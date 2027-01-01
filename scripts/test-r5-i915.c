/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the Intel front end of the R5 DRM library
 * (distro/graphics/libdrm-r5/r5_translate_i915.c, step I3a of
 * docs/design/INTEL-GPU-PLAN.md). A fake R5 GPU interface records every
 * call; the test replays the i915 calls ANV made on Linux in the step T
 * trace (generated/trace-x1-gpu-1/out-intel, strace-vulkaninfo.txt and
 * strace-vkcube.txt), in that order, and checks the answers against
 * Linux's and the R5 calls against the kernel core's rules
 * (r5_gpu_core.cpp: context 1, ring 0, at most 8 waits, signals and
 * batches, no overlapping VA, buffer out of the address space before it
 * is freed).
 *
 *  1. vendor split: an AMD and an Intel file side by side
 *  2. the physical-device probe (vulkaninfo, fd 3)
 *  3. the logical device (vulkaninfo and vkcube, fd 5): VM, buffers,
 *     context, batches, waits, reset stats, teardown
 *  4. what is refused, and how
 *  5. a reused fd number
 *  6. sync files and syncobj fds (step I3d): SYNCOBJ_HANDLE_TO_FD,
 *     FD_TO_HANDLE, and the sync file fences of EXECBUFFER2
 *
 * Build and run: scripts/test-r5-i915.sh (WSL).
 */
#include "r5_gpu.h"
#include "r5_translate.h"

#include <drm.h>
#include <i915_drm.h>

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


static int gChecks;
#define CHECK(x) do { gChecks++; if (!(x)) { printf("FAIL %s:%d %s\n", \
	__FILE__, __LINE__, #x); exit(1); } } while (0)

#define IOCTL(fd, request, arg) \
	r5_drm_ioctl((fd), (request), (arg), (size_t)_IOC_SIZE(request))
#define FAILS_WITH(call, err) do { errno = 0; CHECK((call) == -1); \
	CHECK(errno == (err)); } while (0)


/* #pragma mark - fake R5 GPU interface */


enum { kFiles = 64, kBos = 256, kMaps = 256, kLog = 4096, kMaxList = 8 };

typedef struct {
	int			open;
	uint32_t	vendor;
	int			ctx_refs;
	uint32_t	block;		/* fence block index */
	uint32_t	generation;
	uint64_t	retired;
	uint32_t	api_major;	/* 0: R5_GPU_API_MAJOR */
} fake_file;

typedef struct {
	int			live;
	int			owner;
	uint64_t	bytes;
	void		*memory;
} fake_bo;

typedef struct {
	int			live;
	int			fd;
	uint32_t	handle;
	uint64_t	va;
	uint64_t	bytes;
} fake_map;

typedef struct {
	int			fd;
	unsigned long	op;
	uint32_t	handle;
	uint32_t	ring;
	uint64_t	va;
	uint64_t	bytes;
	uint32_t	waits;
	uint32_t	signals;
	r5_gpu_cs_sync	sync[2 * kMaxList];
} fake_call;

static fake_file gFile[kFiles];
static fake_bo gBo[kBos];
/* #5586: which buffer each handle stands for, and which jobs use one */
static uint32_t gBacking[kBos];
enum { kUses = 64 };
static struct { uint64_t sequence; uint32_t backing; } gUse[kUses];
static uint32_t gUseCount;
static uint64_t gExportSeq[kBos];
static uint64_t gDone[kLog];
static uint32_t gDoneCount;
static int gJobsTracked;


static int
fake_done(uint64_t sequence)
{
	for (uint32_t i = 0; i < gDoneCount; i++) {
		if (gDone[i] == sequence)
			return 1;
	}
	return 0;
}
static fake_map gMap[kMaps];
static fake_call gLog[kLog];
static int gLogCount;
static uint64_t gSequence;
static uint32_t gCaps = R5_GPU_CAP_RENDER;
static uint32_t gRegHiReads;
static uint32_t gSyncNext = 1;
/* Syncobjs: live, and the ring sequence that signals each (0: none). */
enum { kSyncs = 1024 };
static int gSyncLive[kSyncs];
static uint64_t gSyncSeq[kSyncs];

static _Alignas(4096) unsigned char gPageArea[8 * R5_GPU_FENCE_BLOCK_BYTES];
#define kPageArea 7

extern int r5_host_gpu_debug;


static void
fake_page_write(int fd)
{
	r5_gpu_fence_page *page = (r5_gpu_fence_page *)(gPageArea
		+ gFile[fd].block * R5_GPU_FENCE_BLOCK_BYTES);
	page->seq++;
	page->magic = R5_GPU_FENCE_MAGIC;
	page->version = R5_GPU_FENCE_VERSION;
	page->slot_count = R5_GPU_FENCE_SLOTS;
	page->generation = gFile[fd].generation;
	page->retired = gFile[fd].retired;
	page->flags = (gCaps & R5_GPU_CAP_LOST) != 0 ? R5_GPU_FENCE_GONE : 0;
	page->seq++;
}


static void
fake_open(int fd, uint32_t vendor)
{
	static uint32_t sBlock;
	CHECK(fd >= 0 && fd < kFiles);
	memset(&gFile[fd], 0, sizeof(gFile[fd]));
	gFile[fd].open = 1;
	gFile[fd].vendor = vendor;
	gFile[fd].block = sBlock++ % 8u;
	gFile[fd].generation = gFile[fd].block * 100u + sBlock;
	fake_page_write(fd);
}


static fake_call *
fake_log(int fd, unsigned long op)
{
	fake_call *call;
	CHECK(gLogCount < kLog);
	call = &gLog[gLogCount++];
	memset(call, 0, sizeof(*call));
	call->fd = fd;
	call->op = op;
	return call;
}


static int
fake_map_overlap(int fd, uint64_t va, uint64_t bytes)
{
	for (int i = 0; i < kMaps; i++) {
		if (gMap[i].live && gMap[i].fd == fd && va < gMap[i].va + gMap[i].bytes
			&& gMap[i].va < va + bytes)
			return 1;
	}
	return 0;
}


static uint32_t gHuc;


static void
fake_intel_info(r5_gpu_intel_info *intel)
{
	/* A Gen 9 GT2 as the step T trace saw it: 1 slice of 3 possible, 3
	 * subslices of 4 possible, 8 EUs each, render, copy, video and
	 * video-enhance engines on Linux; render only in R5's phase 1. */
	memset(intel, 0, sizeof(*intel));
	intel->size = (uint32_t)sizeof(*intel);
	intel->version = R5_GPU_INTEL_INFO_VERSION;
	intel->device_id = 0x9b41;
	intel->revision = 2;
	intel->huc = gHuc;
	intel->graphics_ver = 90;
	intel->platform = R5_GPU_INTEL_PLATFORM_COMETLAKE;
	intel->flags = R5_GPU_INTEL_HAS_LLC;
	intel->mocs_version = R5_GPU_INTEL_MOCS_GEN9;
	intel->max_slices = 3;
	intel->max_subslices = 4;
	intel->max_eus_per_subslice = 8;
	intel->eu_total = 24;
	intel->slice_mask = 1;
	intel->subslice_mask[0] = 7;
	intel->eu_mask[0][0] = 0xff;
	intel->eu_mask[0][1] = 0xff;
	intel->eu_mask[0][2] = 0xff;
	intel->ppgtt_bytes = 1ull << 48;
	intel->ggtt_bytes = 4ull << 30;
	intel->engine_count = 1;
	intel->engine[0].engine_class = R5_GPU_INTEL_ENGINE_RENDER;
	intel->engine[0].engine_instance = 0;
	intel->engine[0].ring = R5_GPU_INTEL_RING_RENDER;
}


int
r5_host_ioctl(int fd, unsigned long op, void *buf, size_t bytes)
{
	fake_call *log;
	if (fd < 0 || fd >= kFiles || !gFile[fd].open)
		return -EBADF;
	log = fake_log(fd, op);
	switch (op) {
		case R5_GPU_GET_INFO: {
			r5_gpu_info *info = buf;
			uint64_t usage = 0;
			CHECK(bytes >= 32);
			for (int i = 0; i < kBos; i++) {
				if (gBo[i].live)
					usage += gBo[i].bytes;
			}
			memset(buf, 0, bytes < sizeof(*info) ? bytes : sizeof(*info));
			info->size = (uint32_t)sizeof(*info);
			info->version = 1;
			info->api_major = gFile[fd].api_major != 0
				? gFile[fd].api_major : R5_GPU_API_MAJOR;
			info->vendor = gFile[fd].vendor;
			info->device = gFile[fd].vendor == R5_GPU_VENDOR_INTEL ? 0x9b41 : 0x15e7;
			if (bytes < sizeof(*info))
				return 0;
			info->capabilities = gCaps;
			info->gtt_bytes = 8ull << 30;
			info->gtt_usage = usage;
			info->timestamp_hz = gFile[fd].vendor == R5_GPU_VENDOR_INTEL
				? 12000000 : 100000000;
			if (gFile[fd].vendor == R5_GPU_VENDOR_INTEL
				&& bytes >= sizeof(*info) + sizeof(r5_gpu_intel_info)) {
				info->vendor_block_size = (uint32_t)sizeof(r5_gpu_intel_info);
				info->vendor_block_version = R5_GPU_INTEL_INFO_VERSION;
				fake_intel_info((r5_gpu_intel_info *)((uint8_t *)buf + sizeof(*info)));
			}
			return 0;
		}
		case R5_GPU_READ_REG: {
			r5_gpu_read_reg *reg = buf;
			log->va = reg->offset;
			if (gFile[fd].vendor != R5_GPU_VENDOR_INTEL)
				return -EPERM;
			if (reg->offset == R5_GPU_INTEL_REG_TIMESTAMP) {
				reg->value = 0x89abcdefu;
				return 0;
			}
			if (reg->offset == R5_GPU_INTEL_REG_TIMESTAMP_HI) {
				/* The low half wraps between the first two reads. */
				reg->value = gRegHiReads++ == 0 ? 0x11 : 0x12;
				return 0;
			}
			return -EPERM;
		}
		case R5_GPU_CTX_CREATE: {
			r5_gpu_ctx *ctx = buf;
			gFile[fd].ctx_refs++;
			ctx->context = 1;
			return 0;
		}
		case R5_GPU_CTX_DESTROY: {
			r5_gpu_ctx *ctx = buf;
			if (ctx->context != 1 || gFile[fd].ctx_refs == 0)
				return -EINVAL;
			gFile[fd].ctx_refs--;
			return 0;
		}
		case R5_GPU_BO_CREATE: {
			r5_gpu_bo *bo = buf;
			CHECK(bo->domain == R5_GPU_DOMAIN_GTT);
			CHECK((bo->bytes & 4095) == 0);
			for (uint32_t i = 1; i < kBos; i++) {
				if (!gBo[i].live) {
					gBo[i].live = 1;
					gBo[i].owner = fd;
					gBo[i].bytes = bo->bytes;
					gBo[i].memory = calloc(1, bo->bytes);
					bo->handle = i;
					log->handle = i;
					log->bytes = bo->bytes;
					return 0;
				}
			}
			return -ENOMEM;
		}
		case R5_GPU_BO_FREE: {
			r5_gpu_bo *bo = buf;
			log->handle = bo->handle;
			if (bo->handle == 0 || bo->handle >= kBos || !gBo[bo->handle].live
				|| gBo[bo->handle].owner != fd)
				return -EINVAL;
			/* The front end must take it out of the address space first. */
			for (int i = 0; i < kMaps; i++)
				CHECK(!(gMap[i].live && gMap[i].handle == bo->handle));
			free(gBo[bo->handle].memory);
			memset(&gBo[bo->handle], 0, sizeof(gBo[0]));
			return 0;
		}
		case R5_GPU_BO_MAP: {
			r5_gpu_bo *bo = buf;
			if (bo->handle == 0 || bo->handle >= kBos || !gBo[bo->handle].live)
				return -EINVAL;
			bo->area = 100 + (int32_t)bo->handle;
			return 0;
		}
		case R5_GPU_VA_MAP: {
			r5_gpu_va *va = buf;
			log->handle = va->handle;
			log->va = va->gpu_va;
			log->bytes = va->map_bytes;
			/* The Intel rule for I2b: 4 KiB to 2^48, no canonical form. */
			if (va->context != 1 || va->gpu_va < 4096 || (va->gpu_va & 4095) != 0
				|| va->gpu_va + va->map_bytes > (1ull << 48))
				return -EINVAL;
			if (va->handle == 0 || va->handle >= kBos || !gBo[va->handle].live
				|| va->bo_offset + va->map_bytes > gBo[va->handle].bytes)
				return -EINVAL;
			if (fake_map_overlap(fd, va->gpu_va, va->map_bytes))
				return -EINVAL;
			for (int i = 0; i < kMaps; i++) {
				if (!gMap[i].live) {
					gMap[i].live = 1;
					gMap[i].fd = fd;
					gMap[i].handle = va->handle;
					gMap[i].va = va->gpu_va;
					gMap[i].bytes = va->map_bytes;
					return 0;
				}
			}
			return -ENOMEM;
		}
		case R5_GPU_VA_UNMAP: {
			r5_gpu_va *va = buf;
			log->handle = va->handle;
			log->va = va->gpu_va;
			if (va->context != 1)
				return -EINVAL;
			for (int i = 0; i < kMaps; i++) {
				if (gMap[i].live && gMap[i].fd == fd && gMap[i].handle == va->handle
					&& gMap[i].va == va->gpu_va) {
					gMap[i].live = 0;
					return 0;
				}
			}
			return -EINVAL;
		}
		case R5_GPU_CS_SUBMIT: {
			r5_gpu_cs *cs = buf;
			r5_gpu_ib *ibs = (r5_gpu_ib *)(uintptr_t)cs->ibs;
			r5_gpu_cs_sync *waits = (r5_gpu_cs_sync *)(uintptr_t)cs->waits;
			r5_gpu_cs_sync *signals = (r5_gpu_cs_sync *)(uintptr_t)cs->signals;
			/* K14: scheduler numbers, struct version 2 */
			CHECK(cs->version == R5_GPU_SEQUENCE_VERSION);
			if (cs->context != 1 || cs->ring != 0 || gFile[fd].ctx_refs == 0
				|| cs->ib_count == 0 || cs->ib_count > kMaxList
				|| cs->wait_count > kMaxList || cs->signal_count > kMaxList)
				return -EINVAL;
			log->ring = cs->ring;
			log->va = ibs[0].gpu_va;
			log->bytes = ibs[0].dwords;
			log->waits = cs->wait_count;
			log->signals = cs->signal_count;
			for (uint32_t i = 0; i < cs->wait_count; i++)
				log->sync[i] = waits[i];
			for (uint32_t i = 0; i < cs->signal_count; i++)
				log->sync[kMaxList + i] = signals[i];
			cs->sequence = ++gSequence;
			for (uint32_t i = 0; i < cs->signal_count; i++) {
				if (signals[i].handle < kSyncs)
					gSyncSeq[signals[i].handle] = cs->sequence;
			}
			return 0;
		}
		case R5_GPU_FENCE_WAIT: {
			r5_gpu_fence *fence = buf;
			CHECK(fence->version == R5_GPU_SEQUENCE_VERSION);
			log->va = fence->sequence;
			log->bytes = fence->timeout_us;
			if (gJobsTracked) {
				/* files finish out of order: a set, not a number */
				if (fake_done(fence->sequence))
					return 0;
				if (fence->timeout_us == 0)
					return -ETIMEDOUT;
				CHECK(gDoneCount < kLog);
				gDone[gDoneCount++] = fence->sequence;
				return 0;
			}
			if (fence->sequence <= gFile[fd].retired)
				return 0;
			if (fence->timeout_us == 0)
				return -ETIMEDOUT;
			/* A wait that would block: the job finishes. */
			gFile[fd].retired = fence->sequence;
			fake_page_write(fd);
			return 0;
		}
		case R5_GPU_FENCE_PAGE: {
			r5_gpu_fence_page_map *map = buf;
			map->area = kPageArea;
			map->offset = gFile[fd].block * R5_GPU_FENCE_BLOCK_BYTES;
			map->generation = gFile[fd].generation;
			return 0;
		}
		case R5_GPU_SYNCOBJ_CREATE: {
			r5_gpu_syncobj *sync = buf;
			sync->handle = gSyncNext++;
			CHECK(sync->handle < kSyncs);
			gSyncLive[sync->handle] = 1;
			gSyncSeq[sync->handle] = 0;
			return 0;
		}
		case R5_GPU_SYNCOBJ_DESTROY: {
			r5_gpu_syncobj *sync = buf;
			log->handle = sync->handle;
			if (sync->handle >= kSyncs || !gSyncLive[sync->handle])
				return -EINVAL;
			gSyncLive[sync->handle] = 0;
			return 0;
		}
		case R5_GPU_SYNCOBJ_QUERY: {
			r5_gpu_syncobj *sync = buf;
			log->handle = sync->handle;
			if (sync->handle >= kSyncs || !gSyncLive[sync->handle])
				return -EINVAL;
			sync->point = 0;
			return 0;
		}
		case R5_GPU_SYNCOBJ_FENCE: {
			r5_gpu_syncobj_fence *call = buf;
			log->handle = call->handle;
			log->bytes = call->op;
			if (call->handle >= kSyncs || !gSyncLive[call->handle])
				return -ENOENT;
			if (call->op == R5_GPU_SYNC_FENCE_GET) {
				if (gSyncSeq[call->handle] == 0)
					return -EINVAL;
				call->sequence = gSyncSeq[call->handle];
				log->va = call->sequence;
				return 0;
			}
			if (call->op != R5_GPU_SYNC_FENCE_SET || call->sequence > gSequence)
				return -EINVAL;
			log->va = call->sequence;
			gSyncSeq[call->handle] = call->sequence;
			return 0;
		}
		case R5_GPU_BO_FENCE: {
			r5_gpu_bo_fence *use = buf;
			CHECK(use->version == 1 && use->count >= 1
				&& use->count <= R5_GPU_BO_FENCE_HANDLES);
			log->bytes = use->op;
			log->handle = use->handles[0];
			for (uint32_t i = 0; i < use->count; i++) {
				if (use->handles[i] >= kBos || !gBo[use->handles[i]].live)
					return -ENOENT;
			}
			if (use->op == R5_GPU_BO_FENCE_SET) {
				CHECK(use->sequence != 0 && use->sequence <= gSequence
					&& use->up_to == 0);
				log->va = use->sequence;
				log->waits = use->count;
				for (uint32_t i = 0; i < use->count; i++) {
					CHECK(gUseCount < kUses);
					gUse[gUseCount].sequence = use->sequence;
					gUse[gUseCount++].backing = gBacking[use->handles[i]];
				}
				return 0;
			}
			CHECK(use->op == R5_GPU_BO_FENCE_GET && use->count == 1);
			{
				uint32_t backing = gBacking[use->handles[0]];
				if (use->up_to == 0)
					use->up_to = gSequence;
				use->sequence = 0;
				if (gExportSeq[backing] <= use->up_to
					&& !fake_done(gExportSeq[backing]))
					use->sequence = gExportSeq[backing];
				for (uint32_t i = 0; i < gUseCount; i++) {
					if (gUse[i].backing == backing
						&& gUse[i].sequence <= use->up_to
						&& gUse[i].sequence > use->sequence
						&& !fake_done(gUse[i].sequence))
						use->sequence = gUse[i].sequence;
				}
			}
			log->va = use->sequence;
			return 0;
		}
		case R5_GPU_BO_EXPORT: {
			r5_gpu_bo_export *call = buf;
			if (call->handle == 0 || call->handle >= kBos || !gBo[call->handle].live)
				return -EINVAL;
			memset(call->token, 0, sizeof(call->token));
			call->token[0] = (uint8_t)call->handle;
			call->bytes = gBo[call->handle].bytes;
			if (gBacking[call->handle] == 0)
				gBacking[call->handle] = call->handle;
			gExportSeq[gBacking[call->handle]] = gJobsTracked ? gSequence : 0;
			return 0;
		}
		case R5_GPU_BO_IMPORT: {
			r5_gpu_bo_import *call = buf;
			uint32_t source = call->token[0];
			if (source == 0 || source >= kBos || !gBo[source].live)
				return -EINVAL;
			for (uint32_t i = 1; i < kBos; i++) {
				if (!gBo[i].live) {
					gBo[i] = gBo[source];
					gBo[i].owner = fd;
					gBacking[i] = gBacking[source] != 0
						? gBacking[source] : source;
					gBo[i].memory = calloc(1, gBo[source].bytes);
					call->handle = i;
					call->domain = R5_GPU_DOMAIN_GTT;
					call->bytes = gBo[source].bytes;
					return 0;
				}
			}
			return -ENOMEM;
		}
		default:
			return -ENOSYS;
	}
}


void *
r5_area_address(int area)
{
	if (area == kPageArea)
		return gPageArea;
	if (area > 100 && area - 100 < kBos && gBo[area - 100].live)
		return gBo[area - 100].memory;
	return NULL;
}


int
r5_area_destroy(int area)
{
	(void)area;
	return 0;
}


/* #pragma mark - helpers */


static int
count_ops(int from, int fd, unsigned long op)
{
	int count = 0;
	for (int i = from; i < gLogCount; i++) {
		if (gLog[i].fd == fd && gLog[i].op == op)
			count++;
	}
	return count;
}


static fake_call *
last_op(int fd, unsigned long op)
{
	for (int i = gLogCount - 1; i >= 0; i--) {
		if (gLog[i].fd == fd && gLog[i].op == op)
			return &gLog[i];
	}
	return NULL;
}


static int
getparam(int fd, int param, int *value)
{
	struct drm_i915_getparam gp = { .param = param, .value = value };
	return IOCTL(fd, DRM_IOCTL_I915_GETPARAM, &gp);
}


static int32_t
query(int fd, uint64_t id, void *data, int32_t length)
{
	struct drm_i915_query_item item = {
		.query_id = id, .length = length, .data_ptr = (uintptr_t)data,
	};
	struct drm_i915_query q = { .num_items = 1, .items_ptr = (uintptr_t)&item };
	CHECK(IOCTL(fd, DRM_IOCTL_I915_QUERY, &q) == 0);
	return item.length;
}


static uint32_t
gem_create_ext(int fd, uint64_t size)
{
	struct drm_i915_gem_memory_class_instance region = {
		.memory_class = I915_MEMORY_CLASS_SYSTEM, .memory_instance = 0,
	};
	struct drm_i915_gem_create_ext_memory_regions regions = {
		.base = { .name = I915_GEM_CREATE_EXT_MEMORY_REGIONS },
		.num_regions = 1,
		.regions = (uintptr_t)&region,
	};
	struct drm_i915_gem_create_ext create = {
		.size = size, .extensions = (uintptr_t)&regions,
	};
	CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_CREATE_EXT, &create) == 0);
	CHECK(create.handle != 0);
	CHECK(create.size == ((size + 4095) & ~4095ull));
	return create.handle;
}


static void
gem_close(int fd, uint32_t handle)
{
	struct drm_gem_close close = { .handle = handle };
	CHECK(IOCTL(fd, DRM_IOCTL_GEM_CLOSE, &close) == 0);
}


static int
setparam(int fd, uint32_t ctx, uint64_t param, uint64_t value)
{
	struct drm_i915_gem_context_param p = {
		.ctx_id = ctx, .param = param, .value = value,
	};
	return IOCTL(fd, DRM_IOCTL_I915_GEM_CONTEXT_SETPARAM, &p);
}


static uint64_t
ctx_getparam(int fd, uint32_t ctx, uint64_t param)
{
	struct drm_i915_gem_context_param p = { .ctx_id = ctx, .param = param };
	CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_CONTEXT_GETPARAM, &p) == 0);
	return p.value;
}


/* ANV's intel_gem_create_context_engines: ENGINES, RECOVERABLE, VM. */
static int
context_create(int fd, uint32_t vm, uint16_t engineClass, uint64_t protect,
	uint32_t *id)
{
	I915_DEFINE_CONTEXT_PARAM_ENGINES(engines, 1) = {
		.engines = { { .engine_class = engineClass, .engine_instance = 0 } },
	};
	struct drm_i915_gem_context_create_ext_setparam setEngines = {
		.base = { .name = I915_CONTEXT_CREATE_EXT_SETPARAM },
		.param = { .param = I915_CONTEXT_PARAM_ENGINES,
			.value = (uintptr_t)&engines,
			.size = sizeof(engines.extensions) + sizeof(engines.engines[0]) },
	};
	struct drm_i915_gem_context_create_ext_setparam recoverable = {
		.base = { .name = I915_CONTEXT_CREATE_EXT_SETPARAM },
		.param = { .param = I915_CONTEXT_PARAM_RECOVERABLE, .value = 0 },
	};
	struct drm_i915_gem_context_create_ext_setparam vmParam = {
		.base = { .name = I915_CONTEXT_CREATE_EXT_SETPARAM },
		.param = { .param = I915_CONTEXT_PARAM_VM, .value = vm },
	};
	struct drm_i915_gem_context_create_ext_setparam protectedParam = {
		.base = { .name = I915_CONTEXT_CREATE_EXT_SETPARAM },
		.param = { .param = I915_CONTEXT_PARAM_PROTECTED_CONTENT, .value = protect },
	};
	struct drm_i915_gem_context_create_ext create = {
		.flags = I915_CONTEXT_CREATE_FLAGS_USE_EXTENSIONS,
	};
	/* intel_i915_gem_add_ext puts each new one at the head. */
	setEngines.base.next_extension = 0;
	create.extensions = (uintptr_t)&setEngines;
	recoverable.base.next_extension = create.extensions;
	create.extensions = (uintptr_t)&recoverable;
	if (vm != 0) {
		vmParam.base.next_extension = create.extensions;
		create.extensions = (uintptr_t)&vmParam;
	}
	if (protect != 0) {
		protectedParam.base.next_extension = create.extensions;
		create.extensions = (uintptr_t)&protectedParam;
	}
	if (IOCTL(fd, DRM_IOCTL_I915_GEM_CONTEXT_CREATE_EXT, &create) != 0)
		return -1;
	*id = create.ctx_id;
	return 0;
}


static uint32_t
syncobj_create(int fd)
{
	struct drm_syncobj_create create = { 0 };
	CHECK(IOCTL(fd, DRM_IOCTL_SYNCOBJ_CREATE, &create) == 0);
	return create.handle;
}


/* #pragma mark - 1. vendor split */


static void
test_vendors(int amd, int intel)
{
	char name[32];
	struct drm_version version;

	memset(&version, 0, sizeof(version));
	memset(name, 0, sizeof(name));
	version.name = name;
	version.name_len = sizeof(name) - 1;
	CHECK(IOCTL(intel, DRM_IOCTL_VERSION, &version) == 0);
	CHECK(strcmp(name, "i915") == 0);
	CHECK(version.version_major == 1 && version.version_minor == 6);

	memset(&version, 0, sizeof(version));
	memset(name, 0, sizeof(name));
	version.name = name;
	version.name_len = sizeof(name) - 1;
	CHECK(IOCTL(amd, DRM_IOCTL_VERSION, &version) == 0);
	CHECK(strcmp(name, "amdgpu") == 0);

	/* AMDGPU_INFO's number on an Intel file is an i915 number that does
	 * not exist: refused here, never answered by the AMDGPU part. */
	{
		int before = gLogCount;
		unsigned long amdgpuInfo = DRM_IOW(DRM_COMMAND_BASE + 0x05, struct drm_i915_getparam);
		struct drm_i915_getparam gp = { 0 };
		FAILS_WITH(r5_drm_ioctl(intel, amdgpuInfo, &gp, sizeof(gp)), ENOSYS);
		CHECK(count_ops(before, intel, R5_GPU_GET_INFO) <= 1);
	}
	printf("ok vendor split\n");
}


/* #pragma mark - 2. physical device probe */


static void
test_probe(int fd)
{
	int value = -1;
	int32_t length;
	uint8_t buffer[4096];
	uint32_t handle;
	int before = gLogCount;

	/* The order of strace-vulkaninfo.txt, fd 3. */
	CHECK(getparam(fd, I915_PARAM_CS_TIMESTAMP_FREQUENCY, &value) == 0);
	CHECK(value == 12000000);
	CHECK(getparam(fd, I915_PARAM_REVISION, &value) == 0 && value == 2);

	length = query(fd, DRM_I915_QUERY_TOPOLOGY_INFO, NULL, 0);
	CHECK(length > 0 && length <= (int32_t)sizeof(buffer));
	CHECK(query(fd, DRM_I915_QUERY_TOPOLOGY_INFO, buffer, length - 1) < 0);
	memset(buffer, 0xee, sizeof(buffer));
	CHECK(query(fd, DRM_I915_QUERY_TOPOLOGY_INFO, buffer, length) == length);
	{
		struct drm_i915_query_topology_info *topo = (void *)buffer;
		/* Linux's numbers on the same GPU (trace: 3/4/8, slice 1, 7). */
		CHECK(topo->max_slices == 3 && topo->max_subslices == 4
			&& topo->max_eus_per_subslice == 8);
		CHECK(topo->subslice_offset == 1 && topo->subslice_stride == 1);
		CHECK(topo->eu_offset == 4 && topo->eu_stride == 1);
		CHECK(length == (int32_t)(sizeof(*topo) + 4 + 3 * 4));
		CHECK(topo->data[0] == 1);
		CHECK(topo->data[1] == 7 && topo->data[2] == 0 && topo->data[3] == 0);
		CHECK(topo->data[4] == 0xff && topo->data[5] == 0xff
			&& topo->data[6] == 0xff && topo->data[7] == 0);
		CHECK(topo->flags == 0);
	}
	CHECK(query(fd, DRM_I915_QUERY_HWCONFIG_BLOB, NULL, 0) == -ENODEV);
	length = query(fd, DRM_I915_QUERY_MEMORY_REGIONS, NULL, 0);
	memset(buffer, 0, sizeof(buffer));
	CHECK(query(fd, DRM_I915_QUERY_MEMORY_REGIONS, buffer, length) == length);
	{
		struct drm_i915_query_memory_regions *regions = (void *)buffer;
		CHECK(regions->num_regions == 1);
		CHECK(regions->regions[0].region.memory_class == I915_MEMORY_CLASS_SYSTEM);
		CHECK(regions->regions[0].probed_size == 8ull << 30);
		CHECK(regions->regions[0].unallocated_size <= regions->regions[0].probed_size);
		CHECK(regions->regions[0].probed_cpu_visible_size == 8ull << 30);
	}
	length = query(fd, DRM_I915_QUERY_ENGINE_INFO, NULL, 0);
	memset(buffer, 0, sizeof(buffer));
	CHECK(query(fd, DRM_I915_QUERY_ENGINE_INFO, buffer, length) == length);
	{
		struct drm_i915_query_engine_info *engines = (void *)buffer;
		CHECK(engines->num_engines == 1);
		CHECK(engines->engines[0].engine.engine_class == I915_ENGINE_CLASS_RENDER);
		CHECK(engines->engines[0].flags == I915_ENGINE_INFO_HAS_LOGICAL_INSTANCE);
		/* Linux wants the header zero on the way in. */
		engines->num_engines = 5;
		CHECK(query(fd, DRM_I915_QUERY_ENGINE_INFO, buffer, length) < 0);
	}
	CHECK(query(fd, DRM_I915_QUERY_GEOMETRY_SUBSLICES, NULL, 0) < 0);
	CHECK(query(fd, 99, NULL, 0) < 0);

	{
		struct drm_i915_gem_get_aperture aperture = { 0 };
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_GET_APERTURE, &aperture) == 0);
		CHECK(aperture.aper_size == 4ull << 30);
	}
	CHECK(ctx_getparam(fd, 0, I915_CONTEXT_PARAM_GTT_SIZE) == 1ull << 48);

	/* has_get_tiling, then has_userptr: errno EINVAL would mean yes. */
	{
		struct drm_i915_gem_create create = { .size = 4096 };
		struct drm_i915_gem_get_tiling tiling = { 0 };
		struct drm_i915_gem_userptr userptr = { 0 };
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_CREATE, &create) == 0);
		tiling.handle = create.handle;
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_GET_TILING, &tiling) == 0);
		CHECK(tiling.tiling_mode == I915_TILING_NONE);
		gem_close(fd, create.handle);
		errno = 0;
		IOCTL(fd, DRM_IOCTL_I915_GEM_USERPTR, &userptr);
		CHECK(errno != EINVAL && errno != 0);
	}

	CHECK(getparam(fd, I915_PARAM_MMAP_GTT_VERSION, &value) == 0 && value == 5);
	CHECK(getparam(fd, I915_PARAM_HAS_USERPTR_PROBE, &value) == 0 && value == 0);
	CHECK(getparam(fd, I915_PARAM_HAS_CONTEXT_ISOLATION, &value) == 0 && value == 1);
	CHECK(getparam(fd, 59 /* HAS_CONTEXT_FREQ_HINT */, &value) == 0 && value == 0);
	{
		static const int ones[] = {
			I915_PARAM_HAS_WAIT_TIMEOUT, I915_PARAM_HAS_EXECBUF2,
			I915_PARAM_HAS_EXEC_SOFTPIN, I915_PARAM_HAS_EXEC_FENCE_ARRAY,
			I915_PARAM_HAS_EXEC_ASYNC, I915_PARAM_HAS_EXEC_CAPTURE,
			I915_PARAM_HAS_EXEC_TIMELINE_FENCES, I915_PARAM_HAS_LLC,
			I915_PARAM_HAS_EXEC_NO_RELOC, I915_PARAM_HAS_EXEC_HANDLE_LUT,
			I915_PARAM_HAS_EXEC_BATCH_FIRST, I915_PARAM_MMAP_VERSION,
		};
		for (unsigned i = 0; i < sizeof(ones) / sizeof(ones[0]); i++) {
			value = -1;
			CHECK(getparam(fd, ones[i], &value) == 0 && value == 1);
		}
	}
	CHECK(getparam(fd, I915_PARAM_HAS_ALIASING_PPGTT, &value) == 0
		&& value == I915_GEM_PPGTT_FULL);
	CHECK(getparam(fd, I915_PARAM_SLICE_MASK, &value) == 0 && value == 1);
	CHECK(getparam(fd, I915_PARAM_SUBSLICE_MASK, &value) == 0 && value == 7);
	CHECK(getparam(fd, I915_PARAM_SUBSLICE_TOTAL, &value) == 0 && value == 3);
	CHECK(getparam(fd, I915_PARAM_EU_TOTAL, &value) == 0 && value == 24);
	CHECK(getparam(fd, I915_PARAM_CHIPSET_ID, &value) == 0 && value == 0x9b41);
	CHECK(getparam(fd, I915_PARAM_HAS_BLT, &value) == 0 && value == 0);
	CHECK(getparam(fd, I915_PARAM_HAS_EXEC_FENCE, &value) == 0 && value == 1);
	CHECK(getparam(fd, I915_PARAM_HAS_EXEC_SUBMIT_FENCE, &value) == 0 && value == 1);
	FAILS_WITH(getparam(fd, 58 /* PXP_STATUS */, &value), ENODEV);
	FAILS_WITH(getparam(fd, 9999, &value), EINVAL);

	/* i915_gem_supports_dma_buf_sync_file. */
	{
		struct drm_i915_gem_create create = { .size = 64 << 10 };
		struct drm_prime_handle prime = { .flags = DRM_CLOEXEC | DRM_RDWR };
		struct { uint32_t flags; int32_t fd; } sync = { 3 /* RW */, -1 };
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_CREATE, &create) == 0);
		prime.handle = create.handle;
		CHECK(IOCTL(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &prime) == 0);
		CHECK(r5_drm_ioctl(prime.fd, _IOWR('b', 2, sync), &sync, sizeof(sync)) == 0);
		CHECK(sync.fd >= 0);
		CHECK(r5_drm_ioctl(prime.fd, _IOW('b', 3, sync), &sync, sizeof(sync)) == 0);
		close(sync.fd);
		close(prime.fd);
		gem_close(fd, create.handle);
	}

	/* The priority probe on the default context. */
	CHECK(setparam(fd, 0, I915_CONTEXT_PARAM_PRIORITY, (uint64_t)-512) == 0);
	CHECK(setparam(fd, 0, I915_CONTEXT_PARAM_PRIORITY, 0) == 0);
	FAILS_WITH(setparam(fd, 0, I915_CONTEXT_PARAM_PRIORITY, 512), EPERM);
	FAILS_WITH(setparam(fd, 0, I915_CONTEXT_PARAM_PRIORITY, 1023), EPERM);
	FAILS_WITH(setparam(fd, 0, I915_CONTEXT_PARAM_PRIORITY, 1024), EINVAL);
	CHECK(ctx_getparam(fd, 0, I915_CONTEXT_PARAM_VM) == 1);
	FAILS_WITH(getparam(fd, I915_PARAM_HUC_STATUS, &value), EOPNOTSUPP);

	/* REG_READ of the render timestamp with I915_REG_READ_8B_WA. */
	{
		struct drm_i915_reg_read read = { .offset = 0x2358 | I915_REG_READ_8B_WA };
		gRegHiReads = 0;
		CHECK(IOCTL(fd, DRM_IOCTL_I915_REG_READ, &read) == 0);
		CHECK(read.val == ((0x12ull << 32) | 0x89abcdefu));
		read.offset = 0x2358;
		CHECK(IOCTL(fd, DRM_IOCTL_I915_REG_READ, &read) == 0);
		read.offset = 0x2000;
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_REG_READ, &read), EINVAL);
	}
	FAILS_WITH(getparam(fd, I915_PARAM_PERF_REVISION, &value), EINVAL);
	{
		uint64_t config = UINT64_MAX;
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_PERF_REMOVE_CONFIG, &config), EINVAL);
	}

	/* The probe made no context and left no buffer. */
	CHECK(count_ops(before, fd, R5_GPU_CTX_CREATE) == 0);
	CHECK(count_ops(before, fd, R5_GPU_BO_CREATE) == count_ops(before, fd, R5_GPU_BO_FREE));
	/* GET_INFO with the Intel block once, then from the cache (QUERY
	 * MEMORY_REGIONS asks for the live usage). */
	CHECK(count_ops(before, fd, R5_GPU_GET_INFO) <= 3);
	(void)handle;
	printf("ok probe\n");
}


/* #pragma mark - 3. logical device */


static int
execbuf(int fd, uint32_t ctx, struct drm_i915_gem_exec_object2 *objects,
	uint32_t count, uint32_t batchLen, uint64_t flags, void *fences,
	uint32_t fenceCount)
{
	struct drm_i915_gem_execbuffer2 exec = {
		.buffers_ptr = (uintptr_t)objects,
		.buffer_count = count,
		.batch_len = batchLen,
		.flags = flags,
		.cliprects_ptr = (uintptr_t)fences,
		.num_cliprects = fenceCount,
		.rsvd1 = ctx,
	};
	return IOCTL(fd, DRM_IOCTL_I915_GEM_EXECBUFFER2_WR, &exec);
}


#define PINNED (EXEC_OBJECT_PINNED | EXEC_OBJECT_SUPPORTS_48B_ADDRESS)
#define ANV_FLAGS (I915_EXEC_NO_RELOC | I915_EXEC_HANDLE_LUT | 0 /* engine 0 */)


static void
test_device(int fd)
{
	uint32_t handles[11];
	uint32_t ctx = 0;
	uint32_t sync;
	uint64_t offsets[11];
	int before = gLogCount;
	struct drm_i915_gem_vm_control vm = { 0 };
	struct drm_get_cap cap = { .capability = DRM_CAP_SYNCOBJ_TIMELINE };

	CHECK(IOCTL(fd, DRM_IOCTL_GET_CAP, &cap) == 0 && cap.value == 1);
	CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_VM_CREATE, &vm) == 0 && vm.vm_id == 1);

	/* Ten buffers, each with MMAP_OFFSET WB, as vulkaninfo's device. */
	for (int i = 0; i < 10; i++) {
		struct drm_i915_gem_mmap_offset map = { .flags = I915_MMAP_OFFSET_WB };
		void *cpu = NULL;
		handles[i] = gem_create_ext(fd, i == 0 ? 8192 : 4096 * (uint64_t)(i + 1) - 100);
		map.handle = handles[i];
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_MMAP_OFFSET, &map) == 0);
		CHECK(map.offset != 0 && (map.offset & 4095) == 0);
		offsets[i] = map.offset;
		/* What the R5 Mesa patch does in place of mmap(fd, offset). */
		CHECK(r5_bo_cpu_map(fd, handles[i], &cpu, NULL) == 0 && cpu != NULL);
		memset(cpu, 0, 64);
	}
	for (int i = 1; i < 10; i++)
		CHECK(offsets[i] != offsets[0]);

	CHECK(context_create(fd, vm.vm_id, I915_ENGINE_CLASS_RENDER, 0, &ctx) == 0);
	CHECK(ctx == 1);
	CHECK(gFile[fd].ctx_refs == 1);
	CHECK(ctx_getparam(fd, ctx, I915_CONTEXT_PARAM_RECOVERABLE) == 0);
	CHECK(setparam(fd, ctx, I915_CONTEXT_PARAM_RECOVERABLE, 0) == 0);
	CHECK(setparam(fd, ctx, I915_CONTEXT_PARAM_PRIORITY, 0) == 0);
	{
		uint8_t raw[64];
		struct drm_i915_gem_context_param p = {
			.ctx_id = ctx, .param = I915_CONTEXT_PARAM_ENGINES,
		};
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_CONTEXT_GETPARAM, &p) == 0);
		CHECK(p.size == 8 + 4);
		p.value = (uintptr_t)raw;
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_CONTEXT_GETPARAM, &p) == 0);
	}
	sync = syncobj_create(fd);

	/* The first batch: a 4 KiB batch buffer, last in the list, 8 bytes
	 * (MI_BATCH_BUFFER_END, MI_NOOP), one buffer at a canonical high
	 * address, signalling a syncobj through I915_EXEC_FENCE_ARRAY. */
	handles[10] = gem_create_ext(fd, 4096);
	{
		struct drm_i915_gem_exec_object2 objects[3] = {
			{ .handle = handles[0], .offset = 0x0000000100000000ull, .flags = PINNED },
			{ .handle = handles[1], .offset = 0xffff800000000000ull,
				.flags = PINNED | EXEC_OBJECT_WRITE },
			{ .handle = handles[10], .offset = 0x0000000000200000ull, .flags = PINNED },
		};
		struct drm_i915_gem_exec_fence fence = {
			.handle = sync, .flags = I915_EXEC_FENCE_SIGNAL,
		};
		struct drm_i915_gem_wait wait = { .bo_handle = handles[1] };
		struct drm_i915_gem_busy busy = { .handle = handles[1] };
		fake_call *cs;
		int mark = gLogCount;
		CHECK(execbuf(fd, ctx, objects, 3, 8, ANV_FLAGS | I915_EXEC_FENCE_ARRAY,
			&fence, 1) == 0);
		CHECK(count_ops(mark, fd, R5_GPU_VA_MAP) == 3);
		/* 48-bit addresses, not canonical. */
		{
			int seenHigh = 0;
			for (int i = mark; i < gLogCount; i++) {
				if (gLog[i].op == R5_GPU_VA_MAP && gLog[i].handle == handles[1]) {
					CHECK(gLog[i].va == 0x0000800000000000ull);
					CHECK(gLog[i].bytes == 8192);
					seenHigh = 1;
				}
			}
			CHECK(seenHigh);
		}
		cs = last_op(fd, R5_GPU_CS_SUBMIT);
		CHECK(cs != NULL && cs->ring == 0);
		CHECK(cs->va == 0x200000 && cs->bytes == 2);
		CHECK(cs->waits == 0 && cs->signals == 1);
		CHECK(cs->sync[kMaxList].handle == sync
			&& cs->sync[kMaxList].flags == R5_GPU_CS_SYNC_BINARY);

		/* Not done yet: a look says ETIME and busy, as Linux. */
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_WAIT, &wait), ETIME);
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_BUSY, &busy) == 0);
		CHECK(busy.busy == 0x10001);
		/* A short wait: the fake job finishes. */
		wait.timeout_ns = 1000000;
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_WAIT, &wait) == 0);
		CHECK(wait.timeout_ns >= 0 && wait.timeout_ns <= 1000000);
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_BUSY, &busy) == 0 && busy.busy == 0);
		/* Done now: the fence block answers without an ioctl. */
		mark = gLogCount;
		wait.timeout_ns = 0;
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_WAIT, &wait) == 0);
		CHECK(count_ops(mark, fd, R5_GPU_FENCE_WAIT) == 0);

		/* The same objects again: no new VA_MAP. A moved one is
		 * mapped again at its new place. */
		mark = gLogCount;
		CHECK(execbuf(fd, ctx, objects, 3, 0, ANV_FLAGS, NULL, 0) == 0);
		CHECK(count_ops(mark, fd, R5_GPU_VA_MAP) == 0);
		cs = last_op(fd, R5_GPU_CS_SUBMIT);
		CHECK(cs->bytes == 4096 / 4);	/* batch_len 0: the whole buffer */
		/* A batch that is a part of a larger buffer, as ANV makes them
		 * (#6383): it starts at its own place, and batch_len 0 runs to
		 * the end of the large buffer. */
		{
			struct drm_i915_gem_execbuffer2 part = {
				.buffers_ptr = (uintptr_t)objects,
				.buffer_count = 3,
				.batch_start_offset = 1024,
				.flags = ANV_FLAGS,
				.rsvd1 = ctx,
			};
			CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_EXECBUFFER2_WR, &part) == 0);
			cs = last_op(fd, R5_GPU_CS_SUBMIT);
			CHECK(cs->va == 0x200000 + 1024 && cs->bytes == 3072 / 4);
			part.batch_len = 8;
			CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_EXECBUFFER2_WR, &part) == 0);
			cs = last_op(fd, R5_GPU_CS_SUBMIT);
			CHECK(cs->va == 0x200000 + 1024 && cs->bytes == 2);
			part.batch_start_offset = 4096;
			FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_EXECBUFFER2_WR, &part),
				EINVAL);
		}
		objects[0].offset = 0x0000000200000000ull;
		mark = gLogCount;
		CHECK(execbuf(fd, ctx, objects, 3, 8, ANV_FLAGS, NULL, 0) == 0);
		CHECK(count_ops(mark, fd, R5_GPU_VA_UNMAP) == 1);
		CHECK(count_ops(mark, fd, R5_GPU_VA_MAP) == 1);

		/* BATCH_FIRST, and a timeline wait and signal (vkcube). */
		{
			struct drm_i915_gem_exec_object2 first[2] = {
				{ .handle = handles[10], .offset = 0x200000, .flags = PINNED },
				{ .handle = handles[2], .offset = 0x300000, .flags = PINNED },
			};
			struct drm_i915_gem_exec_fence list[3] = {
				{ .handle = sync, .flags = I915_EXEC_FENCE_WAIT },
				{ .handle = 7, .flags = I915_EXEC_FENCE_WAIT },
				{ .handle = 8, .flags = I915_EXEC_FENCE_SIGNAL },
			};
			uint64_t values[3] = { 0, 5, 6 };
			struct drm_i915_gem_execbuffer_ext_timeline_fences timeline = {
				.base = { .name = DRM_I915_GEM_EXECBUFFER_EXT_TIMELINE_FENCES },
				.fence_count = 3,
				.handles_ptr = (uintptr_t)list,
				.values_ptr = (uintptr_t)values,
			};
			CHECK(execbuf(fd, ctx, first, 2, 8,
				ANV_FLAGS | I915_EXEC_BATCH_FIRST | I915_EXEC_USE_EXTENSIONS,
				&timeline, 0) == 0);
			cs = last_op(fd, R5_GPU_CS_SUBMIT);
			CHECK(cs->va == 0x200000);
			CHECK(cs->waits == 2 && cs->signals == 1);
			CHECK(cs->sync[0].flags == R5_GPU_CS_SYNC_BINARY && cs->sync[0].point == 0);
			CHECK(cs->sync[1].handle == 7 && cs->sync[1].flags == 0
				&& cs->sync[1].point == 5);
			CHECK(cs->sync[kMaxList].handle == 8 && cs->sync[kMaxList].point == 6);
		}

		/* vkcube calls GET_RESET_STATS after each batch: the fence
		 * block answers. */
		{
			struct drm_i915_reset_stats stats = { .ctx_id = ctx };
			mark = gLogCount;
			for (int i = 0; i < 4; i++) {
				CHECK(IOCTL(fd, DRM_IOCTL_I915_GET_RESET_STATS, &stats) == 0);
				CHECK(stats.batch_active == 0 && stats.batch_pending == 0);
			}
			CHECK(count_ops(mark, fd, R5_GPU_GET_INFO) == 0);
			/* The GPU is lost and this file is guilty. */
			gCaps = R5_GPU_CAP_RENDER | R5_GPU_CAP_LOST | R5_GPU_CAP_GUILTY;
			fake_page_write(fd);
			CHECK(IOCTL(fd, DRM_IOCTL_I915_GET_RESET_STATS, &stats) == 0);
			CHECK(stats.batch_active == 1 && stats.batch_pending == 0);
			gCaps = R5_GPU_CAP_RENDER | R5_GPU_CAP_LOST;
			fake_page_write(fd);
			CHECK(IOCTL(fd, DRM_IOCTL_I915_GET_RESET_STATS, &stats) == 0);
			CHECK(stats.batch_active == 0 && stats.batch_pending == 1);
			gCaps = R5_GPU_CAP_RENDER;
			fake_page_write(fd);
			stats.ctx_id = 33;
			FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GET_RESET_STATS, &stats), ENOENT);
		}

		/* SET_DOMAIN waits for the GPU. */
		{
			struct drm_i915_gem_set_domain domain = {
				.handle = handles[2], .read_domains = I915_GEM_DOMAIN_CPU,
				.write_domain = I915_GEM_DOMAIN_CPU,
			};
			CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_SET_DOMAIN, &domain) == 0);
			domain.write_domain = I915_GEM_DOMAIN_RENDER;
			FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_SET_DOMAIN, &domain), EINVAL);
		}
	}

	/* An import from another program (app_server's way in): the bytes of
	 * BO_IMPORT are the ones put in the address space. */
	{
		uint8_t token[R5_GPU_SHARE_TOKEN_BYTES] = { (uint8_t)handles[3] };
		struct drm_prime_handle prime = { 0 };
		uint32_t id = 0;
		int dmaFd = -1;
		CHECK(r5_drm_token_to_fd(-1, token, 0, &dmaFd, &id) == 0);
		prime.fd = dmaFd;
		CHECK(IOCTL(fd, DRM_IOCTL_PRIME_FD_TO_HANDLE, &prime) == 0);
		CHECK(prime.handle != 0 && prime.handle != handles[3]);
		{
			struct drm_i915_gem_exec_object2 objects[2] = {
				{ .handle = prime.handle, .offset = 0x40000000, .flags = PINNED },
				{ .handle = handles[10], .offset = 0x200000, .flags = PINNED },
			};
			CHECK(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS, NULL, 0) == 0);
			CHECK(last_op(fd, R5_GPU_VA_MAP)->bytes == gBo[handles[3]].bytes);
		}
		gem_close(fd, prime.handle);
		close(dmaFd);
	}

	/* Teardown in vulkaninfo's order: syncobj, context, buffers, VM. */
	{
		struct drm_syncobj_destroy destroy = { .handle = sync };
		struct drm_i915_gem_context_destroy ctxDestroy = { .ctx_id = ctx };
		int mark = gLogCount;
		CHECK(IOCTL(fd, DRM_IOCTL_SYNCOBJ_DESTROY, &destroy) == 0);
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_CONTEXT_DESTROY, &ctxDestroy) == 0);
		CHECK(gFile[fd].ctx_refs == 0);
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_CONTEXT_DESTROY, &ctxDestroy), ENOENT);
		for (int i = 10; i >= 0; i--)
			gem_close(fd, handles[i]);
		CHECK(count_ops(mark, fd, R5_GPU_VA_UNMAP) == 4);
		CHECK(count_ops(mark, fd, R5_GPU_BO_FREE) == 11);
		for (int i = 0; i < kMaps; i++)
			CHECK(!(gMap[i].live && gMap[i].fd == fd));
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_VM_DESTROY, &vm) == 0);
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_VM_DESTROY, &vm), ENOENT);
	}
	CHECK(count_ops(before, fd, R5_GPU_CTX_CREATE) == 1);
	printf("ok device\n");
}


/* #pragma mark - 4. refused */


static void
test_refused(int fd)
{
	struct drm_i915_gem_vm_control vm = { 0 };
	uint32_t ctx = 0;
	uint32_t batch;
	uint32_t other;

	CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_VM_CREATE, &vm) == 0);
	{
		struct drm_i915_gem_vm_control second = { 0 };
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_VM_CREATE, &second), EBUSY);
	}
	FAILS_WITH(context_create(fd, vm.vm_id, I915_ENGINE_CLASS_COPY, 0, &ctx), EINVAL);
	FAILS_WITH(context_create(fd, 2, I915_ENGINE_CLASS_RENDER, 0, &ctx), ENOENT);
	FAILS_WITH(context_create(fd, vm.vm_id, I915_ENGINE_CLASS_RENDER, 1, &ctx), ENODEV);
	CHECK(gFile[fd].ctx_refs == 0);
	CHECK(context_create(fd, vm.vm_id, I915_ENGINE_CLASS_RENDER, 0, &ctx) == 0);
	FAILS_WITH(setparam(fd, ctx, I915_CONTEXT_PARAM_VM, 1), EINVAL);
	FAILS_WITH(setparam(fd, ctx, I915_CONTEXT_PARAM_SSEU, 0), ENODEV);
	FAILS_WITH(setparam(fd, 40, I915_CONTEXT_PARAM_PRIORITY, 0), ENOENT);

	/* Buffers: only system memory; no PAT index, no protected content. */
	{
		struct drm_i915_gem_memory_class_instance local = {
			.memory_class = I915_MEMORY_CLASS_DEVICE,
		};
		struct drm_i915_gem_create_ext_memory_regions regions = {
			.base = { .name = I915_GEM_CREATE_EXT_MEMORY_REGIONS },
			.num_regions = 1, .regions = (uintptr_t)&local,
		};
		struct i915_user_extension pat = { .name = 2 /* SET_PAT */ };
		struct drm_i915_gem_create_ext create = {
			.size = 4096, .extensions = (uintptr_t)&regions,
		};
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_CREATE_EXT, &create), EINVAL);
		create.extensions = (uintptr_t)&pat;
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_CREATE_EXT, &create), ENODEV);
		create.extensions = 0;
		create.flags = I915_GEM_CREATE_EXT_FLAG_NEEDS_CPU_ACCESS;
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_CREATE_EXT, &create), EINVAL);
		create.flags = 0;
		create.size = 0;
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_CREATE_EXT, &create), EINVAL);
	}
	batch = gem_create_ext(fd, 4096);
	other = gem_create_ext(fd, 4096);
	{
		struct drm_i915_gem_mmap_offset map = { .handle = batch,
			.flags = I915_MMAP_OFFSET_GTT };
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_MMAP_OFFSET, &map), ENODEV);
		map.flags = I915_MMAP_OFFSET_WC;
		map.handle = 200;
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_MMAP_OFFSET, &map), ENOENT);
	}
	{
		struct drm_i915_gem_exec_object2 objects[2] = {
			{ .handle = other, .offset = 0x100000, .flags = PINNED },
			{ .handle = batch, .offset = 0x200000, .flags = PINNED },
		};
		struct drm_i915_gem_relocation_entry reloc = { 0 };
		struct drm_i915_gem_exec_fence fences[9];
		int submits = count_ops(0, fd, R5_GPU_CS_SUBMIT);

		objects[0].relocation_count = 1;
		objects[0].relocs_ptr = (uintptr_t)&reloc;
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS, NULL, 0), EINVAL);
		objects[0].relocation_count = 0;
		objects[0].flags = EXEC_OBJECT_SUPPORTS_48B_ADDRESS;
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS, NULL, 0), EINVAL);
		objects[0].flags = PINNED;
		objects[0].offset = 0x0000900000000000ull;	/* not canonical */
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS, NULL, 0), EINVAL);
		objects[0].offset = 0x100800;			/* not a page */
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS, NULL, 0), EINVAL);
		objects[0].offset = 0x100000000ull;		/* above 4 GiB, no 48B */
		objects[0].flags = EXEC_OBJECT_PINNED;
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS, NULL, 0), EINVAL);
		objects[0].offset = 0x100000;
		objects[0].flags = PINNED | EXEC_OBJECT_NEEDS_GTT;
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS, NULL, 0), EINVAL);
		objects[0].flags = PINNED;
		objects[1].handle = other;			/* twice */
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS, NULL, 0), EINVAL);
		objects[1].handle = batch;
		objects[0].handle = 201;
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS, NULL, 0), ENOENT);
		objects[0].handle = other;
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 6, ANV_FLAGS, NULL, 0), EINVAL);
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8192, ANV_FLAGS, NULL, 0), EINVAL);
		/* Linux: IN and SUBMIT together, or an in-fence that is no
		 * sync file (rsvd2 0 is fd 0 here, not a sync file). */
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8,
			ANV_FLAGS | I915_EXEC_FENCE_IN | I915_EXEC_FENCE_SUBMIT, NULL, 0), EINVAL);
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS | I915_EXEC_FENCE_IN,
			NULL, 0), EINVAL);
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS | I915_EXEC_SECURE,
			NULL, 0), EPERM);
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS | 1 /* engine 1 */,
			NULL, 0), EINVAL);
		FAILS_WITH(execbuf(fd, 9, objects, 2, 8, ANV_FLAGS, NULL, 0), ENOENT);
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS, &reloc, 1), EINVAL);
		for (int i = 0; i < 9; i++) {
			fences[i].handle = (uint32_t)i + 1;
			fences[i].flags = I915_EXEC_FENCE_WAIT;
		}
		FAILS_WITH(execbuf(fd, ctx, objects, 2, 8, ANV_FLAGS | I915_EXEC_FENCE_ARRAY,
			fences, 9), EINVAL);
		/* Nothing reached the kernel's CS_SUBMIT. */
		CHECK(count_ops(0, fd, R5_GPU_CS_SUBMIT) == submits);
		/* The default context (legacy ring flags) works. */
		CHECK(execbuf(fd, 0, objects, 2, 8, I915_EXEC_RENDER | I915_EXEC_NO_RELOC,
			NULL, 0) == 0);
		FAILS_WITH(execbuf(fd, 0, objects, 2, 8, I915_EXEC_BLT, NULL, 0), EINVAL);
		/* DR4 0xffffffff is what old userspace sent; accepted and left as
		 * it came in. DR1 is refused. */
		{
			struct drm_i915_gem_execbuffer2 exec = {
				.buffers_ptr = (uintptr_t)objects, .buffer_count = 2,
				.batch_len = 8, .flags = I915_EXEC_RENDER, .DR4 = 0xffffffffu,
			};
			CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_EXECBUFFER2_WR, &exec) == 0);
			CHECK(exec.DR4 == 0xffffffffu);
			exec.DR1 = 1;
			FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_EXECBUFFER2_WR, &exec), EINVAL);
		}
	}
	{
		struct drm_i915_query_item item = { .query_id = DRM_I915_QUERY_TOPOLOGY_INFO };
		struct drm_i915_query q = { .num_items = 1, .flags = 1,
			.items_ptr = (uintptr_t)&item };
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_QUERY, &q), EINVAL);
	}
	{
		/* An i915 number R5 does not have (OVERLAY_ATTRS). */
		struct drm_intel_overlay_attrs attrs = { 0 };
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_OVERLAY_ATTRS, &attrs), ENOSYS);
	}
	{
		struct drm_i915_gem_madvise madvise = { .handle = batch,
			.madv = I915_MADV_DONTNEED };
		struct drm_i915_gem_caching caching = { .handle = batch,
			.caching = I915_CACHING_NONE };
		struct drm_i915_gem_set_tiling tiling = { .handle = batch,
			.tiling_mode = I915_TILING_Y, .stride = 512 };
		struct drm_i915_gem_get_tiling get = { .handle = batch };
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_MADVISE, &madvise) == 0
			&& madvise.retained == 1);
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_SET_CACHING, &caching) == 0);
		caching.caching = 77;
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_GET_CACHING, &caching) == 0
			&& caching.caching == I915_CACHING_NONE);
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_SET_TILING, &tiling) == 0
			&& tiling.swizzle_mode == I915_BIT_6_SWIZZLE_NONE);
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_GET_TILING, &get) == 0
			&& get.tiling_mode == I915_TILING_Y);
	}
	{
		struct drm_i915_gem_mmap map = { .handle = batch, .size = 4096 };
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_MMAP, &map) == 0 && map.addr_ptr != 0);
		map.size = 8192;
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_MMAP, &map), EINVAL);
	}
	printf("ok refused\n");
}


/* #pragma mark - 5. a reused fd number */


static void
test_reuse(int fd)
{
	struct drm_i915_gem_vm_control vm = { 0 };
	uint32_t ctx = 0;
	/* The file of test_refused still holds its VM and a context; it is
	 * closed and the number comes back for a new file. */
	fake_open(fd, R5_GPU_VENDOR_INTEL);
	vm.vm_id = 7;	/* only an answer: Linux does not look at it */
	CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_VM_CREATE, &vm) == 0 && vm.vm_id == 1);
	CHECK(context_create(fd, vm.vm_id, I915_ENGINE_CLASS_RENDER, 0, &ctx) == 0);
	CHECK(ctx == 1);
	printf("ok reuse\n");
}


/* #pragma mark - 6. sync files and syncobj fds */


static int
syncobj_handle_to_fd(int fd, uint32_t handle, uint32_t flags, uint64_t point,
	int32_t *out)
{
	struct drm_syncobj_handle args = {
		.handle = handle, .flags = flags, .fd = -1, .point = point,
	};
	int ret = IOCTL(fd, DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD, &args);
	*out = args.fd;
	return ret;
}


static int
syncobj_fd_to_handle(int fd, int32_t syncFd, uint32_t flags, uint64_t point,
	uint32_t *handle)
{
	struct drm_syncobj_handle args = {
		.handle = *handle, .flags = flags, .fd = syncFd, .point = point,
	};
	int ret = IOCTL(fd, DRM_IOCTL_SYNCOBJ_FD_TO_HANDLE, &args);
	*handle = args.handle;
	return ret;
}


static void
syncobj_destroy(int fd, uint32_t handle, int expect)
{
	struct drm_syncobj_destroy destroy = { .handle = handle };
	CHECK(IOCTL(fd, DRM_IOCTL_SYNCOBJ_DESTROY, &destroy) == expect);
}


static void
test_sync_files(int fd)
{
	enum {
		kExport = DRM_SYNCOBJ_HANDLE_TO_FD_FLAGS_EXPORT_SYNC_FILE,
		kImport = DRM_SYNCOBJ_FD_TO_HANDLE_FLAGS_IMPORT_SYNC_FILE,
		kTimeline = DRM_SYNCOBJ_HANDLE_TO_FD_FLAGS_TIMELINE,
	};
	struct drm_i915_gem_vm_control vm = { 0 };
	struct drm_i915_gem_exec_fence fence;
	uint32_t ctx = 0;
	uint32_t batch;
	uint32_t a;
	uint32_t b;
	uint32_t got;
	uint64_t sequence;
	int32_t out = -1;
	int32_t opaque = -1;
	fake_call *call;

	CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_VM_CREATE, &vm) == 0);
	CHECK(context_create(fd, vm.vm_id, I915_ENGINE_CLASS_RENDER, 0, &ctx) == 0);
	a = syncobj_create(fd);
	b = syncobj_create(fd);

	/* drm_syncobj_handle_to_fd_ioctl(): pad, flags, a point without
	 * TIMELINE; a binary syncobj without a fence is EINVAL; an unknown
	 * handle is ENOENT for a sync file, EINVAL for an opaque fd. */
	{
		struct drm_syncobj_handle args = { .handle = a, .flags = kExport, .pad = 1 };
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD, &args), EINVAL);
		args.pad = 0;
		args.flags = 4;
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD, &args), EINVAL);
		args.flags = 0;
		args.point = 3;
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_SYNCOBJ_HANDLE_TO_FD, &args), EINVAL);
		args.flags = DRM_SYNCOBJ_FD_TO_HANDLE_FLAGS_IMPORT_SYNC_FILE;
		args.point = 0;
		args.fd = 0;
		args.pad = 1;
		FAILS_WITH(IOCTL(fd, DRM_IOCTL_SYNCOBJ_FD_TO_HANDLE, &args), EINVAL);
	}
	FAILS_WITH(syncobj_handle_to_fd(fd, a, kExport, 0, &out), EINVAL);
	FAILS_WITH(syncobj_handle_to_fd(fd, 900, kExport, 0, &out), ENOENT);
	FAILS_WITH(syncobj_handle_to_fd(fd, 900, 0, 0, &out), EINVAL);

	/* A batch that signals a; its sync file is that batch's sequence. */
	batch = gem_create_ext(fd, 4096);
	{
		struct drm_i915_gem_exec_object2 objects[1] = {
			{ .handle = batch, .offset = 0x200000, .flags = PINNED },
		};
		fence.handle = a;
		fence.flags = I915_EXEC_FENCE_SIGNAL;
		CHECK(execbuf(fd, ctx, objects, 1, 8, ANV_FLAGS | I915_EXEC_FENCE_ARRAY,
			&fence, 1) == 0);
	}
	sequence = gSequence;
	CHECK(syncobj_handle_to_fd(fd, a, kExport, 0, &out) == 0 && out >= 0);
	call = last_op(fd, R5_GPU_SYNCOBJ_FENCE);
	CHECK(call != NULL && call->handle == a && call->bytes == R5_GPU_SYNC_FENCE_GET);
	/* Imported into b: b follows the same sequence, in the kernel. */
	got = b;
	CHECK(syncobj_fd_to_handle(fd, out, kImport, 0, &got) == 0 && got == b);
	call = last_op(fd, R5_GPU_SYNCOBJ_FENCE);
	CHECK(call->handle == b && call->bytes == R5_GPU_SYNC_FENCE_SET
		&& call->va == sequence);
	/* A timeline point. */
	got = b;
	CHECK(syncobj_fd_to_handle(fd, out, kImport | kTimeline, 5, &got) == 0);
	CHECK(syncobj_handle_to_fd(fd, b, kExport | kTimeline, 5, &out) == 0);
	/* Not a sync file, an unknown handle. */
	got = b;
	FAILS_WITH(syncobj_fd_to_handle(fd, 0, kImport, 0, &got), EINVAL);
	got = 900;
	FAILS_WITH(syncobj_fd_to_handle(fd, out, kImport, 0, &got), ENOENT);
	/* The dma-buf calls take the same sync file. */
	{
		struct drm_prime_handle prime = { .handle = batch, .flags = DRM_CLOEXEC };
		struct { uint32_t flags; int32_t fd; } sync = { 2 /* WRITE */, out };
		CHECK(IOCTL(fd, DRM_IOCTL_PRIME_HANDLE_TO_FD, &prime) == 0);
		CHECK(r5_drm_ioctl(prime.fd, _IOW('b', 3, sync), &sync, sizeof(sync)) == 0);
		close(prime.fd);
	}
	close(out);

	/* An opaque fd comes back as the same handle on the same file; one
	 * destroy only drops the count, the next one reaches the kernel. */
	CHECK(syncobj_handle_to_fd(fd, a, 0, 0, &opaque) == 0 && opaque >= 0);
	got = 0;
	CHECK(syncobj_fd_to_handle(fd, opaque, 0, 0, &got) == 0 && got == a);
	{
		int destroys = count_ops(0, fd, R5_GPU_SYNCOBJ_DESTROY);
		syncobj_destroy(fd, a, 0);
		CHECK(count_ops(0, fd, R5_GPU_SYNCOBJ_DESTROY) == destroys);
		syncobj_destroy(fd, a, 0);
		CHECK(count_ops(0, fd, R5_GPU_SYNCOBJ_DESTROY) == destroys + 1);
	}
	/* Every handle is gone: the fd brings nothing back. */
	got = 0;
	FAILS_WITH(syncobj_fd_to_handle(fd, opaque, 0, 0, &got), EINVAL);
	FAILS_WITH(syncobj_fd_to_handle(fd, opaque, 0, 1, &got), EINVAL);
	close(opaque);

	/* EXECBUFFER2 FENCE_OUT, then FENCE_IN and FENCE_SUBMIT with it. */
	{
		struct drm_i915_gem_exec_object2 objects[1] = {
			{ .handle = batch, .offset = 0x200000, .flags = PINNED },
		};
		struct drm_i915_gem_execbuffer2 exec = {
			.buffers_ptr = (uintptr_t)objects, .buffer_count = 1,
			.batch_len = 8, .rsvd1 = ctx,
			.flags = ANV_FLAGS | I915_EXEC_FENCE_OUT,
			.rsvd2 = 0x12345678u,
		};
		int32_t fenceOut;
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_EXECBUFFER2_WR, &exec) == 0);
		fenceOut = (int32_t)(exec.rsvd2 >> 32);
		CHECK(fenceOut >= 0 && (uint32_t)exec.rsvd2 == 0x12345678u);
		/* It stands for that batch: into b, sequence and all. */
		got = b;
		CHECK(syncobj_fd_to_handle(fd, fenceOut, kImport, 0, &got) == 0);
		CHECK(last_op(fd, R5_GPU_SYNCOBJ_FENCE)->va == gSequence);
		exec.flags = ANV_FLAGS | I915_EXEC_FENCE_IN;
		exec.rsvd2 = (uint32_t)fenceOut;
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_EXECBUFFER2_WR, &exec) == 0);
		exec.flags = ANV_FLAGS | I915_EXEC_FENCE_SUBMIT;
		exec.rsvd2 = (uint32_t)fenceOut;
		CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_EXECBUFFER2_WR, &exec) == 0);
		close(fenceOut);
	}
	syncobj_destroy(fd, b, 0);
	gem_close(fd, batch);
	printf("ok sync files\n");
}


/* #pragma mark - 7. a driver of another interface version */


/* #5586: two files, one buffer. The importer hears about the exporter's
 * jobs: the one from before the export, the later ones, and not about work
 * submitted after it asked. A buffer nobody shares costs no call. */
static void
test_shared(int writer, int reader)
{
	struct drm_i915_gem_create a = { .size = 8192 };
	struct drm_i915_gem_create b = { .size = 8192 };
	struct drm_i915_gem_create batch = { .size = 8192 };
	struct drm_prime_handle out = { 0 };
	struct drm_prime_handle in = { 0 };
	struct drm_i915_gem_busy busy = { 0 };
	struct drm_i915_gem_wait wait = { 0 };
	struct drm_i915_gem_set_domain domain = { 0 };
	uint8_t token[R5_GPU_SHARE_TOKEN_BYTES];
	uint32_t id = 0;
	uint32_t importId = 0;
	int shareFd = -1;
	int mark;
	uint64_t early;
	uint64_t late;
	gJobsTracked = 1;
	CHECK(IOCTL(writer, DRM_IOCTL_I915_GEM_CREATE, &a) == 0);
	CHECK(IOCTL(writer, DRM_IOCTL_I915_GEM_CREATE, &b) == 0);
	CHECK(IOCTL(writer, DRM_IOCTL_I915_GEM_CREATE, &batch) == 0);
	struct drm_i915_gem_exec_object2 both[3] = {
		{ .handle = a.handle, .offset = 0x100000, .flags = PINNED },
		{ .handle = b.handle, .offset = 0x200000, .flags = PINNED },
		{ .handle = batch.handle, .offset = 0x300000, .flags = PINNED },
	};
	mark = gLogCount;
	CHECK(execbuf(writer, 0, both, 3, 8, ANV_FLAGS, NULL, 0) == 0);
	early = gSequence;
	CHECK(count_ops(mark, writer, R5_GPU_BO_FENCE) == 0);

	out.handle = a.handle;
	CHECK(IOCTL(writer, DRM_IOCTL_PRIME_HANDLE_TO_FD, &out) == 0);
	CHECK(r5_drm_fd_to_token(out.fd, token, &id) == 0);
	CHECK(r5_drm_token_to_fd(-1, token, 0, &shareFd, &importId) == 0);
	in.fd = shareFd;
	CHECK(IOCTL(reader, DRM_IOCTL_PRIME_FD_TO_HANDLE, &in) == 0);
	busy.handle = in.handle;
	/* the job from before the export */
	CHECK(IOCTL(reader, DRM_IOCTL_I915_GEM_BUSY, &busy) == 0 && busy.busy != 0);
	wait.bo_handle = in.handle;
	wait.timeout_ns = 0;
	FAILS_WITH(IOCTL(reader, DRM_IOCTL_I915_GEM_WAIT, &wait), ETIME);
	wait.timeout_ns = -1;
	CHECK(IOCTL(reader, DRM_IOCTL_I915_GEM_WAIT, &wait) == 0);
	CHECK(fake_done(early));
	CHECK(IOCTL(reader, DRM_IOCTL_I915_GEM_BUSY, &busy) == 0 && busy.busy == 0);

	/* later jobs name the one shared buffer, and only that one */
	mark = gLogCount;
	CHECK(execbuf(writer, 0, both, 3, 8, ANV_FLAGS, NULL, 0) == 0);
	late = gSequence;
	CHECK(count_ops(mark, writer, R5_GPU_BO_FENCE) == 1);
	CHECK(last_op(writer, R5_GPU_BO_FENCE)->handle == a.handle);
	CHECK(last_op(writer, R5_GPU_BO_FENCE)->waits == 1);
	CHECK(last_op(writer, R5_GPU_BO_FENCE)->va == late);
	CHECK(IOCTL(reader, DRM_IOCTL_I915_GEM_BUSY, &busy) == 0 && busy.busy != 0);
	/* the newest job is done first: the older one still counts */
	CHECK(execbuf(writer, 0, both, 3, 8, ANV_FLAGS, NULL, 0) == 0);
	gDone[gDoneCount++] = gSequence;
	CHECK(IOCTL(reader, DRM_IOCTL_I915_GEM_BUSY, &busy) == 0 && busy.busy != 0);
	/* two jobs open: SET_DOMAIN waits for both */
	CHECK(execbuf(writer, 0, both, 3, 8, ANV_FLAGS, NULL, 0) == 0);
	domain.handle = in.handle;
	domain.read_domains = I915_GEM_DOMAIN_CPU;
	CHECK(IOCTL(reader, DRM_IOCTL_I915_GEM_SET_DOMAIN, &domain) == 0);
	CHECK(fake_done(late) && fake_done(gSequence));
	CHECK(IOCTL(reader, DRM_IOCTL_I915_GEM_BUSY, &busy) == 0 && busy.busy == 0);

	/* the unshared buffer asks the kernel for nothing extra */
	mark = gLogCount;
	busy.handle = b.handle;
	CHECK(IOCTL(writer, DRM_IOCTL_I915_GEM_BUSY, &busy) == 0);
	CHECK(count_ops(mark, writer, R5_GPU_BO_FENCE) == 0);
	busy.handle = 200;
	FAILS_WITH(IOCTL(reader, DRM_IOCTL_I915_GEM_BUSY, &busy), ENOENT);
	gem_close(reader, in.handle);
	close(shareFd);
	close(out.fd);
	gem_close(writer, a.handle);
	gem_close(writer, b.handle);
	gem_close(writer, batch.handle);
	gJobsTracked = 0;
	printf("ok shared\n");
}


/* K14: a kernel of another major version reads sequence numbers
 * differently. Every call on its file fails with ENODEV, so Mesa leaves the
 * device alone; a new file on the same number is asked again. */
static void
test_api_version(int fd)
{
	struct drm_version version;
	struct drm_i915_gem_vm_control vm = { 0 };
	fake_open(fd, R5_GPU_VENDOR_INTEL);
	gFile[fd].api_major = R5_GPU_API_MAJOR - 1u;
	memset(&version, 0, sizeof(version));
	FAILS_WITH(IOCTL(fd, DRM_IOCTL_VERSION, &version), ENODEV);
	FAILS_WITH(IOCTL(fd, DRM_IOCTL_I915_GEM_VM_CREATE, &vm), ENODEV);
	gFile[fd].api_major = R5_GPU_API_MAJOR + 1u;
	memset(&version, 0, sizeof(version));
	FAILS_WITH(IOCTL(fd, DRM_IOCTL_VERSION, &version), ENODEV);
	fake_open(fd, R5_GPU_VENDOR_INTEL);
	memset(&version, 0, sizeof(version));
	CHECK(IOCTL(fd, DRM_IOCTL_VERSION, &version) == 0);
	CHECK(IOCTL(fd, DRM_IOCTL_I915_GEM_VM_CREATE, &vm) == 0 && vm.vm_id == 1);
	printf("ok api version\n");
}


static int
open_fake(uint32_t vendor)
{
	int fd = open("/dev/null", O_RDWR);
	CHECK(fd >= 0);
	fake_open(fd, vendor);
	return fd;
}


/* The state of the processor for video, as the kernel gives it. The library asks
 * once for each file. */
static void
test_huc(void)
{
	static const uint32_t kStates[] = { R5_GPU_INTEL_HUC_RUNS,
		R5_GPU_INTEL_HUC_FAILED };
	for (int i = 0; i < 2; i++) {
		int fd = open_fake(R5_GPU_VENDOR_INTEL);
		int value = -1;
		gHuc = kStates[i];
		CHECK(getparam(fd, I915_PARAM_HUC_STATUS, &value) == 0
			&& value == (i == 0));
	}
	gHuc = R5_GPU_INTEL_HUC_OFF;
}


int
main(void)
{
	int amd = open_fake(0x1002);
	int probe = open_fake(R5_GPU_VENDOR_INTEL);
	int device = open_fake(R5_GPU_VENDOR_INTEL);
	int refused = open_fake(R5_GPU_VENDOR_INTEL);
	int syncs = open_fake(R5_GPU_VENDOR_INTEL);

	test_vendors(amd, probe);
	test_probe(probe);
	test_device(device);
	test_refused(refused);
	test_reuse(refused);
	test_sync_files(syncs);
	test_shared(open_fake(R5_GPU_VENDOR_INTEL),
		open_fake(R5_GPU_VENDOR_INTEL));
	test_api_version(open_fake(R5_GPU_VENDOR_INTEL));
	test_huc();
	printf("PASS %d checks\n", gChecks);
	return 0;
}
