/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Intel front end of the R5 DRM library (docs/design/INTEL-GPU-PLAN.md,
 * step I3a). It turns the i915 calls ANV makes into calls of the R5 GPU
 * interface (r5_gpu.h), row by row after the plan's table "What ANV needs
 * from the kernel, and how R5 answers". r5_translate.c sends every call of
 * an Intel file here first; what this file leaves (R5_DRM_PASS) is common
 * to every vendor: VERSION, GET_CAP, SYNCOBJ_*, PRIME_*, the end of
 * GEM_CLOSE.
 *
 * The R5 kernel has one address space and one context per open file. i915
 * has contexts, VMs and engines; this file keeps those per file and maps
 * them on the kernel's: every i915 context holds the kernel's context 1,
 * the one VM is the file's address space, and an engine is a CS_SUBMIT
 * ring from the Intel block of GET_INFO. ANV places every buffer itself
 * (softpin), so a buffer is put in the address space when a batch first
 * names it at its address, and taken out at GEM_CLOSE.
 *
 * Not answered, with the reason in the plan: user pointers, GTT mmaps,
 * relocations, sync_file in and out fences of EXECBUFFER2, OA perf and
 * local memory. Each is refused the way Linux refuses a kernel without it,
 * so ANV turns the feature off.
 */

#include "r5_translate.h"
#include "r5_translate_private.h"
#include "r5_gpu.h"

#include <drm.h>
#include <i915_drm.h>

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined(__HAIKU__)
#include <OS.h>
#endif

/* Newer than libdrm 2.4.134's i915_drm.h; the numbers are Linux's. */
#ifndef I915_PARAM_OA_TIMESTAMP_FREQUENCY
#define I915_PARAM_OA_TIMESTAMP_FREQUENCY 57
#endif
#ifndef I915_PARAM_PXP_STATUS
#define I915_PARAM_PXP_STATUS 58
#endif
#ifndef I915_PARAM_HAS_CONTEXT_FREQ_HINT
#define I915_PARAM_HAS_CONTEXT_FREQ_HINT 59
#endif
#ifndef I915_CONTEXT_PARAM_LOW_LATENCY
#define I915_CONTEXT_PARAM_LOW_LATENCY 0xe
#endif
#ifndef DRM_I915_QUERY_GUC_SUBMISSION_VERSION
#define DRM_I915_QUERY_GUC_SUBMISSION_VERSION 7
#endif
#ifndef I915_GEM_CREATE_EXT_SET_PAT
#define I915_GEM_CREATE_EXT_SET_PAT 2
#endif

/* Linux's I915_GEM_GPU_DOMAINS (i915_gem.h, not in the uapi header). */
#define R5_I915_GPU_DOMAINS (I915_GEM_DOMAIN_RENDER | I915_GEM_DOMAIN_SAMPLER \
	| I915_GEM_DOMAIN_COMMAND | I915_GEM_DOMAIN_INSTRUCTION | I915_GEM_DOMAIN_VERTEX)

#define R5_I915_NR(request) ((unsigned)(request) & 0xffu)
#define R5_I915_IS(nr, name) ((nr) == DRM_COMMAND_BASE + (name))

#define R5_I915_FDS 1024
#define R5_I915_CONTEXTS 64		/* i915 ids 1..64; 0 is the default */
#define R5_I915_ENGINE_SLOTS 64		/* I915_EXEC_RING_MASK + 1 */
#define R5_I915_MAX_HANDLE (1u << 20)
#define R5_I915_EXTENSIONS 64		/* longest chain walked */
#define R5_I915_PAGE 4096ull
#define R5_I915_VA_BITS 48
#define R5_I915_VM_ID 1u
/* "Forever" for FENCE_WAIT: the kernel adds the timeout to system_time(). */
#define R5_I915_FOREVER_US (1ull << 40)
/* The kernel's most waits, signals or batches of one CS_SUBMIT (kMaxList). */
#define R5_I915_MAX_SYNC 8u
/* A failed QUERY item says so in a negative length. Haiku's errno values
 * are negative already, Linux's positive. */
#define R5_I915_ERR(err) ((err) < 0 ? (int32_t)(err) : -(int32_t)(err))


typedef struct {
	uint8_t		live;
	uint8_t		bound;
	uint8_t		tiling;
	uint8_t		caching;
	uint32_t	stride;
	uint64_t	bytes;
	uint64_t	va;		/* 48-bit, where it is bound */
	uint64_t	last_seq;	/* the last CS_SUBMIT that named it */
	uint32_t	exec_mark;	/* the EXECBUFFER2 that last named it */
	uint32_t	shared;		/* exported, or imported from another file */
} r5_i915_bo;

typedef struct {
	uint8_t		live;
	uint8_t		kernel;		/* holds a CTX_CREATE */
	uint8_t		recoverable;
	uint8_t		has_engines;	/* an ENGINES map was set */
	int32_t		priority;
	uint32_t	engine_count;
	uint16_t	engine_class[R5_I915_ENGINE_SLOTS];
	uint16_t	engine_instance[R5_I915_ENGINE_SLOTS];
} r5_i915_ctx;

typedef struct {
	uint64_t		key;		/* r5_drm_file_key() when made */
	int			info_valid;
	r5_gpu_info		info;
	r5_gpu_intel_info	intel;
	int			vm_live;
	uint32_t		exec_serial;
	r5_i915_bo		*bo;
	uint32_t		bo_count;
	r5_i915_ctx		ctx[R5_I915_CONTEXTS + 1];
} r5_i915_file;


/* One lock for every Intel file of the team. It is never held across a
 * CS_SUBMIT or a wait. */
static pthread_mutex_t sI915Lock = PTHREAD_MUTEX_INITIALIZER;
static r5_i915_file *sI915Files[R5_I915_FDS];
static unsigned char sI915Unknown[32];


static void
r5_i915_file_clear(r5_i915_file *file)
{
	free(file->bo);
	memset(file, 0, sizeof(*file));
	file->ctx[0].live = 1;
	file->ctx[0].recoverable = 1;
}


/* The file's state, made at first use. Locked. */
static r5_i915_file *
r5_i915_file_of(int fd)
{
	r5_i915_file *file;
	if (fd < 0 || fd >= R5_I915_FDS)
		return NULL;
	file = sI915Files[fd];
	if (file == NULL) {
		file = calloc(1, sizeof(*file));
		if (file == NULL)
			return NULL;
		r5_i915_file_clear(file);
		sI915Files[fd] = file;
	}
	return file;
}


/* Before a call that makes a context or the VM: when the fd number now
 * names another open file (the old one was closed without its VM or
 * contexts given back), start over. Locked. */
static void
r5_i915_file_check(int fd, r5_i915_file *file)
{
	uint64_t key = r5_drm_file_key(fd);
	if (key == 0)
		return;
	if (file->key != 0 && file->key != key)
		r5_i915_file_clear(file);
	file->key = key;
}


/* GET_INFO with the Intel block, once per file. Locked. */
static int
r5_i915_info(int fd, r5_i915_file *file)
{
	unsigned char bytes[sizeof(r5_gpu_info) + sizeof(r5_gpu_intel_info)];
	r5_gpu_info *head = (r5_gpu_info *)bytes;
	r5_gpu_intel_info *intel = (r5_gpu_intel_info *)(bytes + sizeof(r5_gpu_info));
	if (file->info_valid)
		return 0;
	memset(bytes, 0, sizeof(bytes));
	head->size = (uint32_t)sizeof(*head);
	head->version = 1;
	if (r5_drm_call(fd, R5_GPU_GET_INFO, bytes, sizeof(bytes)) != 0)
		return -1;
	if (head->vendor != R5_GPU_VENDOR_INTEL
		|| head->vendor_block_size < sizeof(r5_gpu_intel_info)
		|| intel->size < sizeof(r5_gpu_intel_info)
		|| intel->version < R5_GPU_INTEL_INFO_VERSION
		|| intel->engine_count > R5_GPU_INTEL_MAX_ENGINES
		|| intel->max_slices > R5_GPU_INTEL_MAX_SLICES
		|| intel->max_subslices > R5_GPU_INTEL_MAX_SUBSLICES
		|| intel->max_eus_per_subslice > 16)
		return r5_drm_fail(ENODEV);
	/* The cards of Intel's driver xe (graphics 20 and later). ANV asks them
	 * other questions than i915's, and nothing here answers those yet, so
	 * programs draw in software. */
	if (intel->graphics_ver >= 200)
		return r5_drm_fail(ENODEV);
	memcpy(&file->info, head, sizeof(file->info));
	memcpy(&file->intel, intel, sizeof(file->intel));
	file->info_valid = 1;
	return 0;
}


/* Only the common part of GET_INFO, for the live numbers. Not locked. */
static int
r5_i915_info_now(int fd, r5_gpu_info *info)
{
	memset(info, 0, sizeof(*info));
	info->size = (uint32_t)sizeof(*info);
	info->version = 1;
	return r5_drm_call(fd, R5_GPU_GET_INFO, info, sizeof(*info));
}


static r5_i915_bo *
r5_i915_bo_of(r5_i915_file *file, uint32_t handle)
{
	if (handle == 0 || handle >= file->bo_count || !file->bo[handle].live)
		return NULL;
	return &file->bo[handle];
}


/* A new handle from BO_CREATE or an import. Locked. */
static r5_i915_bo *
r5_i915_bo_add(r5_i915_file *file, uint32_t handle, uint64_t bytes)
{
	r5_i915_bo *bo;
	if (handle == 0 || handle >= R5_I915_MAX_HANDLE)
		return NULL;
	if (handle >= file->bo_count) {
		uint32_t count = file->bo_count == 0 ? 256 : file->bo_count;
		r5_i915_bo *grown;
		while (count <= handle)
			count *= 2;
		grown = realloc(file->bo, count * sizeof(*grown));
		if (grown == NULL)
			return NULL;
		memset(grown + file->bo_count, 0,
			(count - file->bo_count) * sizeof(*grown));
		file->bo = grown;
		file->bo_count = count;
	}
	bo = &file->bo[handle];
	memset(bo, 0, sizeof(*bo));
	bo->live = 1;
	bo->bytes = bytes;
	bo->caching = I915_CACHING_CACHED;
	return bo;
}


static r5_i915_ctx *
r5_i915_ctx_of(r5_i915_file *file, uint32_t id)
{
	if (id > R5_I915_CONTEXTS || !file->ctx[id].live)
		return NULL;
	return &file->ctx[id];
}


static int
r5_i915_timed_out(int err)
{
	return err == ETIMEDOUT || err == ETIME
#if defined(__HAIKU__)
		|| err == B_TIMED_OUT
#endif
		;
}


/* 0 when sequence is done, -1 with ETIME when timeoutUs (0 is a look)
 * passed first, -1 with the kernel's errno otherwise. */
static int
r5_i915_wait_seq(int fd, uint64_t sequence, uint64_t timeoutUs)
{
	r5_gpu_fence fence;
	/* sequence is a buffer's last_seq, which only this fd's own execbuffer
	 * writes (its CS_SUBMIT number), so this fd's retired jobs decide it.
	 * The other files of a shared buffer: r5_i915_wait_shared(). */
	if (sequence == 0 || r5_drm_fence_done(fd, sequence))
		return 0;
	memset(&fence, 0, sizeof(fence));
	fence.size = (uint32_t)sizeof(fence);
	fence.version = R5_GPU_SEQUENCE_VERSION;
	fence.sequence = sequence;
	fence.timeout_us = timeoutUs;
	if (r5_drm_call(fd, R5_GPU_FENCE_WAIT, &fence, sizeof(fence)) != 0) {
		if (r5_i915_timed_out(errno))
			return r5_drm_fail(ETIME);
		return -1;
	}
	return 0;
}


static uint64_t r5_i915_now_ns(void);


/* A buffer more than one file has (#5586): the jobs of every file that use
 * it, up to the moment of this call, as i915_gem_object_wait() waits for
 * the fences in the buffer's dma_resv. Results as r5_i915_wait_seq(). */
static int
r5_i915_wait_shared(int fd, uint32_t handle, uint64_t timeoutUs)
{
	uint64_t start = r5_i915_now_ns();
	r5_gpu_bo_fence use;
	memset(&use, 0, sizeof(use));
	use.size = (uint32_t)sizeof(use);
	use.version = 1;
	use.op = R5_GPU_BO_FENCE_GET;
	use.count = 1;
	use.handles[0] = handle;
	for (;;) {
		r5_gpu_fence fence;
		uint64_t spent;
		if (r5_drm_call(fd, R5_GPU_BO_FENCE, &use, sizeof(use)) != 0)
			return -1;
		if (use.sequence == 0)
			return 0;
		if (timeoutUs == 0)
			return r5_drm_fail(ETIME);
		spent = (r5_i915_now_ns() - start) / 1000u;
		if (spent >= timeoutUs)
			return r5_drm_fail(ETIME);
		/* Not the fence page: that is this file's jobs only. */
		memset(&fence, 0, sizeof(fence));
		fence.size = (uint32_t)sizeof(fence);
		fence.version = R5_GPU_SEQUENCE_VERSION;
		fence.sequence = use.sequence;
		fence.timeout_us = timeoutUs - spent;
		if (r5_drm_call(fd, R5_GPU_FENCE_WAIT, &fence, sizeof(fence)) != 0)
			return r5_i915_timed_out(errno) ? r5_drm_fail(ETIME) : -1;
	}
}


static uint64_t
r5_i915_now_ns(void)
{
	struct timespec now;
	if (clock_gettime(CLOCK_MONOTONIC, &now) != 0)
		return 0;
	return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}


static int
r5_i915_has_engine(const r5_gpu_intel_info *intel, uint16_t engineClass,
	uint16_t instance, uint32_t *ring)
{
	uint32_t i;
	for (i = 0; i < intel->engine_count; i++) {
		if (intel->engine[i].engine_class == engineClass
			&& intel->engine[i].engine_instance == instance) {
			if (ring != NULL)
				*ring = intel->engine[i].ring;
			return 1;
		}
	}
	return 0;
}


static int
r5_i915_has_class(const r5_gpu_intel_info *intel, uint16_t engineClass)
{
	uint32_t i;
	for (i = 0; i < intel->engine_count; i++) {
		if (intel->engine[i].engine_class == engineClass)
			return 1;
	}
	return 0;
}


static uint32_t
r5_i915_popcount(uint32_t value)
{
	uint32_t count = 0;
	while (value != 0) {
		value &= value - 1u;
		count++;
	}
	return count;
}


/* GETPARAM: the answers ANV reads (plan, table row GETPARAM). */
static int
r5_i915_getparam(int fd, struct drm_i915_getparam *param)
{
	r5_i915_file *file;
	r5_gpu_intel_info intel;
	r5_gpu_info info;
	int value;
	uint32_t i;
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	if (file == NULL) {
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(ENOMEM);
	}
	if (r5_i915_info(fd, file) != 0) {
		pthread_mutex_unlock(&sI915Lock);
		return -1;
	}
	info = file->info;
	intel = file->intel;
	pthread_mutex_unlock(&sI915Lock);

	switch (param->param) {
		case I915_PARAM_CHIPSET_ID:
			value = (int)intel.device_id;
			break;
		case I915_PARAM_REVISION:
			value = (int)intel.revision;
			break;
		case I915_PARAM_HAS_GEM:
		case I915_PARAM_HAS_EXECBUF2:
		case I915_PARAM_HAS_RELAXED_FENCING:
		case I915_PARAM_HAS_WAIT_TIMEOUT:
		case I915_PARAM_HAS_PRIME_VMAP_FLUSH:
		case I915_PARAM_HAS_EXEC_NO_RELOC:
		case I915_PARAM_HAS_EXEC_HANDLE_LUT:
		case I915_PARAM_HAS_EXEC_SOFTPIN:
		case I915_PARAM_HAS_EXEC_ASYNC:
		case I915_PARAM_HAS_EXEC_CAPTURE:
		case I915_PARAM_HAS_EXEC_BATCH_FIRST:
		case I915_PARAM_HAS_EXEC_FENCE_ARRAY:
		case I915_PARAM_HAS_EXEC_TIMELINE_FENCES:
			value = 1;
			break;
		case I915_PARAM_HAS_LLC:
			value = (intel.flags & R5_GPU_INTEL_HAS_LLC) != 0;
			break;
		case I915_PARAM_HAS_ALIASING_PPGTT:
			value = I915_GEM_PPGTT_FULL;
			break;
		case I915_PARAM_MMAP_VERSION:
			value = 1;
			break;
		case I915_PARAM_MMAP_GTT_VERSION:
			/* 5: a part of a buffer can be mapped. r5_bo_cpu_map() maps
			 * the whole buffer once and i915_gem_mmap() adds the offset
			 * (haiku-anv-bo-cpu-map.patch). Below 5 ANV makes a kernel
			 * buffer of every small allocation instead of a part of a
			 * 2 MB one, and app_server ran into the limit of 4096 (#6383). */
			value = 5;
			break;
		case I915_PARAM_HAS_CONTEXT_ISOLATION:
			value = 0;
			for (i = 0; i < intel.engine_count; i++)
				value |= 1 << intel.engine[i].engine_class;
			break;
		case I915_PARAM_CS_TIMESTAMP_FREQUENCY:
			if (info.timestamp_hz == 0 || info.timestamp_hz > 0x7fffffffull)
				return r5_drm_fail(ENODEV);
			value = (int)info.timestamp_hz;
			break;
		case I915_PARAM_SLICE_MASK:
			if (intel.slice_mask == 0)
				return r5_drm_fail(ENODEV);
			value = (int)intel.slice_mask;
			break;
		case I915_PARAM_SUBSLICE_MASK:
			if (intel.subslice_mask[0] == 0)
				return r5_drm_fail(ENODEV);
			value = (int)intel.subslice_mask[0];
			break;
		case I915_PARAM_SUBSLICE_TOTAL:
			value = 0;
			for (i = 0; i < intel.max_slices; i++)
				value += (int)r5_i915_popcount(intel.subslice_mask[i]);
			if (value == 0)
				return r5_drm_fail(ENODEV);
			break;
		case I915_PARAM_EU_TOTAL:
			if (intel.eu_total == 0)
				return r5_drm_fail(ENODEV);
			value = (int)intel.eu_total;
			break;
		case I915_PARAM_HAS_BSD:
			value = r5_i915_has_class(&intel, I915_ENGINE_CLASS_VIDEO);
			break;
		case I915_PARAM_HAS_BLT:
			value = r5_i915_has_class(&intel, I915_ENGINE_CLASS_COPY);
			break;
		case I915_PARAM_HAS_VEBOX:
			value = r5_i915_has_class(&intel, I915_ENGINE_CLASS_VIDEO_ENHANCE);
			break;
		case I915_PARAM_HAS_BSD2:
			value = r5_i915_has_engine(&intel, I915_ENGINE_CLASS_VIDEO, 1, NULL);
			break;
		/* Sync file fences on EXECBUFFER2 (step I3d): FENCE_IN,
		 * FENCE_SUBMIT and FENCE_OUT. */
		case I915_PARAM_HAS_EXEC_FENCE:
		case I915_PARAM_HAS_EXEC_SUBMIT_FENCE:
			value = 1;
			break;
		/* Review of boot i7d: the hang policy resets the whole GT (step
		 * I4). i915_getparam.c answers 1 for that, 2 only with a reset
		 * per engine, which R5 does not have. */
		case I915_PARAM_HAS_GPU_RESET:
			value = 1;
			break;
		/* Not in R5 (plan, GETPARAM row): no user pointers, no
		 * scheduler priorities, no fence registers, no pooled EUs, no
		 * frequency hint. */
		case I915_PARAM_HAS_USERPTR_PROBE:
		case I915_PARAM_HAS_SCHEDULER:
		case I915_PARAM_NUM_FENCES_AVAIL:
		case I915_PARAM_HAS_POOLED_EU:
		case I915_PARAM_MIN_EU_IN_POOL:
		case I915_PARAM_HAS_CONTEXT_FREQ_HINT:
		case I915_PARAM_HAS_SEMAPHORES:
		case I915_PARAM_HAS_SECURE_BATCHES:
		case I915_PARAM_HAS_PINNED_BATCHES:
		case I915_PARAM_HAS_RESOURCE_STREAMER:
		case I915_PARAM_CMD_PARSER_VERSION:
			value = 0;
			break;
		/* As Linux: 1 when it runs, 0 when it does not, and an error when
		 * nobody asked for it. A probe, so not printed on every start (step
		 * I3d). */
		case I915_PARAM_HUC_STATUS:
			if (intel.huc == R5_GPU_INTEL_HUC_OFF) {
				r5_drm_quiet();
				return r5_drm_fail(EOPNOTSUPP);
			}
			value = intel.huc == R5_GPU_INTEL_HUC_RUNS;
			break;
		case I915_PARAM_PXP_STATUS:
		case I915_PARAM_OA_TIMESTAMP_FREQUENCY:
		case I915_PARAM_MMAP_GTT_COHERENT:
			r5_drm_quiet();
			return r5_drm_fail(ENODEV);
		/* A kernel older than OA perf (Linux 5.x): no OA here. */
		case I915_PARAM_PERF_REVISION:
			r5_drm_quiet();
			return r5_drm_fail(EINVAL);
		default:
			return r5_drm_fail(EINVAL);
	}
	if (param->value == NULL)
		return r5_drm_fail(EFAULT);
	*param->value = value;
	return 0;
}


/* QUERY TOPOLOGY_INFO in Linux's layout: the slice mask, a subslice mask
 * per slice, an EU mask per subslice, each rounded up to bytes. */
static int32_t
r5_i915_query_topology(const r5_gpu_intel_info *intel, void *data, int32_t length)
{
	struct drm_i915_query_topology_info *topo = data;
	uint32_t sliceBytes = (intel->max_slices + 7u) / 8u;
	uint32_t ssStride = (intel->max_subslices + 7u) / 8u;
	uint32_t euStride = (intel->max_eus_per_subslice + 7u) / 8u;
	uint32_t ssOffset = sliceBytes;
	uint32_t euOffset = ssOffset + intel->max_slices * ssStride;
	uint32_t total = (uint32_t)sizeof(*topo) + euOffset
		+ intel->max_slices * intel->max_subslices * euStride;
	uint32_t s, ss, b;
	if (intel->max_slices == 0 || intel->max_subslices == 0
		|| intel->max_eus_per_subslice == 0)
		return R5_I915_ERR(ENODEV);
	if (length == 0)
		return (int32_t)total;
	if (length < (int32_t)total)
		return R5_I915_ERR(EINVAL);
	if (data == NULL)
		return R5_I915_ERR(EFAULT);
	memset(data, 0, total);
	topo->max_slices = (uint16_t)intel->max_slices;
	topo->max_subslices = (uint16_t)intel->max_subslices;
	topo->max_eus_per_subslice = (uint16_t)intel->max_eus_per_subslice;
	topo->subslice_offset = (uint16_t)ssOffset;
	topo->subslice_stride = (uint16_t)ssStride;
	topo->eu_offset = (uint16_t)euOffset;
	topo->eu_stride = (uint16_t)euStride;
	for (b = 0; b < sliceBytes; b++)
		topo->data[b] = (uint8_t)(intel->slice_mask >> (8u * b));
	for (s = 0; s < intel->max_slices; s++) {
		for (b = 0; b < ssStride; b++)
			topo->data[ssOffset + s * ssStride + b]
				= (uint8_t)(intel->subslice_mask[s] >> (8u * b));
		for (ss = 0; ss < intel->max_subslices; ss++) {
			for (b = 0; b < euStride; b++)
				topo->data[euOffset + (s * intel->max_subslices + ss) * euStride + b]
					= (uint8_t)(intel->eu_mask[s][ss] >> (8u * b));
		}
	}
	return (int32_t)total;
}


static int
r5_i915_zero(const void *data, size_t bytes)
{
	const uint8_t *p = data;
	size_t i;
	for (i = 0; i < bytes; i++) {
		if (p[i] != 0)
			return 0;
	}
	return 1;
}


static int32_t
r5_i915_query_engines(const r5_gpu_intel_info *intel, void *data, int32_t length)
{
	struct drm_i915_query_engine_info *list = data;
	uint32_t total = (uint32_t)sizeof(*list)
		+ intel->engine_count * (uint32_t)sizeof(list->engines[0]);
	uint32_t i;
	if (length == 0)
		return (int32_t)total;
	if (length < (int32_t)total)
		return R5_I915_ERR(EINVAL);
	if (data == NULL)
		return R5_I915_ERR(EFAULT);
	/* Linux wants the header the caller passes in to be zero. */
	if (!r5_i915_zero(list, sizeof(*list)))
		return R5_I915_ERR(EINVAL);
	memset(data, 0, total);
	list->num_engines = intel->engine_count;
	for (i = 0; i < intel->engine_count; i++) {
		list->engines[i].engine.engine_class = intel->engine[i].engine_class;
		list->engines[i].engine.engine_instance = intel->engine[i].engine_instance;
		list->engines[i].flags = I915_ENGINE_INFO_HAS_LOGICAL_INSTANCE;
		list->engines[i].logical_instance = intel->engine[i].engine_instance;
	}
	return (int32_t)total;
}


/* One system region: the GTT memory the kernel gives buffers. */
static int32_t
r5_i915_query_regions(int fd, void *data, int32_t length)
{
	struct drm_i915_query_memory_regions *list = data;
	uint32_t total = (uint32_t)sizeof(*list) + (uint32_t)sizeof(list->regions[0]);
	r5_gpu_info info;
	uint64_t left;
	if (length == 0)
		return (int32_t)total;
	if (length < (int32_t)total)
		return R5_I915_ERR(EINVAL);
	if (data == NULL)
		return R5_I915_ERR(EFAULT);
	if (!r5_i915_zero(list, sizeof(*list)))
		return R5_I915_ERR(EINVAL);
	if (r5_i915_info_now(fd, &info) != 0)
		return R5_I915_ERR(errno);
	left = info.gtt_usage < info.gtt_bytes ? info.gtt_bytes - info.gtt_usage : 0;
	memset(data, 0, total);
	list->num_regions = 1;
	list->regions[0].region.memory_class = I915_MEMORY_CLASS_SYSTEM;
	list->regions[0].region.memory_instance = 0;
	list->regions[0].probed_size = info.gtt_bytes;
	list->regions[0].unallocated_size = left;
	list->regions[0].probed_cpu_visible_size = info.gtt_bytes;
	list->regions[0].unallocated_cpu_visible_size = left;
	return (int32_t)total;
}


/* QUERY: each item answers in its own length, the call itself succeeds. */
static int
r5_i915_query(int fd, struct drm_i915_query *query)
{
	struct drm_i915_query_item *items
		= (struct drm_i915_query_item *)(uintptr_t)query->items_ptr;
	r5_i915_file *file;
	r5_gpu_intel_info intel;
	uint32_t i;
	if (query->flags != 0)
		return r5_drm_fail(EINVAL);
	if (query->num_items != 0 && items == NULL)
		return r5_drm_fail(EFAULT);
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	if (file == NULL) {
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(ENOMEM);
	}
	if (r5_i915_info(fd, file) != 0) {
		pthread_mutex_unlock(&sI915Lock);
		return -1;
	}
	intel = file->intel;
	pthread_mutex_unlock(&sI915Lock);
	for (i = 0; i < query->num_items; i++) {
		struct drm_i915_query_item *item = &items[i];
		void *data = (void *)(uintptr_t)item->data_ptr;
		int32_t answer;
		if (item->length < 0) {
			item->length = R5_I915_ERR(EINVAL);
			continue;
		}
		switch (item->query_id) {
			case DRM_I915_QUERY_TOPOLOGY_INFO:
				answer = item->flags != 0 ? R5_I915_ERR(EINVAL)
					: r5_i915_query_topology(&intel, data, item->length);
				break;
			case DRM_I915_QUERY_ENGINE_INFO:
				answer = item->flags != 0 ? R5_I915_ERR(EINVAL)
					: r5_i915_query_engines(&intel, data, item->length);
				break;
			case DRM_I915_QUERY_MEMORY_REGIONS:
				answer = item->flags != 0 ? R5_I915_ERR(EINVAL)
					: r5_i915_query_regions(fd, data, item->length);
				break;
			/* Gen 12.5 and GuC only; Linux answers -ENODEV here. */
			case DRM_I915_QUERY_HWCONFIG_BLOB:
			case DRM_I915_QUERY_GEOMETRY_SUBSLICES:
			case DRM_I915_QUERY_GUC_SUBMISSION_VERSION:
			case DRM_I915_QUERY_PERF_CONFIG:
				answer = R5_I915_ERR(ENODEV);
				break;
			default:
				answer = R5_I915_ERR(EINVAL);
				break;
		}
		item->length = answer;
	}
	return 0;
}


/* ENGINES (I915_CONTEXT_PARAM_ENGINES) into ctx. Every engine must be in
 * the Intel block; class and instance both INVALID is an empty place. */
static int
r5_i915_set_engines(const r5_gpu_intel_info *intel, r5_i915_ctx *ctx,
	const struct drm_i915_gem_context_param *param)
{
	const struct i915_context_param_engines *engines
		= (const struct i915_context_param_engines *)(uintptr_t)param->value;
	uint32_t count;
	uint32_t i;
	if (param->size == 0) {
		ctx->has_engines = 0;
		ctx->engine_count = 0;
		return 0;
	}
	if (param->size < sizeof(*engines)
		|| (param->size - sizeof(*engines)) % sizeof(engines->engines[0]) != 0)
		return r5_drm_fail(EINVAL);
	count = (uint32_t)((param->size - sizeof(*engines)) / sizeof(engines->engines[0]));
	if (count > R5_I915_ENGINE_SLOTS)
		return r5_drm_fail(EINVAL);
	if (engines == NULL)
		return r5_drm_fail(EFAULT);
	/* Load balancing, bonding and parallel submit need more than one
	 * engine of a class. */
	if (engines->extensions != 0)
		return r5_drm_fail(EINVAL);
	for (i = 0; i < count; i++) {
		uint16_t engineClass = engines->engines[i].engine_class;
		uint16_t instance = engines->engines[i].engine_instance;
		if (engineClass == (uint16_t)I915_ENGINE_CLASS_INVALID
			&& instance == (uint16_t)I915_ENGINE_CLASS_INVALID_NONE)
			continue;
		if (!r5_i915_has_engine(intel, engineClass, instance, NULL))
			return r5_drm_fail(EINVAL);
	}
	for (i = 0; i < count; i++) {
		ctx->engine_class[i] = engines->engines[i].engine_class;
		ctx->engine_instance[i] = engines->engines[i].engine_instance;
	}
	ctx->engine_count = count;
	ctx->has_engines = 1;
	return 0;
}


static int
r5_i915_priority_ok(int64_t priority)
{
	if (priority > I915_CONTEXT_MAX_USER_PRIORITY
		|| priority < I915_CONTEXT_MIN_USER_PRIORITY)
		return r5_drm_fail(EINVAL);
	/* Linux wants CAP_SYS_NICE above the default; R5 has no scheduler
	 * priorities, so a higher one is refused as for a plain user. ANV
	 * probes it at every start. */
	if (priority > I915_CONTEXT_DEFAULT_PRIORITY) {
		r5_drm_quiet();
		return r5_drm_fail(EPERM);
	}
	return 0;
}


/* One SETPARAM, at create (creating != 0) or later. Locked. */
static int
r5_i915_ctx_setparam(r5_i915_file *file, r5_i915_ctx *ctx,
	const struct drm_i915_gem_context_param *param, int creating)
{
	switch (param->param) {
		case I915_CONTEXT_PARAM_PRIORITY:
			if (param->size != 0)
				return r5_drm_fail(EINVAL);
			if (r5_i915_priority_ok((int64_t)param->value) != 0)
				return -1;
			ctx->priority = (int32_t)(int64_t)param->value;
			return 0;
		case I915_CONTEXT_PARAM_RECOVERABLE:
			if (param->size != 0)
				return r5_drm_fail(EINVAL);
			ctx->recoverable = param->value != 0;
			return 0;
		case I915_CONTEXT_PARAM_BANNABLE:
			if (param->size != 0)
				return r5_drm_fail(EINVAL);
			/* Linux: only CAP_SYS_ADMIN may turn banning off. */
			return param->value != 0 ? 0 : r5_drm_fail(EPERM);
		case I915_CONTEXT_PARAM_NO_ERROR_CAPTURE:
		case I915_CONTEXT_PARAM_PERSISTENCE:
			if (param->size != 0)
				return r5_drm_fail(EINVAL);
			return 0;
		case I915_CONTEXT_PARAM_VM:
			if (!creating || param->size != 0)
				return r5_drm_fail(EINVAL);
			if (param->value != R5_I915_VM_ID || !file->vm_live)
				return r5_drm_fail(ENOENT);
			return 0;
		case I915_CONTEXT_PARAM_ENGINES:
			if (!creating)
				return r5_drm_fail(EINVAL);
			return r5_i915_set_engines(&file->intel, ctx, param);
		case I915_CONTEXT_PARAM_PROTECTED_CONTENT:
			if (!creating)
				return r5_drm_fail(EINVAL);
			/* No PXP (Linux: -ENODEV without it). */
			return param->value != 0 ? r5_drm_fail(ENODEV) : 0;
		case I915_CONTEXT_PARAM_SSEU:
		case I915_CONTEXT_PARAM_RINGSIZE:
			return r5_drm_fail(ENODEV);
		case I915_CONTEXT_PARAM_LOW_LATENCY:
		default:
			return r5_drm_fail(EINVAL);
	}
}


/* CONTEXT_CREATE (size 8) and CONTEXT_CREATE_EXT (size 16). Each i915
 * context holds the kernel's context 1 until it is destroyed. */
static int
r5_i915_ctx_create(int fd, struct drm_i915_gem_context_create_ext *create,
	size_t size)
{
	r5_i915_file *file;
	r5_i915_ctx made;
	r5_gpu_ctx call;
	uint32_t id;
	uint32_t flags = 0;
	uint64_t next = 0;
	int walked = 0;
	if (size >= sizeof(*create)) {
		flags = create->flags;
		next = create->extensions;
	}
	if ((flags & I915_CONTEXT_CREATE_FLAGS_UNKNOWN) != 0)
		return r5_drm_fail(EINVAL);
	if ((flags & I915_CONTEXT_CREATE_FLAGS_USE_EXTENSIONS) == 0)
		next = 0;

	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	if (file == NULL) {
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(ENOMEM);
	}
	r5_i915_file_check(fd, file);
	if (r5_i915_info(fd, file) != 0) {
		pthread_mutex_unlock(&sI915Lock);
		return -1;
	}
	memset(&made, 0, sizeof(made));
	made.live = 1;
	made.recoverable = 1;
	while (next != 0) {
		const struct drm_i915_gem_context_create_ext_setparam *ext
			= (const struct drm_i915_gem_context_create_ext_setparam *)(uintptr_t)next;
		if (++walked > R5_I915_EXTENSIONS) {
			pthread_mutex_unlock(&sI915Lock);
			return r5_drm_fail(E2BIG);
		}
		if (ext->base.flags != 0 || !r5_i915_zero(ext->base.rsvd, sizeof(ext->base.rsvd))) {
			pthread_mutex_unlock(&sI915Lock);
			return r5_drm_fail(EINVAL);
		}
		/* CLONE is gone from Linux; no other extension exists. */
		if (ext->base.name != I915_CONTEXT_CREATE_EXT_SETPARAM
			|| ext->param.ctx_id != 0) {
			pthread_mutex_unlock(&sI915Lock);
			return r5_drm_fail(EINVAL);
		}
		if (r5_i915_ctx_setparam(file, &made, &ext->param, 1) != 0) {
			int err = errno;
			pthread_mutex_unlock(&sI915Lock);
			return r5_drm_fail(err);
		}
		next = ext->base.next_extension;
	}
	for (id = 1; id <= R5_I915_CONTEXTS; id++) {
		if (!file->ctx[id].live)
			break;
	}
	if (id > R5_I915_CONTEXTS) {
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(ENOSPC);
	}
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	if (r5_drm_call(fd, R5_GPU_CTX_CREATE, &call, sizeof(call)) != 0) {
		int err = errno;
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(err);
	}
	made.kernel = 1;
	file->ctx[id] = made;
	pthread_mutex_unlock(&sI915Lock);
	create->ctx_id = id;
	return 0;
}


static int
r5_i915_ctx_destroy(int fd, struct drm_i915_gem_context_destroy *destroy)
{
	r5_i915_file *file;
	r5_i915_ctx *ctx;
	r5_gpu_ctx call;
	if (destroy->pad != 0)
		return r5_drm_fail(EINVAL);
	if (destroy->ctx_id == 0)
		return r5_drm_fail(ENOENT);
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	ctx = file != NULL ? r5_i915_ctx_of(file, destroy->ctx_id) : NULL;
	if (ctx == NULL) {
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(ENOENT);
	}
	if (ctx->kernel) {
		memset(&call, 0, sizeof(call));
		call.size = (uint32_t)sizeof(call);
		call.version = 1;
		call.context = 1;
		if (r5_drm_call(fd, R5_GPU_CTX_DESTROY, &call, sizeof(call)) != 0) {
			int err = errno;
			pthread_mutex_unlock(&sI915Lock);
			return r5_drm_fail(err);
		}
	}
	memset(ctx, 0, sizeof(*ctx));
	pthread_mutex_unlock(&sI915Lock);
	return 0;
}


static int
r5_i915_ctx_param(int fd, struct drm_i915_gem_context_param *param, int set)
{
	r5_i915_file *file;
	r5_i915_ctx *ctx;
	int ret = 0;
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	if (file == NULL) {
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(ENOMEM);
	}
	if (r5_i915_info(fd, file) != 0) {
		pthread_mutex_unlock(&sI915Lock);
		return -1;
	}
	ctx = r5_i915_ctx_of(file, param->ctx_id);
	if (ctx == NULL) {
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(ENOENT);
	}
	if (set) {
		if (r5_i915_ctx_setparam(file, ctx, param, 0) != 0)
			ret = errno;
		pthread_mutex_unlock(&sI915Lock);
		return ret != 0 ? r5_drm_fail(ret) : 0;
	}
	switch (param->param) {
		case I915_CONTEXT_PARAM_GTT_SIZE:
			param->size = 0;
			param->value = file->intel.ppgtt_bytes;
			break;
		case I915_CONTEXT_PARAM_VM:
			param->size = 0;
			param->value = R5_I915_VM_ID;
			break;
		case I915_CONTEXT_PARAM_PRIORITY:
			param->size = 0;
			param->value = (uint64_t)(int64_t)ctx->priority;
			break;
		case I915_CONTEXT_PARAM_RECOVERABLE:
			param->size = 0;
			param->value = ctx->recoverable;
			break;
		case I915_CONTEXT_PARAM_BANNABLE:
		case I915_CONTEXT_PARAM_PERSISTENCE:
			param->size = 0;
			param->value = 1;
			break;
		case I915_CONTEXT_PARAM_NO_ERROR_CAPTURE:
		case I915_CONTEXT_PARAM_PROTECTED_CONTENT:
			param->size = 0;
			param->value = 0;
			break;
		case I915_CONTEXT_PARAM_SSEU: {
			struct drm_i915_gem_context_param_sseu *sseu
				= (struct drm_i915_gem_context_param_sseu *)(uintptr_t)param->value;
			if (param->size == 0) {
				param->size = sizeof(*sseu);
				break;
			}
			if (param->size < sizeof(*sseu) || sseu == NULL) {
				ret = EINVAL;
				break;
			}
			if (sseu->flags != 0 || sseu->rsvd != 0
				|| sseu->engine.engine_class != I915_ENGINE_CLASS_RENDER
				|| !r5_i915_has_engine(&file->intel, sseu->engine.engine_class,
					sseu->engine.engine_instance, NULL)) {
				ret = EINVAL;
				break;
			}
			sseu->slice_mask = file->intel.slice_mask;
			sseu->subslice_mask = file->intel.subslice_mask[0];
			sseu->min_eus_per_subslice = (uint16_t)file->intel.max_eus_per_subslice;
			sseu->max_eus_per_subslice = (uint16_t)file->intel.max_eus_per_subslice;
			param->size = sizeof(*sseu);
			break;
		}
		case I915_CONTEXT_PARAM_ENGINES: {
			struct i915_context_param_engines *engines
				= (struct i915_context_param_engines *)(uintptr_t)param->value;
			uint32_t needed;
			uint32_t i;
			if (!ctx->has_engines) {
				param->size = 0;
				break;
			}
			needed = (uint32_t)(sizeof(*engines)
				+ ctx->engine_count * sizeof(engines->engines[0]));
			if (param->size == 0) {
				param->size = needed;
				break;
			}
			if (param->size < needed || engines == NULL) {
				ret = EINVAL;
				break;
			}
			engines->extensions = 0;
			for (i = 0; i < ctx->engine_count; i++) {
				engines->engines[i].engine_class = ctx->engine_class[i];
				engines->engines[i].engine_instance = ctx->engine_instance[i];
			}
			param->size = needed;
			break;
		}
		case I915_CONTEXT_PARAM_RINGSIZE:
			ret = ENODEV;
			break;
		default:
			ret = EINVAL;
			break;
	}
	pthread_mutex_unlock(&sI915Lock);
	return ret != 0 ? r5_drm_fail(ret) : 0;
}


/* The file's one address space. ANV makes one VM per device fd. */
static int
r5_i915_vm(int fd, struct drm_i915_gem_vm_control *vm, int create)
{
	r5_i915_file *file;
	int ret = 0;
	if (vm->extensions != 0 || vm->flags != 0)
		return r5_drm_fail(EINVAL);
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	if (file == NULL) {
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(ENOMEM);
	}
	if (create) {
		/* vm_id is only an answer; Linux does not look at what came in. */
		r5_i915_file_check(fd, file);
		if (file->vm_live)
			ret = EBUSY;
		else {
			file->vm_live = 1;
			vm->vm_id = R5_I915_VM_ID;
		}
	} else {
		if (vm->vm_id != R5_I915_VM_ID || !file->vm_live)
			ret = ENOENT;
		else
			file->vm_live = 0;
	}
	pthread_mutex_unlock(&sI915Lock);
	return ret != 0 ? r5_drm_fail(ret) : 0;
}


static int
r5_i915_bo_create(int fd, __u64 *size, __u32 *handle)
{
	r5_i915_file *file;
	r5_gpu_bo bo;
	uint64_t bytes = *size;
	if (bytes == 0 || bytes > (1ull << R5_I915_VA_BITS))
		return r5_drm_fail(EINVAL);
	bytes = (bytes + R5_I915_PAGE - 1) & ~(R5_I915_PAGE - 1);
	memset(&bo, 0, sizeof(bo));
	bo.size = (uint32_t)sizeof(bo);
	bo.version = 1;
	bo.domain = R5_GPU_DOMAIN_GTT;
	bo.bytes = bytes;
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	if (file == NULL) {
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(ENOMEM);
	}
	if (r5_drm_call(fd, R5_GPU_BO_CREATE, &bo, sizeof(bo)) != 0) {
		int err = errno;
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(err);
	}
	if (r5_i915_bo_add(file, bo.handle, bytes) == NULL) {
		r5_gpu_bo gone = bo;
		pthread_mutex_unlock(&sI915Lock);
		r5_drm_call(fd, R5_GPU_BO_FREE, &gone, sizeof(gone));
		return r5_drm_fail(ENOMEM);
	}
	pthread_mutex_unlock(&sI915Lock);
	*size = bytes;
	*handle = bo.handle;
	return 0;
}


/* GEM_CREATE_EXT: only system memory exists (an integrated GPU). */
static int
r5_i915_gem_create_ext(int fd, struct drm_i915_gem_create_ext *create)
{
	uint64_t next = create->extensions;
	int walked = 0;
	int regions = 0;
	if ((create->flags & ~(uint32_t)I915_GEM_CREATE_EXT_FLAG_NEEDS_CPU_ACCESS) != 0)
		return r5_drm_fail(EINVAL);
	while (next != 0) {
		const struct i915_user_extension *base
			= (const struct i915_user_extension *)(uintptr_t)next;
		if (++walked > R5_I915_EXTENSIONS)
			return r5_drm_fail(E2BIG);
		if (base->flags != 0 || !r5_i915_zero(base->rsvd, sizeof(base->rsvd)))
			return r5_drm_fail(EINVAL);
		if (base->name == I915_GEM_CREATE_EXT_MEMORY_REGIONS) {
			const struct drm_i915_gem_create_ext_memory_regions *ext
				= (const void *)base;
			const struct drm_i915_gem_memory_class_instance *list
				= (const void *)(uintptr_t)ext->regions;
			uint32_t i;
			if (regions++ != 0 || ext->pad != 0 || ext->num_regions == 0)
				return r5_drm_fail(EINVAL);
			if (list == NULL)
				return r5_drm_fail(EFAULT);
			/* Linux set_placements(): an unknown region or the same
			 * one twice is EINVAL; system memory is the only one. */
			for (i = 0; i < ext->num_regions; i++) {
				if (list[i].memory_class != I915_MEMORY_CLASS_SYSTEM
					|| list[i].memory_instance != 0 || i != 0)
					return r5_drm_fail(EINVAL);
			}
		} else if (base->name == I915_GEM_CREATE_EXT_PROTECTED_CONTENT
			|| base->name == I915_GEM_CREATE_EXT_SET_PAT) {
			/* No PXP; PAT indices are Meteor Lake and later. */
			return r5_drm_fail(ENODEV);
		} else
			return r5_drm_fail(EINVAL);
		next = base->next_extension;
	}
	/* Linux: CPU access is a placement hint for local memory only. */
	if ((create->flags & I915_GEM_CREATE_EXT_FLAG_NEEDS_CPU_ACCESS) != 0)
		return r5_drm_fail(EINVAL);
	return r5_i915_bo_create(fd, &create->size, &create->handle);
}


/* Locked: the buffer's place in the address space, or -1. */
static int
r5_i915_handle_check(int fd, uint32_t handle, uint64_t *bytes)
{
	r5_i915_file *file;
	r5_i915_bo *bo;
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	bo = file != NULL ? r5_i915_bo_of(file, handle) : NULL;
	if (bo != NULL && bytes != NULL)
		*bytes = bo->bytes;
	pthread_mutex_unlock(&sI915Lock);
	return bo != NULL ? 0 : r5_drm_fail(ENOENT);
}


/* MMAP_OFFSET: the offset is only a token. The R5 Mesa patch (step I3b)
 * maps with r5_bo_cpu_map(fd, handle) and never passes it to mmap(). */
static int
r5_i915_mmap_offset(int fd, struct drm_i915_gem_mmap_offset *map)
{
	if (map->pad != 0 || map->extensions != 0)
		return r5_drm_fail(EINVAL);
	if (r5_i915_handle_check(fd, map->handle, NULL) != 0)
		return -1;
	/* The buffer stays cached (LLC); WC is answered with the same
	 * coherent map. GTT and UC go through an aperture R5 does not map. */
	if (map->flags != I915_MMAP_OFFSET_WB && map->flags != I915_MMAP_OFFSET_WC)
		return r5_drm_fail(ENODEV);
	map->offset = (uint64_t)map->handle << 12;
	return 0;
}


static int
r5_i915_gem_mmap(int fd, struct drm_i915_gem_mmap *map)
{
	uint64_t bytes = 0;
	void *cpu = NULL;
	int ret;
	/* Linux i915_gem_mmap_ioctl() does not look at pad. */
	if ((map->flags & ~(uint64_t)I915_MMAP_WC) != 0)
		return r5_drm_fail(EINVAL);
	if (r5_i915_handle_check(fd, map->handle, &bytes) != 0)
		return -1;
	if (map->size == 0 || map->offset > bytes || map->size > bytes - map->offset)
		return r5_drm_fail(EINVAL);
	ret = r5_bo_cpu_map(fd, map->handle, &cpu, NULL);
	if (ret != 0)
		return r5_drm_fail(EINVAL < 0 ? ret : -ret);
	map->addr_ptr = (uint64_t)(uintptr_t)((uint8_t *)cpu + map->offset);
	return 0;
}


/* GEM_CLOSE: out of the address space first, then the common part frees
 * the buffer (BO_FREE) and its shares.
 * Boot i7c (X1, 14 Dec 2026): all of it under sI915Lock. The kernel hands
 * the lowest free handle out again at once; with the lock let go between
 * BO_FREE and the clear of the entry, a BO_CREATE or import on another
 * thread got the same number, and this close then wiped that new entry.
 * ANV's next EXECBUFFER2 naming it failed with ENOENT, and app_server's
 * GPU drawing restarted. BO_FREE does not wait (a busy buffer is parked
 * in the kernel), and the lock order sI915Lock, then sShareLock, is the
 * one the import already uses. */
static int
r5_i915_gem_close(int fd, struct drm_gem_close *close)
{
	r5_i915_file *file;
	r5_i915_bo *bo;
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	bo = file != NULL ? r5_i915_bo_of(file, close->handle) : NULL;
	if (bo != NULL && bo->bound) {
		r5_gpu_va va;
		memset(&va, 0, sizeof(va));
		va.size = (uint32_t)sizeof(va);
		va.version = 1;
		va.context = 1;
		va.handle = close->handle;
		va.gpu_va = bo->va;
		va.map_bytes = bo->bytes;
		if (r5_drm_call(fd, R5_GPU_VA_UNMAP, &va, sizeof(va)) != 0) {
			int err = errno;
			pthread_mutex_unlock(&sI915Lock);
			fprintf(stderr, "r5 libdrm: GEM_CLOSE handle %u: unmap at %#llx"
				" refused, errno %d\n", close->handle,
				(unsigned long long)bo->va, err);
			return r5_drm_fail(err);
		}
		bo->bound = 0;
	}
	if (r5_drm_ioctl_common(fd, DRM_IOCTL_GEM_CLOSE, close, sizeof(*close)) != 0) {
		int err = errno;
		pthread_mutex_unlock(&sI915Lock);
		/* Which handle, and whether this file still knew it. */
		fprintf(stderr, "r5 libdrm: GEM_CLOSE handle %u refused (%s), errno %d\n",
			close->handle, bo != NULL ? "known here" : "unknown here", err);
		return r5_drm_fail(err);
	}
	if (file != NULL && close->handle < file->bo_count)
		memset(&file->bo[close->handle], 0, sizeof(file->bo[0]));
	pthread_mutex_unlock(&sI915Lock);
	return 0;
}


static int
r5_i915_prime_import(int fd, struct drm_prime_handle *prime)
{
	r5_i915_file *file;
	uint64_t bytes = 0;
	/* Review of boot i7d: all of it under sI915Lock, as GEM_CLOSE (boot
	 * i7c): the kernel's new handle is in the file's table before another
	 * thread can use or close that number, and the give-back below cannot
	 * close a handle another import of the same buffer just recorded.
	 * The import does not wait; the order sI915Lock, then sShareLock, is
	 * GEM_CLOSE's. */
	pthread_mutex_lock(&sI915Lock);
	if (r5_drm_ioctl_common(fd, DRM_IOCTL_PRIME_FD_TO_HANDLE, prime,
			sizeof(*prime)) != 0) {
		int err = errno;
		pthread_mutex_unlock(&sI915Lock);
		errno = err;
		return -1;
	}
	file = r5_i915_file_of(fd);
	/* A handle the front end already knows stays as it is. */
	if (file != NULL && r5_i915_bo_of(file, prime->handle) == NULL
		&& (r5_drm_import_handle_bytes(fd, prime->handle, &bytes) != 0
			|| r5_i915_bo_add(file, prime->handle, bytes) == NULL))
		file = NULL;
	if (file != NULL)
		file->bo[prime->handle].shared = 1;
	if (file == NULL) {
		/* Not kept: give the kernel's handle back, as a failed
		 * PRIME_FD_TO_HANDLE leaves none on Linux. */
		struct drm_gem_close close = { .handle = prime->handle };
		r5_drm_ioctl_common(fd, DRM_IOCTL_GEM_CLOSE, &close, sizeof(close));
		pthread_mutex_unlock(&sI915Lock);
		return r5_drm_fail(ENOMEM);
	}
	pthread_mutex_unlock(&sI915Lock);
	return 0;
}


/* PRIME_HANDLE_TO_FD: the common part exports it. shared is set before the
 * kernel's export, so a batch submitted from then on names the buffer, and
 * the kernel covers the batches before it (r5_gpu_bo_fence). */
static void
r5_i915_note_export(int fd, uint32_t handle)
{
	r5_i915_file *file;
	r5_i915_bo *bo;
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	bo = file != NULL ? r5_i915_bo_of(file, handle) : NULL;
	if (bo != NULL)
		bo->shared = 1;
	pthread_mutex_unlock(&sI915Lock);
}


/* Linux's gen8_canonical_addr: bit 47 repeated above it. */
static uint64_t
r5_i915_canonical(uint64_t address)
{
	return (uint64_t)((int64_t)(address << (64 - R5_I915_VA_BITS))
		>> (64 - R5_I915_VA_BITS));
}


/* Put bo at va (48-bit) in the file's address space. Locked. */
static int
r5_i915_bind(int fd, r5_i915_bo *bo, uint32_t handle, uint64_t va)
{
	r5_gpu_va call;
	if (bo->bound && bo->va == va)
		return 0;
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	call.context = 1;
	call.handle = handle;
	if (bo->bound) {
		call.gpu_va = bo->va;
		call.map_bytes = bo->bytes;
		if (r5_drm_call(fd, R5_GPU_VA_UNMAP, &call, sizeof(call)) != 0)
			return -1;
		bo->bound = 0;
	}
	call.gpu_va = va;
	call.bo_offset = 0;
	call.map_bytes = bo->bytes;
	call.flags = R5_GPU_VA_READ | R5_GPU_VA_WRITE | R5_GPU_VA_EXEC;
	if (r5_drm_call(fd, R5_GPU_VA_MAP, &call, sizeof(call)) != 0)
		return -1;
	bo->bound = 1;
	bo->va = va;
	return 0;
}


/* The fences of one EXECBUFFER2: I915_EXEC_FENCE_ARRAY or the
 * TIMELINE_FENCES extension. A value of 0 is a binary syncobj. */
static int
r5_i915_exec_fences(const struct drm_i915_gem_exec_fence *fences,
	const uint64_t *values, uint64_t count, r5_gpu_cs_sync *waits,
	uint32_t *waitCount, r5_gpu_cs_sync *signals, uint32_t *signalCount)
{
	uint64_t i;
	if (count != 0 && fences == NULL)
		return r5_drm_fail(EFAULT);
	for (i = 0; i < count; i++) {
		uint32_t flags = fences[i].flags;
		uint64_t point = values != NULL ? values[i] : 0;
		r5_gpu_cs_sync *slot;
		if ((flags & __I915_EXEC_FENCE_UNKNOWN_FLAGS) != 0 || fences[i].handle == 0)
			return r5_drm_fail(EINVAL);
		if ((flags & I915_EXEC_FENCE_WAIT) != 0) {
			if (*waitCount >= R5_I915_MAX_SYNC)
				return r5_drm_fail(EINVAL);
			slot = &waits[(*waitCount)++];
			slot->handle = fences[i].handle;
			slot->flags = point == 0 ? R5_GPU_CS_SYNC_BINARY : 0;
			slot->point = point;
		}
		if ((flags & I915_EXEC_FENCE_SIGNAL) != 0) {
			if (*signalCount >= R5_I915_MAX_SYNC)
				return r5_drm_fail(EINVAL);
			slot = &signals[(*signalCount)++];
			slot->handle = fences[i].handle;
			slot->flags = point == 0 ? R5_GPU_CS_SYNC_BINARY : 0;
			slot->point = point;
		}
	}
	return 0;
}


/* Which CS_SUBMIT ring the flags pick, for ctx. Locked. */
static int
r5_i915_exec_ring(const r5_gpu_intel_info *intel, const r5_i915_ctx *ctx,
	uint64_t flags, uint32_t *ring)
{
	uint32_t index = (uint32_t)(flags & I915_EXEC_RING_MASK);
	uint16_t engineClass;
	uint16_t instance = 0;
	if (ctx->has_engines) {
		if (index >= ctx->engine_count)
			return r5_drm_fail(EINVAL);
		engineClass = ctx->engine_class[index];
		instance = ctx->engine_instance[index];
	} else {
		switch (index) {
			case I915_EXEC_DEFAULT:
			case I915_EXEC_RENDER:
				engineClass = I915_ENGINE_CLASS_RENDER;
				break;
			case I915_EXEC_BSD:
				engineClass = I915_ENGINE_CLASS_VIDEO;
				if ((flags & I915_EXEC_BSD_MASK) == I915_EXEC_BSD_RING2)
					instance = 1;
				break;
			case I915_EXEC_BLT:
				engineClass = I915_ENGINE_CLASS_COPY;
				break;
			case I915_EXEC_VEBOX:
				engineClass = I915_ENGINE_CLASS_VIDEO_ENHANCE;
				break;
			default:
				return r5_drm_fail(EINVAL);
		}
	}
	if (!r5_i915_has_engine(intel, engineClass, instance, ring))
		return r5_drm_fail(EINVAL);
	return 0;
}


#define R5_I915_EXEC_REFUSED (I915_EXEC_GEN7_SOL_RESET | I915_EXEC_RESOURCE_STREAMER \
	| I915_EXEC_CONSTANTS_MASK)
#define R5_I915_IN_FENCES (I915_EXEC_FENCE_IN | I915_EXEC_FENCE_SUBMIT)
#define R5_I915_OBJECT_REFUSED (EXEC_OBJECT_NEEDS_FENCE | EXEC_OBJECT_NEEDS_GTT \
	| EXEC_OBJECT_PAD_TO_SIZE | __EXEC_OBJECT_UNKNOWN_FLAGS)


/* The shared buffers of a batch that was just submitted (#5586). Locked:
 * the call does not wait. The batch is on its way, so a refusal can only be
 * said, not returned. */
static void
r5_i915_name_shared(int fd, r5_gpu_bo_fence *use)
{
	static int sSaid;
	if (use->count == 0)
		return;
	if (r5_drm_call(fd, R5_GPU_BO_FENCE, use, sizeof(*use)) != 0
		&& errno != ECANCELED && !sSaid) {
		sSaid = 1;
		fprintf(stderr, "r5 libdrm: BO_FENCE refused, errno %d; another"
			" program may see a shared buffer as idle\n", errno);
	}
	use->count = 0;
}


/* EXECBUFFER2: every object pinned by ANV at its own address (softpin),
 * no relocations; the batch is the last object unless BATCH_FIRST. */
static int
r5_i915_execbuffer2(int fd, struct drm_i915_gem_execbuffer2 *exec)
{
	struct drm_i915_gem_exec_object2 *objects
		= (struct drm_i915_gem_exec_object2 *)(uintptr_t)exec->buffers_ptr;
	r5_gpu_cs_sync waits[R5_I915_MAX_SYNC];
	r5_gpu_cs_sync signals[R5_I915_MAX_SYNC];
	uint32_t waitCount = 0;
	uint32_t signalCount = 0;
	uint32_t ctxId = (uint32_t)(exec->rsvd1 & I915_EXEC_CONTEXT_ID_MASK);
	int32_t outFence = -1;
	r5_i915_file *file;
	r5_i915_ctx *ctx;
	r5_gpu_ib ib;
	r5_gpu_cs call;
	r5_gpu_bo_fence use;
	uint32_t ring = 0;
	uint32_t batch;
	uint32_t serial;
	uint32_t i;
	uint64_t batchBytes = 0;
	uint64_t batchVa = 0;
	uint64_t length;
	int err;

	if ((exec->flags & __I915_EXEC_UNKNOWN_FLAGS) != 0
		|| (exec->flags & R5_I915_EXEC_REFUSED) != 0)
		return r5_drm_fail(EINVAL);
	if ((exec->flags & I915_EXEC_SECURE) != 0)
		return r5_drm_fail(EPERM);
	if (exec->buffer_count == 0)
		return r5_drm_fail(EINVAL);
	if (objects == NULL)
		return r5_drm_fail(EFAULT);
	/* As Linux's i915_gem_check_execbuffer; rsvd2 carries the sync file
	 * fences (step I3d), checked after the fence array as Linux does. */
	if (exec->DR1 != 0 || (exec->DR4 != 0 && exec->DR4 != 0xffffffffu))
		return r5_drm_fail(EINVAL);
	if (((exec->batch_start_offset | exec->batch_len) & 7u) != 0)
		return r5_drm_fail(EINVAL);

	memset(waits, 0, sizeof(waits));
	memset(signals, 0, sizeof(signals));
	if ((exec->flags & I915_EXEC_USE_EXTENSIONS) != 0) {
		uint64_t next = exec->cliprects_ptr;
		int walked = 0;
		int timeline = 0;
		if (exec->num_cliprects != 0 || (exec->flags & I915_EXEC_FENCE_ARRAY) != 0)
			return r5_drm_fail(EINVAL);
		while (next != 0) {
			const struct drm_i915_gem_execbuffer_ext_timeline_fences *ext
				= (const void *)(uintptr_t)next;
			if (++walked > R5_I915_EXTENSIONS)
				return r5_drm_fail(E2BIG);
			if (ext->base.flags != 0
				|| !r5_i915_zero(ext->base.rsvd, sizeof(ext->base.rsvd))
				|| ext->base.name != DRM_I915_GEM_EXECBUFFER_EXT_TIMELINE_FENCES
				|| timeline++ != 0)
				return r5_drm_fail(EINVAL);
			if (ext->fence_count != 0 && ext->values_ptr == 0)
				return r5_drm_fail(EFAULT);
			if (r5_i915_exec_fences(
					(const void *)(uintptr_t)ext->handles_ptr,
					(const uint64_t *)(uintptr_t)ext->values_ptr,
					ext->fence_count, waits, &waitCount, signals,
					&signalCount) != 0)
				return -1;
			next = ext->base.next_extension;
		}
	} else if ((exec->flags & I915_EXEC_FENCE_ARRAY) != 0) {
		if (r5_i915_exec_fences((const void *)(uintptr_t)exec->cliprects_ptr,
				NULL, exec->num_cliprects, waits, &waitCount, signals,
				&signalCount) != 0)
			return -1;
	} else if (exec->num_cliprects != 0 || exec->cliprects_ptr != 0)
		return r5_drm_fail(EINVAL);

	/* Linux i915_gem_do_execbuffer(): IN and SUBMIT together are EINVAL,
	 * an in-fence that is no sync file too. */
	if ((exec->flags & R5_I915_IN_FENCES) == R5_I915_IN_FENCES)
		return r5_drm_fail(EINVAL);
	if ((exec->flags & R5_I915_IN_FENCES) != 0
		&& r5_drm_sync_file_check((int32_t)(uint32_t)exec->rsvd2) != 0)
		return -1;

	batch = (exec->flags & I915_EXEC_BATCH_FIRST) != 0 ? 0 : exec->buffer_count - 1;

	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	if (file == NULL) {
		err = ENOMEM;
		goto fail;
	}
	if (r5_i915_info(fd, file) != 0) {
		err = errno;
		goto fail;
	}
	ctx = r5_i915_ctx_of(file, ctxId);
	if (ctx == NULL) {
		/* Boot i7c: say which lookup failed */
		fprintf(stderr, "r5 libdrm: EXECBUFFER2 context %u unknown here\n",
			(unsigned)ctxId);
		err = ENOENT;
		goto fail;
	}
	if (r5_i915_exec_ring(&file->intel, ctx, exec->flags, &ring) != 0) {
		err = errno;
		goto fail;
	}
	/* The default context gets the kernel's context at its first batch
	 * and keeps it while the file is open. */
	if (!ctx->kernel) {
		r5_gpu_ctx made;
		memset(&made, 0, sizeof(made));
		made.size = (uint32_t)sizeof(made);
		made.version = 1;
		if (r5_drm_call(fd, R5_GPU_CTX_CREATE, &made, sizeof(made)) != 0) {
			err = errno;
			goto fail;
		}
		ctx->kernel = 1;
	}
	serial = ++file->exec_serial;
	if (serial == 0)
		serial = ++file->exec_serial;
	for (i = 0; i < exec->buffer_count; i++) {
		struct drm_i915_gem_exec_object2 *object = &objects[i];
		r5_i915_bo *bo = r5_i915_bo_of(file, object->handle);
		uint64_t va = object->offset & ((1ull << R5_I915_VA_BITS) - 1);
		if (bo == NULL) {
			/* Boot i7c: the handle that failed */
			fprintf(stderr, "r5 libdrm: EXECBUFFER2 handle %u (object %u of %u)"
				" unknown here\n", object->handle, (unsigned)i,
				(unsigned)exec->buffer_count);
			err = ENOENT;
			goto fail;
		}
		if (bo->exec_mark == serial
			|| object->relocation_count != 0
			|| (object->flags & R5_I915_OBJECT_REFUSED) != 0
			|| (object->flags & EXEC_OBJECT_PINNED) == 0
			|| object->offset != r5_i915_canonical(object->offset)
			|| (va & (R5_I915_PAGE - 1)) != 0
			|| va + bo->bytes > (1ull << R5_I915_VA_BITS)
			|| (object->alignment != 0
				&& ((object->alignment & (object->alignment - 1)) != 0
					|| (va & (object->alignment - 1)) != 0))) {
			err = EINVAL;
			goto fail;
		}
		/* Linux: an object without 48-bit addresses must end a page
		 * below 4 GiB. */
		if ((object->flags & EXEC_OBJECT_SUPPORTS_48B_ADDRESS) == 0
			&& ((va + bo->bytes + R5_I915_PAGE - 1) >> 32) != 0) {
			err = EINVAL;
			goto fail;
		}
		bo->exec_mark = serial;
		if (r5_i915_bind(fd, bo, object->handle, va) != 0) {
			err = errno;
			goto fail;
		}
		if (i == batch) {
			batchBytes = bo->bytes;
			batchVa = va;
		}
	}
	pthread_mutex_unlock(&sI915Lock);

	if (exec->batch_start_offset >= batchBytes)
		return r5_drm_fail(EINVAL);
	length = exec->batch_len != 0 ? exec->batch_len
		: batchBytes - exec->batch_start_offset;
	if (length > batchBytes - exec->batch_start_offset || length / 4u > 0xffffffffull)
		return r5_drm_fail(EINVAL);
	memset(&ib, 0, sizeof(ib));
	ib.gpu_va = batchVa + exec->batch_start_offset;
	ib.dwords = (uint32_t)(length / 4u);
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = R5_GPU_SEQUENCE_VERSION;
	call.context = 1;
	call.ring = ring;
	call.ib_count = 1;
	call.wait_count = waitCount;
	call.signal_count = signalCount;
	call.ibs = (uint64_t)(uintptr_t)&ib;
	call.waits = (uint64_t)(uintptr_t)waits;
	call.signals = (uint64_t)(uintptr_t)signals;
	/* FENCE_IN: the batch starts after the fence, which R5 waits for here,
	 * as the kernel waits for a syncobj before it writes the ring.
	 * FENCE_SUBMIT asks only that the fence's batch is in a ring: a sync
	 * file is made after its submit, so that is true already. The wait
	 * stops after R5_SYNC_FILE_WAIT_US (r5_translate.c); then the submit
	 * fails with ETIME. */
	if ((exec->flags & I915_EXEC_FENCE_IN) != 0
		&& r5_drm_sync_file_wait((int32_t)(uint32_t)exec->rsvd2) != 0)
		return -1;
	/* Review of boot i7d: the out fence's fd before the submit, as
	 * i915_gem_do_execbuffer() takes it with get_unused_fd_flags(); this
	 * made it after, so a full table failed a call whose batch ran. */
	if ((exec->flags & I915_EXEC_FENCE_OUT) != 0
		&& r5_drm_sync_file_reserve(fd, &outFence) != 0)
		return -1;
	if (r5_drm_call(fd, R5_GPU_CS_SUBMIT, &call, sizeof(call)) != 0) {
		if (outFence >= 0) {
			int err = errno;
			r5_drm_sync_file_drop(outFence);
			errno = err;
		}
		return -1;
	}
	r5_drm_note_submit(fd, call.sequence);

	/* For GEM_WAIT and GEM_BUSY. A handle closed meanwhile is skipped. */
	pthread_mutex_lock(&sI915Lock);
	memset(&use, 0, sizeof(use));
	use.size = (uint32_t)sizeof(use);
	use.version = 1;
	use.op = R5_GPU_BO_FENCE_SET;
	use.sequence = call.sequence;
	for (i = 0; i < exec->buffer_count; i++) {
		r5_i915_bo *bo = r5_i915_bo_of(file, objects[i].handle);
		if (bo == NULL)
			continue;
		if (bo->last_seq < call.sequence)
			bo->last_seq = call.sequence;
		if (bo->shared) {
			use.handles[use.count++] = objects[i].handle;
			if (use.count == R5_GPU_BO_FENCE_HANDLES)
				r5_i915_name_shared(fd, &use);
		}
	}
	r5_i915_name_shared(fd, &use);
	pthread_mutex_unlock(&sI915Lock);
	if (outFence >= 0) {
		r5_drm_sync_file_fill(outFence, fd, call.sequence);
		/* Linux keeps the in-fence in the low half. */
		exec->rsvd2 = (exec->rsvd2 & 0xffffffffull)
			| ((uint64_t)(uint32_t)outFence << 32);
	}
	return 0;

fail:
	pthread_mutex_unlock(&sI915Lock);
	return r5_drm_fail(err);
}


/* Until handle is idle: this file's last job on it, then, for a shared
 * buffer, the other files' jobs. ENOENT for an unknown handle, else as
 * r5_i915_wait_seq(). */
static int
r5_i915_wait_bo(int fd, uint32_t handle, uint64_t timeoutUs)
{
	uint64_t sequence = 0;
	uint64_t start = r5_i915_now_ns();
	uint64_t spent;
	uint32_t shared = 0;
	r5_i915_file *file;
	r5_i915_bo *bo;
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	bo = file != NULL ? r5_i915_bo_of(file, handle) : NULL;
	if (bo != NULL) {
		sequence = bo->last_seq;
		shared = bo->shared;
	}
	pthread_mutex_unlock(&sI915Lock);
	if (bo == NULL)
		return r5_drm_fail(ENOENT);
	if (r5_i915_wait_seq(fd, sequence, timeoutUs) != 0)
		return -1;
	if (!shared)
		return 0;
	spent = (r5_i915_now_ns() - start) / 1000u;
	return r5_i915_wait_shared(fd, handle,
		spent < timeoutUs ? timeoutUs - spent : 0);
}


/* GEM_WAIT: a negative timeout waits for ever; what is left is written
 * back, as Linux does. */
static int
r5_i915_gem_wait(int fd, struct drm_i915_gem_wait *wait)
{
	uint64_t timeoutUs;
	uint64_t start;
	int ret;
	if (wait->flags != 0)
		return r5_drm_fail(EINVAL);
	if (wait->timeout_ns < 0)
		timeoutUs = R5_I915_FOREVER_US;
	else {
		timeoutUs = ((uint64_t)wait->timeout_ns + 999u) / 1000u;
		if (timeoutUs > R5_I915_FOREVER_US)
			timeoutUs = R5_I915_FOREVER_US;
	}
	start = r5_i915_now_ns();
	ret = r5_i915_wait_bo(fd, wait->bo_handle, timeoutUs);
	if (wait->timeout_ns > 0 && (ret == 0 || errno != ENOENT)) {
		uint64_t spent = r5_i915_now_ns() - start;
		if (ret != 0 && errno == ETIME)
			wait->timeout_ns = 0;
		else if (spent < (uint64_t)wait->timeout_ns)
			wait->timeout_ns -= (int64_t)spent;
		else
			wait->timeout_ns = 0;
	}
	return ret;
}


static int
r5_i915_gem_busy(int fd, struct drm_i915_gem_busy *busy)
{
	int idle = r5_i915_wait_bo(fd, busy->handle, 0);
	if (idle != 0 && errno == ENOENT)
		return -1;
	busy->busy = 0;
	if (idle != 0) {
		if (errno != ETIME)
			return -1;
		/* Linux: the writer's class + 1 in the low half, the readers'
		 * classes as bits in the high half. Only render runs here. */
		busy->busy = (I915_ENGINE_CLASS_RENDER + 1u)
			| (0x10000u << I915_ENGINE_CLASS_RENDER);
	}
	return 0;
}


static int
r5_i915_set_domain(int fd, struct drm_i915_gem_set_domain *domain)
{
	/* Linux i915_gem_set_domain_ioctl(): the domains first, no read
	 * domain is done, then the handle. */
	if (((domain->write_domain | domain->read_domains) & R5_I915_GPU_DOMAINS) != 0)
		return r5_drm_fail(EINVAL);
	if (domain->write_domain != 0 && domain->read_domains != domain->write_domain)
		return r5_drm_fail(EINVAL);
	if (domain->read_domains == 0)
		return 0;
	/* The buffer is coherent (LLC); the CPU waits for the GPU. */
	return r5_i915_wait_bo(fd, domain->handle, R5_I915_FOREVER_US);
}


static int
r5_i915_caching(int fd, struct drm_i915_gem_caching *caching, int set)
{
	r5_i915_file *file;
	r5_i915_bo *bo;
	uint32_t level = caching->caching;
	int ret = 0;
	/* Linux i915_gem_set_caching_ioctl(): the mode first, then the
	 * handle. DISPLAY is write-through only where the GPU has it
	 * (Haswell GT3e); everywhere else it is NONE, and GET says so. */
	if (set) {
		if (level == I915_CACHING_DISPLAY)
			level = I915_CACHING_NONE;
		else if (level != I915_CACHING_NONE && level != I915_CACHING_CACHED)
			return r5_drm_fail(EINVAL);
	}
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	bo = file != NULL ? r5_i915_bo_of(file, caching->handle) : NULL;
	if (bo == NULL)
		ret = ENOENT;
	else if (set) {
		/* Kept as asked. The pages stay cached and the GPU snoops
		 * them through the LLC, so every mode is coherent. */
		bo->caching = (uint8_t)level;
	} else
		caching->caching = bo->caching;
	pthread_mutex_unlock(&sI915Lock);
	return ret != 0 ? r5_drm_fail(ret) : 0;
}


/* Linux i915_tiling_ok() for Gen 7 and later (only Gen 9 and later reach
 * this front end): a pitch of at most 2048 * 128 bytes, a whole number of
 * tiles of 512 bytes (X) or 128 bytes (Y: HAS_128_BYTE_Y_TILING). */
static int
r5_i915_tiling_ok(uint32_t mode, uint32_t stride)
{
	uint32_t tileWidth;
	if (mode == I915_TILING_NONE)
		return 1;
	if (mode > I915_TILING_Y || stride / 128u > 0x800u)
		return 0;
	tileWidth = mode == I915_TILING_Y ? 128u : 512u;
	return stride != 0 && stride % tileWidth == 0;
}


/* Tiling is only kept for GET_TILING: the WSI is R5's own and the GPU
 * gets its tiling from the surface state, so there is nothing to set up. */
static int
r5_i915_set_tiling(int fd, struct drm_i915_gem_set_tiling *tiling)
{
	r5_i915_file *file;
	r5_i915_bo *bo;
	int ret = 0;
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	bo = file != NULL ? r5_i915_bo_of(file, tiling->handle) : NULL;
	if (bo == NULL)
		ret = ENOENT;
	else if (!r5_i915_tiling_ok(tiling->tiling_mode, tiling->stride))
		ret = EINVAL;
	else {
		bo->tiling = (uint8_t)tiling->tiling_mode;
		bo->stride = tiling->tiling_mode == I915_TILING_NONE ? 0 : tiling->stride;
		tiling->stride = bo->stride;
		tiling->swizzle_mode = I915_BIT_6_SWIZZLE_NONE;
	}
	pthread_mutex_unlock(&sI915Lock);
	return ret != 0 ? r5_drm_fail(ret) : 0;
}


static int
r5_i915_get_tiling(int fd, struct drm_i915_gem_get_tiling *tiling)
{
	r5_i915_file *file;
	r5_i915_bo *bo;
	int ret = 0;
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	bo = file != NULL ? r5_i915_bo_of(file, tiling->handle) : NULL;
	if (bo == NULL)
		ret = ENOENT;
	else {
		tiling->tiling_mode = bo->tiling;
		tiling->swizzle_mode = I915_BIT_6_SWIZZLE_NONE;
		tiling->phys_swizzle_mode = I915_BIT_6_SWIZZLE_NONE;
	}
	pthread_mutex_unlock(&sI915Lock);
	return ret != 0 ? r5_drm_fail(ret) : 0;
}


static int
r5_i915_madvise(int fd, struct drm_i915_gem_madvise *madvise)
{
	if (madvise->madv != I915_MADV_WILLNEED && madvise->madv != I915_MADV_DONTNEED)
		return r5_drm_fail(EINVAL);
	if (r5_i915_handle_check(fd, madvise->handle, NULL) != 0)
		return -1;
	/* R5 never takes a buffer's pages back. */
	madvise->retained = 1;
	return 0;
}


static int
r5_i915_read_reg32(int fd, uint32_t offset, uint32_t *value)
{
	r5_gpu_read_reg reg;
	memset(&reg, 0, sizeof(reg));
	reg.size = (uint32_t)sizeof(reg);
	reg.version = 1;
	reg.offset = offset;
	if (r5_drm_call(fd, R5_GPU_READ_REG, &reg, sizeof(reg)) != 0)
		return -1;
	*value = reg.value;
	return 0;
}


/* REG_READ: only the render timestamp, as i915's whitelist on Gen 9. Read
 * as I915_REG_READ_8B_WA does: high, low, high, until the high half holds
 * still. */
static int
r5_i915_reg_read(int fd, struct drm_i915_reg_read *read)
{
	uint32_t high = 0;
	uint32_t low = 0;
	uint32_t again = 0;
	int tries;
	if ((read->offset & ~(uint64_t)I915_REG_READ_8B_WA) != R5_GPU_INTEL_REG_TIMESTAMP)
		return r5_drm_fail(EINVAL);
	if (r5_i915_read_reg32(fd, R5_GPU_INTEL_REG_TIMESTAMP_HI, &high) != 0)
		return -1;
	for (tries = 0; tries < 3; tries++) {
		if (r5_i915_read_reg32(fd, R5_GPU_INTEL_REG_TIMESTAMP, &low) != 0
			|| r5_i915_read_reg32(fd, R5_GPU_INTEL_REG_TIMESTAMP_HI, &again) != 0)
			return -1;
		if (again == high)
			break;
		high = again;
	}
	read->val = ((uint64_t)high << 32) | low;
	return 0;
}


/* GET_RESET_STATS: ANV calls it after every batch. The fence block says
 * "not lost" without an ioctl; otherwise the kernel's capabilities. Only
 * a whole-GPU loss exists until step I4: GUILTY is the batch that hung,
 * LOST alone is a batch that was waiting. */
static int
r5_i915_reset_stats(int fd, struct drm_i915_reset_stats *stats)
{
	r5_i915_file *file;
	r5_gpu_info info;
	int known;
	if (stats->flags != 0 || stats->pad != 0)
		return r5_drm_fail(EINVAL);
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	known = file != NULL && r5_i915_ctx_of(file, stats->ctx_id) != NULL;
	pthread_mutex_unlock(&sI915Lock);
	if (!known)
		return r5_drm_fail(ENOENT);
	stats->reset_count = 0;
	stats->batch_active = 0;
	stats->batch_pending = 0;
	if (r5_drm_fence_gone(fd) == 0)
		return 0;
	if (r5_i915_info_now(fd, &info) != 0)
		return -1;
	if ((info.capabilities & R5_GPU_CAP_LOST) != 0) {
		if (r5_gpu_query_guilty(info.capabilities))
			stats->batch_active = 1;
		else
			stats->batch_pending = 1;
	}
	return 0;
}


static int
r5_i915_aperture(int fd, struct drm_i915_gem_get_aperture *aperture)
{
	r5_i915_file *file;
	int ret = 0;
	pthread_mutex_lock(&sI915Lock);
	file = r5_i915_file_of(fd);
	if (file == NULL)
		ret = ENOMEM;
	else if (r5_i915_info(fd, file) != 0)
		ret = errno;
	else {
		aperture->aper_size = file->intel.ggtt_bytes;
		aperture->aper_available_size = file->intel.ggtt_bytes;
	}
	pthread_mutex_unlock(&sI915Lock);
	return ret != 0 ? r5_drm_fail(ret) : 0;
}


static void
r5_i915_unknown(unsigned nr)
{
	if (sI915Unknown[nr / 8] & (1u << (nr % 8)))
		return;
	sI915Unknown[nr / 8] |= (unsigned char)(1u << (nr % 8));
	fprintf(stderr, "r5 libdrm: i915 ioctl nr %#x is not translated\n", nr);
}


int
r5_i915_ioctl(int fd, unsigned long request, void *arg, size_t size)
{
	unsigned nr = R5_I915_NR(request);

	if (nr == R5_I915_NR(DRM_IOCTL_VERSION)) {
		/* The fd may name another device now: ask GET_INFO again.
		 * Review of boot i7d: and another open file. VERSION is the first
		 * call of every libdrm and Mesa device, so a file that was closed
		 * without its buffers and contexts given back is forgotten here,
		 * before a GEM_CREATE, an import or an EXECBUFFER2 of the new one
		 * finds its stale entries (r5_i915_file_check(), one ioctl). */
		pthread_mutex_lock(&sI915Lock);
		if (fd >= 0 && fd < R5_I915_FDS && sI915Files[fd] != NULL) {
			sI915Files[fd]->info_valid = 0;
			r5_i915_file_check(fd, sI915Files[fd]);
		}
		pthread_mutex_unlock(&sI915Lock);
		return R5_DRM_PASS;
	}
	if (nr == R5_I915_NR(DRM_IOCTL_GEM_CLOSE)) {
		if (size < sizeof(struct drm_gem_close))
			return r5_drm_fail(EINVAL);
		r5_drm_ioctl_named("DRM_IOCTL_GEM_CLOSE");
		return r5_i915_gem_close(fd, arg);
	}
	if (nr == R5_I915_NR(DRM_IOCTL_PRIME_HANDLE_TO_FD)) {
		if (size < sizeof(struct drm_prime_handle))
			return r5_drm_fail(EINVAL);
		r5_i915_note_export(fd, ((struct drm_prime_handle *)arg)->handle);
		return R5_DRM_PASS;
	}
	if (nr == R5_I915_NR(DRM_IOCTL_PRIME_FD_TO_HANDLE)) {
		if (size < sizeof(struct drm_prime_handle))
			return r5_drm_fail(EINVAL);
		r5_drm_ioctl_named("DRM_IOCTL_PRIME_FD_TO_HANDLE");
		return r5_i915_prime_import(fd, arg);
	}
	/* Core DRM numbers above the driver range (SYNCOBJ_*, MODE_*) too. */
	if (nr < DRM_COMMAND_BASE || nr >= DRM_COMMAND_END)
		return R5_DRM_PASS;

	if (R5_I915_IS(nr, DRM_I915_GETPARAM)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GETPARAM");
		if (size < sizeof(struct drm_i915_getparam))
			return r5_drm_fail(EINVAL);
		return r5_i915_getparam(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_QUERY)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_QUERY");
		if (size < sizeof(struct drm_i915_query))
			return r5_drm_fail(EINVAL);
		return r5_i915_query(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_CONTEXT_CREATE)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_CONTEXT_CREATE");
		if (size < sizeof(struct drm_i915_gem_context_create))
			return r5_drm_fail(EINVAL);
		return r5_i915_ctx_create(fd, arg, size);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_CONTEXT_DESTROY)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_CONTEXT_DESTROY");
		if (size < sizeof(struct drm_i915_gem_context_destroy))
			return r5_drm_fail(EINVAL);
		return r5_i915_ctx_destroy(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_CONTEXT_GETPARAM)
		|| R5_I915_IS(nr, DRM_I915_GEM_CONTEXT_SETPARAM)) {
		int set = R5_I915_IS(nr, DRM_I915_GEM_CONTEXT_SETPARAM);
		r5_drm_ioctl_named(set ? "DRM_IOCTL_I915_GEM_CONTEXT_SETPARAM"
			: "DRM_IOCTL_I915_GEM_CONTEXT_GETPARAM");
		if (size < sizeof(struct drm_i915_gem_context_param))
			return r5_drm_fail(EINVAL);
		return r5_i915_ctx_param(fd, arg, set);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_VM_CREATE) || R5_I915_IS(nr, DRM_I915_GEM_VM_DESTROY)) {
		int create = R5_I915_IS(nr, DRM_I915_GEM_VM_CREATE);
		r5_drm_ioctl_named(create ? "DRM_IOCTL_I915_GEM_VM_CREATE"
			: "DRM_IOCTL_I915_GEM_VM_DESTROY");
		if (size < sizeof(struct drm_i915_gem_vm_control))
			return r5_drm_fail(EINVAL);
		return r5_i915_vm(fd, arg, create);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_CREATE_EXT)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_CREATE_EXT");
		if (size < sizeof(struct drm_i915_gem_create_ext))
			return r5_drm_fail(EINVAL);
		return r5_i915_gem_create_ext(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_CREATE)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_CREATE");
		if (size < sizeof(struct drm_i915_gem_create))
			return r5_drm_fail(EINVAL);
		{
			struct drm_i915_gem_create *create = arg;
			return r5_i915_bo_create(fd, &create->size, &create->handle);
		}
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_MMAP_GTT)) {
		/* MMAP_OFFSET took MMAP_GTT's number with a larger argument. */
		if (size >= sizeof(struct drm_i915_gem_mmap_offset)) {
			r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_MMAP_OFFSET");
			return r5_i915_mmap_offset(fd, arg);
		}
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_MMAP_GTT");
		return r5_drm_fail(ENODEV);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_MMAP)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_MMAP");
		if (size < sizeof(struct drm_i915_gem_mmap))
			return r5_drm_fail(EINVAL);
		return r5_i915_gem_mmap(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_EXECBUFFER2)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_EXECBUFFER2");
		if (size < sizeof(struct drm_i915_gem_execbuffer2))
			return r5_drm_fail(EINVAL);
		return r5_i915_execbuffer2(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_WAIT)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_WAIT");
		if (size < sizeof(struct drm_i915_gem_wait))
			return r5_drm_fail(EINVAL);
		return r5_i915_gem_wait(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_BUSY)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_BUSY");
		if (size < sizeof(struct drm_i915_gem_busy))
			return r5_drm_fail(EINVAL);
		return r5_i915_gem_busy(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_SET_DOMAIN)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_SET_DOMAIN");
		if (size < sizeof(struct drm_i915_gem_set_domain))
			return r5_drm_fail(EINVAL);
		return r5_i915_set_domain(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_SET_CACHING) || R5_I915_IS(nr, DRM_I915_GEM_GET_CACHING)) {
		int set = R5_I915_IS(nr, DRM_I915_GEM_SET_CACHING);
		r5_drm_ioctl_named(set ? "DRM_IOCTL_I915_GEM_SET_CACHING"
			: "DRM_IOCTL_I915_GEM_GET_CACHING");
		if (size < sizeof(struct drm_i915_gem_caching))
			return r5_drm_fail(EINVAL);
		return r5_i915_caching(fd, arg, set);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_SET_TILING)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_SET_TILING");
		if (size < sizeof(struct drm_i915_gem_set_tiling))
			return r5_drm_fail(EINVAL);
		return r5_i915_set_tiling(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_GET_TILING)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_GET_TILING");
		if (size < sizeof(struct drm_i915_gem_get_tiling))
			return r5_drm_fail(EINVAL);
		return r5_i915_get_tiling(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_MADVISE)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_MADVISE");
		if (size < sizeof(struct drm_i915_gem_madvise))
			return r5_drm_fail(EINVAL);
		return r5_i915_madvise(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_REG_READ)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_REG_READ");
		if (size < sizeof(struct drm_i915_reg_read))
			return r5_drm_fail(EINVAL);
		return r5_i915_reg_read(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GET_RESET_STATS)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GET_RESET_STATS");
		if (size < sizeof(struct drm_i915_reset_stats))
			return r5_drm_fail(EINVAL);
		return r5_i915_reset_stats(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_GET_APERTURE)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_GET_APERTURE");
		if (size < sizeof(struct drm_i915_gem_get_aperture))
			return r5_drm_fail(EINVAL);
		return r5_i915_aperture(fd, arg);
	}
	if (R5_I915_IS(nr, DRM_I915_GEM_USERPTR)) {
		/* Not EINVAL: ANV reads EINVAL as "user pointers exist". ENOTTY
		 * is a kernel without the call. ANV probes it at every start. */
		r5_drm_ioctl_named("DRM_IOCTL_I915_GEM_USERPTR");
		r5_drm_quiet();
		return r5_drm_fail(ENOTTY);
	}
	if (R5_I915_IS(nr, DRM_I915_PERF_REMOVE_CONFIG)) {
		/* ENOENT would say OA perf exists. */
		r5_drm_ioctl_named("DRM_IOCTL_I915_PERF_REMOVE_CONFIG");
		r5_drm_quiet();
		return r5_drm_fail(EINVAL);
	}
	if (R5_I915_IS(nr, DRM_I915_PERF_OPEN) || R5_I915_IS(nr, DRM_I915_PERF_ADD_CONFIG)) {
		r5_drm_ioctl_named("DRM_IOCTL_I915_PERF");
		r5_drm_quiet();
		return r5_drm_fail(ENODEV);
	}
	r5_i915_unknown(nr);
	return r5_drm_fail(ENOSYS);
}
