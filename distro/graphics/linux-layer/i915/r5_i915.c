/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * i915 under R5's shell: every entry of r5_core.h, on i915's own functions. A
 * file of the shell is a file of i915 with one address space, and in it a context
 * for each ring. A buffer is one of i915's, and has a number in each file that used
 * it. What a file has at which address goes with each job, as Intel's own programs
 * do it.
 */


#include <drm/drm_drv.h>
#include <drm/drm_file.h>
#include <drm/drm_gem.h>
#include <drm/drm_ioctl.h>
#include <drm/i915_drm.h>
#include <linux/file.h>

#include "gem/i915_gem_context.h"
#include "gem/i915_gem_ioctls.h"
#ifdef R5_I915_SCREEN
#	include "display/intel_display_core.h"
#	include "display/intel_display_types.h"
#endif
#include "gem/i915_gem_object.h"
#include "gt/intel_engine_regs.h"
#include "gt/intel_engine_user.h"
#include "gt/intel_gpu_commands.h"
#include "gt/intel_gt.h"
#include "gt/intel_reset.h"
#include "gt/intel_rps.h"
#include "i915_drv.h"
#include "i915_file_private.h"
#include "i915_params.h"

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "r5_i915.h"
#include "r5_i915_card.h"
#include "r5_i915_private.h"
#ifdef R5_I915_SCREEN
#	include "r5_drm_screen.h"
#endif


/* page 0 has nothing, so that a program's mistake is found */
#define FIRST_ADDRESS	0x1000ull

int lx_module_drm_core_init(void);
void lx_module_drm_core_exit(void);
int lx_module_gpu_buddy_module_init(void);
void lx_module_gpu_buddy_module_exit(void);
int lx_module_i915_init(void);
void lx_module_i915_exit(void);


const struct r5_i915_host* gR5I915Host;


/* #pragma mark - files */


static void
drop_context(struct r5_core_file* file, struct ring_context* ring)
{
	struct drm_i915_gem_context_destroy destroy = { .ctx_id = ring->number };

	if (ring->context == NULL)
		return;
	i915_gem_context_destroy_ioctl(&file->card->i915->drm, &destroy,
		file->own.drm);
	i915_gem_context_put(ring->context);
	ring->context = NULL;
}


static int
new_context(struct r5_core_file* file, struct ring_context* _ring)
{
	struct drm_device* device = &file->card->i915->drm;
	struct drm_i915_file_private* own = file->own.drm->driver_priv;
	struct drm_i915_gem_context_create_ext create = {
		.flags = I915_CONTEXT_CREATE_FLAGS_SINGLE_TIMELINE,
	};
	struct drm_i915_gem_context_param set = {};
	struct i915_gem_context* context;
	int status;

	do {
		status = i915_gem_context_create_ioctl(device, &create, file->own.drm);
	} while (r5_drm_try_again(status));
	if (status != 0)
		return status;

	set.ctx_id = create.ctx_id;
	set.param = I915_CONTEXT_PARAM_VM;
	set.value = file->addresses;
	status = i915_gem_context_setparam_ioctl(device, &set, file->own.drm);
	if (status == 0) {
		/* after a mistake all of its jobs end, and it takes no new ones */
		set.param = I915_CONTEXT_PARAM_RECOVERABLE;
		set.value = 0;
		status = i915_gem_context_setparam_ioctl(device, &set, file->own.drm);
	}
	context = ERR_PTR(status);
	if (status == 0)
		context = i915_gem_context_lookup(own, create.ctx_id);
	if (IS_ERR(context)) {
		struct drm_i915_gem_context_destroy destroy = {
			.ctx_id = create.ctx_id,
		};

		i915_gem_context_destroy_ioctl(device, &destroy, file->own.drm);
		return PTR_ERR(context);
	}

	_ring->context = context;
	_ring->number = create.ctx_id;
	return 0;
}


/*	Gives every ring of the file a context, in the place of the one that it has.
	All of them, or nothing changes. */
static int
new_contexts(struct r5_core_file* file)
{
	struct drm_i915_file_private* own = file->own.drm->driver_priv;
	struct ring_context fresh[R5_GPU_RING_MAX] = {};
	int status = 0;
	u32 i;

	/*	i915 counts the mistakes of a file and gives it no context after three.
		In R5 the shell decides that. */
	atomic_set(&own->ban_score, 0);
	for (i = 0; i < file->card->ringCount && status == 0; i++)
		status = new_context(file, &fresh[i]);
	for (i = 0; i < file->card->ringCount; i++) {
		if (status == 0)
			swap(file->ring[i], fresh[i]);
		drop_context(file, &fresh[i]);
	}
	return status;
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
	status = r5_drm_file_open(&card->i915->drm, &file->own);
	if (status != 0) {
		kfree(file);
		return r5_drm_answer(status);
	}
	do {
		status = i915_gem_vm_create_ioctl(&card->i915->drm, &addresses,
			file->own.drm);
	} while (r5_drm_try_again(status));
	if (status == 0) {
		file->addresses = addresses.vm_id;
		status = new_contexts(file);
	}
	if (status != 0) {
		fput(file->own.file);
		kfree(file);
		return r5_drm_answer(status);
	}
	*_file = file;
	return R5_CORE_OK;
}


static void
i915_file_close(struct r5_core_file* file)
{
	u32 i;

	mutex_lock(&file->card->lock);
	r5_drm_forget_file(&file->own);
	mutex_unlock(&file->card->lock);
	for (i = 0; i < file->card->ringCount; i++)
		i915_gem_context_put(file->ring[i].context);
	fput(file->own.file);
	kfree(file);
}


static int
i915_file_renew(struct r5_core_file* file)
{
	return r5_drm_answer(new_contexts(file));
}


/*	Files of Linux that a program has by number. None of R5's calls gives one yet,
	so nothing is left here (docs/design/GPU-LINUX-CORE.md, section 7). */
static void
i915_team_gone(struct r5_core_card* card, int32_t team)
{
	lx_files_team_gone(team);
}


/* #pragma mark - buffers */


/*	i915 would only look for memory when a job uses the buffer. Then nobody can tell
	the program that there is none. */
static int
keep_pages(struct drm_i915_gem_object* object)
{
	int status;

	do {
		status = i915_gem_object_pin_pages_unlocked(object);
	} while (r5_drm_try_again(status));
	return status;
}


/*	A screen reads the memory, not the caches. i915 stops using them for a buffer
	when a screen shows it for the first time, and takes it from every address for
	that. A buffer for a screen is so from the start, and nothing has to wait. */
static int
make_buffer(struct r5_core_card* card, uint64_t bytes, bool isForScreen,
	struct r5_core_bo** _bo)
{
	struct drm_i915_private* i915 = card->i915;
	struct intel_memory_region* memory
		= i915->mm.regions[INTEL_REGION_SMEM];
	struct r5_core_bo* bo = kzalloc_obj(*bo);
	int status;

	if (bo == NULL)
		return R5_CORE_NO_MEMORY;
	bo->card = card;
	bo->isForScreen = isForScreen;
	INIT_LIST_HEAD(&bo->own.names);
	bo->object = __i915_gem_object_create_user(i915, bytes, &memory, 1);
	if (IS_ERR(bo->object)) {
		status = PTR_ERR(bo->object);
		kfree(bo);
		return r5_drm_answer(status);
	}
	/*	Without a cache in common the card has to look into that of the processor,
		or a program reads what was there before. */
	if (isForScreen) {
		i915_gem_object_set_cache_coherency(bo->object,
			HAS_WT(i915) ? I915_CACHE_WT : I915_CACHE_NONE);
	} else if (!HAS_LLC(i915))
		i915_gem_object_set_cache_coherency(bo->object, I915_CACHE_LLC);
	status = keep_pages(bo->object);
	if (status != 0) {
		i915_gem_object_put(bo->object);
		kfree(bo);
		return r5_drm_answer(status);
	}
	bo->own.object = &bo->object->base;
	*_bo = bo;
	return R5_CORE_OK;
}


static int
i915_bo_create(struct r5_core_file* file, uint32_t domain, uint32_t* flags,
	uint64_t bytes, struct r5_core_bo** _bo)
{
	/* there is no memory of its own, and all of it is cached */
	if (domain != R5_GPU_DOMAIN_GTT)
		return R5_CORE_NOT_SUPPORTED;
	*flags &= ~(R5_GPU_BO_WC | R5_GPU_BO_VRAM_CLEARED);
	return make_buffer(file->card, bytes, false, _bo);
}


static void
i915_bo_put(struct r5_core_bo* bo)
{
	mutex_lock(&bo->card->lock);
	r5_drm_forget_bo(&bo->own);
	mutex_unlock(&bo->card->lock);
#ifdef R5_I915_SCREEN
	if (bo->isOffered)
		r5_drm_screen_withdraw(&bo->object->base);
#endif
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
	struct drm_i915_gem_mmap_offset place = {
		.flags = bo->isForScreen ? I915_MMAP_OFFSET_WC : I915_MMAP_OFFSET_WB
	};
	void* address = NULL;
	int area = -1;
	int status;

	status = drm_gem_handle_create(viewer, &bo->object->base, &place.handle);
	if (status != 0)
		return r5_drm_answer(status);
	status = i915_gem_mmap_offset_ioctl(&card->i915->drm, &place, viewer);
	if (status == 0) {
		status = lx_haiku_mmap(card->viewer, place.offset,
			bo->object->base.size, 1, &address, &area);
	}
	/* what the program sees now keeps the buffer */
	drm_gem_handle_delete(viewer, place.handle);
	*_area = area;
	return r5_drm_answer(status);
}


#ifdef R5_I915_SCREEN
static int
i915_scanout(struct r5_core_file* file, int own, struct r5_core_picture* picture,
	struct r5_core_bo** _bo)
{
	struct drm_gem_object* object;
	struct r5_core_bo* bo;
	int status;

	if (own == 0) {
		status = make_buffer(file->card, picture->bytes, true, &bo);
		if (status != R5_CORE_OK)
			return status;
		status = r5_drm_screen_offer(&bo->object->base, picture);
		if (status != R5_CORE_OK) {
			i915_bo_put(bo);
			return status;
		}
		bo->isOffered = true;
		*_bo = bo;
		return R5_CORE_OK;
	}

	/* A screen showed it already, so i915 has stopped using the caches for it. */
	object = r5_drm_screen_own(&file->card->i915->drm, picture);
	if (object == NULL)
		return R5_CORE_NOT_SUPPORTED;
	bo = kzalloc_obj(*bo);
	status = bo != NULL ? keep_pages(to_intel_bo(object)) : -ENOMEM;
	if (status != 0) {
		drm_gem_object_put(object);
		kfree(bo);
		return r5_drm_answer(status);
	}
	bo->card = file->card;
	bo->isForScreen = true;
	INIT_LIST_HEAD(&bo->own.names);
	bo->object = to_intel_bo(object);
	bo->own.object = object;
	*_bo = bo;
	return R5_CORE_OK;
}


#endif


/* #pragma mark - the card */


/* The number that programs get for a chip. 0: is_known_id() refuses it. */
static u32
platform_of(struct drm_i915_private* i915)
{
	switch (INTEL_INFO(i915)->platform) {
		case INTEL_BROADWELL:
			return R5_GPU_INTEL_PLATFORM_BROADWELL;
		case INTEL_SKYLAKE:
			return R5_GPU_INTEL_PLATFORM_SKYLAKE;
		case INTEL_BROXTON:
			return R5_GPU_INTEL_PLATFORM_BROXTON;
		case INTEL_KABYLAKE:
			return R5_GPU_INTEL_PLATFORM_KABYLAKE;
		case INTEL_GEMINILAKE:
			return R5_GPU_INTEL_PLATFORM_GEMINILAKE;
		case INTEL_COFFEELAKE:
			return R5_GPU_INTEL_PLATFORM_COFFEELAKE;
		case INTEL_COMETLAKE:
			return R5_GPU_INTEL_PLATFORM_COMETLAKE;
		case INTEL_ICELAKE:
			return R5_GPU_INTEL_PLATFORM_ICELAKE;
		case INTEL_ELKHARTLAKE:
			return R5_GPU_INTEL_PLATFORM_ELKHARTLAKE;
		case INTEL_JASPERLAKE:
			return R5_GPU_INTEL_PLATFORM_JASPERLAKE;
		case INTEL_TIGERLAKE:
			return R5_GPU_INTEL_PLATFORM_TIGERLAKE;
		case INTEL_ROCKETLAKE:
			return R5_GPU_INTEL_PLATFORM_ROCKETLAKE;
		case INTEL_ALDERLAKE_S:
			return R5_GPU_INTEL_PLATFORM_ALDERLAKE_S;
		case INTEL_ALDERLAKE_P:
			return R5_GPU_INTEL_PLATFORM_ALDERLAKE_P;
		case INTEL_METEORLAKE:
			return R5_GPU_INTEL_PLATFORM_METEORLAKE;
		default:
			return 0;
	}
}


/* Which table i915 wrote: the choice of get_mocs_settings() in intel_mocs.c. */
static u32
mocs_of(struct drm_i915_private* i915)
{
	if (GRAPHICS_VER_FULL(i915) >= IP_VER(12, 70))
		return R5_GPU_INTEL_MOCS_METEORLAKE;
	if (IS_TIGERLAKE(i915) || IS_ROCKETLAKE(i915))
		return R5_GPU_INTEL_MOCS_TIGERLAKE;
	if (GRAPHICS_VER(i915) >= 12)
		return R5_GPU_INTEL_MOCS_GEN12;
	if (GRAPHICS_VER(i915) == 11)
		return R5_GPU_INTEL_MOCS_GEN11;
	if (IS_GEN9_LP(i915))
		return R5_GPU_INTEL_MOCS_GEN9_LP;
	return GRAPHICS_VER(i915) == 9 ? R5_GPU_INTEL_MOCS_GEN9 : 0;
}


/*	The rings of the shell: the engine for 3D, and with "video" those for video as
	i915 found them on this card. */
static void
fill_rings(struct r5_core_card* card, bool video)
{
	struct drm_i915_private* i915 = card->i915;
	const bool several
		= i915->engine_uabi_class_count[I915_ENGINE_CLASS_VIDEO] > 1;
	struct intel_engine_cs* engine;

	card->ring[0].flags = I915_EXEC_RENDER;
	card->ring[0].engineClass = R5_GPU_INTEL_ENGINE_RENDER;
	card->ringCount = 1;
	if (!video)
		return;
	for_each_uabi_engine(engine, i915) {
		struct ring* ring = &card->ring[card->ringCount];

		if (engine->uabi_class != I915_ENGINE_CLASS_VIDEO)
			continue;
		/*	A job can name two of them. On version 9 only the first one does
			H.265, and nothing tells a program so. */
		if (engine->uabi_instance >= (GRAPHICS_VER(i915) == 9 ? 1 : 2)
				|| card->ringCount == R5_GPU_RING_MAX)
			break;
		ring->flags = I915_EXEC_BSD;
		if (several) {
			ring->flags |= engine->uabi_instance == 0
				? I915_EXEC_BSD_RING1 : I915_EXEC_BSD_RING2;
		}
		ring->engineClass = R5_GPU_INTEL_ENGINE_VIDEO;
		ring->instance = engine->uabi_instance;
		card->ringCount++;
	}
}


/*	A sentence of R5's own, also when the messages of i915 are off (gpu_debug). */
static void
say(const char* what, int status)
{
	char line[160];

	snprintf(line, sizeof(line), "i915: %s (%d)\n", what, status);
	lx_haiku_log(line);
}


/* The small processor for video, which is with the engines for video. */
static u32
huc_state(struct drm_i915_private* i915, bool video)
{
	struct intel_gt* part = i915->media_gt != NULL ? i915->media_gt
		: to_gt(i915);
	int status;

	if (!video)
		return R5_GPU_INTEL_HUC_OFF;
	status = intel_huc_check_status(&part->uc.huc);
	if (status == -ENODEV || status == -EOPNOTSUPP)
		return R5_GPU_INTEL_HUC_OFF;
	/* 2: for all video that is not protected, and R5 has no other */
	if (status == 1 || status == 2) {
		say("the firmware for H.265 runs", status);
		return R5_GPU_INTEL_HUC_RUNS;
	}
	say("no H.265: the firmware for video does not run", status);
	return R5_GPU_INTEL_HUC_FAILED;
}


static void
fill_block(struct r5_core_card* card, bool video)
{
	struct drm_i915_private* i915 = card->i915;
	const struct sseu_dev_info* units = &to_gt(i915)->info.sseu;
	r5_gpu_intel_info* block = &card->block;
	const int release = RUNTIME_INFO(i915)->graphics.ip.rel;
	int slice, part;
	u32 i;

	block->size = sizeof(*block);
	block->version = R5_GPU_INTEL_INFO_VERSION;
	block->device_id = card->pci->device;
	block->revision = card->pci->revision;
	/* 12.70 is 127 */
	block->graphics_ver = GRAPHICS_VER(i915) * 10
		+ (release < 10 ? release : release / 10);
	block->platform = platform_of(i915);
	block->flags = HAS_LLC(i915) ? R5_GPU_INTEL_HAS_LLC : 0;
	block->mocs_version = mocs_of(i915);
	block->max_slices = units->max_slices;
	block->max_subslices = min_t(u32, units->max_subslices,
		R5_GPU_INTEL_MAX_SUBSLICES);
	block->max_eus_per_subslice = units->max_eus_per_subslice;
	block->eu_total = units->eu_total;
	block->slice_mask = units->slice_mask;
	for (slice = 0; slice < min_t(int, units->max_slices,
			R5_GPU_INTEL_MAX_SLICES); slice++) {
		if ((units->slice_mask & BIT(slice)) == 0)
			continue;
		/*	Meteor Lake has another shape of these: one slice, and room for more
			parts than such a card has (has_eight_parts()) */
		block->subslice_mask[slice] = units->has_xehp_dss
			? (u32)units->subslice_mask.xehp[0]
			: units->subslice_mask.hsw[slice];
		for (part = 0; part < block->max_subslices; part++) {
			block->eu_mask[slice][part] = units->has_xehp_dss
				? units->eu_mask.xehp[part]
				: units->eu_mask.hsw[slice][part];
		}
	}
	block->ppgtt_bytes = 1ull << RUNTIME_INFO(i915)->ppgtt_size;
	block->ggtt_bytes = to_gt(i915)->ggtt->vm.total;
	block->huc = huc_state(i915, video);
	block->engine_count = card->ringCount;
	for (i = 0; i < card->ringCount; i++) {
		block->engine[i].engine_class = card->ring[i].engineClass;
		block->engine[i].engine_instance = card->ring[i].instance;
		block->engine[i].ring = i;
	}
}


static void
i915_facts(struct r5_core_card* card, struct r5_core_facts* facts)
{
	struct drm_i915_private* i915 = card->i915;
	const struct pci_dev* pci = card->pci;
	u32 i;

	facts->info.vendor = R5_GPU_VENDOR_INTEL;
	facts->info.device = pci->device;
	facts->info.revision = pci->revision;
	facts->info.subsystem_vendor = pci->subsystem_vendor;
	facts->info.subsystem_device = pci->subsystem_device;
	facts->info.bus = gR5I915Host->bus;
	facts->info.dev = gR5I915Host->device;
	facts->info.func = gR5I915Host->function;
	facts->info.va_offset = FIRST_ADDRESS;
	facts->info.va_max = card->block.ppgtt_bytes;
	facts->info.timestamp_hz = to_gt(i915)->clock_frequency;
	facts->info.vendor_block_size = sizeof(card->block);
	facts->info.vendor_block_version = R5_GPU_INTEL_INFO_VERSION;
	facts->vendor_block = &card->block;
	/*	i915 has a buffer at one address in an address space, and all of it; and
		it takes one piece of commands in a job */
	facts->whole_buffers = 1;
	facts->max_ibs = 1;
	/*	What an engine for video can read is not in i915. The Vulkan driver knows
		it, so the list of formats stays empty. */
	facts->engines.ring_count = card->ringCount;
	for (i = 0; i < card->ringCount; i++) {
		facts->engines.ring[i].engine = i == R5_GPU_INTEL_RING_RENDER
			? R5_GPU_ENGINE_3D : R5_GPU_ENGINE_VIDEO_DEC;
		facts->engines.ring[i].ring = i;
		facts->engines.ring[i].address_align = 8;
		facts->engines.ring[i].size_align = 8;
	}
	scnprintf(facts->name, sizeof(facts->name), "Intel %s",
		intel_platform_name(INTEL_INFO(i915)->platform));
}


bool
r5_i915_gave_up(struct drm_i915_private* card)
{
	struct intel_gt* part;
	unsigned int i;

	for_each_gt(part, card, i) {
		if (intel_gt_is_wedged(part))
			return true;
	}
	return false;
}


static int
i915_lost(struct r5_core_card* card)
{
	return READ_ONCE(card->resting) || r5_i915_gave_up(card->i915);
}


static int
i915_read_reg(struct r5_core_card* card, uint32_t offset, uint32_t instance,
	uint32_t* _value)
{
	struct drm_i915_private* i915 = card->i915;
	intel_wakeref_t wakeref;

	/* the clock of the engine for 3D, and nothing else */
	if (offset != R5_GPU_INTEL_REG_TIMESTAMP
			&& offset != R5_GPU_INTEL_REG_TIMESTAMP_HI)
		return R5_CORE_BAD_VALUE;
	if (READ_ONCE(card->resting))
		return R5_CORE_LOST;
	with_intel_runtime_pm(&i915->runtime_pm, wakeref)
		*_value = intel_uncore_read(&i915->uncore, _MMIO(offset));
	return R5_CORE_OK;
}


static int
i915_enter(struct r5_core_card* card)
{
	return r5_drm_answer(lx_task_enter());
}


/*	The clock, and 0 while the engines sleep, as Linux says it. i915 reads a
	temperature on separate cards only (DG1, DG2); graphics inside the processor
	have the processor's. */
static void
i915_read_sensors(struct r5_core_card* card, r5_gpu_sensors* sensors)
{
	r5_gpu_sensor* sensor;

	if (READ_ONCE(card->resting) || sensors->count >= R5_GPU_SENSOR_MAX)
		return;
	sensor = &sensors->sensor[sensors->count++];
	sensor->kind = R5_GPU_SENSOR_CLOCK_GFX;
	sensor->flags = 0;
	sensor->value = (s64)intel_rps_read_actual_frequency(
		&to_gt(card->i915)->rps) * 1000;
}


const struct r5_core_ops kI915Core = {
	.name = "i915",
	.facts = i915_facts,
	.lost = i915_lost,
	.enter = i915_enter,
	.file_open = i915_file_open,
	.file_close = i915_file_close,
	.file_renew = i915_file_renew,
	.team_gone = i915_team_gone,
	.bo_create = i915_bo_create,
	.bo_put = i915_bo_put,
	.bo_map = i915_bo_map,
#ifdef R5_I915_SCREEN
	.scanout = i915_scanout,
#endif
	.submit = i915_submit,
	.fence_state = i915_fence_state,
	.fence_hook = i915_fence_hook,
	.fence_put = i915_fence_put,
	.read_reg = i915_read_reg,
	.read_sensors = i915_read_sensors,
};


/* #pragma mark - start and stop */


/*	Meteor Lake and Arrow Lake have their engines for video in a second part of the
	card. Other kinds of parts are not known here. */
static bool
knows_parts(const struct intel_device_info* info)
{
	const struct intel_gt_definition* part = info->extra_gt_list;

	return part == NULL || (part[0].type == GT_MEDIA && part[1].name == NULL);
}


/*	What programs are told has room for eight parts with engines of 3D, and no chip
	of these has more. */
static bool
has_eight_parts(struct drm_i915_private* i915)
{
	const struct sseu_dev_info* units = &to_gt(i915)->info.sseu;

	return !units->has_xehp_dss || find_next_bit(units->subslice_mask.xehp,
		XEHP_BITMAP_BITS(units->subslice_mask), R5_GPU_INTEL_MAX_SUBSLICES)
			>= XEHP_BITMAP_BITS(units->subslice_mask);
}


/*	Whether this file knows how to use a card, from the table of i915 alone, so
	that a card that cannot be used is never touched. It has to have the memory of
	the computer, seen through the processor's cache, and four levels of tables. */
static bool
is_known_id(const struct pci_device_id* entry)
{
	const struct intel_device_info* info = (void*)entry->driver_data;
	const struct intel_runtime_info* first;

	if (info == NULL || info->require_force_probe || info->is_dgfx)
		return false;
	first = &info->__runtime;
	if (first->graphics.ip.ver < 8 || first->graphics.ip.ver > 12
			|| !knows_parts(info))
		return false;
	if (info->has_llc && first->ppgtt_size == 48)
		return true;
	/*	Broxton, Gemini Lake and Meteor Lake have no cache in common with the
		processor, but can look into it; Elkhart Lake and Jasper Lake have shorter
		addresses. They came with video. Cherryview has only three levels. */
	return gR5I915Host->video && (info->has_llc || info->has_snoop)
		&& first->ppgtt_size > 32;
}


/*	Broxton behind an IOMMU, or in a virtual machine (i915_vtd_active()): i915 stops
	all other processors to write its table of addresses, and the layer cannot do
	that. */
static bool
stops_processors(struct pci_dev* pci, const struct pci_device_id* entry)
{
	const struct intel_device_info* info = (void*)entry->driver_data;

	return info->platform == INTEL_BROXTON
		&& (device_iommu_mapped(&pci->dev) || i915_run_as_guest());
}


/*	i915 only loads the firmware for video by itself on the newest cards. On the
	older ones it has to be asked, and that does not change who gives the jobs to
	the engines. */
static bool
ask_for_firmware(const struct pci_device_id* entry)
{
	const struct intel_device_info* info = (void*)entry->driver_data;

	return info->has_gt_uc && (info->__runtime.graphics.ip.ver < 12
		|| info->platform == INTEL_TIGERLAKE
		|| info->platform == INTEL_ROCKETLAKE);
}


#ifdef R5_I915_SCREEN
extern int* const r5_i915_setting_enable_fbc;
extern int* const r5_i915_setting_enable_psr;
extern int* const r5_i915_setting_enable_panel_replay;


/*	The card can show a copy of the picture that it made smaller (FBC), and a panel
	can show the last one that it got (PSR and Panel Replay). Both have to hear that
	the picture is another one. app_server draws in the one that is shown, with the
	processor or the card, and tells nobody, so without this the screen would stand
	still. */
static void
always_read_the_picture(void)
{
	*r5_i915_setting_enable_fbc = 0;
	*r5_i915_setting_enable_psr = 0;
	*r5_i915_setting_enable_panel_replay = 0;
}


/*	i915 goes on with the light that the firmware left behind the panel. When it is
	off at 0, the panel would stay dark: on Linux another program sets the light, and
	R5 has none. i915 itself leaves it so when it stops. */
static void
light_the_panel(struct drm_i915_private* i915)
{
	struct intel_display* display = i915->display;
	struct drm_connector_list_iter all;
	struct drm_connector* connector;

	drm_connector_list_iter_begin(&i915->drm, &all);
	drm_for_each_connector_iter(connector, &all) {
		struct intel_panel* panel = &to_intel_connector(connector)->panel;

		mutex_lock(&display->backlight.lock);
		if (panel->backlight.present && !panel->backlight.enabled
				&& panel->backlight.level <= panel->backlight.min) {
			panel->backlight.level = panel->backlight.max;
			if (panel->backlight.device != NULL) {
				panel->backlight.device->props.brightness
					= panel->backlight.device->props.max_brightness;
			}
		}
		mutex_unlock(&display->backlight.lock);
	}
	drm_connector_list_iter_end(&all);
}


#endif


static int
start_card(struct r5_core_card* card, bool video)
{
	const int firmware = i915_modparams.enable_guc;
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
	if (entry != NULL && is_known_id(entry)
			&& !stops_processors(card->pci, entry)) {
		/* i915 has a copy of its settings for each card */
		if (video && ask_for_firmware(entry))
			i915_modparams.enable_guc = ENABLE_GUC_LOAD_HUC;
#ifdef R5_I915_SCREEN
		always_read_the_picture();
#endif
		/*	The third small processor of a Meteor Lake (GSC) is for protected video,
			and only a reset of the whole card stops it, with the screen of R5.
			Without its file i915 leaves it off, and then the part for video does
			not sleep as deep. */
		i915_modparams.gsc_firmware_path = "";
		status = card->driver->probe(card->pci, entry);
		i915_modparams.gsc_firmware_path = NULL;
		i915_modparams.enable_guc = firmware;
	}
	if (status != 0) {
		status = r5_drm_start_failed(card->pci, status);
		r5_drm_release_card(card->pci);
		return status;
	}
	card->i915 = to_i915((struct drm_device*)pci_get_drvdata(card->pci));

	/*	i915 goes on without its engines when they do not start, for the screen.
		Where that is another driver's it is no use. */
	if (r5_i915_gave_up(card->i915)) {
#ifdef R5_I915_SCREEN
		say("the engines do not start, only the screens", -EIO);
#else
		status = -EIO;
#endif
	} else if (!has_eight_parts(card->i915)) {
#ifdef R5_I915_SCREEN
		/* i915 has set up the screens, so nobody else can have the card now */
		status = -EIO;
#else
		status = -ENODEV;
#endif
	}
	if (status == 0) {
		card->viewer = r5_drm_open(&card->i915->drm);
		status = PTR_ERR_OR_ZERO(card->viewer);
	}
	if (status != 0) {
		status = r5_drm_start_failed(card->pci, status);
		card->driver->remove(card->pci);
		r5_drm_release_card(card->pci);
		return status;
	}
#ifdef R5_I915_SCREEN
	light_the_panel(card->i915);
#endif
	fill_rings(card, video);
	fill_block(card, video);
	return 0;
}


int
r5_i915_start(const struct r5_i915_host* host, struct r5_core_card** _card)
{
	struct r5_core_card* card;
	int status;

	if (gR5I915Host != NULL)
		return R5_CORE_BUSY;
	if (lx_task_enter() != 0)
		return R5_CORE_NO_MEMORY;
	card = kzalloc_obj(*card);
	if (card == NULL)
		return R5_CORE_NO_MEMORY;
	mutex_init(&card->lock);
	mutex_init(&card->submitting);
	INIT_LIST_HEAD(&card->jobs);
	INIT_DELAYED_WORK(&card->watch, i915_watch_jobs);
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
	status = start_card(card, host->video != 0);
	if (status != 0 && status != -ENODEV && host->video != 0) {
		/*	Not once more without video: a firmware that was tried keeps its place
			until the computer starts again, and i915 then refuses to go on without
			it, because the card could hang (__uc_check_hw()). */
		say("the card does not start with video. The next start of the computer "
			"is without", status);
	}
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
	return r5_drm_answer(status);
}


int
r5_i915_draws(struct r5_core_card* card)
{
	return !r5_i915_gave_up(card->i915);
}


/*	No job goes to i915 from here on, and nobody looks how long they run. */
static void
stop_jobs(struct r5_core_card* card)
{
	mutex_lock(&card->submitting);
	mutex_lock(&card->lock);
	WRITE_ONCE(card->resting, true);
	mutex_unlock(&card->lock);
	mutex_unlock(&card->submitting);
	cancel_delayed_work_sync(&card->watch);
}


void
r5_i915_rest(struct r5_core_card* card)
{
	lx_task_enter_wait();
	stop_jobs(card);
	card->driver->shutdown(card->pci);
}


/* #pragma mark - sleep */


/* what intel_gt_suspend_late() and suspend_to_idle() look at (r5_i915_config.h) */
suspend_state_t r5_i915_sleep_target = PM_SUSPEND_TO_IDLE;


/*	The steps of i915's own pm_ops, in the order in which Linux calls them for one
	card (drivers/base/power/main.c). The part of the PCI bus is not here: R5's
	bus manager keeps the configuration. It leaves a graphics card in D0, where Linux
	uses D3hot. */
int
r5_i915_resume(struct r5_core_card* card)
{
	const struct dev_pm_ops* steps = card->driver->driver.pm;
	struct device* device = &card->pci->dev;
	int status;

	lx_task_enter_wait();
	status = steps->resume_early(device);
	if (status == 0)
		status = steps->resume(device);
	/* without the processor's own firmware it stops in the middle */
	if (status != 0)
		intel_gt_set_wedged(to_gt(card->i915));
	steps->complete(device);
	if (status == 0 && i915_lost(card))
		status = -EIO;
	if (status != 0)
		say("the card did not wake up", status);
	return r5_drm_answer(status);
}


int
r5_i915_suspend(struct r5_core_card* card, int off)
{
	const struct dev_pm_ops* steps = card->driver->driver.pm;
	struct device* device = &card->pci->dev;
	int status;

	lx_task_enter_wait();
	r5_i915_sleep_target = off ? PM_SUSPEND_MEM : PM_SUSPEND_TO_IDLE;
	status = steps->prepare(device);
	if (status != 0) {
		/* nothing was turned off yet */
		say("the card does not go to sleep", status);
		return r5_drm_answer(status);
	}
	status = steps->suspend(device);
	if (status == 0)
		status = steps->suspend_late(device);
	/* what is not idle in time, i915 gives up */
	if (status == 0 && i915_lost(card))
		status = -EBUSY;
	if (status != 0) {
		say("the card does not go to sleep", status);
		r5_i915_resume(card);
	}
	return r5_drm_answer(status);
}


void
r5_i915_stop(struct r5_core_card* card)
{
	lx_task_enter_wait();
	stop_jobs(card);
	fput(card->viewer);
	flush_delayed_fput();
	card->driver->remove(card->pci);
	r5_drm_release_card(card->pci);
	rcu_barrier();
	lx_module_i915_exit();
	lx_module_gpu_buddy_module_exit();
	lx_module_drm_core_exit();
	lx_pci_exit();
	gR5I915Host = NULL;
	kfree(card);
}


#ifdef R5_I915_SCREEN
struct drm_device*
r5_i915_screen_device(struct r5_core_card* card)
{
	return pci_get_drvdata(card->pci);
}


#endif
