/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * i915 under R5's shell: every entry of r5_core.h, on i915's own functions. A
 * file of the shell is a file of i915 with one address space and one context. A
 * buffer is one of i915's, and has a number in each file that used it. What a
 * file has at which address goes with each job, as Intel's own programs do it.
 */


#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_syncobj.h>
#include <drm/i915_drm.h>
#include <linux/dma-fence.h>
#include <linux/dma-fence-array.h>
#include <linux/file.h>

#include "gem/i915_gem_context.h"
#include "gem/i915_gem_ioctls.h"
#include "gem/i915_gem_object.h"
#include "gt/intel_engine_regs.h"
#include "gt/intel_gpu_commands.h"
#include "gt/intel_gt.h"
#include "gt/intel_reset.h"
#include "i915_drv.h"
#include "i915_file_private.h"

#include <r5_layer_haiku.h>

#include "r5_i915.h"
#include "r5_i915_private.h"


/* page 0 has nothing, so that a program's mistake is found */
#define FIRST_ADDRESS	0x1000ull

int lx_module_drm_core_init(void);
void lx_module_drm_core_exit(void);
int lx_module_gpu_buddy_module_init(void);
void lx_module_gpu_buddy_module_exit(void);
int lx_module_i915_init(void);
void lx_module_i915_exit(void);


struct r5_core_card {
	struct pci_dev* pci;
	struct drm_i915_private* i915;
	const struct pci_driver* driver;
	r5_gpu_intel_info block;
	/*	The numbers of buffers: open, close and new buffers come without the lock
		of the shell. */
	struct mutex lock;
	/* shows buffers to programs; no job goes through it */
	struct file* viewer;
	u64 submitted;			/* under the shell's lock */
};

struct r5_core_file {
	struct r5_core_card* card;
	struct file* file;
	struct drm_file* drm;
	u32 addresses;			/* i915's number of the address space */
	u32 contextNumber;
	struct i915_gem_context* context;
	struct list_head names;	/* of buffers, under the card's lock */
};

/* the number that a buffer has in one file */
struct name {
	struct list_head ofBuffer;
	struct list_head ofFile;
	struct r5_core_file* file;
	u32 number;
};

struct r5_core_bo {
	struct r5_core_card* card;
	struct drm_i915_gem_object* object;
	struct list_head names;
	u64 lastJob;			/* the last one that lists it */
};

struct r5_core_fence {
	struct dma_fence* fence;
	struct dma_fence_cb callback;
	struct i915_gem_context* context;
	void (*hook)(void* cookie);
	void* cookie;
};

/*	Stands for a fence of another file. i915 gives the error of a fence to the job
	that waits for it, and does not run that job. In R5 a program does not pay for
	the mistake of another one. */
struct stand_in {
	struct dma_fence fence;
	struct dma_fence_cb callback;
	struct dma_fence* real;
	spinlock_t lock;
};

const struct r5_i915_host* gR5I915Host;


static int
to_answer(int status)
{
	switch (status) {
		case 0:
			return R5_CORE_OK;
		case -EAGAIN:
		case -EBUSY:
		case -ENOSPC:
			return R5_CORE_BUSY;
		case -ENOMEM:
			return R5_CORE_NO_MEMORY;
		case -EINVAL:
		case -E2BIG:
			return R5_CORE_BAD_VALUE;
		case -EIO:
			return R5_CORE_LOST;
		case -ENODEV:
		case -EOPNOTSUPP:
			return R5_CORE_NOT_SUPPORTED;
		default:
			return R5_CORE_FAILED;
	}
}


/*	i915 may give up a wait for a lock when a signal came. The program does not
	ask again then, as it does on Linux; so this does. A program that is being
	killed needs no answer. */
static bool
try_again(int status)
{
	if (status != -EINTR && status != -ERESTARTSYS)
		return false;
	if (fatal_signal_pending(current))
		return false;
	usleep_range(50, 100);
	return true;
}


/* #pragma mark - files */


static struct file*
open_card(struct drm_i915_private* i915)
{
	static const struct file_operations kNeverOpen = {};
	struct drm_minor* minor = i915->drm.render;
	const struct file_operations* calls = i915->drm.driver->fops;
	struct file* file = anon_inode_getfile("i915", calls, NULL,
		O_RDWR | O_NONBLOCK);
	int status;

	if (IS_ERR(file))
		return file;
	file->f_inode->i_rdev = MKDEV(DRM_MAJOR, minor->index);
	status = calls->open(file->f_inode, file);
	if (status == 0)
		return file;

	/* it was never open, so it is not closed either */
	file->f_op = &kNeverOpen;
	fput(file);
	return ERR_PTR(status);
}


/* Gives the file a context, in the place of the one that it has. */
static int
new_context(struct r5_core_file* file)
{
	struct drm_device* device = &file->card->i915->drm;
	struct drm_i915_file_private* own = file->drm->driver_priv;
	struct drm_i915_gem_context_create_ext create = {
		.flags = I915_CONTEXT_CREATE_FLAGS_SINGLE_TIMELINE,
	};
	struct drm_i915_gem_context_param set = {};
	struct i915_gem_context* context;
	int status;

	/*	i915 counts the mistakes of a file and gives it no context after three.
		In R5 the shell decides that. */
	atomic_set(&own->ban_score, 0);
	do {
		status = i915_gem_context_create_ioctl(device, &create, file->drm);
	} while (try_again(status));
	if (status != 0)
		return status;

	set.ctx_id = create.ctx_id;
	set.param = I915_CONTEXT_PARAM_VM;
	set.value = file->addresses;
	status = i915_gem_context_setparam_ioctl(device, &set, file->drm);
	if (status == 0) {
		/* after a mistake all of its jobs end, and it takes no new ones */
		set.param = I915_CONTEXT_PARAM_RECOVERABLE;
		set.value = 0;
		status = i915_gem_context_setparam_ioctl(device, &set, file->drm);
	}
	context = ERR_PTR(status);
	if (status == 0)
		context = i915_gem_context_lookup(own, create.ctx_id);
	if (IS_ERR(context)) {
		struct drm_i915_gem_context_destroy destroy = {
			.ctx_id = create.ctx_id,
		};

		i915_gem_context_destroy_ioctl(device, &destroy, file->drm);
		return PTR_ERR(context);
	}

	if (file->context != NULL) {
		struct drm_i915_gem_context_destroy destroy = {
			.ctx_id = file->contextNumber,
		};

		i915_gem_context_destroy_ioctl(device, &destroy, file->drm);
		i915_gem_context_put(file->context);
	}
	file->context = context;
	file->contextNumber = create.ctx_id;
	return 0;
}


static int
i915_file_open(struct r5_core_card* card, struct r5_core_file** _file)
{
	struct r5_core_file* file = kzalloc_obj(*file);
	struct drm_i915_gem_vm_control addresses = {};
	int status;

	if (file == NULL)
		return R5_CORE_NO_MEMORY;
	file->card = card;
	INIT_LIST_HEAD(&file->names);
	file->file = open_card(card->i915);
	if (IS_ERR(file->file)) {
		status = PTR_ERR(file->file);
		kfree(file);
		return to_answer(status);
	}
	file->drm = file->file->private_data;
	do {
		status = i915_gem_vm_create_ioctl(&card->i915->drm, &addresses,
			file->drm);
	} while (try_again(status));
	if (status == 0) {
		file->addresses = addresses.vm_id;
		status = new_context(file);
	}
	if (status != 0) {
		fput(file->file);
		kfree(file);
		return to_answer(status);
	}
	*_file = file;
	return R5_CORE_OK;
}


static void
i915_file_close(struct r5_core_file* file)
{
	struct name* name;
	struct name* next;

	/* the numbers themselves go with the file */
	mutex_lock(&file->card->lock);
	list_for_each_entry_safe(name, next, &file->names, ofFile) {
		list_del(&name->ofBuffer);
		kfree(name);
	}
	mutex_unlock(&file->card->lock);
	i915_gem_context_put(file->context);
	fput(file->file);
	kfree(file);
}


static int
i915_file_renew(struct r5_core_file* file)
{
	return to_answer(new_context(file));
}


/*	Files of Linux that a program has by number. None of R5's calls gives one yet,
	so nothing is left here (docs/design/GPU-LINUX-CORE.md, section 7). */
static void
i915_team_gone(struct r5_core_card* card, int32_t team)
{
	lx_files_team_gone(team);
}


/* #pragma mark - buffers */


static int
i915_bo_create(struct r5_core_file* file, uint32_t domain, uint32_t* flags,
	uint64_t bytes, struct r5_core_bo** _bo)
{
	struct drm_i915_private* i915 = file->card->i915;
	struct intel_memory_region* memory
		= i915->mm.regions[INTEL_REGION_SMEM];
	struct r5_core_bo* bo;
	int status;

	/* there is no memory of its own, and all of it is cached */
	if (domain != R5_GPU_DOMAIN_GTT)
		return R5_CORE_NOT_SUPPORTED;
	*flags &= ~(R5_GPU_BO_WC | R5_GPU_BO_VRAM_CLEARED);

	bo = kzalloc_obj(*bo);
	if (bo == NULL)
		return R5_CORE_NO_MEMORY;
	bo->card = file->card;
	INIT_LIST_HEAD(&bo->names);
	bo->object = __i915_gem_object_create_user(i915, bytes, &memory, 1);
	if (IS_ERR(bo->object)) {
		status = PTR_ERR(bo->object);
		kfree(bo);
		return to_answer(status);
	}
	/*	i915 would only look for memory when a job uses the buffer. Then nobody
		can tell the program that there is none. */
	do {
		status = i915_gem_object_pin_pages_unlocked(bo->object);
	} while (try_again(status));
	if (status != 0) {
		i915_gem_object_put(bo->object);
		kfree(bo);
		return to_answer(status);
	}
	*_bo = bo;
	return R5_CORE_OK;
}


static void
i915_bo_put(struct r5_core_bo* bo)
{
	struct name* name;
	struct name* next;

	mutex_lock(&bo->card->lock);
	list_for_each_entry_safe(name, next, &bo->names, ofBuffer) {
		list_del(&name->ofFile);
		drm_gem_handle_delete(name->file->drm, name->number);
		kfree(name);
	}
	mutex_unlock(&bo->card->lock);
	/* a job that runs has the buffer too, and its pages */
	i915_gem_object_unpin_pages(bo->object);
	i915_gem_object_put(bo->object);
	kfree(bo);
}


static int
i915_bo_map(struct r5_core_bo* bo, int32_t* _area)
{
	struct r5_core_card* card = bo->card;
	struct drm_file* viewer = card->viewer->private_data;
	struct drm_i915_gem_mmap_offset place = { .flags = I915_MMAP_OFFSET_WB };
	void* address = NULL;
	int area = -1;
	int status;

	status = drm_gem_handle_create(viewer, &bo->object->base, &place.handle);
	if (status != 0)
		return to_answer(status);
	status = i915_gem_mmap_offset_ioctl(&card->i915->drm, &place, viewer);
	if (status == 0) {
		status = lx_haiku_mmap(card->viewer, place.offset,
			bo->object->base.size, 1, &address, &area);
	}
	/* what the program sees now keeps the buffer */
	drm_gem_handle_delete(viewer, place.handle);
	*_area = area;
	return to_answer(status);
}


/* The number of a buffer in a file; it gets one when it has none. */
static int
name_of(struct r5_core_file* file, struct r5_core_bo* bo, u32* _number)
{
	struct name* name;
	int status;

	list_for_each_entry(name, &bo->names, ofBuffer) {
		if (name->file == file) {
			*_number = name->number;
			return 0;
		}
	}
	name = kzalloc_obj(*name);
	if (name == NULL)
		return -ENOMEM;
	name->file = file;
	status = drm_gem_handle_create(file->drm, &bo->object->base,
		&name->number);
	if (status != 0) {
		kfree(name);
		return status;
	}
	list_add(&name->ofBuffer, &bo->names);
	list_add(&name->ofFile, &file->names);
	*_number = name->number;
	return 0;
}


/* #pragma mark - waiting for another file */


static const char*
stand_in_name(struct dma_fence* fence)
{
	return "r5";
}


static void
stand_in_free(struct dma_fence* fence)
{
	struct stand_in* standIn = container_of(fence, struct stand_in, fence);

	dma_fence_put(standIn->real);
	kfree_rcu(standIn, fence.rcu);
}


static const struct dma_fence_ops kStandIn = {
	.get_driver_name = stand_in_name,
	.get_timeline_name = stand_in_name,
	.release = stand_in_free,
};


static void
stand_in_done(struct dma_fence* real, struct dma_fence_cb* callback)
{
	struct stand_in* standIn = container_of(callback, struct stand_in,
		callback);

	dma_fence_signal(&standIn->fence);
	dma_fence_put(&standIn->fence);
}


static struct dma_fence*
stand_in_for(struct dma_fence* real)
{
	struct stand_in* standIn = kzalloc_obj(*standIn);
	struct dma_fence* fence;

	if (standIn == NULL)
		return NULL;
	fence = &standIn->fence;
	spin_lock_init(&standIn->lock);
	standIn->real = dma_fence_get(real);
	dma_fence_init(fence, &kStandIn, &standIn->lock,
		dma_fence_context_alloc(1), 1);
	/* one for the callback */
	dma_fence_get(fence);
	if (dma_fence_add_callback(real, &standIn->callback, stand_in_done) != 0)
		stand_in_done(real, &standIn->callback);
	return fence;
}


/*	One fence for all that the job waits for. NULL when there is no memory. */
static struct dma_fence*
wait_fence(struct r5_core_file* file, const struct r5_core_job* job)
{
	struct dma_fence_array* all;
	struct dma_fence** fences;
	struct dma_fence* fence;
	u32 count = 0;
	u32 i;

	if (job->wait_count == 0)
		return dma_fence_get_stub();
	fences = kcalloc(job->wait_count, sizeof(*fences), GFP_KERNEL);
	if (fences == NULL)
		return NULL;
	for (i = 0; i < job->wait_count; i++) {
		struct r5_core_fence* wait = job->waits[i];

		/* the jobs of one context come one after the other already */
		if (wait->context == file->context)
			continue;
		fences[count] = stand_in_for(wait->fence);
		if (fences[count] == NULL)
			goto noMemory;
		count++;
	}
	if (count == 0) {
		kfree(fences);
		return dma_fence_get_stub();
	}
	all = dma_fence_array_create(count, fences, dma_fence_context_alloc(1), 1);
	if (all != NULL) {
		fence = &all->base;
		return fence;
	}

noMemory:
	while (count > 0)
		dma_fence_put(fences[--count]);
	kfree(fences);
	return NULL;
}


/* #pragma mark - jobs */


/*	The list of buffers as i915 wants it, with that of the commands first. The
	caller has the card's lock. */
static int
fill_list(struct r5_core_file* file, const struct r5_core_job* job,
	struct drm_i915_gem_exec_object2* list,
	struct drm_i915_gem_execbuffer2* exec)
{
	const r5_gpu_ib* commands = &job->ibs[0];
	u64 number = ++file->card->submitted;
	int first = -1;
	u32 i;

	for (i = 0; i < job->mapping_count; i++) {
		const struct r5_core_mapping* mapping = &job->mappings[i];
		struct r5_core_bo* bo = mapping->bo;
		int status;

		/* the shell refused these already (whole_buffers) */
		if (bo == NULL || mapping->offset != 0
				|| mapping->bytes != bo->object->base.size
				|| bo->lastJob == number)
			return -EOPNOTSUPP;
		bo->lastJob = number;
		status = name_of(file, bo, &list[i].handle);
		if (status != 0)
			return status;
		list[i].offset = gen8_canonical_addr(mapping->va);
		list[i].flags = EXEC_OBJECT_PINNED | EXEC_OBJECT_SUPPORTS_48B_ADDRESS
			| EXEC_OBJECT_ASYNC;
		if (commands->gpu_va >= mapping->va
				&& commands->gpu_va - mapping->va < mapping->bytes) {
			first = i;
			exec->batch_start_offset = commands->gpu_va - mapping->va;
		}
	}
	if (first < 0)
		return -EINVAL;
	swap(list[0], list[first]);
	return 0;
}


static int
i915_submit(struct r5_core_file* file, const struct r5_core_job* job,
	struct r5_core_fence** _fence)
{
	struct r5_core_card* card = file->card;
	struct drm_i915_gem_execbuffer2 exec = {
		.buffer_count = job->mapping_count,
		.flags = I915_EXEC_RENDER | I915_EXEC_NO_RELOC | I915_EXEC_BATCH_FIRST,
		.rsvd1 = file->contextNumber,
	};
	struct drm_i915_gem_exec_object2* list;
	struct r5_core_fence* fence;
	struct dma_fence* wait;
	int status;

	/* the shell refused this already (max_ibs) */
	if (job->ib_count != 1)
		return R5_CORE_NOT_SUPPORTED;
	exec.batch_len = job->ibs[0].dwords * 4;
	if (intel_gt_is_wedged(to_gt(card->i915)))
		return R5_CORE_LOST;

	fence = kzalloc_obj(*fence);
	list = kvcalloc(job->mapping_count + 1, sizeof(*list), GFP_KERNEL);
	wait = wait_fence(file, job);
	status = -ENOMEM;
	if (fence == NULL || list == NULL || wait == NULL)
		goto out;
	mutex_lock(&card->lock);
	status = fill_list(file, job, list, &exec);
	mutex_unlock(&card->lock);
	if (status != 0)
		goto out;

	/*	A context with one line of jobs has an object with the fence of the last
		one. The next job waits for what is in it, and puts its own there. */
	drm_syncobj_replace_fence(file->context->syncobj, wait);
	do {
		status = r5_i915_execbuffer(&card->i915->drm, file->drm, &exec, list);
	} while (try_again(status));
	if (status != 0)
		goto out;
	fence->fence = drm_syncobj_fence_get(file->context->syncobj);
	fence->context = i915_gem_context_get(file->context);
	*_fence = fence;
	fence = NULL;

out:
	dma_fence_put(wait);
	kvfree(list);
	kfree(fence);
	return to_answer(status);
}


static int
i915_fence_state(struct r5_core_fence* fence)
{
	int status = dma_fence_get_status(fence->fence);

	if (status == 0)
		return R5_CORE_RUNS;
	if (status > 0)
		return R5_CORE_DONE;
	/*	-EINTR: it took longer than a job may, and i915 also counts the time that it
		waited for the engine. -EIO: it hung, or a job of the same
		context before it did; or the whole card was given up. */
	if (status == -EINTR || (status == -EIO
			&& atomic_read(&fence->context->guilty_count) != 0))
		return R5_CORE_GUILTY;
	return R5_CORE_INNOCENT;
}


static void
fence_done(struct dma_fence* unused, struct dma_fence_cb* callback)
{
	struct r5_core_fence* fence = container_of(callback, struct r5_core_fence,
		callback);

	fence->hook(fence->cookie);
}


static void
i915_fence_hook(struct r5_core_fence* fence, void (*hook)(void* cookie),
	void* cookie)
{
	fence->hook = hook;
	fence->cookie = cookie;
	if (dma_fence_add_callback(fence->fence, &fence->callback, fence_done)
			!= 0)
		hook(cookie);
}


static void
i915_fence_put(struct r5_core_fence* fence)
{
	if (fence->hook != NULL)
		dma_fence_remove_callback(fence->fence, &fence->callback);
	dma_fence_put(fence->fence);
	i915_gem_context_put(fence->context);
	kfree(fence);
}


/* #pragma mark - the card */


static void
fill_block(struct r5_core_card* card)
{
	struct drm_i915_private* i915 = card->i915;
	const struct sseu_dev_info* units = &to_gt(i915)->info.sseu;
	r5_gpu_intel_info* block = &card->block;
	int slice, part;

	block->size = sizeof(*block);
	block->version = R5_GPU_INTEL_INFO_VERSION;
	block->device_id = card->pci->device;
	block->revision = card->pci->revision;
	block->graphics_ver = GRAPHICS_VER(i915) * 10
		+ RUNTIME_INFO(i915)->graphics.ip.rel;
	block->platform = IS_COMETLAKE(i915) ? R5_GPU_INTEL_PLATFORM_COMETLAKE : 0;
	block->flags = HAS_LLC(i915) ? R5_GPU_INTEL_HAS_LLC : 0;
	block->mocs_version = GRAPHICS_VER(i915) == 9 ? R5_GPU_INTEL_MOCS_GEN9 : 0;
	block->max_slices = units->max_slices;
	block->max_subslices = units->max_subslices;
	block->max_eus_per_subslice = units->max_eus_per_subslice;
	block->eu_total = units->eu_total;
	block->slice_mask = units->slice_mask;
	for (slice = 0; slice < min_t(int, units->max_slices,
			R5_GPU_INTEL_MAX_SLICES); slice++) {
		if ((units->slice_mask & BIT(slice)) == 0)
			continue;
		block->subslice_mask[slice] = units->subslice_mask.hsw[slice];
		for (part = 0; part < min_t(int, units->max_subslices,
				R5_GPU_INTEL_MAX_SUBSLICES); part++)
			block->eu_mask[slice][part] = units->eu_mask.hsw[slice][part];
	}
	block->ppgtt_bytes = 1ull << 48;
	block->ggtt_bytes = to_gt(i915)->ggtt->vm.total;
	block->engine_count = 1;
	block->engine[0].engine_class = R5_GPU_INTEL_ENGINE_RENDER;
	block->engine[0].ring = R5_GPU_INTEL_RING_RENDER;
}


static void
i915_facts(struct r5_core_card* card, struct r5_core_facts* facts)
{
	struct drm_i915_private* i915 = card->i915;
	const struct pci_dev* pci = card->pci;

	facts->info.vendor = R5_GPU_VENDOR_INTEL;
	facts->info.device = pci->device;
	facts->info.revision = pci->revision;
	facts->info.subsystem_vendor = pci->subsystem_vendor;
	facts->info.subsystem_device = pci->subsystem_device;
	facts->info.bus = gR5I915Host->bus;
	facts->info.dev = gR5I915Host->device;
	facts->info.func = gR5I915Host->function;
	facts->info.va_offset = FIRST_ADDRESS;
	facts->info.va_max = 1ull << 48;
	facts->info.timestamp_hz = to_gt(i915)->clock_frequency;
	facts->info.vendor_block_size = sizeof(card->block);
	facts->info.vendor_block_version = R5_GPU_INTEL_INFO_VERSION;
	facts->vendor_block = &card->block;
	/*	i915 has a buffer at one address in an address space, and all of it; and
		it takes one piece of commands in a job */
	facts->whole_buffers = 1;
	facts->max_ibs = 1;
	facts->engines.ring_count = 1;
	facts->engines.ring[0].engine = R5_GPU_ENGINE_3D;
	facts->engines.ring[0].ring = R5_GPU_INTEL_RING_RENDER;
	facts->engines.ring[0].address_align = 8;
	facts->engines.ring[0].size_align = 8;
	scnprintf(facts->name, sizeof(facts->name), "Intel %s",
		intel_platform_name(INTEL_INFO(i915)->platform));
}


static int
i915_lost(struct r5_core_card* card)
{
	return intel_gt_is_wedged(to_gt(card->i915));
}


static int
i915_read_reg(struct r5_core_card* card, uint32_t offset, uint32_t* _value)
{
	struct drm_i915_private* i915 = card->i915;
	intel_wakeref_t wakeref;

	/* the clock of the engine for 3D, and nothing else */
	if (offset != R5_GPU_INTEL_REG_TIMESTAMP
			&& offset != R5_GPU_INTEL_REG_TIMESTAMP_HI)
		return R5_CORE_BAD_VALUE;
	with_intel_runtime_pm(&i915->runtime_pm, wakeref)
		*_value = intel_uncore_read(&i915->uncore, _MMIO(offset));
	return R5_CORE_OK;
}


const struct r5_core_ops kI915Core = {
	.facts = i915_facts,
	.lost = i915_lost,
	.file_open = i915_file_open,
	.file_close = i915_file_close,
	.file_renew = i915_file_renew,
	.team_gone = i915_team_gone,
	.bo_create = i915_bo_create,
	.bo_put = i915_bo_put,
	.bo_map = i915_bo_map,
	.submit = i915_submit,
	.fence_state = i915_fence_state,
	.fence_hook = i915_fence_hook,
	.fence_put = i915_fence_put,
	.read_reg = i915_read_reg,
};


/* #pragma mark - start and stop */


/*	Whether this file knows how to use the card: the memory of the computer, seen
	through the processor's cache, and four levels of tables. */
static bool
is_known(struct drm_i915_private* i915)
{
	return GRAPHICS_VER(i915) >= 8 && GRAPHICS_VER(i915) <= 12
		&& HAS_LLC(i915) && !IS_DGFX(i915)
		&& RUNTIME_INFO(i915)->ppgtt_size == 48;
}


/*	What the bus of Linux does when a driver leaves a card: what the driver asked
	for as long as it has the card goes now. */
static void
release_device(struct r5_core_card* card)
{
	devres_release_all(&card->pci->dev);
	pm_runtime_put_noidle(&card->pci->dev);
	pci_dev_put(card->pci);
}


static int
start_card(struct r5_core_card* card)
{
	const struct pci_device_id* entry;
	int status;

	card->pci = pci_get_domain_bus_and_slot(0, gR5I915Host->bus,
		PCI_DEVFN(gR5I915Host->device, gR5I915Host->function));
	if (card->pci == NULL)
		return -ENODEV;
	card->driver = lx_pci_registered_driver();
	entry = pci_match_id(card->driver->id_table, card->pci);
	status = -ENODEV;
	/*	i915 expects that whoever starts it keeps the card awake, and gives that
		back when it ends */
	pm_runtime_get_noresume(&card->pci->dev);
	if (entry != NULL)
		status = card->driver->probe(card->pci, entry);
	if (status != 0) {
		release_device(card);
		return status;
	}
	card->i915 = to_i915((struct drm_device*)pci_get_drvdata(card->pci));

	/*	i915 goes on without its engines when they do not start, for the screen.
		Here that is no use. */
	if (intel_gt_is_wedged(to_gt(card->i915)))
		status = -EIO;
	else if (!is_known(card->i915))
		status = -ENODEV;
	if (status == 0) {
		card->viewer = open_card(card->i915);
		status = PTR_ERR_OR_ZERO(card->viewer);
	}
	if (status != 0) {
		card->driver->remove(card->pci);
		release_device(card);
		return status;
	}
	fill_block(card);
	return 0;
}


int
r5_i915_start(const struct r5_i915_host* host, struct r5_core_card** _card)
{
	struct r5_core_card* card;
	int status;

	if (gR5I915Host != NULL)
		return R5_CORE_BUSY;
	card = kzalloc_obj(*card);
	if (card == NULL)
		return R5_CORE_NO_MEMORY;
	mutex_init(&card->lock);
	gR5I915Host = host;

	status = lx_module_drm_core_init();
	if (status != 0)
		goto noDrm;
	status = lx_module_gpu_buddy_module_init();
	if (status != 0)
		goto noBuddy;
	status = lx_module_i915_init();
	if (status != 0)
		goto noModule;
	status = start_card(card);
	if (status == 0) {
		*_card = card;
		return R5_CORE_OK;
	}

	rcu_barrier();
	lx_module_i915_exit();
noModule:
	lx_module_gpu_buddy_module_exit();
noBuddy:
	lx_module_drm_core_exit();
noDrm:
	lx_pci_exit();
	gR5I915Host = NULL;
	kfree(card);
	return to_answer(status);
}


void
r5_i915_stop(struct r5_core_card* card)
{
	fput(card->viewer);
	flush_delayed_fput();
	card->driver->remove(card->pci);
	release_device(card);
	rcu_barrier();
	lx_module_i915_exit();
	lx_module_gpu_buddy_module_exit();
	lx_module_drm_core_exit();
	lx_pci_exit();
	gR5I915Host = NULL;
	kfree(card);
}
