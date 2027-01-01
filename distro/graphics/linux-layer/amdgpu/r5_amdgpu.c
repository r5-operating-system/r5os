/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * amdgpu under R5's shell: every entry of r5_core.h, on amdgpu's own functions. A
 * file of the shell is a file of amdgpu, which has an address space, with one
 * context. A buffer is one of amdgpu's, and has a number in each file that used it.
 * amdgpu knows what a file has at which address, and gets the list of the file's
 * buffers with each job.
 */


#include <drm/amdgpu_drm.h>
#include <drm/drm_drv.h>
#include <drm/drm_gem.h>
#include <linux/file.h>

#include "amdgpu.h"
#include "amdgpu_discovery.h"
#include "amdgpu_display.h"
#include "amdgpu_dpm.h"
#include "amdgpu_gem.h"
#include "amdgpu_object.h"
#include "amdgpu_reset.h"

#include <r5_layer_haiku.h>

#include "r5_amdgpu.h"
#include "r5_amdgpu_card.h"
#include "r5_drm_screen.h"


#define VENDOR_AMD		0x1002
/* where Linux has the register with the form of tiled pictures (GB_ADDR_CONFIG);
 * the library of R5 for programs asks for it by this number, on every card */
#define ADDRESS_CONFIG	0x063e

int lx_module_drm_core_init(void);
void lx_module_drm_core_exit(void);
int lx_module_gpu_buddy_module_init(void);
void lx_module_gpu_buddy_module_exit(void);
int lx_module_drm_sched_fence_slab_init(void);
void lx_module_drm_sched_fence_slab_fini(void);
int lx_module_amdgpu_init(void);
void lx_module_amdgpu_exit(void);


static bool sInUse;


/* #pragma mark - files */


static void
amdgpu_file_close(struct r5_core_file* file)
{
	r5_amdgpu_video_close(file);
	mutex_lock(&file->card->lock);
	amdgpu_list_put(file);
	r5_drm_forget_file(&file->own);
	mutex_unlock(&file->card->lock);
	amdgpu_old_contexts_put(file, true);
	amdgpu_last_put(file->last);
	fput(file->own.file);
	kfree(file);
}


static int
amdgpu_file_open(struct r5_core_card* card, struct r5_core_file** _file)
{
	struct r5_core_file* file = kzalloc_obj(*file);
	int status;

	if (file == NULL)
		return R5_CORE_NO_MEMORY;
	file->card = card;
	INIT_LIST_HEAD(&file->old);
	do {
		status = r5_drm_file_open(adev_to_drm(card->amd), &file->own);
	} while (r5_drm_try_again(status));
	if (status != 0) {
		kfree(file);
		return r5_drm_answer(status);
	}
	status = amdgpu_new_context(file);
	if (status != 0) {
		fput(file->own.file);
		kfree(file);
		return r5_drm_answer(status);
	}
	status = r5_amdgpu_video_open(file);
	if (status != R5_CORE_OK) {
		amdgpu_file_close(file);
		return status;
	}
	*_file = file;
	return R5_CORE_OK;
}


static int
amdgpu_file_renew(struct r5_core_file* file)
{
	return r5_drm_answer(amdgpu_new_context(file));
}


static void
amdgpu_team_gone(struct r5_core_card* card, int32_t team)
{
	lx_files_team_gone(team);
}


/* #pragma mark - buffers */


static int
amdgpu_core_bo_create(struct r5_core_file* file, uint32_t domain,
	uint32_t* flags, uint64_t bytes, struct r5_core_bo** _bo)
{
	struct amdgpu_device* amd = file->card->amd;
	struct amdgpu_fpriv* own = file->own.drm->driver_priv;
	/*	The shell has the order of the jobs of different programs. Video memory is
		always cleared; other memory is new pages, and those are zeros. */
	u64 how = AMDGPU_GEM_CREATE_EXPLICIT_SYNC | AMDGPU_GEM_CREATE_VRAM_CLEARED;
	bool window = amd->gmc.visible_vram_size < amd->gmc.real_vram_size;
	u32 where;
	struct r5_core_bo* bo;
	int status;

	if (domain == R5_GPU_DOMAIN_VRAM) {
		where = AMDGPU_GEM_DOMAIN_VRAM;
		*flags &= ~R5_GPU_BO_WC;
	} else if (domain == R5_GPU_DOMAIN_GTT) {
		where = AMDGPU_GEM_DOMAIN_GTT;
		*flags &= ~R5_GPU_BO_VRAM_CLEARED;
	} else if (domain == R5_GPU_DOMAIN_OA && amd->gds.oa_size != 0) {
		/* amdgpu counts these, and not their bytes */
		where = AMDGPU_GEM_DOMAIN_OA;
		how |= AMDGPU_GEM_CREATE_NO_CPU_ACCESS;
		bytes >>= PAGE_SHIFT;
		*flags = 0;
	} else
		return R5_CORE_NOT_SUPPORTED;
	/*	A card with memory of its own may show the computer 256 MB of it. Then only
		what a program looks into has to be there. */
	if (domain != R5_GPU_DOMAIN_OA
			&& (!window || (*flags & R5_GPU_BO_CPU_ACCESS) != 0))
		how |= AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED;
	*flags &= R5_GPU_BO_WC | R5_GPU_BO_VRAM_CLEARED | R5_GPU_BO_CPU_ACCESS;
	if ((*flags & R5_GPU_BO_WC) != 0)
		how |= AMDGPU_GEM_CREATE_CPU_GTT_USWC;

	bo = kzalloc_obj(*bo);
	if (bo == NULL)
		return R5_CORE_NO_MEMORY;
	bo->card = file->card;
	INIT_LIST_HEAD(&bo->own.names);
	for (;;) {
		status = amdgpu_gem_object_create(amd, bytes, 0, where, how,
			ttm_bo_type_device, NULL, &bo->own.object, own->xcp_id + 1);
		if (status == 0)
			break;
		if (r5_drm_try_again(status))
			continue;
		/* as amdgpu does it for a program of Linux */
		if (status == -ENOMEM && window
				&& (how & AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED) != 0) {
			how &= ~AMDGPU_GEM_CREATE_CPU_ACCESS_REQUIRED;
			continue;
		}
		if (status == -ENOMEM && where == AMDGPU_GEM_DOMAIN_VRAM) {
			where |= AMDGPU_GEM_DOMAIN_GTT;
			continue;
		}
		kfree(bo);
		return r5_drm_answer(status);
	}
	*_bo = bo;
	return R5_CORE_OK;
}


static void
amdgpu_core_bo_put(struct r5_core_bo* bo)
{
	struct r5_drm_name* name;

	mutex_lock(&bo->card->lock);
	list_for_each_entry(name, &bo->own.names, ofBuffer)
		amdgpu_list_put(container_of(name->file, struct r5_core_file, own));
	r5_drm_forget_bo(&bo->own);
	mutex_unlock(&bo->card->lock);
	if (bo->isOffered)
		r5_drm_screen_withdraw(bo->own.object);
	/* amdgpu keeps the memory while a job uses it */
	drm_gem_object_put(bo->own.object);
	kfree(bo);
}


static int
amdgpu_core_bo_map(struct r5_core_bo* bo, int32_t* _area)
{
	struct r5_core_card* card = bo->card;
	struct drm_file* viewer = card->viewer->private_data;
	union drm_amdgpu_gem_mmap place = {};
	void* address = NULL;
	int area = -1;
	int status;
	u32 number;

	status = drm_gem_handle_create(viewer, bo->own.object, &number);
	if (status != 0)
		return r5_drm_answer(status);
	place.in.handle = number;
	status = amdgpu_gem_mmap_ioctl(adev_to_drm(card->amd), &place, viewer);
	if (status == 0) {
		status = lx_haiku_mmap(card->viewer, place.out.addr_ptr,
			bo->own.object->size, 1, &address, &area);
	}
	/* what the program sees now keeps the buffer */
	drm_gem_handle_delete(viewer, number);
	*_area = area;
	return r5_drm_answer(status);
}


/* A new one is as every other buffer. amdgpu looks for a place in one piece when a
 * screen is going to show it. */
static int
amdgpu_core_scanout(struct r5_core_file* file, int own,
	struct r5_core_picture* picture, struct r5_core_bo** _bo)
{
	struct r5_core_bo* bo;
	u32 flags = 0;
	int status;

	if (own == 0) {
		status = amdgpu_core_bo_create(file, R5_GPU_DOMAIN_VRAM, &flags,
			picture->bytes, &bo);
		if (status != R5_CORE_OK)
			return status;
		status = r5_drm_screen_offer(bo->own.object, picture);
		if (status != R5_CORE_OK) {
			amdgpu_core_bo_put(bo);
			return status;
		}
		bo->isOffered = true;
		*_bo = bo;
		return R5_CORE_OK;
	}

	bo = kzalloc_obj(*bo);
	if (bo == NULL)
		return R5_CORE_NO_MEMORY;
	bo->card = file->card;
	INIT_LIST_HEAD(&bo->own.names);
	bo->own.object = r5_drm_screen_own(adev_to_drm(file->card->amd), picture);
	if (bo->own.object == NULL) {
		kfree(bo);
		return R5_CORE_NOT_SUPPORTED;
	}
	*_bo = bo;
	return R5_CORE_OK;
}


/* For the kernel's debugger. A screen that shows the buffer has a pin of its own; this
 * one asks for the same places (amdgpu_display_supported_domains()). */
static int
pin_for_kernel(struct drm_gem_object* memory)
{
	struct amdgpu_bo* bo = gem_to_amdgpu_bo(memory);
	int status = amdgpu_bo_reserve(bo, true);

	if (status != 0)
		return status;
	status = amdgpu_bo_pin(bo, amdgpu_display_supported_domains(
		amdgpu_ttm_adev(bo->tbo.bdev), bo->flags));
	amdgpu_bo_unreserve(bo);
	return status;
}


static void
unpin_for_kernel(struct drm_gem_object* memory)
{
	struct amdgpu_bo* bo = gem_to_amdgpu_bo(memory);

	if (amdgpu_bo_reserve(bo, true) != 0)
		return;
	amdgpu_bo_unpin(bo);
	amdgpu_bo_unreserve(bo);
}


/* #pragma mark - addresses */


static int
change_addresses(struct r5_core_file* file, struct drm_amdgpu_gem_va* change)
{
	int status;

	/* the card's own tables change with the next job */
	change->flags |= AMDGPU_VM_DELAY_UPDATE;
	do {
		status = amdgpu_gem_va_ioctl(adev_to_drm(file->card->amd), change,
			file->own.drm);
	} while (r5_drm_try_again(status));
	return r5_drm_answer(status);
}


static int
amdgpu_va_map(struct r5_core_file* file, const struct r5_core_mapping* mapping)
{
	/* "replace": memory without contents may be there */
	struct drm_amdgpu_gem_va change = {
		.operation = AMDGPU_VA_OP_REPLACE,
		.va_address = mapping->va,
		.map_size = mapping->bytes,
	};
	u32 before;
	int status;

	if (mapping->bo == NULL) {
		change.flags = AMDGPU_VM_PAGE_PRT;
		return change_addresses(file, &change);
	}

	change.offset_in_bo = mapping->offset;
	if ((mapping->flags & R5_GPU_VA_READ) != 0)
		change.flags |= AMDGPU_VM_PAGE_READABLE;
	if ((mapping->flags & R5_GPU_VA_WRITE) != 0)
		change.flags |= AMDGPU_VM_PAGE_WRITEABLE;
	if ((mapping->flags & R5_GPU_VA_EXEC) != 0)
		change.flags |= AMDGPU_VM_PAGE_EXECUTABLE;
	/*	GFX 9 keeps what it does with radeon_hd until a computer has shown the
		difference. The cards before it have no such thing. */
	if ((mapping->flags & R5_GPU_VA_UNCACHED) != 0
			&& amdgpu_ip_version(file->card->amd, GC_HWIP, 0) >= IP_VERSION(10, 0, 0))
		change.flags |= AMDGPU_VM_MTYPE_UC;

	mutex_lock(&file->card->lock);
	before = file->own.nameCount;
	status = r5_drm_name_of(&file->own, &mapping->bo->own, &change.handle);
	if (status == 0 && file->own.nameCount != before)
		amdgpu_list_put(file);
	mutex_unlock(&file->card->lock);
	if (status != 0)
		return r5_drm_answer(status);
	return change_addresses(file, &change);
}


static int
amdgpu_va_clear(struct r5_core_file* file, uint64_t va, uint64_t bytes)
{
	struct drm_amdgpu_gem_va change = {
		.operation = AMDGPU_VA_OP_CLEAR,
		.va_address = va,
		.map_size = bytes,
	};

	return change_addresses(file, &change);
}


/* #pragma mark - the card */


static void
add_ring(struct r5_core_card* card, u32 engine, u32 kind)
{
	r5_gpu_engine_table* engines = &card->engines;
	r5_amdgpu_info_hw_ip* about = &card->block.hw_ip[kind];
	r5_gpu_ring* ring = &engines->ring[engines->ring_count];

	about->available_rings = 1;
	ring->engine = engine;
	ring->ring = engines->ring_count;
	ring->address_align = about->ib_start_alignment;
	ring->size_align = about->ib_size_alignment;
	card->kind[engines->ring_count++] = kind;
}


/*	The engine that decodes, with the formats that amdgpu names for this chip. Newer
	cards do it on the engine that also makes video. */
static void
add_video(struct r5_core_card* card)
{
	static const u32 kKinds[] = {
		AMDGPU_HW_IP_UVD, AMDGPU_HW_IP_VCN_DEC, AMDGPU_HW_IP_VCN_ENC
	};
	static const struct {
		u32 number;
		u32 codec;
	} kCodecs[] = {
		{ AMDGPU_INFO_VIDEO_CAPS_CODEC_IDX_MPEG4_AVC, R5_GPU_VIDEO_H264 },
		{ AMDGPU_INFO_VIDEO_CAPS_CODEC_IDX_HEVC, R5_GPU_VIDEO_H265 },
		{ AMDGPU_INFO_VIDEO_CAPS_CODEC_IDX_VP9, R5_GPU_VIDEO_VP9 },
		{ AMDGPU_INFO_VIDEO_CAPS_CODEC_IDX_AV1, R5_GPU_VIDEO_AV1 },
	};
	struct drm_amdgpu_info question = {};
	struct drm_amdgpu_info_video_caps caps;
	r5_gpu_engine_table* engines = &card->engines;
	u32 i;

	question.query = AMDGPU_INFO_VIDEO_CAPS;
	question.video_cap.type = AMDGPU_INFO_VIDEO_CAPS_DECODE;
	if (r5_amdgpu_info(card, &question, &caps, sizeof(caps)) != 0)
		return;
	for (i = 0; i < ARRAY_SIZE(kKinds); i++) {
		if (card->block.hw_ip[kKinds[i]].available_rings != 0)
			break;
	}
	if (i == ARRAY_SIZE(kKinds) || !r5_amdgpu_video_known(card, kKinds[i]))
		return;
	add_ring(card, R5_GPU_ENGINE_VIDEO_DEC, kKinds[i]);

	for (i = 0; i < ARRAY_SIZE(kCodecs); i++) {
		const struct drm_amdgpu_info_video_codec_info* codec
			= &caps.codec_info[kCodecs[i].number];
		r5_gpu_video_format* format = &engines->format[engines->format_count];

		if (codec->valid == 0)
			continue;
		format->codec = kCodecs[i].codec;
		format->engine = R5_GPU_ENGINE_VIDEO_DEC;
		/* amdgpu does not say which have 10 bits; Mesa knows it by the engine */
		format->bits = R5_GPU_VIDEO_8BIT;
		format->max_width = codec->max_width;
		format->max_height = codec->max_height;
		format->max_level = codec->max_level;
		engines->format_count++;
	}
}


static int
fill_block(struct r5_core_card* card)
{
	r5_gpu_amd_info* block = &card->block;
	struct drm_amdgpu_info question = {};
	struct drm_amdgpu_info_vram_gtt memory;
	int status;
	u32 i;

	BUILD_BUG_ON(sizeof(block->device) != sizeof(struct drm_amdgpu_info_device));
	BUILD_BUG_ON(sizeof(block->hw_ip[0]) > sizeof(struct drm_amdgpu_info_hw_ip));
	BUILD_BUG_ON(sizeof(block->firmware[0])
		!= sizeof(struct drm_amdgpu_info_firmware));

	block->size = sizeof(*block);
	block->version = 1;
	question.query = AMDGPU_INFO_DEV_INFO;
	status = r5_amdgpu_info(card, &question, &block->device,
		sizeof(block->device));
	if (status != 0)
		return status;
	/* what the shell does not take from a program, a program must not see */
	block->device.ids_flags &= AMDGPU_IDS_FLAGS_FUSION
		| AMDGPU_IDS_FLAGS_CONFORMANT_TRUNC_COORD;

	question.query = AMDGPU_INFO_VRAM_GTT;
	status = r5_amdgpu_info(card, &question, &memory, sizeof(memory));
	if (status != 0)
		return status;
	card->videoMemory = memory.vram_size;
	if (memory.vram_cpu_accessible_size < memory.vram_size)
		card->visibleMemory = memory.vram_cpu_accessible_size;

	/* a kind that the card does not have stays zeros */
	for (i = 0; i < R5_AMDGPU_FW_COUNT; i++) {
		question.query = AMDGPU_INFO_FW_VERSION;
		memset(&question.query_fw, 0, sizeof(question.query_fw));
		question.query_fw.fw_type = i;
		r5_amdgpu_info(card, &question, &block->firmware[i],
			sizeof(block->firmware[i]));
	}
	for (i = 0; i < R5_AMDGPU_HW_IP_COUNT; i++) {
		question.query = AMDGPU_INFO_HW_IP_INFO;
		memset(&question.query_hw_ip, 0, sizeof(question.query_hw_ip));
		question.query_hw_ip.type = i;
		status = r5_amdgpu_info(card, &question, &block->hw_ip[i],
			sizeof(block->hw_ip[i]));
		if (status != 0)
			return status;
	}
	/* without an engine for 3D there is nothing for the shell */
	if (block->hw_ip[R5_AMDGPU_HW_IP_GFX].available_rings == 0)
		return -ENODEV;
	add_ring(card, R5_GPU_ENGINE_3D, AMDGPU_HW_IP_GFX);
	if (card->host.video != 0)
		add_video(card);

	/* a program sees no engine that takes no jobs from it */
	for (i = 0; i < R5_AMDGPU_HW_IP_COUNT; i++) {
		u32 ring = 0;

		while (ring < card->engines.ring_count && card->kind[ring] != i)
			ring++;
		if (ring == card->engines.ring_count)
			block->hw_ip[i].available_rings = 0;
	}
	return 0;
}


static void
amdgpu_core_facts(struct r5_core_card* card, struct r5_core_facts* facts)
{
	const struct pci_dev* pci = card->pci;
	const r5_gpu_amd_info* block = &card->block;

	facts->info.vendor = VENDOR_AMD;
	facts->info.device = pci->device;
	facts->info.revision = pci->revision;
	facts->info.subsystem_vendor = pci->subsystem_vendor;
	facts->info.subsystem_device = pci->subsystem_device;
	facts->info.bus = card->host.bus;
	facts->info.dev = card->host.device;
	facts->info.func = card->host.function;
	facts->info.vram_bytes = card->videoMemory;
	facts->info.visible_vram_bytes = card->visibleMemory;
	facts->info.va_offset = block->device.virtual_address_offset;
	facts->info.va_max = block->device.virtual_address_max;
	facts->info.high_va_offset = block->device.high_va_offset;
	facts->info.high_va_max = block->device.high_va_max;
	facts->info.timestamp_hz = block->device.gpu_counter_freq * 1000ull;
	facts->info.vendor_block_size = sizeof(*block);
	facts->info.vendor_block_version = block->version;
	facts->vendor_block = block;
	facts->engines = card->engines;
	facts->more_addresses = 1;
	strscpy(facts->name, "AMD Radeon Graphics", sizeof(facts->name));
}


/*	A reset that failed leaves amdgpu's queues standing still, and no fence comes
	any more. */
int
amdgpu_core_lost(struct r5_core_card* card)
{
	struct amdgpu_device* amd = card->amd;

	if (atomic_read(&amd->reset_domain->reset_res) != 0 || !amd->accel_working
			|| amd->no_hw_access || drm_dev_is_unplugged(adev_to_drm(amd)))
		WRITE_ONCE(card->lost, true);
	return READ_ONCE(card->lost);
}


static int
amdgpu_core_read_reg(struct r5_core_card* card, uint32_t offset,
	uint32_t instance, uint32_t* _value)
{
	struct drm_amdgpu_info question = {
		.query = AMDGPU_INFO_READ_MMR_REG,
		.read_mmr_reg = {
			.dword_offset = offset,
			.count = 1,
			.instance = instance,
		},
	};

	if (offset == ADDRESS_CONFIG) {
		*_value = card->amd->gfx.config.gb_addr_config;
		return R5_CORE_OK;
	}
	/*	The cards of before Vega: Mesa asks how their pictures lie in memory. amdgpu
		has the list of what a program may read. */
	if (card->amd->asic_type >= CHIP_VEGA10
			|| r5_amdgpu_info(card, &question, _value, sizeof(*_value)) != 0)
		return R5_CORE_BAD_VALUE;
	return R5_CORE_OK;
}


static int
amdgpu_core_enter(struct r5_core_card* card)
{
	return r5_drm_answer(lx_task_enter());
}


/* #pragma mark - sensors */


/* False when the card does not have it, or cannot say it now. */
static bool
read_sensor(struct r5_core_card* card, enum amd_pp_sensors which, u32* _value)
{
	struct amdgpu_device* amd = card->amd;
	u32 size = sizeof(*_value);
	int status;

	*_value = 0;
	/* the firmware takes no questions in the middle of a reset */
	if (!down_read_trylock(&amd->reset_domain->sem))
		return false;
	status = amdgpu_dpm_read_sensor(amd, which, _value, &size);
	up_read(&amd->reset_domain->sem);
	return status == 0;
}


static void
amdgpu_core_read_sensors(struct r5_core_card* card, r5_gpu_sensors* sensors)
{
	static const struct {
		enum amd_pp_sensors which;
		u32 kind;
		s32 times;			/* from AMD's unit to R5's */
	} kSensors[] = {
		{ AMDGPU_PP_SENSOR_EDGE_TEMP, R5_GPU_SENSOR_TEMP_EDGE, 1 },
		{ AMDGPU_PP_SENSOR_HOTSPOT_TEMP, R5_GPU_SENSOR_TEMP_JUNCTION, 1 },
		/* only a card with memory of its own */
		{ AMDGPU_PP_SENSOR_MEM_TEMP, R5_GPU_SENSOR_TEMP_MEMORY, 1 },
		/* from 10 kHz */
		{ AMDGPU_PP_SENSOR_GFX_SCLK, R5_GPU_SENSOR_CLOCK_GFX, 10 },
		{ AMDGPU_PP_SENSOR_GFX_MCLK, R5_GPU_SENSOR_CLOCK_MEMORY, 10 },
		/* from per cent */
		{ AMDGPU_PP_SENSOR_GPU_LOAD, R5_GPU_SENSOR_LOAD_GFX, 10 },
	};
	u32 i;

	for (i = 0; i < ARRAY_SIZE(kSensors); i++) {
		u32 value;
		r5_gpu_sensor* sensor;

		if (sensors->count >= R5_GPU_SENSOR_MAX)
			break;
		if (!read_sensor(card, kSensors[i].which, &value))
			continue;
		sensor = &sensors->sensor[sensors->count++];
		sensor->kind = kSensors[i].kind;
		sensor->flags = 0;
		sensor->value = (s64)(s32)value * kSensors[i].times;
	}
}


static void
amdgpu_core_read_activity(struct r5_core_card* card, r5_gpu_activity* activity)
{
	u32 percent;
	u32 i;

	if (!read_sensor(card, AMDGPU_PP_SENSOR_GPU_LOAD, &percent))
		return;
	for (i = 0; i < activity->engine_count; i++) {
		if (activity->engine[i].engine != R5_GPU_ENGINE_3D)
			continue;
		activity->engine[i].percent_x100 = percent * 100;
		activity->engine[i].flags |= R5_GPU_ACTIVITY_FIRMWARE;
	}
}


const struct r5_core_ops kAmdgpuCore = {
	.name = "amdgpu",
	.facts = amdgpu_core_facts,
	.lost = amdgpu_core_lost,
	.enter = amdgpu_core_enter,
	.file_open = amdgpu_file_open,
	.file_close = amdgpu_file_close,
	.file_renew = amdgpu_file_renew,
	.team_gone = amdgpu_team_gone,
	.bo_create = amdgpu_core_bo_create,
	.bo_put = amdgpu_core_bo_put,
	.bo_map = amdgpu_core_bo_map,
	.scanout = amdgpu_core_scanout,
	.va_map = amdgpu_va_map,
	.va_clear = amdgpu_va_clear,
	.submit = amdgpu_submit,
	.fence_state = amdgpu_core_fence_state,
	.fence_hook = amdgpu_core_fence_hook,
	.fence_put = amdgpu_core_fence_put,
	.read_reg = amdgpu_core_read_reg,
	.read_sensors = amdgpu_core_read_sensors,
	.read_activity = amdgpu_core_read_activity,
};


/* #pragma mark - start and stop */


/*	Two seconds after a start amdgpu sends a job through every ring. It only writes
	down which one did not do it, and still says that the card works. The ring that
	draws is in accel_working. Without a ring that copies nobody can fill the tables
	of a program, so no program could use the card; and where a card has more than
	one, opening the node runs into a NULL pointer. */
static bool
rings_work(struct amdgpu_device* amd)
{
	unsigned int i;

	flush_delayed_work(&amd->delayed_init_work);
	for (i = 0; i < amd->vm_manager.vm_pte_num_scheds; i++) {
		if (READ_ONCE(amd->vm_manager.vm_pte_scheds[i]->ready))
			return true;
	}
	pr_err("amdgpu: no ring that copies does its work\n");
	return false;
}


static int
start_card(struct r5_core_card* card)
{
	const struct pci_device_id* entry;
	int status = -ENODEV;

	card->pci = pci_get_domain_bus_and_slot(0, card->host.bus,
		PCI_DEVFN(card->host.device, card->host.function));
	if (card->pci == NULL)
		return -ENODEV;
	card->driver = lx_pci_registered_driver();
	/* from amdgpu's own table, so that a card it does not know is never touched */
	entry = pci_match_id(card->driver->id_table, card->pci);
	/* whoever starts a driver keeps the card awake meanwhile, as Linux's bus */
	pm_runtime_get_noresume(&card->pci->dev);
	if (entry != NULL)
		status = card->driver->probe(card->pci, entry);
	if (status != 0) {
		status = r5_drm_start_failed(card->pci, status);
		/* amdgpu leaves this one behind, and it keeps the card */
		amdgpu_discovery_sysfs_early_fini(card->pci);
		r5_drm_release_card(card->pci);
		return status;
	}
	card->amd = drm_to_adev(pci_get_drvdata(card->pci));

	status = !rings_work(card->amd) || amdgpu_core_lost(card) ? -EIO : 0;
	if (status == 0) {
		card->viewer = r5_drm_open(adev_to_drm(card->amd));
		status = PTR_ERR_OR_ZERO(card->viewer);
		if (status == 0) {
			status = fill_block(card);
			if (status != 0) {
				fput(card->viewer);
				flush_delayed_fput();
			}
		}
	}
	if (status != 0) {
		status = r5_drm_start_failed(card->pci, status);
		card->driver->remove(card->pci);
		r5_drm_release_card(card->pci);
	}
	return status;
}


int
r5_amdgpu_start(const struct r5_amdgpu_host* host, struct r5_core_card** _card)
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

	/* the shell calls amdgpu's functions itself, and nothing wakes the card */
	amdgpu_runtime_pm = 0;
	amdgpu_dc = host->screen != 0 ? -1 : 0;
	/* A panel that shows its own copy of a picture that stands still does not see
	 * what app_server draws into it. */
	amdgpu_dc_debug_mask |= DC_DISABLE_PSR | DC_DISABLE_PSR_SU
		| DC_DISABLE_REPLAY;
	r5_drm_screen_set_pin(pin_for_kernel, unpin_for_kernel);
	r5_drm_screen_set_link(r5_amdgpu_link);
	r5_drm_screen_set_depth(r5_amdgpu_depth);

	status = lx_module_drm_core_init();
	if (status != 0)
		goto noDrm;
	status = lx_module_gpu_buddy_module_init();
	if (status != 0)
		goto noBuddy;
	status = lx_module_drm_sched_fence_slab_init();
	if (status != 0)
		goto noScheduler;
	status = lx_module_amdgpu_init();
	if (status != 0)
		goto noModule;
	status = start_card(card);
	if (status == 0) {
		*_card = card;
		return R5_CORE_OK;
	}

	rcu_barrier();
	lx_module_amdgpu_exit();
noModule:
	lx_module_drm_sched_fence_slab_fini();
noScheduler:
	lx_module_gpu_buddy_module_exit();
noBuddy:
	lx_module_drm_core_exit();
noDrm:
	lx_pci_exit();
	kfree(card);
	sInUse = false;
	return r5_drm_answer(status);
}


struct drm_device*
r5_amdgpu_screen_device(struct r5_core_card* card)
{
	return adev_to_drm(card->amd);
}


void
r5_amdgpu_rest(struct r5_core_card* card)
{
	lx_task_enter_wait();
	/* the shell and the screens let nobody in any more; this is for a call that
	 * did not end in time */
	WRITE_ONCE(card->lost, true);
	card->driver->shutdown(card->pci);
}


/* #pragma mark - sleep */


/*	Which way amdgpu goes (amdgpu_acpi.c, which R5 does not build: the rest of it calls
	methods of the firmware). A processor's graphics have a way of their own for S0ix.
	They count on the engines being off then, and on the power controller of the
	processor; whoever calls this knows about that one. */
static bool
can_idle(const struct amdgpu_device* amd)
{
	return (amd->flags & AMD_IS_APU) != 0 && amd->asic_type >= CHIP_RAVEN
		&& (amd->pm.pp_feature & PP_GFXOFF_MASK) != 0;
}


int
r5_amdgpu_is_in_processor(struct r5_core_card* card)
{
	return (card->amd->flags & AMD_IS_APU) != 0;
}


const char*
r5_amdgpu_stays_awake(struct r5_core_card* card, int idle)
{
	const struct amdgpu_device* amd = card->amd;

	if (idle != 0)
		return (amd->flags & AMD_IS_APU) == 0 || can_idle(amd) ? NULL : " from S0ix";
	/*	Vega, and the processors up to Cezanne. At the wake amdgpu resets them when
		the computer never got as far as S3 (soc15_need_reset_on_resume()), and
		R5's kernel does not say whether it did. The layer's answer is "it did not"
		(pm_resume_via_firmware()), and after a real S3 that is wrong. */
	if (amd->family == AMDGPU_FAMILY_AI || amd->family == AMDGPU_FAMILY_RV)
		return " from S3";
	return NULL;
}


/* amdgpu_pmops_resume() and amdgpu_pmops_complete() */
int
r5_amdgpu_resume(struct r5_core_card* card)
{
	struct drm_device* device = adev_to_drm(card->amd);
	int status;

	lx_task_enter_wait();
	if (!pci_device_is_present(card->pci))
		card->amd->no_hw_access = true;
	status = amdgpu_device_resume(device, true);
	card->amd->in_s0ix = card->amd->in_s3 = false;
	amdgpu_device_complete(device);
	if (status != 0) {
		WRITE_ONCE(card->lost, true);
		dev_err(card->amd->dev, "the card did not wake up: %d\n", status);
	}
	return r5_drm_answer(status);
}


/*	The steps of amdgpu_pmops_prepare(), _suspend() and _suspend_noirq(), in the order
	in which Linux calls them. The part of the PCI bus is not here: R5's bus manager
	keeps the configuration, and leaves a graphics card in D0. */
int
r5_amdgpu_suspend(struct r5_core_card* card, int idle)
{
	const suspend_state_t target = idle != 0 ? PM_SUSPEND_TO_IDLE : PM_SUSPEND_MEM;
	struct amdgpu_device* amd = card->amd;
	struct drm_device* device = adev_to_drm(amd);
	int status;

	lx_task_enter_wait();
	/* amdgpu allows one kind until the next start */
	if (r5_amdgpu_stays_awake(card, idle) != NULL
			|| (amd->last_suspend_state != PM_SUSPEND_ON
				&& amd->last_suspend_state != target))
		return R5_CORE_NOT_SUPPORTED;
	status = amdgpu_device_prepare(device);
	if (status == 0) {
		amd->in_s0ix = idle != 0 && can_idle(amd);
		amd->in_s3 = !amd->in_s0ix;
		amd->last_suspend_state = target;
		status = amdgpu_device_suspend(device, true);
	}
	if (status != 0) {
		/* amdgpu has turned on again what it had turned off, or this says it has not */
		if (amd->in_suspend)
			WRITE_ONCE(card->lost, true);
		amd->in_s0ix = amd->in_s3 = false;
		amdgpu_device_complete(device);
		dev_err(amd->dev, "the card does not go to sleep: %d\n", status);
		return r5_drm_answer(status);
	}
	/*	A card of its own goes through a reset, as in Linux before S3, so that it comes
		back the same way also when the computer does not get that far. In S0ix Linux
		takes its power away instead. R5's bus manager leaves the power on, so there it
		is the reset too. */
	if ((amd->flags & AMD_IS_APU) == 0) {
		amdgpu_device_lock_reset_domain(amd->reset_domain);
		status = amdgpu_asic_reset(amd);
		amdgpu_device_unlock_reset_domain(amd->reset_domain);
		if (status != 0) {
			dev_err(amd->dev, "no reset before the sleep: %d\n", status);
			r5_amdgpu_resume(card);
		}
	}
	return r5_drm_answer(status);
}


void
r5_amdgpu_stop(struct r5_core_card* card)
{
	lx_task_enter_wait();
	fput(card->viewer);
	flush_delayed_fput();
	card->driver->remove(card->pci);
	r5_drm_release_card(card->pci);
	rcu_barrier();
	lx_module_amdgpu_exit();
	lx_module_drm_sched_fence_slab_fini();
	lx_module_gpu_buddy_module_exit();
	lx_module_drm_core_exit();
	lx_pci_exit();
	kfree(card);
	sInUse = false;
}
