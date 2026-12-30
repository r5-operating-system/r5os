/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * amdgpu's amdgpu_cs.c as it is, and one more way in. Its own way in reads a job
 * from the memory of a program; R5's shell has it in the kernel. No call of a
 * program ends up in this file.
 *
 * amdgpu may make room for a buffer by waiting until a job is done. The shell
 * holds the lock of the card then, so here that says "busy" instead, and the
 * shell asks again later.
 */


#include <drm/ttm/ttm_bo.h>
#include <linux/uaccess.h>


static unsigned long
copy_from_kernel(void* to, const void* from, unsigned long size)
{
	memcpy(to, from, size);
	return 0;
}


static void*
copy_of(const void* from, size_t size)
{
	void* copy = kmemdup(from, size, GFP_KERNEL);

	return copy != NULL ? copy : ERR_PTR(-ENOMEM);
}


static int
validate_if_idle(struct ttm_buffer_object* bo, struct ttm_placement* placement,
	struct ttm_operation_ctx* how)
{
	how->no_wait_gpu = true;
	return ttm_bo_validate(bo, placement, how);
}


#undef copy_from_user
#undef memdup_array_user
#undef vmemdup_array_user
#define copy_from_user(to, from, size) \
	copy_from_kernel(to, (const void*)(uintptr_t)(from), size)
#define memdup_array_user(from, count, size) \
	copy_of((const void*)(uintptr_t)(from), size_mul(count, size))
#define vmemdup_array_user(from, count, size) \
	memdup_array_user(from, count, size)
#define ttm_bo_validate(bo, placement, how) \
	validate_if_idle(bo, placement, how)

#include "amdgpu_cs.c"

#include "r5_amdgpu_card.h"


/* as many pieces of commands as the shell takes in a job */
#define MAX_PIECES	8


/*	amdgpu keeps the fences of the last jobs of a context, and waits when the
	oldest of them still runs. */
static bool
is_full(struct amdgpu_ctx* context, struct drm_sched_entity* entity)
{
	struct amdgpu_ctx_entity* own = container_of(entity,
		struct amdgpu_ctx_entity, entity);
	struct dma_fence* oldest;
	bool full;

	spin_lock(&context->ring_lock);
	oldest = dma_fence_get(own->fences[own->sequence
		& (amdgpu_sched_jobs - 1)]);
	spin_unlock(&context->ring_lock);
	full = oldest != NULL && !dma_fence_is_signaled(oldest);
	dma_fence_put(oldest);
	return full;
}


/*	The rest of amdgpu_cs_ioctl(), with the list of buffers and the fences that
	are there already. */
static int
give_job(struct amdgpu_cs_parser* parser, union drm_amdgpu_cs* list,
	struct r5_core_file* file, const struct r5_core_job* job)
{
	const u32 kind = file->card->kind[job->ring];
	const bool video = file->card->engines.ring[job->ring].engine
		== R5_GPU_ENGINE_VIDEO_DEC;
	struct drm_sched_entity* entity;
	int status;
	u32 i;

	status = amdgpu_ctx_get_entity(parser->ctx, kind, 0, 0, &entity);
	if (status != 0)
		return status;
	if (video)
		r5_amdgpu_video_engine(file, kind, entity);
	if (is_full(parser->ctx, entity))
		return -EBUSY;

	status = amdgpu_cs_pass1(parser, list);
	if (status != 0)
		return status;
	status = amdgpu_cs_pass2(parser);
	if (status != 0)
		return status;
	for (i = 0; i < job->wait_count; i++) {
		status = amdgpu_sync_fence(&parser->sync, job->waits[i]->own.fence,
			GFP_KERNEL);
		if (status != 0)
			return status;
	}
	kref_get(&file->list->refcount);
	parser->bo_list = file->list;
	status = amdgpu_cs_parser_bos(parser, list);
	if (status != 0)
		return status;
	if (video) {
		status = r5_amdgpu_video_take(file, parser);
		if (status != 0)
			return status;
	}
	status = amdgpu_cs_patch_jobs(parser);
	if (status != 0)
		return status;
	status = amdgpu_cs_vm_handling(parser);
	if (status != 0)
		return status;
	status = amdgpu_cs_sync_rings(parser);
	if (status != 0)
		return status;
	return amdgpu_cs_submit(parser, list);
}


int
r5_amdgpu_cs(struct r5_core_file* file, const struct r5_core_job* job,
	struct dma_fence** _fence)
{
	struct drm_amdgpu_cs_chunk_ib pieces[MAX_PIECES] = {};
	struct drm_amdgpu_cs_chunk chunks[MAX_PIECES] = {};
	u64 places[MAX_PIECES];
	union drm_amdgpu_cs list = {};
	struct amdgpu_cs_parser parser;
	int status;
	u32 i;

	if (job->ib_count == 0 || job->ib_count > MAX_PIECES)
		return -EINVAL;
	for (i = 0; i < job->ib_count; i++) {
		if (job->ibs[i].dwords > U32_MAX / 4)
			return -EINVAL;
		pieces[i].ip_type = file->card->kind[job->ring];
		pieces[i].va_start = job->ibs[i].gpu_va;
		pieces[i].ib_bytes = job->ibs[i].dwords * 4;
		chunks[i].chunk_id = AMDGPU_CHUNK_ID_IB;
		chunks[i].length_dw = sizeof(pieces[i]) / 4;
		chunks[i].chunk_data = (uintptr_t)&pieces[i];
		places[i] = (uintptr_t)&chunks[i];
	}
	list.in.ctx_id = file->context;
	list.in.num_chunks = job->ib_count;
	list.in.chunks = (uintptr_t)places;

	if (amdgpu_ras_intr_triggered())
		return -EIO;
	status = amdgpu_cs_parser_init(&parser, file->card->amd, file->own.drm,
		&list);
	if (status != 0)
		return status;
	status = give_job(&parser, &list, file, job);
	if (status == 0) {
		*_fence = dma_fence_get(parser.fence);
		r5_amdgpu_video_sent(file, parser.fence);
	}
	amdgpu_cs_parser_fini(&parser);
	return status;
}
