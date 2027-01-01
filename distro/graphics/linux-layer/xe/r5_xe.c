/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe under R5's shell: every entry of r5_core.h, on xe's own functions. A file of
 * the shell is a file of xe with one address space and one queue of jobs. A buffer
 * is one of xe's, and has a number in each file that used it. xe knows what a file
 * has at which address; the card's tables change behind the back of the program,
 * and every job waits for the last change.
 *
 * Nothing of this has run on a card yet.
 */



#include <drm/drm_drv.h>
#include <drm/drm_gem.h>
#include <drm/intel/pciids.h>
#include <drm/xe_drm.h>
#include <linux/file.h>

#include "regs/xe_engine_regs.h"
#include "regs/xe_gt_regs.h"
#include "xe_bo.h"
#include "xe_device.h"
#include "xe_exec.h"
#include "xe_exec_queue.h"
#include "xe_force_wake.h"
#include "xe_gt.h"
#include "xe_gt_topology.h"
#include "xe_guc_hwconfig.h"
#include "xe_mmio.h"
#include "xe_module.h"
#include "xe_pat.h"
#include "xe_pci_types.h"
#include "xe_ttm_vram_mgr.h"
#include "xe_vm.h"

#include <r5_layer_haiku.h>

#include "r5_drm_core.h"
#include "r5_xe.h"
#include "r5_xe_picture.h"
#include "r5_xe_safe.h"


/* page 0 has nothing, so that a program's mistake is found */
#define FIRST_ADDRESS	0x1000ull
/* xe has a bit for each kind of memory */
#define SYSTEM_MEMORY	BIT(0)
#define VIDEO_MEMORY	BIT(1)
/* as many jobs as the shell lets a job wait for, and one for the addresses */
#define FEW_WAITS		8

int lx_module_drm_core_init(void);
void lx_module_drm_core_exit(void);
int lx_module_gpu_buddy_module_init(void);
void lx_module_gpu_buddy_module_exit(void);
int lx_module_drm_sched_fence_slab_init(void);
void lx_module_drm_sched_fence_slab_fini(void);
int lx_module_xe_init(void);
void lx_module_xe_exit(void);


struct r5_core_card {
	struct pci_dev* pci;
	struct xe_device* xe;
	const struct pci_driver* driver;
	const struct known_platform* platform;
	struct r5_xe_host host;
	/* with Intel's table about the chip after it */
	r5_gpu_intel_xe_info* block;
	/*	The numbers of buffers: open, close and new buffers come without the lock
		of the shell. */
	struct mutex lock;
	/* shows buffers to programs; no job goes through it */
	struct file* viewer;
	bool lost;
};

struct r5_core_file {
	struct r5_core_card* card;
	struct r5_drm_file own;
	u32 addresses;				/* xe's number of the address space */
	u32 queue;					/* and of the queue of jobs */
	/* the last change of the addresses */
	struct dma_fence* changed;
};

struct r5_core_bo {
	struct r5_core_card* card;
	struct r5_drm_bo own;
	bool hidden;				/* no program looks into it */
};

struct r5_core_fence {
	struct r5_drm_fence own;
};

/*	The cards for this driver. i915 and R5's own drivers have the older ones, also
	where xe knows them. Linux takes an Arc A with xe only when it is told to; what that
	means is in docs/design/GPU-LINUX-CORE.md, section 18. */
static const struct known_platform {
	enum xe_platform its;
	u32 number;
	const char* name;
} kPlatforms[] = {
	{ XE_DG2, R5_GPU_INTEL_PLATFORM_ALCHEMIST, "Intel Arc A-Series" },
	{ XE_LUNARLAKE, R5_GPU_INTEL_PLATFORM_LUNARLAKE, "Intel Lunar Lake" },
	{ XE_BATTLEMAGE, R5_GPU_INTEL_PLATFORM_BATTLEMAGE, "Intel Arc B-Series" },
};

/*	And the numbers of these cards, as Intel's own list has them. Not those of the
	cards for servers with the chip of Arc A (INTEL_ATS_M_IDS). */
#define NUMBER_OF(id)	id
static const u16 kNumbers[] = {
	INTEL_DG2_IDS(NUMBER_OF),
	INTEL_LNL_IDS(NUMBER_OF),
	INTEL_BMG_IDS(NUMBER_OF),
};
#undef NUMBER_OF

static bool sInUse;


/* #pragma mark - files */


/* Gives the file a queue, in the place of the one that it has. */
static int
new_queue(struct r5_core_file* file)
{
	struct drm_device* device = &file->card->xe->drm;
	struct drm_xe_engine_class_instance engine = {
		.engine_class = DRM_XE_ENGINE_CLASS_RENDER,
	};
	struct drm_xe_exec_queue_create create = {
		.width = 1,
		.num_placements = 1,
		.vm_id = file->addresses,
		.instances = (uintptr_t)&engine,
	};
	struct drm_xe_exec_queue_destroy destroy = { .exec_queue_id = file->queue };
	int status;

	do {
		status = xe_exec_queue_create_ioctl(device, &create, file->own.drm);
	} while (r5_drm_try_again(status));
	if (status != 0)
		return status;
	/* ends what still runs in the old one */
	if (file->queue != 0)
		xe_exec_queue_destroy_ioctl(device, &destroy, file->own.drm);
	file->queue = create.exec_queue_id;
	return 0;
}


/*	Before each job the engine forgets all addresses itself. xe does so in address spaces
	with a spare page behind the empty places; here it is the second guard against
	22022079272 (r5_xe_safe.h), for when GuC did not forget one. */
static int
forget_before_jobs(struct r5_core_file* file)
{
	struct xe_vm* addresses;

	if (!r5_xe_is_safe_way(file->card->xe))
		return 0;
	addresses = xe_vm_lookup(to_xe_file(file->own.drm), file->addresses);
	if (addresses == NULL)
		return -ENOENT;
	/* it is new, and has no job yet */
	addresses->batch_invalidate_tlb = true;
	xe_vm_put(addresses);
	return 0;
}


static int
xe_core_file_open(struct r5_core_card* card, struct r5_core_file** _file)
{
	struct r5_core_file* file = kzalloc_obj(*file);
	struct drm_xe_vm_create create = {};
	int status;

	if (file == NULL)
		return R5_CORE_NO_MEMORY;
	file->card = card;
	do {
		status = r5_drm_file_open(&card->xe->drm, &file->own);
	} while (r5_drm_try_again(status));
	if (status != 0) {
		kfree(file);
		return r5_drm_answer(status);
	}
	do {
		/*	Behind an address without a buffer is nothing before version 20: Mesa
			counts on that there, and from 20 on it does not (has_scratch_page in
			anv_physical_device.c). A write goes nowhere, and a read gives 0. */
		if (GRAPHICS_VER(card->xe) < 20)
			create.flags = DRM_XE_VM_CREATE_FLAG_SCRATCH_PAGE;
		status = xe_vm_create_ioctl(&card->xe->drm, &create, file->own.drm);
	} while (r5_drm_try_again(status));
	if (status == 0) {
		file->addresses = create.vm_id;
		status = forget_before_jobs(file);
	}
	if (status == 0)
		status = new_queue(file);
	if (status != 0) {
		fput(file->own.file);
		kfree(file);
		return r5_drm_answer(status);
	}
	*_file = file;
	return R5_CORE_OK;
}


/* xe ends the jobs of a file that is closed */
static void
xe_core_file_close(struct r5_core_file* file)
{
	mutex_lock(&file->card->lock);
	r5_drm_forget_file(&file->own);
	mutex_unlock(&file->card->lock);
	dma_fence_put(file->changed);
	fput(file->own.file);
	kfree(file);
}


static int
xe_core_file_renew(struct r5_core_file* file)
{
	return r5_drm_answer(new_queue(file));
}


static void
xe_core_team_gone(struct r5_core_card* card, int32_t team)
{
	lx_files_team_gone(team);
}


/* #pragma mark - buffers */


static u64
video_memory(struct xe_device* xe)
{
	return IS_DGFX(xe) ? ttm_manager_type(&xe->ttm, XE_PL_VRAM0)->size : 0;
}


static int
xe_core_bo_create(struct r5_core_file* file, uint32_t domain, uint32_t* flags,
	uint64_t bytes, struct r5_core_bo** _bo)
{
	struct xe_device* xe = file->card->xe;
	/*	xe clears all memory that a program can have */
	struct drm_xe_gem_create create = {
		.size = bytes,
		.placement = SYSTEM_MEMORY,
		.cpu_caching = DRM_XE_GEM_CPU_CACHING_WB,
	};
	struct r5_core_bo* bo;
	int status;

	if (domain == R5_GPU_DOMAIN_VRAM && IS_DGFX(xe)) {
		/* the computer's memory when it is full */
		create.placement |= VIDEO_MEMORY;
		create.cpu_caching = DRM_XE_GEM_CPU_CACHING_WC;
		*flags &= R5_GPU_BO_VRAM_CLEARED | R5_GPU_BO_NO_CPU;
		if (file->card->block->visible_vram_bytes >= video_memory(xe))
			*flags &= ~R5_GPU_BO_NO_CPU;
		if ((*flags & R5_GPU_BO_NO_CPU) == 0)
			create.flags = DRM_XE_GEM_CREATE_FLAG_NEEDS_VISIBLE_VRAM;
	} else if (domain == R5_GPU_DOMAIN_GTT) {
		*flags &= R5_GPU_BO_WC;
		if (*flags != 0)
			create.cpu_caching = DRM_XE_GEM_CPU_CACHING_WC;
	} else
		return R5_CORE_NOT_SUPPORTED;

	bo = kzalloc_obj(*bo);
	if (bo == NULL)
		return R5_CORE_NO_MEMORY;
	bo->card = file->card;
	bo->hidden = domain == R5_GPU_DOMAIN_VRAM
		&& (*flags & R5_GPU_BO_NO_CPU) != 0;
	INIT_LIST_HEAD(&bo->own.names);
	do {
		status = xe_gem_create_ioctl(&xe->drm, &create, file->own.drm);
	} while (r5_drm_try_again(status));
	if (status == 0) {
		bo->own.object = drm_gem_object_lookup(file->own.drm, create.handle);
		drm_gem_handle_delete(file->own.drm, create.handle);
		if (bo->own.object == NULL)
			status = -ENOENT;
	}
	if (status != 0) {
		kfree(bo);
		return r5_drm_answer(status);
	}
	*_bo = bo;
	return R5_CORE_OK;
}


static void
xe_core_bo_put(struct r5_core_bo* bo)
{
	mutex_lock(&bo->card->lock);
	r5_drm_forget_bo(&bo->own);
	mutex_unlock(&bo->card->lock);
	/* xe keeps the memory while a job uses it */
	drm_gem_object_put(bo->own.object);
	kfree(bo);
}


static int
xe_core_bo_map(struct r5_core_bo* bo, int32_t* _area)
{
	struct r5_core_card* card = bo->card;
	struct drm_file* viewer = card->viewer->private_data;
	struct drm_xe_gem_mmap_offset place = {};
	void* address = NULL;
	int area = -1;
	int status;

	if (bo->hidden)
		return R5_CORE_NOT_SUPPORTED;
	status = drm_gem_handle_create(viewer, bo->own.object, &place.handle);
	if (status != 0)
		return r5_drm_answer(status);
	status = xe_gem_mmap_offset_ioctl(&card->xe->drm, &place, viewer);
	if (status == 0) {
		status = lx_haiku_mmap(card->viewer, place.offset,
			bo->own.object->size, 1, &address, &area);
	}
	/* what the program sees now keeps the buffer */
	drm_gem_handle_delete(viewer, place.handle);
	*_area = area;
	return r5_drm_answer(status);
}


/* #pragma mark - addresses */


static int
change_addresses(struct r5_core_file* file, struct drm_xe_vm_bind* change)
{
	struct drm_xe_sync done = {
		.flags = DRM_XE_SYNC_FLAG_SIGNAL,
		.addr = (uintptr_t)&file->changed,
	};
	int status;

	change->vm_id = file->addresses;
	change->num_binds = 1;
	change->num_syncs = 1;
	/* read only during the call below; every caller drops "change" after it */
	// cppcheck-suppress autoVariables
	change->syncs = (uintptr_t)&done;
	do {
		status = xe_vm_bind_ioctl(&file->card->xe->drm, change, file->own.drm);
	} while (r5_drm_try_again(status));
	return r5_drm_answer(status);
}


/*	xe has no way to forbid commands in a piece of memory, or reading: a program
	that asks for less gets more, but only in its own memory. */
static int
xe_core_va_map(struct r5_core_file* file, const struct r5_core_mapping* mapping)
{
	struct xe_device* xe = file->card->xe;
	struct drm_xe_vm_bind change = {
		.bind = {
			.op = DRM_XE_VM_BIND_OP_MAP,
			.addr = mapping->va,
			.range = mapping->bytes,
			/* the card looks into the cache of the processor */
			.pat_index = xe->pat.idx[XE_CACHE_WB],
		},
	};
	int status;

	if (mapping->bo == NULL) {
		change.bind.flags = DRM_XE_VM_BIND_FLAG_NULL;
		return change_addresses(file, &change);
	}
	change.bind.obj_offset = mapping->offset;
	if ((mapping->flags & R5_GPU_VA_WRITE) == 0)
		change.bind.flags = DRM_XE_VM_BIND_FLAG_READONLY;
	/* xe refuses a type that does not go with how the processor sees the buffer */
	if ((mapping->flags & R5_GPU_VA_MEMORY_TYPE) != 0)
		change.bind.pat_index = mapping->memory_type;

	mutex_lock(&file->card->lock);
	status = r5_drm_name_of(&file->own, &mapping->bo->own, &change.bind.obj);
	mutex_unlock(&file->card->lock);
	if (status != 0)
		return r5_drm_answer(status);
	return change_addresses(file, &change);
}


static int
xe_core_va_clear(struct r5_core_file* file, uint64_t va, uint64_t bytes)
{
	struct drm_xe_vm_bind change = {
		.bind = {
			.op = DRM_XE_VM_BIND_OP_UNMAP,
			.addr = va,
			.range = bytes,
		},
	};

	return change_addresses(file, &change);
}


/* #pragma mark - jobs */


static int
xe_core_lost(struct r5_core_card* card)
{
	if (xe_device_wedged(card->xe) || drm_dev_is_unplugged(&card->xe->drm))
		WRITE_ONCE(card->lost, true);
	return READ_ONCE(card->lost);
}


static int
xe_core_submit(struct r5_core_file* file, const struct r5_core_job* job,
	struct r5_core_fence** _fence)
{
	struct drm_xe_sync few[FEW_WAITS + 2] = {};
	struct drm_xe_sync* syncs = few;
	struct drm_xe_exec exec = {
		.exec_queue_id = file->queue,
		.num_batch_buffer = 1,
	};
	struct r5_core_fence* fence;
	int status;
	u32 i;

	if (xe_core_lost(file->card))
		return R5_CORE_LOST;
	/* the shell keeps to the facts */
	if (job->ring != 0 || job->ib_count != 1)
		return R5_CORE_NOT_SUPPORTED;
	fence = kzalloc_obj(*fence);
	if (fence == NULL)
		return R5_CORE_NO_MEMORY;
	if (job->wait_count > FEW_WAITS) {
		syncs = kvcalloc(job->wait_count + 2, sizeof(*syncs), GFP_KERNEL);
		if (syncs == NULL) {
			kfree(fence);
			return R5_CORE_NO_MEMORY;
		}
	}

	syncs[0].flags = DRM_XE_SYNC_FLAG_SIGNAL;
	syncs[0].addr = (uintptr_t)&fence->own.fence;
	exec.num_syncs = 1;
	if (file->changed != NULL)
		syncs[exec.num_syncs++].addr = (uintptr_t)file->changed;
	for (i = 0; i < job->wait_count; i++)
		syncs[exec.num_syncs++].addr = (uintptr_t)job->waits[i]->own.fence;
	exec.syncs = (uintptr_t)syncs;
	/* as Mesa gives it to xe: the highest bit of the address goes on to the top */
	exec.address = xe_device_canonicalize_addr(file->card->xe,
		job->ibs[0].gpu_va);
	do {
		status = xe_exec_ioctl(&file->card->xe->drm, &exec, file->own.drm);
	} while (r5_drm_try_again(status));
	if (syncs != few)
		kvfree(syncs);
	if (status != 0) {
		dma_fence_put(fence->own.fence);
		kfree(fence);
		/* the queue is no more: a new one */
		return status == -ECANCELED ? R5_CORE_LOST : r5_drm_answer(status);
	}
	*_fence = fence;
	return R5_CORE_OK;
}


static int
xe_core_fence_state(struct r5_core_fence* fence)
{
	int status = dma_fence_get_status(fence->own.fence);

	if (status == 0)
		return R5_CORE_RUNS;
	if (status > 0)
		return R5_CORE_DONE;
	/*	The job that hung has one of these, and the one that ran when its file was
		closed; the others of the queue have -ECANCELED. */
	return status == -ETIME || status == -EIO
		? R5_CORE_GUILTY : R5_CORE_INNOCENT;
}


static void
xe_core_fence_hook(struct r5_core_fence* fence, void (*hook)(void* cookie),
	void* cookie)
{
	r5_drm_fence_hook(&fence->own, hook, cookie);
}


static void
xe_core_fence_put(struct r5_core_fence* fence)
{
	r5_drm_fence_put(&fence->own);
	kfree(fence);
}


/* #pragma mark - the card */


/*	What xe answers to the questions of Mesa (xe_query.c). R5's library makes the
	same answers of it. */
static void
fill_answers(struct r5_core_card* card, r5_gpu_intel_xe_info* block)
{
	struct xe_device* xe = card->xe;
	struct xe_gt* gt = xe_root_mmio_gt(xe);
	const struct xe_uc_fw_version* version
		= &gt->uc.guc.fw.versions.found[XE_UC_FW_VER_COMPATIBILITY];

	BUILD_BUG_ON(sizeof(gt->fuse_topo.g_dss_mask) > sizeof(block->geometry_mask));
	BUILD_BUG_ON(sizeof(gt->fuse_topo.c_dss_mask) > sizeof(block->compute_mask));
	BUILD_BUG_ON(sizeof(gt->fuse_topo.l3_bank_mask) > sizeof(block->l3_mask));
	BUILD_BUG_ON(sizeof(gt->fuse_topo.eu_mask_per_dss) > sizeof(block->eu_mask));

	block->graphics_major = REG_FIELD_GET(GMD_ID_ARCH_MASK, gt->info.gmdid);
	block->graphics_minor = REG_FIELD_GET(GMD_ID_RELEASE_MASK, gt->info.gmdid);
	block->graphics_revision = REG_FIELD_GET(GMD_ID_REVID, gt->info.gmdid);
	block->va_bits = xe->info.va_bits;
	block->min_alignment = xe->info.vram_flags & XE_VRAM_FLAGS_NEED64K
		? SZ_64K : SZ_4K;
	block->memory_types = xe->pat.n_entries;
	block->submission_version[0] = version->major;
	block->submission_version[1] = version->minor;
	block->submission_version[2] = version->patch;
	if (IS_DGFX(xe)) {
		block->visible_vram_bytes = xe_ttm_vram_get_cpu_visible_size(
			ttm_manager_type(&xe->ttm, XE_PL_VRAM0));
	}
	memcpy(block->geometry_mask, gt->fuse_topo.g_dss_mask,
		sizeof(gt->fuse_topo.g_dss_mask));
	memcpy(block->compute_mask, gt->fuse_topo.c_dss_mask,
		sizeof(gt->fuse_topo.c_dss_mask));
	memcpy(block->eu_mask, gt->fuse_topo.eu_mask_per_dss,
		sizeof(gt->fuse_topo.eu_mask_per_dss));
	if (gt->fuse_topo.eu_type == XE_GT_EU_TYPE_SIMD16)
		block->flags |= R5_GPU_INTEL_XE_EU_SIMD16;
	if (xe_gt_topology_report_l3(gt)) {
		memcpy(block->l3_mask, gt->fuse_topo.l3_bank_mask,
			sizeof(gt->fuse_topo.l3_bank_mask));
		block->flags |= R5_GPU_INTEL_XE_HAS_L3_MASK;
	}
	if (block->table_bytes != 0)
		xe_guc_hwconfig_copy(&gt->uc.guc, block + 1);
}


static int
fill_block(struct r5_core_card* card)
{
	struct xe_device* xe = card->xe;
	struct xe_gt* gt = xe_root_mmio_gt(xe);
	const u32 table = xe_guc_hwconfig_size(&gt->uc.guc);
	r5_gpu_intel_info* block;
	const u32 units = bitmap_weight(gt->fuse_topo.eu_mask_per_dss,
		XE_MAX_EU_FUSE_BITS);
	const u32 perSlice = min_t(u32, gt->steering_dss_per_grp,
		R5_GPU_INTEL_MAX_SUBSLICES);
	unsigned int part;

	card->block = kzalloc(sizeof(*card->block) + table, GFP_KERNEL);
	if (card->block == NULL)
		return -ENOMEM;
	card->block->table_bytes = table;
	fill_answers(card, card->block);

	block = &card->block->common;
	block->size = sizeof(*card->block) + table;
	block->version = R5_GPU_INTEL_XE_INFO_VERSION;
	block->device_id = card->pci->device;
	block->revision = card->pci->revision;
	/* 20.04 is 204, and 12.55 is 125, as for i915's cards */
	block->graphics_ver = GRAPHICS_VERx100(xe) < 2000
		? GRAPHICS_VERx100(xe) / 10
		: GRAPHICS_VERx100(xe) / 100 * 10 + GRAPHICS_VERx100(xe) % 100;
	block->platform = card->platform->number;
	block->flags = xe->info.has_llc ? R5_GPU_INTEL_HAS_LLC : 0;
	block->max_subslices = perSlice;
	block->max_eus_per_subslice = units;
	for_each_set_bit(part, gt->fuse_topo.g_dss_mask, XE_MAX_DSS_FUSE_BITS) {
		u32 slice = part / perSlice;

		if (slice >= R5_GPU_INTEL_MAX_SLICES)
			break;
		block->slice_mask |= BIT(slice);
		block->subslice_mask[slice] |= BIT(part % perSlice);
		block->eu_mask[slice][part % perSlice] = GENMASK(units - 1, 0);
		block->max_slices = slice + 1;
		block->eu_total += units;
	}
	block->ppgtt_bytes = 1ull << xe->info.va_bits;
	block->ggtt_bytes = SZ_4G;
	block->huc = R5_GPU_INTEL_HUC_OFF;
	block->engine_count = 1;
	block->engine[0].engine_class = R5_GPU_INTEL_ENGINE_RENDER;
	return 0;
}


static void
xe_core_facts(struct r5_core_card* card, struct r5_core_facts* facts)
{
	const struct pci_dev* pci = card->pci;
	struct xe_device* xe = card->xe;

	facts->info.vendor = R5_GPU_VENDOR_INTEL;
	facts->info.device = pci->device;
	facts->info.revision = pci->revision;
	facts->info.subsystem_vendor = pci->subsystem_vendor;
	facts->info.subsystem_device = pci->subsystem_device;
	facts->info.bus = card->host.bus;
	facts->info.dev = card->host.device;
	facts->info.func = card->host.function;
	facts->info.vram_bytes = video_memory(xe);
	facts->info.visible_vram_bytes = card->block->visible_vram_bytes;
	facts->info.va_offset = FIRST_ADDRESS;
	facts->info.va_max = card->block->common.ppgtt_bytes;
	facts->info.timestamp_hz = xe_root_mmio_gt(xe)->info.reference_clock;
	facts->info.vendor_block_size = card->block->common.size;
	facts->info.vendor_block_version = R5_GPU_INTEL_XE_INFO_VERSION;
	facts->vendor_block = card->block;
	facts->max_ibs = 1;
	facts->memory_types = card->block->memory_types;
	facts->engines.ring_count = 1;
	facts->engines.ring[0].engine = R5_GPU_ENGINE_3D;
	facts->engines.ring[0].address_align = 8;
	facts->engines.ring[0].size_align = 8;
	strscpy(facts->name, card->platform->name, sizeof(facts->name));
}


static int
xe_core_read_reg(struct r5_core_card* card, uint32_t offset, uint32_t instance,
	uint32_t* _value)
{
	struct xe_gt* gt = xe_root_mmio_gt(card->xe);
	const struct xe_reg place = { .addr = offset };

	/* the clock of the engine for 3D, and nothing else */
	if (offset != R5_GPU_INTEL_REG_TIMESTAMP
			&& offset != R5_GPU_INTEL_REG_TIMESTAMP_HI)
		return R5_CORE_BAD_VALUE;
	xe_with_force_wake(awake, gt_to_fw(gt), XE_FW_RENDER) {
		*_value = xe_mmio_read32(&gt->mmio, place);
	}
	return R5_CORE_OK;
}


static int
xe_core_enter(struct r5_core_card* card)
{
	return r5_drm_answer(lx_task_enter());
}


const struct r5_core_ops kXeCore = {
	.name = "xe",
	.facts = xe_core_facts,
	.lost = xe_core_lost,
	.enter = xe_core_enter,
	.file_open = xe_core_file_open,
	.file_close = xe_core_file_close,
	.file_renew = xe_core_file_renew,
	.team_gone = xe_core_team_gone,
	.bo_create = xe_core_bo_create,
	.bo_put = xe_core_bo_put,
	.bo_map = xe_core_bo_map,
	.va_map = xe_core_va_map,
	.va_clear = xe_core_va_clear,
	.submit = xe_core_submit,
	.fence_state = xe_core_fence_state,
	.fence_hook = xe_core_fence_hook,
	.fence_put = xe_core_fence_put,
	.read_reg = xe_core_read_reg,
};


/* #pragma mark - start and stop */


/*	From xe's own table alone, so that a card that cannot be used is never
	touched. */
static const struct known_platform*
find_platform(const struct pci_device_id* entry)
{
	const struct xe_device_desc* about = (const void*)entry->driver_data;
	u32 i;

	for (i = 0; i < ARRAY_SIZE(kPlatforms); i++) {
		if (about->platform == kPlatforms[i].its)
			return kPlatforms + i;
	}
	return NULL;
}


static int
start_card(struct r5_core_card* card)
{
	static char sThisCard[8];
	const struct pci_device_id* entry;
	int status = -ENODEV;

	card->pci = pci_get_domain_bus_and_slot(0, card->host.bus,
		PCI_DEVFN(card->host.device, card->host.function));
	if (card->pci == NULL)
		return -ENODEV;
	card->driver = lx_pci_registered_driver();
	entry = pci_match_id(card->driver->id_table, card->pci);
	/* whoever starts a driver keeps the card awake meanwhile, as Linux's bus */
	pm_runtime_get_noresume(&card->pci->dev);
	if (entry != NULL && r5_xe_has_card(card->pci->device))
		card->platform = find_platform(entry);
	/* xe asks whether somebody chose it for this card: R5 did, with its own list */
	snprintf(sThisCard, sizeof(sThisCard), "%04x", card->pci->device);
	xe_modparam.force_probe = sThisCard;
	if (card->platform != NULL)
		status = card->driver->probe(card->pci, entry);
	if (status != 0) {
		status = r5_drm_start_failed(card->pci, status);
		r5_drm_release_card(card->pci);
		return status;
	}
	card->xe = pdev_to_xe_device(card->pci);
	/*	Without Linux's report of a hang (CONFIG_DEV_COREDUMP), xe still collects
		for it at each hang, and never gives that back. This says that there is a
		report already. */
	card->xe->devcoredump.captured = true;

	status = xe_core_lost(card) || xe_root_mmio_gt(card->xe) == NULL ? -EIO : 0;
	if (status == 0)
		status = fill_block(card);
	if (status == 0) {
		card->viewer = r5_drm_open(&card->xe->drm);
		status = PTR_ERR_OR_ZERO(card->viewer);
	}
	if (status != 0) {
		status = r5_drm_start_failed(card->pci, status);
		card->driver->remove(card->pci);
		r5_drm_release_card(card->pci);
	}
	return status;
}


int
r5_xe_has_card(uint32_t device)
{
	u32 i;

	for (i = 0; i < ARRAY_SIZE(kNumbers); i++) {
		if (kNumbers[i] == device)
			return 1;
	}
	return 0;
}


int
r5_xe_start(const struct r5_xe_host* host, struct r5_core_card** _card)
{
	struct r5_core_card* card;
	int status;

	if (sInUse)
		return R5_CORE_BUSY;
	if (lx_task_enter() != 0)
		return R5_CORE_NO_MEMORY;
	card = kzalloc_obj(*card);
	if (card == NULL)
		return R5_CORE_NO_MEMORY;
	mutex_init(&card->lock);
	card->host = *host;
	sInUse = true;

	/* what of the video memory the processor sees stays as the computer set it */
	xe_modparam.force_vram_bar_size = -1;
	r5_xe_picture_is_at(host->picture_start, host->picture_bytes);

	status = lx_module_drm_core_init();
	if (status != 0)
		goto noDrm;
	status = lx_module_gpu_buddy_module_init();
	if (status != 0)
		goto noBuddy;
	status = lx_module_drm_sched_fence_slab_init();
	if (status != 0)
		goto noScheduler;
	status = lx_module_xe_init();
	if (status != 0)
		goto noModule;
	status = start_card(card);
	if (status == 0) {
		*_card = card;
		return R5_CORE_OK;
	}

	rcu_barrier();
	lx_module_xe_exit();
noModule:
	lx_module_drm_sched_fence_slab_fini();
noScheduler:
	lx_module_gpu_buddy_module_exit();
noBuddy:
	lx_module_drm_core_exit();
noDrm:
	lx_pci_exit();
	kfree(card->block);
	kfree(card);
	sInUse = false;
	return r5_drm_answer(status);
}


void
r5_xe_rest(struct r5_core_card* card)
{
	lx_task_enter_wait();
	/* the shell lets nobody in any more; this is for a call that did not end in
	 * time */
	WRITE_ONCE(card->lost, true);
	card->driver->shutdown(card->pci);
}


void
r5_xe_stop(struct r5_core_card* card)
{
	lx_task_enter_wait();
	fput(card->viewer);
	flush_delayed_fput();
	card->driver->remove(card->pci);
	r5_drm_release_card(card->pci);
	rcu_barrier();
	lx_module_xe_exit();
	lx_module_drm_sched_fence_slab_fini();
	lx_module_gpu_buddy_module_exit();
	lx_module_drm_core_exit();
	lx_pci_exit();
	kfree(card->block);
	kfree(card);
	sInUse = false;
}
