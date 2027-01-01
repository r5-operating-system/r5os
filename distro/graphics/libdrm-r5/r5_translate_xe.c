/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The front end of the R5 DRM library for the cards that Intel's driver xe has:
 * graphics 20 and later, and Arc A (docs/design/GPU-LINUX-CORE.md, section 18).
 * It turns the calls that ANV makes to xe into calls of the R5 GPU interface
 * (r5_gpu.h). r5_translate.c sends every call of such a file here first. What this
 * file leaves (R5_DRM_PASS) is common to every vendor: VERSION, GET_CAP, SYNCOBJ_*,
 * PRIME_*, GEM_CLOSE.
 *
 * On xe a program says itself which buffer is at which address, and a job is an
 * address and nothing else. R5 has the same, so there is no list of buffers here. An
 * open file of R5 has one address space and one queue of jobs:
 *
 * - the one VM is the file's address space, and has number 1;
 * - every queue for jobs is the file's queue, so jobs of two queues of a program run
 *   after each other;
 * - a change of the addresses holds as soon as the call returns, because the kernel
 *   lets every later job wait for it. A queue for such changes is only a number, and
 *   what a change signals is signalled here. What it waits for is waited for here.
 *
 * Not there: memory of the program itself as a buffer, more than one engine, the
 * counters, protected content and the list of page faults. Each is refused as Linux
 * refuses it on a computer without it, so ANV turns it off. A program cannot map a
 * buffer with mmap(): ANV uses r5_bo_cpu_map() (distro/mesa/patches).
 */

#include "r5_translate.h"
#include "r5_translate_private.h"
#include "r5_gpu.h"

#include <drm.h>
#include "xe_drm.h"

#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>


#define R5_XE_NR(request) ((unsigned)(request) & 0xffu)
#define R5_XE_IS(nr, name) ((nr) == DRM_COMMAND_BASE + (name))

#define R5_XE_FDS 1024
#define R5_XE_QUEUES 64			/* numbers 1 to 64 */
#define R5_XE_VM 1u
#define R5_XE_PAGE 4096ull
#define R5_XE_EXTENSIONS 16		/* the longest chain that is walked */
#define R5_XE_SYNCS 1024		/* Linux: DRM_XE_MAX_SYNCS */
#define R5_XE_BINDS 65536u
/* The kernel's most waits, and signals, of one CS_SUBMIT (kMaxList). */
#define R5_XE_LIST 8
/* DRM_SCHED_PRIORITY_NORMAL. R5 has one priority, and more is not for programs. */
#define R5_XE_PRIORITY 1u
/* What a program can ask for in GEM_CREATE. xe numbers memory from 0. */
#define R5_XE_SYSTEM (1u << 0)
#define R5_XE_OWN (1u << 1)

enum { QUEUE_NONE, QUEUE_JOBS, QUEUE_ADDRESSES };

typedef struct {
	uint64_t		key;		/* r5_drm_file_key() when made */
	int			vm;
	uint8_t			queue[R5_XE_QUEUES + 1];
	uint64_t		last;		/* the last job of the file */
	/* what does not change, once it was asked */
	r5_gpu_info		info;
	r5_gpu_intel_xe_info	*block;
} r5_xe_file;


/* For the files of the team. Never held across a wait or a submit. */
static pthread_mutex_t sXeLock = PTHREAD_MUTEX_INITIALIZER;
static r5_xe_file *sXeFiles[R5_XE_FDS];


/* Locked. */
static r5_xe_file *
r5_xe_file_of(int fd)
{
	if (fd < 0 || fd >= R5_XE_FDS)
		return NULL;
	if (sXeFiles[fd] == NULL)
		sXeFiles[fd] = calloc(1, sizeof(r5_xe_file));
	return sXeFiles[fd];
}


/* The number fd may be another open file by now. Locked. */
static void
r5_xe_file_check(int fd, r5_xe_file *file)
{
	uint64_t key = r5_drm_file_key(fd);
	if (key == 0 || key == file->key)
		return;
	if (file->key != 0) {
		free(file->block);
		memset(file, 0, sizeof(*file));
	}
	file->key = key;
}


static int
r5_xe_info_now(int fd, r5_gpu_info *info)
{
	memset(info, 0, sizeof(*info));
	info->size = (uint32_t)sizeof(*info);
	info->version = 1;
	return r5_drm_call(fd, R5_GPU_GET_INFO, info, sizeof(*info));
}


/* The card's own block. It ends with a table that has another size on another
 * card, so its size is asked first. Locked. */
static int
r5_xe_info(int fd, r5_xe_file *file)
{
	r5_gpu_info info;
	r5_gpu_intel_xe_info *block;
	uint8_t *all;
	size_t bytes;
	int status;

	if (file->block != NULL)
		return 0;
	if (r5_xe_info_now(fd, &info) != 0)
		return -1;
	if (info.vendor != R5_GPU_VENDOR_INTEL
		|| info.vendor_block_version != R5_GPU_INTEL_XE_INFO_VERSION
		|| info.vendor_block_size < sizeof(*block))
		return r5_drm_fail(ENODEV);
	bytes = sizeof(info) + info.vendor_block_size;
	all = calloc(1, bytes);
	block = calloc(1, info.vendor_block_size);
	if (all == NULL || block == NULL) {
		free(all);
		free(block);
		return r5_drm_fail(ENOMEM);
	}
	memcpy(all, &info, sizeof(info));
	status = r5_drm_call(fd, R5_GPU_GET_INFO, all, bytes);
	memcpy(block, all + sizeof(info), info.vendor_block_size);
	free(all);
	if (status != 0) {
		free(block);
		return -1;
	}
	if (block->common.version != R5_GPU_INTEL_XE_INFO_VERSION
		|| block->table_bytes > info.vendor_block_size - sizeof(*block)) {
		free(block);
		return r5_drm_fail(ENODEV);
	}
	file->info = info;
	file->block = block;
	return 0;
}


/* #pragma mark - questions about the card */


/* A query with size 0 asks how much room the answer needs. */
static int
r5_xe_answer(struct drm_xe_device_query *query, const void *data, size_t bytes)
{
	if (query->size == 0) {
		query->size = (uint32_t)bytes;
		return 0;
	}
	if (query->size != bytes)
		return r5_drm_fail(EINVAL);
	if (query->data == 0)
		return r5_drm_fail(EFAULT);
	memcpy((void *)(uintptr_t)query->data, data, bytes);
	return 0;
}


/* The flags stay 0 for what R5 does not pass on: a program then does without the
 * hint (low latency, no compression, memory that may go). */
static int
r5_xe_query_config(const r5_xe_file *file, struct drm_xe_device_query *query)
{
	const r5_gpu_intel_xe_info *block = file->block;
	uint64_t room[(sizeof(struct drm_xe_query_config) + 7) / 8
		+ DRM_XE_QUERY_CONFIG_MAX_EXEC_QUEUE_PRIORITY + 1];
	struct drm_xe_query_config *config = (struct drm_xe_query_config *)room;

	memset(room, 0, sizeof(room));
	config->num_params = DRM_XE_QUERY_CONFIG_MAX_EXEC_QUEUE_PRIORITY + 1;
	config->info[DRM_XE_QUERY_CONFIG_REV_AND_DEVICE_ID]
		= block->common.device_id | (block->common.revision << 16);
	if (file->info.vram_bytes != 0)
		config->info[DRM_XE_QUERY_CONFIG_FLAGS]
			|= DRM_XE_QUERY_CONFIG_FLAG_HAS_VRAM;
	config->info[DRM_XE_QUERY_CONFIG_MIN_ALIGNMENT] = block->min_alignment;
	config->info[DRM_XE_QUERY_CONFIG_VA_BITS] = block->va_bits;
	config->info[DRM_XE_QUERY_CONFIG_MAX_EXEC_QUEUE_PRIORITY] = R5_XE_PRIORITY;
	return r5_xe_answer(query, room, sizeof(*config)
		+ config->num_params * sizeof(config->info[0]));
}


/* ANV takes what is used off the size, so it is never more than that. All of the
 * card's own memory that is in use counts as the part that the processor sees,
 * until that part is full. */
static int
r5_xe_query_memory(int fd, const r5_xe_file *file,
	struct drm_xe_device_query *query)
{
	struct {
		struct drm_xe_query_mem_regions	head;
		struct drm_xe_mem_region	region[2];
	} answer;
	struct drm_xe_mem_region *region = answer.region;
	r5_gpu_info now;
	uint32_t count = file->info.vram_bytes != 0 ? 2 : 1;

	if (r5_xe_info_now(fd, &now) != 0)
		return -1;
	memset(&answer, 0, sizeof(answer));
	answer.head.num_mem_regions = count;
	region[0].mem_class = DRM_XE_MEM_REGION_CLASS_SYSMEM;
	region[0].min_page_size = R5_XE_PAGE;
	region[0].total_size = now.gtt_bytes;
	region[0].used = now.gtt_usage < now.gtt_bytes
		? now.gtt_usage : now.gtt_bytes;
	if (count == 2) {
		uint64_t visible = file->block->visible_vram_bytes;
		region[1].mem_class = DRM_XE_MEM_REGION_CLASS_VRAM;
		region[1].instance = 1;
		region[1].min_page_size = file->block->min_alignment;
		region[1].total_size = now.vram_bytes;
		region[1].used = now.vram_usage < now.vram_bytes
			? now.vram_usage : now.vram_bytes;
		region[1].cpu_visible_size = visible;
		region[1].cpu_visible_used = region[1].used < visible
			? region[1].used : visible;
	}
	return r5_xe_answer(query, &answer,
		sizeof(answer.head) + count * sizeof(region[0]));
}


/* Only the part of the card that draws. The one for video has no engine here. */
static int
r5_xe_query_parts(const r5_xe_file *file, struct drm_xe_device_query *query)
{
	const r5_gpu_intel_xe_info *block = file->block;
	struct {
		struct drm_xe_query_gt_list	head;
		struct drm_xe_gt		gt;
	} answer;

	memset(&answer, 0, sizeof(answer));
	answer.head.num_gt = 1;
	answer.gt.type = DRM_XE_QUERY_GT_TYPE_MAIN;
	answer.gt.reference_clock = (uint32_t)file->info.timestamp_hz;
	answer.gt.near_mem_regions = R5_XE_SYSTEM;
	if (file->info.vram_bytes != 0) {
		answer.gt.near_mem_regions = R5_XE_OWN;
		answer.gt.far_mem_regions = R5_XE_SYSTEM;
	}
	answer.gt.ip_ver_major = block->graphics_major;
	answer.gt.ip_ver_minor = block->graphics_minor;
	answer.gt.ip_ver_rev = block->graphics_revision;
	return r5_xe_answer(query, &answer, sizeof(answer));
}


static uint8_t *
r5_xe_add_mask(uint8_t *to, uint16_t type, const void *mask, uint32_t bytes)
{
	struct drm_xe_query_topology_mask head;
	memset(&head, 0, sizeof(head));
	head.type = type;
	head.num_bytes = bytes;
	memcpy(to, &head, sizeof(head));
	memcpy(to + sizeof(head), mask, bytes);
	return to + sizeof(head) + bytes;
}


static int
r5_xe_query_topology(const r5_xe_file *file, struct drm_xe_device_query *query)
{
	const r5_gpu_intel_xe_info *block = file->block;
	uint8_t answer[4 * sizeof(struct drm_xe_query_topology_mask)
		+ sizeof(block->geometry_mask) + sizeof(block->compute_mask)
		+ sizeof(block->l3_mask) + sizeof(block->eu_mask)];
	uint8_t *end = answer;

	end = r5_xe_add_mask(end, DRM_XE_TOPO_DSS_GEOMETRY, block->geometry_mask,
		sizeof(block->geometry_mask));
	end = r5_xe_add_mask(end, DRM_XE_TOPO_DSS_COMPUTE, block->compute_mask,
		sizeof(block->compute_mask));
	if ((block->flags & R5_GPU_INTEL_XE_HAS_L3_MASK) != 0) {
		end = r5_xe_add_mask(end, DRM_XE_TOPO_L3_BANK, block->l3_mask,
			sizeof(block->l3_mask));
	}
	end = r5_xe_add_mask(end, (block->flags & R5_GPU_INTEL_XE_EU_SIMD16) != 0
		? DRM_XE_TOPO_SIMD16_EU_PER_DSS : DRM_XE_TOPO_EU_PER_DSS,
		block->eu_mask, sizeof(block->eu_mask));
	return r5_xe_answer(query, answer, (size_t)(end - answer));
}


static int
r5_xe_query_engines(struct drm_xe_device_query *query)
{
	struct {
		struct drm_xe_query_engines	head;
		struct drm_xe_engine		engine;
	} answer;

	memset(&answer, 0, sizeof(answer));
	answer.head.num_engines = 1;
	answer.engine.instance.engine_class = DRM_XE_ENGINE_CLASS_RENDER;
	return r5_xe_answer(query, &answer, sizeof(answer));
}


/* Neither Linux's guc->fw nor R5 has another branch than 0. The processor for video
 * does not run here. */
static int
r5_xe_query_firmware(const r5_xe_file *file, struct drm_xe_device_query *query)
{
	struct drm_xe_query_uc_fw_version answer;

	memset(&answer, 0, sizeof(answer));
	if (query->size == 0)
		return r5_xe_answer(query, &answer, sizeof(answer));
	if (query->size != sizeof(answer))
		return r5_drm_fail(EINVAL);
	if (query->data == 0)
		return r5_drm_fail(EFAULT);
	memcpy(&answer, (void *)(uintptr_t)query->data, sizeof(answer));
	if (answer.pad != 0 || answer.pad2 != 0 || answer.reserved != 0)
		return r5_drm_fail(EINVAL);
	if (answer.uc_type == XE_QUERY_UC_TYPE_HUC) {
		r5_drm_quiet();
		return r5_drm_fail(ENODEV);
	}
	if (answer.uc_type != XE_QUERY_UC_TYPE_GUC_SUBMISSION)
		return r5_drm_fail(EINVAL);
	answer.branch_ver = 0;
	answer.major_ver = file->block->submission_version[0];
	answer.minor_ver = file->block->submission_version[1];
	answer.patch_ver = file->block->submission_version[2];
	return r5_xe_answer(query, &answer, sizeof(answer));
}


static uint64_t
r5_xe_clock(int32_t clock)
{
	struct timespec now;
	if (clock_gettime((clockid_t)clock, &now) != 0)
		return 0;
	return (uint64_t)now.tv_sec * 1000000000ull + (uint64_t)now.tv_nsec;
}


static int
r5_xe_read(int fd, uint32_t offset, uint32_t *value)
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


/* The clock of the engine and that of the computer at one moment, as Linux's
 * hwe_read_timestamp() takes them. Not locked. */
static int
r5_xe_query_clock(int fd, struct drm_xe_device_query *query)
{
	struct drm_xe_query_engine_cycles answer;
	uint32_t high = 0;
	uint32_t low = 0;
	uint32_t before;
	uint32_t width = 64;
	int tries = 0;
	int status = 0;
	r5_xe_file *file;

	memset(&answer, 0, sizeof(answer));
	if (query->size == 0)
		return r5_xe_answer(query, &answer, sizeof(answer));
	if (query->size != sizeof(answer))
		return r5_drm_fail(EINVAL);
	if (query->data == 0)
		return r5_drm_fail(EFAULT);
	memcpy(&answer, (void *)(uintptr_t)query->data, sizeof(answer));
	if (answer.eci.engine_class != DRM_XE_ENGINE_CLASS_RENDER
		|| answer.eci.engine_instance != 0 || answer.eci.gt_id != 0
		|| r5_xe_clock(answer.clockid) == 0)
		return r5_drm_fail(EINVAL);
	pthread_mutex_lock(&sXeLock);
	file = r5_xe_file_of(fd);
	if (file == NULL)
		status = r5_drm_fail(ENOMEM);
	else if (r5_xe_info(fd, file) != 0)
		status = -1;
	else if (file->block->common.graphics_ver < 200)
		width = 36;
	pthread_mutex_unlock(&sXeLock);
	if (status != 0)
		return status;
	if (r5_xe_read(fd, R5_GPU_INTEL_REG_TIMESTAMP_HI, &high) != 0)
		return -1;
	do {
		uint64_t start = r5_xe_clock(CLOCK_MONOTONIC);
		before = high;
		answer.cpu_timestamp = r5_xe_clock(answer.clockid);
		if (r5_xe_read(fd, R5_GPU_INTEL_REG_TIMESTAMP, &low) != 0)
			return -1;
		answer.cpu_delta = r5_xe_clock(CLOCK_MONOTONIC) - start;
		if (r5_xe_read(fd, R5_GPU_INTEL_REG_TIMESTAMP_HI, &high) != 0)
			return -1;
	} while (high != before && tries++ < 2);
	answer.engine_cycles = (uint64_t)high << 32 | low;
	answer.width = width;
	return r5_xe_answer(query, &answer, sizeof(answer));
}


static int
r5_xe_query(int fd, struct drm_xe_device_query *query)
{
	r5_xe_file *file;
	int status;

	if (query->extensions != 0 || query->reserved[0] != 0
		|| query->reserved[1] != 0)
		return r5_drm_fail(EINVAL);
	switch (query->query) {
	case DRM_XE_DEVICE_QUERY_ENGINE_CYCLES:
		return r5_xe_query_clock(fd, query);
	case DRM_XE_DEVICE_QUERY_OA_UNITS:
	case DRM_XE_DEVICE_QUERY_EU_STALL:
	case DRM_XE_DEVICE_QUERY_PXP_STATUS:
		r5_drm_quiet();
		return r5_drm_fail(ENODEV);
	}

	pthread_mutex_lock(&sXeLock);
	file = r5_xe_file_of(fd);
	if (file == NULL)
		status = r5_drm_fail(ENOMEM);
	else if (r5_xe_info(fd, file) != 0)
		status = -1;
	else {
		switch (query->query) {
		case DRM_XE_DEVICE_QUERY_ENGINES:
			status = r5_xe_query_engines(query);
			break;
		case DRM_XE_DEVICE_QUERY_MEM_REGIONS:
			status = r5_xe_query_memory(fd, file, query);
			break;
		case DRM_XE_DEVICE_QUERY_CONFIG:
			status = r5_xe_query_config(file, query);
			break;
		case DRM_XE_DEVICE_QUERY_GT_LIST:
			status = r5_xe_query_parts(file, query);
			break;
		case DRM_XE_DEVICE_QUERY_HWCONFIG:
			status = r5_xe_answer(query, file->block + 1,
				file->block->table_bytes);
			break;
		case DRM_XE_DEVICE_QUERY_GT_TOPOLOGY:
			status = r5_xe_query_topology(file, query);
			break;
		case DRM_XE_DEVICE_QUERY_UC_FW_VERSION:
			status = r5_xe_query_firmware(file, query);
			break;
		default:
			status = r5_drm_fail(EINVAL);
		}
	}
	pthread_mutex_unlock(&sXeLock);
	return status;
}


/* #pragma mark - buffers */


static int
r5_xe_gem_create(int fd, struct drm_xe_gem_create *create)
{
	const uint32_t known = DRM_XE_GEM_CREATE_FLAG_DEFER_BACKING
		| DRM_XE_GEM_CREATE_FLAG_SCANOUT
		| DRM_XE_GEM_CREATE_FLAG_NEEDS_VISIBLE_VRAM
		| DRM_XE_GEM_CREATE_FLAG_NO_COMPRESSION;
	r5_xe_file *file;
	r5_gpu_bo bo;
	uint32_t regions = R5_XE_SYSTEM;
	uint64_t alignment = R5_XE_PAGE;
	int hidden = 0;
	int older = 0;
	int status = 0;

	pthread_mutex_lock(&sXeLock);
	file = r5_xe_file_of(fd);
	if (file == NULL)
		status = r5_drm_fail(ENOMEM);
	else if (r5_xe_info(fd, file) != 0)
		status = -1;
	else {
		alignment = file->block->min_alignment;
		older = file->block->common.graphics_ver < 200;
		if (file->info.vram_bytes != 0)
			regions |= R5_XE_OWN;
		hidden = file->block->visible_vram_bytes < file->info.vram_bytes;
	}
	pthread_mutex_unlock(&sXeLock);
	if (status != 0)
		return status;

	/* An extension asks for protected content, which is not there. */
	if (create->extensions != 0 || (create->flags & ~known) != 0
		|| create->pad[0] != 0 || create->pad[1] != 0 || create->pad[2] != 0
		|| create->reserved[0] != 0 || create->reserved[1] != 0
		|| create->placement == 0 || (create->placement & ~regions) != 0
		|| create->size == 0 || (create->size & (alignment - 1)) != 0
		|| (create->vm_id != 0 && create->vm_id != R5_XE_VM))
		return r5_drm_fail(EINVAL);
	if (create->cpu_caching != DRM_XE_GEM_CPU_CACHING_WC
		&& (create->cpu_caching != DRM_XE_GEM_CPU_CACHING_WB
			|| (create->placement & R5_XE_OWN) != 0
			|| (create->flags & DRM_XE_GEM_CREATE_FLAG_SCANOUT) != 0))
		return r5_drm_fail(EINVAL);
	if ((create->flags & DRM_XE_GEM_CREATE_FLAG_NEEDS_VISIBLE_VRAM) != 0
		&& (create->placement & R5_XE_OWN) == 0)
		return r5_drm_fail(EINVAL);
	if (older && (create->flags & DRM_XE_GEM_CREATE_FLAG_NO_COMPRESSION) != 0)
		return r5_drm_fail(EOPNOTSUPP);

	memset(&bo, 0, sizeof(bo));
	bo.size = (uint32_t)sizeof(bo);
	bo.version = 1;
	bo.bytes = create->size;
	if ((create->placement & R5_XE_OWN) != 0) {
		bo.domain = R5_GPU_DOMAIN_VRAM;
		if (hidden && (create->flags
				& DRM_XE_GEM_CREATE_FLAG_NEEDS_VISIBLE_VRAM) == 0)
			bo.flags = R5_GPU_BO_NO_CPU;
	} else {
		bo.domain = R5_GPU_DOMAIN_GTT;
		if (create->cpu_caching == DRM_XE_GEM_CPU_CACHING_WC)
			bo.flags = R5_GPU_BO_WC;
	}
	if (r5_drm_call(fd, R5_GPU_BO_CREATE, &bo, sizeof(bo)) != 0)
		return -1;
	create->handle = bo.handle;
	return 0;
}


/* #pragma mark - what a call waits for and signals */


/* Until the point is reached, also when it is not submitted yet. */
static int
r5_xe_wait(int fd, const struct drm_xe_sync *sync)
{
	uint64_t point = sync->type == DRM_XE_SYNC_TYPE_TIMELINE_SYNCOBJ
		? sync->timeline_value : 0;
	uint32_t handle = sync->handle;
	struct drm_syncobj_timeline_wait wait;
	memset(&wait, 0, sizeof(wait));
	wait.handles = (uintptr_t)&handle;
	wait.points = (uintptr_t)&point;
	wait.count_handles = 1;
	wait.timeout_nsec = INT64_MAX;
	wait.flags = DRM_SYNCOBJ_WAIT_FLAGS_WAIT_ALL
		| DRM_SYNCOBJ_WAIT_FLAGS_WAIT_FOR_SUBMIT;
	return r5_drm_ioctl_common(fd, DRM_IOCTL_SYNCOBJ_TIMELINE_WAIT, &wait,
		sizeof(wait));
}


/* Signalled when the job is done; 0: now. */
static int
r5_xe_signal(int fd, const struct drm_xe_sync *sync, uint64_t sequence)
{
	r5_gpu_syncobj_fence fence;
	memset(&fence, 0, sizeof(fence));
	fence.size = (uint32_t)sizeof(fence);
	fence.version = 1;
	fence.op = R5_GPU_SYNC_FENCE_SET;
	fence.handle = sync->handle;
	if (sync->type == DRM_XE_SYNC_TYPE_TIMELINE_SYNCOBJ)
		fence.point = sync->timeline_value;
	fence.sequence = sequence;
	return r5_drm_call(fd, R5_GPU_SYNCOBJ_FENCE, &fence, sizeof(fence));
}


/* A fence that is a number in memory is for programs that are not there on R5. */
static int
r5_xe_syncs_check(uint64_t address, uint32_t count)
{
	const struct drm_xe_sync *syncs = (const void *)(uintptr_t)address;
	uint32_t i;

	if (count > R5_XE_SYNCS)
		return r5_drm_fail(EINVAL);
	if (count != 0 && syncs == NULL)
		return r5_drm_fail(EFAULT);
	for (i = 0; i < count; i++) {
		const struct drm_xe_sync *sync = &syncs[i];
		if (sync->type == DRM_XE_SYNC_TYPE_USER_FENCE)
			return r5_drm_fail(EOPNOTSUPP);
		if (sync->extensions != 0
			|| (sync->flags & ~DRM_XE_SYNC_FLAG_SIGNAL) != 0
			|| sync->reserved[0] != 0 || sync->reserved[1] != 0
			|| (sync->type != DRM_XE_SYNC_TYPE_SYNCOBJ
				&& sync->type != DRM_XE_SYNC_TYPE_TIMELINE_SYNCOBJ)
			|| (sync->type == DRM_XE_SYNC_TYPE_TIMELINE_SYNCOBJ
				&& sync->timeline_value == 0))
			return r5_drm_fail(EINVAL);
		if (sync->handle == 0)
			return r5_drm_fail(ENOENT);
	}
	return 0;
}


static int
r5_xe_wait_all(int fd, const struct drm_xe_sync *syncs, uint32_t count)
{
	uint32_t i;
	for (i = 0; i < count; i++) {
		if ((syncs[i].flags & DRM_XE_SYNC_FLAG_SIGNAL) == 0
			&& r5_xe_wait(fd, &syncs[i]) != 0)
			return -1;
	}
	return 0;
}


static int
r5_xe_signal_all(int fd, const struct drm_xe_sync *syncs, uint32_t count,
	uint64_t sequence)
{
	int status = 0;
	uint32_t i;
	for (i = 0; i < count; i++) {
		if ((syncs[i].flags & DRM_XE_SYNC_FLAG_SIGNAL) != 0
			&& r5_xe_signal(fd, &syncs[i], sequence) != 0)
			status = -1;
	}
	return status;
}


/* #pragma mark - addresses */


static int
r5_xe_vm_create(int fd, struct drm_xe_vm_create *create)
{
	r5_xe_file *file;
	r5_gpu_ctx context;
	int err = 0;

	/* The spare page behind empty addresses comes with the card: before graphics 20
	 * the kernel always has it, and ANV asks for it. From 20 on there is none. */
	if (create->extensions != 0
		|| (create->flags & ~DRM_XE_VM_CREATE_FLAG_SCRATCH_PAGE) != 0
		|| create->reserved[0] != 0 || create->reserved[1] != 0)
		return r5_drm_fail(EINVAL);
	pthread_mutex_lock(&sXeLock);
	file = r5_xe_file_of(fd);
	if (file == NULL)
		err = ENOMEM;
	else {
		r5_xe_file_check(fd, file);
		if (file->vm)
			err = EBUSY;
		else if (r5_xe_info(fd, file) != 0)
			err = errno;
		else if (create->flags != 0 && file->block->common.graphics_ver >= 200)
			err = EINVAL;
	}
	if (err == 0) {
		memset(&context, 0, sizeof(context));
		context.size = (uint32_t)sizeof(context);
		context.version = 1;
		if (r5_drm_call(fd, R5_GPU_CTX_CREATE, &context, sizeof(context)) != 0)
			err = errno;
		else
			file->vm = 1;
	}
	pthread_mutex_unlock(&sXeLock);
	if (err != 0)
		return r5_drm_fail(err);
	create->vm_id = R5_XE_VM;
	return 0;
}


/* Nothing of the old one is in the next. */
static int
r5_xe_vm_destroy(int fd, struct drm_xe_vm_destroy *destroy)
{
	r5_xe_file *file;
	r5_gpu_ctx context;
	r5_gpu_va all;
	int status = 0;

	if (destroy->pad != 0 || destroy->reserved[0] != 0
		|| destroy->reserved[1] != 0)
		return r5_drm_fail(EINVAL);
	pthread_mutex_lock(&sXeLock);
	file = r5_xe_file_of(fd);
	if (file == NULL || !file->vm || destroy->vm_id != R5_XE_VM)
		status = r5_drm_fail(ENOENT);
	else if (r5_xe_info(fd, file) != 0)
		status = -1;
	else {
		memset(&all, 0, sizeof(all));
		all.size = (uint32_t)sizeof(all);
		all.version = 1;
		all.context = 1;
		all.gpu_va = file->info.va_offset;
		all.map_bytes = file->info.va_max - file->info.va_offset;
		status = r5_drm_call(fd, R5_GPU_VA_CLEAR, &all, sizeof(all));
		memset(&context, 0, sizeof(context));
		context.size = (uint32_t)sizeof(context);
		context.version = 1;
		context.context = 1;
		if (r5_drm_call(fd, R5_GPU_CTX_DESTROY, &context, sizeof(context)) != 0)
			status = -1;
		file->vm = 0;
	}
	pthread_mutex_unlock(&sXeLock);
	return status;
}


/* What was at an address before makes place, as on Linux. */
static int
r5_xe_bind_one(int fd, const struct drm_xe_vm_bind_op *bind)
{
	const uint32_t known = DRM_XE_VM_BIND_FLAG_READONLY
		| DRM_XE_VM_BIND_FLAG_IMMEDIATE | DRM_XE_VM_BIND_FLAG_NULL
		| DRM_XE_VM_BIND_FLAG_DUMPABLE;
	const int nothing = (bind->flags & DRM_XE_VM_BIND_FLAG_NULL) != 0;
	unsigned long op = R5_GPU_VA_CLEAR;
	r5_gpu_va call;

	if (bind->extensions != 0 || bind->pad != 0 || bind->pad2 != 0
		|| (bind->flags & ~known) != 0)
		return r5_drm_fail(EINVAL);
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = 1;
	call.context = 1;
	call.gpu_va = bind->addr;
	call.map_bytes = bind->range;
	switch (bind->op) {
	case DRM_XE_VM_BIND_OP_MAP:
		op = R5_GPU_VA_REPLACE;
		if (nothing != (bind->obj == 0) || (nothing && bind->obj_offset != 0))
			return r5_drm_fail(EINVAL);
		if (nothing) {
			call.flags = R5_GPU_VA_PRT;
			break;
		}
		call.handle = bind->obj;
		call.bo_offset = bind->obj_offset;
		call.flags = R5_GPU_VA_READ | R5_GPU_VA_EXEC | R5_GPU_VA_MEMORY_TYPE;
		if ((bind->flags & DRM_XE_VM_BIND_FLAG_READONLY) == 0)
			call.flags |= R5_GPU_VA_WRITE;
		call.memory_type = bind->pat_index;
		break;
	case DRM_XE_VM_BIND_OP_UNMAP:
		if (bind->obj != 0 || nothing)
			return r5_drm_fail(EINVAL);
		break;
	case DRM_XE_VM_BIND_OP_UNMAP_ALL:
		if (bind->obj == 0 || bind->addr != 0 || bind->range != 0 || nothing)
			return r5_drm_fail(EINVAL);
		/* everywhere the buffer is */
		op = R5_GPU_VA_UNMAP;
		call.handle = bind->obj;
		break;
	case DRM_XE_VM_BIND_OP_MAP_USERPTR:
		/* ANV takes "no memory" for a refusal, and every other answer for the
		 * loss of the card. */
		return r5_drm_fail(ENOMEM);
	default:
		return r5_drm_fail(EINVAL);
	}
	return r5_drm_call(fd, op, &call, sizeof(call));
}


/* The changes one by one. When one fails, those before it stay, and nothing is
 * signalled. */
static int
r5_xe_vm_bind(int fd, struct drm_xe_vm_bind *args)
{
	const struct drm_xe_sync *syncs = (const void *)(uintptr_t)args->syncs;
	const struct drm_xe_vm_bind_op *binds = &args->bind;
	r5_xe_file *file;
	uint32_t i;
	int known;

	if (args->extensions != 0 || args->pad != 0 || args->pad2 != 0
		|| args->reserved[0] != 0 || args->reserved[1] != 0
		|| args->num_binds > R5_XE_BINDS)
		return r5_drm_fail(EINVAL);
	if (args->num_binds > 1)
		binds = (const void *)(uintptr_t)args->vector_of_binds;
	if (binds == NULL)
		return r5_drm_fail(EFAULT);
	if (r5_xe_syncs_check(args->syncs, args->num_syncs) != 0)
		return -1;
	pthread_mutex_lock(&sXeLock);
	file = r5_xe_file_of(fd);
	known = file != NULL && file->vm && args->vm_id == R5_XE_VM
		&& (args->exec_queue_id == 0 || (args->exec_queue_id <= R5_XE_QUEUES
			&& file->queue[args->exec_queue_id] == QUEUE_ADDRESSES));
	pthread_mutex_unlock(&sXeLock);
	if (!known)
		return r5_drm_fail(ENOENT);

	if (r5_xe_wait_all(fd, syncs, args->num_syncs) != 0)
		return -1;
	for (i = 0; i < args->num_binds; i++) {
		if (r5_xe_bind_one(fd, &binds[i]) != 0)
			return -1;
	}
	return r5_xe_signal_all(fd, syncs, args->num_syncs, 0);
}


/* #pragma mark - queues and jobs */


static int
r5_xe_queue_create(int fd, struct drm_xe_exec_queue_create *create)
{
	/* ANV leaves "pad" of the place as it was, and Linux does not look */
	const struct drm_xe_engine_class_instance *place
		= (const void *)(uintptr_t)create->instances;
	uint64_t next = create->extensions;
	uint8_t kind = QUEUE_NONE;
	r5_xe_file *file;
	uint32_t number = 0;
	uint32_t i;
	int walked = 0;

	if (create->width != 1 || create->num_placements != 1
		|| (create->flags & ~DRM_XE_EXEC_QUEUE_LOW_LATENCY_HINT) != 0
		|| create->reserved[0] != 0 || create->reserved[1] != 0)
		return r5_drm_fail(EINVAL);
	if (place == NULL)
		return r5_drm_fail(EFAULT);
	if (place->engine_class == DRM_XE_ENGINE_CLASS_VM_BIND)
		kind = QUEUE_ADDRESSES;
	else if (place->engine_class == DRM_XE_ENGINE_CLASS_RENDER)
		kind = QUEUE_JOBS;
	if (kind == QUEUE_NONE || place->engine_instance != 0 || place->gt_id != 0)
		return r5_drm_fail(EINVAL);
	while (next != 0) {
		const struct drm_xe_ext_set_property *ext = (const void *)(uintptr_t)next;
		if (++walked > R5_XE_EXTENSIONS)
			return r5_drm_fail(E2BIG);
		if (ext->base.name != DRM_XE_EXEC_QUEUE_EXTENSION_SET_PROPERTY
			|| ext->base.pad != 0
			|| ext->property != DRM_XE_EXEC_QUEUE_SET_PROPERTY_PRIORITY)
			return r5_drm_fail(EINVAL);
		if (ext->value > R5_XE_PRIORITY)
			return r5_drm_fail(EPERM);
		next = ext->base.next_extension;
	}

	pthread_mutex_lock(&sXeLock);
	file = r5_xe_file_of(fd);
	if (file != NULL && file->vm && create->vm_id == R5_XE_VM) {
		for (i = 1; i <= R5_XE_QUEUES && number == 0; i++) {
			if (file->queue[i] == QUEUE_NONE)
				number = i;
		}
		file->queue[number] = kind;
		file->queue[0] = QUEUE_NONE;
	} else
		file = NULL;
	pthread_mutex_unlock(&sXeLock);
	if (file == NULL)
		return r5_drm_fail(ENOENT);
	if (number == 0)
		return r5_drm_fail(ENOSPC);
	create->exec_queue_id = number;
	return 0;
}


/* What kind it is; the file's last job in *last. */
static uint8_t
r5_xe_queue_kind(int fd, uint32_t number, uint64_t *last)
{
	uint8_t kind = QUEUE_NONE;
	r5_xe_file *file;
	pthread_mutex_lock(&sXeLock);
	file = r5_xe_file_of(fd);
	if (file != NULL && number <= R5_XE_QUEUES) {
		kind = file->queue[number];
		*last = file->last;
	}
	pthread_mutex_unlock(&sXeLock);
	return kind;
}


static int
r5_xe_queue_destroy(int fd, struct drm_xe_exec_queue_destroy *destroy)
{
	r5_xe_file *file;
	int known = 0;

	if (destroy->pad != 0 || destroy->reserved[0] != 0
		|| destroy->reserved[1] != 0)
		return r5_drm_fail(EINVAL);
	pthread_mutex_lock(&sXeLock);
	file = r5_xe_file_of(fd);
	if (file != NULL && destroy->exec_queue_id <= R5_XE_QUEUES) {
		known = file->queue[destroy->exec_queue_id] != QUEUE_NONE;
		file->queue[destroy->exec_queue_id] = QUEUE_NONE;
	}
	pthread_mutex_unlock(&sXeLock);
	return known ? 0 : r5_drm_fail(ENOENT);
}


/* ANV asks after every job whether the queue still runs. The fence page says so
 * without a call to the kernel. */
static int
r5_xe_queue_property(int fd, struct drm_xe_exec_queue_get_property *get)
{
	r5_gpu_info info;
	uint64_t last;

	if (get->extensions != 0 || get->reserved[0] != 0 || get->reserved[1] != 0
		|| get->property != DRM_XE_EXEC_QUEUE_GET_PROPERTY_BAN)
		return r5_drm_fail(EINVAL);
	if (r5_xe_queue_kind(fd, get->exec_queue_id, &last) == QUEUE_NONE)
		return r5_drm_fail(ENOENT);
	get->value = 0;
	if (r5_drm_fence_gone(fd) == 0)
		return 0;
	if (r5_xe_info_now(fd, &info) != 0)
		return -1;
	if ((info.capabilities & R5_GPU_CAP_LOST) != 0)
		get->value = DRM_XE_EXEC_QUEUE_BAN_REASON_GPU_HANG;
	return 0;
}


/* Without a job (num_batch_buffer 0) it asks for a signal when the last job is
 * done. */
static int
r5_xe_exec(int fd, struct drm_xe_exec *exec)
{
	const struct drm_xe_sync *syncs = (const void *)(uintptr_t)exec->syncs;
	r5_gpu_cs_sync waits[R5_XE_LIST];
	r5_gpu_cs_sync signals[R5_XE_LIST];
	uint32_t waitCount = 0;
	uint32_t signalCount = 0;
	r5_xe_file *file;
	r5_gpu_ib ib;
	r5_gpu_cs call;
	uint64_t last = 0;
	uint32_t i;
	int status = 0;

	if (exec->extensions != 0 || exec->num_batch_buffer > 1
		|| exec->pad[0] != 0 || exec->pad[1] != 0 || exec->pad[2] != 0
		|| exec->reserved[0] != 0 || exec->reserved[1] != 0)
		return r5_drm_fail(EINVAL);
	if (r5_xe_queue_kind(fd, exec->exec_queue_id, &last) != QUEUE_JOBS)
		return r5_drm_fail(ENOENT);
	if (r5_xe_syncs_check(exec->syncs, exec->num_syncs) != 0)
		return -1;
	if (exec->num_batch_buffer == 0) {
		if (r5_xe_wait_all(fd, syncs, exec->num_syncs) != 0)
			return -1;
		return r5_xe_signal_all(fd, syncs, exec->num_syncs, last);
	}

	/* What is too much for one call: a wait happens here, and a signal follows the
	 * job below. */
	for (i = 0; i < exec->num_syncs; i++) {
		const int signal = (syncs[i].flags & DRM_XE_SYNC_FLAG_SIGNAL) != 0;
		r5_gpu_cs_sync *to;
		if (signal ? signalCount == R5_XE_LIST : waitCount == R5_XE_LIST) {
			if (!signal && r5_xe_wait(fd, &syncs[i]) != 0)
				return -1;
			continue;
		}
		to = signal ? &signals[signalCount++] : &waits[waitCount++];
		memset(to, 0, sizeof(*to));
		to->handle = syncs[i].handle;
		if (syncs[i].type == DRM_XE_SYNC_TYPE_SYNCOBJ)
			to->flags = R5_GPU_CS_SYNC_BINARY;
		else
			to->point = syncs[i].timeline_value;
	}

	/* The commands say themselves where they end. The kernel looks whether there is
	 * something at the address of the first. */
	memset(&ib, 0, sizeof(ib));
	pthread_mutex_lock(&sXeLock);
	file = r5_xe_file_of(fd);
	if (file == NULL || r5_xe_info(fd, file) != 0)
		status = errno;
	else
		ib.gpu_va = exec->address & ((1ull << file->block->va_bits) - 1);
	pthread_mutex_unlock(&sXeLock);
	if (status != 0)
		return r5_drm_fail(status);
	ib.dwords = 2;
	memset(&call, 0, sizeof(call));
	call.size = (uint32_t)sizeof(call);
	call.version = R5_GPU_SEQUENCE_VERSION;
	call.context = 1;
	call.ib_count = 1;
	call.wait_count = waitCount;
	call.signal_count = signalCount;
	call.ibs = (uintptr_t)&ib;
	call.waits = (uintptr_t)waits;
	call.signals = (uintptr_t)signals;
	if (r5_drm_call(fd, R5_GPU_CS_SUBMIT, &call, sizeof(call)) != 0)
		return -1;
	r5_drm_note_submit(fd, call.sequence);
	pthread_mutex_lock(&sXeLock);
	if (file->last < call.sequence)
		file->last = call.sequence;
	pthread_mutex_unlock(&sXeLock);

	for (i = 0; i < exec->num_syncs; i++) {
		if ((syncs[i].flags & DRM_XE_SYNC_FLAG_SIGNAL) == 0)
			continue;
		if (signalCount > 0)
			signalCount--;
		else if (r5_xe_signal(fd, &syncs[i], call.sequence) != 0)
			status = -1;
	}
	return status;
}


/* #pragma mark - */


int
r5_xe_ioctl(int fd, unsigned long request, void *arg, size_t size)
{
	unsigned nr = R5_XE_NR(request);

	if (nr == R5_XE_NR(DRM_IOCTL_VERSION)) {
		/* The first call of every device: fd may be another file or card now. */
		pthread_mutex_lock(&sXeLock);
		if (fd >= 0 && fd < R5_XE_FDS && sXeFiles[fd] != NULL) {
			free(sXeFiles[fd]->block);
			sXeFiles[fd]->block = NULL;
			r5_xe_file_check(fd, sXeFiles[fd]);
		}
		pthread_mutex_unlock(&sXeLock);
		return R5_DRM_PASS;
	}
	if (nr < DRM_COMMAND_BASE || nr >= DRM_COMMAND_END)
		return R5_DRM_PASS;

#define R5_XE_CALL(name, type, function) \
	if (R5_XE_IS(nr, DRM_XE_##name)) { \
		r5_drm_ioctl_named("DRM_IOCTL_XE_" #name); \
		if (size < sizeof(struct type)) \
			return r5_drm_fail(EINVAL); \
		return function(fd, arg); \
	}
	R5_XE_CALL(DEVICE_QUERY, drm_xe_device_query, r5_xe_query)
	R5_XE_CALL(GEM_CREATE, drm_xe_gem_create, r5_xe_gem_create)
	R5_XE_CALL(VM_CREATE, drm_xe_vm_create, r5_xe_vm_create)
	R5_XE_CALL(VM_DESTROY, drm_xe_vm_destroy, r5_xe_vm_destroy)
	R5_XE_CALL(VM_BIND, drm_xe_vm_bind, r5_xe_vm_bind)
	R5_XE_CALL(EXEC_QUEUE_CREATE, drm_xe_exec_queue_create, r5_xe_queue_create)
	R5_XE_CALL(EXEC_QUEUE_DESTROY, drm_xe_exec_queue_destroy, r5_xe_queue_destroy)
	R5_XE_CALL(EXEC_QUEUE_GET_PROPERTY, drm_xe_exec_queue_get_property,
		r5_xe_queue_property)
	R5_XE_CALL(EXEC, drm_xe_exec, r5_xe_exec)
#undef R5_XE_CALL

	if (R5_XE_IS(nr, DRM_XE_VM_GET_PROPERTY)) {
		/* ENOENT would say that there is a list of page faults. */
		r5_drm_ioctl_named("DRM_IOCTL_XE_VM_GET_PROPERTY");
		r5_drm_quiet();
		return r5_drm_fail(EINVAL);
	}
	if (R5_XE_IS(nr, DRM_XE_OBSERVATION)) {
		r5_drm_ioctl_named("DRM_IOCTL_XE_OBSERVATION");
		r5_drm_quiet();
		return r5_drm_fail(ENODEV);
	}
	/* GEM_MMAP_OFFSET too: a program cannot use its answer on R5 */
	r5_drm_ioctl_named("DRM_IOCTL_XE");
	return r5_drm_fail(ENOSYS);
}
