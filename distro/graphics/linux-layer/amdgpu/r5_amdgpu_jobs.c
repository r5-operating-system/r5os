/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Contexts, jobs and fences of amdgpu under R5's shell; r5_amdgpu.c has the rest.
 */


#include "amdgpu.h"
#include "amdgpu_bo_list.h"
#include "amdgpu_ctx.h"

#include "r5_amdgpu_card.h"


struct old_context {
	struct list_head link;
	u32 number;
	struct dma_fence* last[R5_GPU_RING_MAX];
};


/* #pragma mark - contexts */


static bool
is_done(struct dma_fence** last)
{
	u32 i;

	for (i = 0; i < R5_GPU_RING_MAX; i++) {
		if (last[i] != NULL && !dma_fence_is_signaled(last[i]))
			return false;
	}
	return true;
}


void
amdgpu_last_put(struct dma_fence** last)
{
	u32 i;

	for (i = 0; i < R5_GPU_RING_MAX; i++) {
		dma_fence_put(last[i]);
		last[i] = NULL;
	}
}


static void
free_context(struct r5_core_file* file, u32 number)
{
	union drm_amdgpu_ctx call = {};

	call.in.op = AMDGPU_CTX_OP_FREE_CTX;
	call.in.ctx_id = number;
	amdgpu_ctx_ioctl(adev_to_drm(file->card->amd), &call, file->own.drm);
}


/*	amdgpu waits for the jobs of a context when that goes, and the shell holds the
	lock of the card. So one with jobs stays until they are done. "all": the file is
	closed next, and amdgpu then does this itself. */
void
amdgpu_old_contexts_put(struct r5_core_file* file, bool all)
{
	struct old_context* context;
	struct old_context* next;

	list_for_each_entry_safe(context, next, &file->old, link) {
		if (!all && !is_done(context->last))
			continue;
		list_del(&context->link);
		if (!all)
			free_context(file, context->number);
		amdgpu_last_put(context->last);
		kfree(context);
	}
}


/* Gives the file a context, in the place of the one that it has. */
int
amdgpu_new_context(struct r5_core_file* file)
{
	struct old_context* old = NULL;
	union drm_amdgpu_ctx call = {};
	int status;

	amdgpu_old_contexts_put(file, false);
	if (!is_done(file->last)) {
		old = kzalloc_obj(*old);
		if (old == NULL)
			return -ENOMEM;
	}
	call.in.op = AMDGPU_CTX_OP_ALLOC_CTX;
	call.in.priority = AMDGPU_CTX_PRIORITY_NORMAL;
	status = amdgpu_ctx_ioctl(adev_to_drm(file->card->amd), &call,
		file->own.drm);
	if (status != 0) {
		kfree(old);
		return status;
	}
	if (old != NULL) {
		old->number = file->context;
		memcpy(old->last, file->last, sizeof(old->last));
		memset(file->last, 0, sizeof(file->last));
		list_add(&old->link, &file->old);
	} else {
		amdgpu_last_put(file->last);
		if (file->context != 0)
			free_context(file, file->context);
	}
	file->context = call.out.alloc.ctx_id;
	return 0;
}


/* #pragma mark - jobs */


/* The caller has the card's lock. */
void
amdgpu_list_put(struct r5_core_file* file)
{
	if (file->list != NULL)
		amdgpu_bo_list_put(file->list);
	file->list = NULL;
}


static int
make_list(struct r5_core_file* file)
{
	struct drm_amdgpu_bo_list_entry* entries;
	struct amdgpu_bo_list* list;
	struct r5_drm_name* name;
	size_t count = 0;

	if (file->list != NULL)
		return 0;
	entries = kvcalloc(file->own.nameCount + 1, sizeof(*entries), GFP_KERNEL);
	if (entries == NULL)
		return -ENOMEM;
	list_for_each_entry(name, &file->own.names, ofFile)
		entries[count++].bo_handle = name->number;
	list = amdgpu_bo_list_create(file->card->amd, file->own.drm, entries,
		count);
	kvfree(entries);
	if (IS_ERR(list))
		return PTR_ERR(list);
	file->list = list;
	return 0;
}


int
amdgpu_submit(struct r5_core_file* file, const struct r5_core_job* job,
	struct r5_core_fence** _fence)
{
	struct r5_core_card* card = file->card;
	struct r5_core_fence* fence;
	int status;

	if (amdgpu_core_lost(card))
		return R5_CORE_LOST;
	/* the shell gives no ring that the facts do not have */
	if (job->ring >= card->engines.ring_count)
		return R5_CORE_NOT_SUPPORTED;
	fence = kzalloc_obj(*fence);
	if (fence == NULL)
		return R5_CORE_NO_MEMORY;
	mutex_lock(&card->lock);
	status = make_list(file);
	if (status == 0) {
		do {
			status = r5_amdgpu_cs(file, job, &fence->own.fence);
		} while (r5_drm_try_again(status));
	}
	mutex_unlock(&card->lock);
	if (status != 0) {
		kfree(fence);
		/* the card was reset and its memory is gone: a new context */
		return status == -ECANCELED ? R5_CORE_LOST : r5_drm_answer(status);
	}
	dma_fence_put(file->last[job->ring]);
	file->last[job->ring] = dma_fence_get(fence->own.fence);
	*_fence = fence;
	return R5_CORE_OK;
}


int
amdgpu_core_fence_state(struct r5_core_fence* fence)
{
	int status = dma_fence_get_status(fence->own.fence);

	if (status == 0)
		return R5_CORE_RUNS;
	if (status > 0)
		return R5_CORE_DONE;
	/*	-ETIME: the job that hung, when an engine or the card was reset for it.
		-ENODATA: the same, when ending its own work was enough. A later job of the
		same context has the same error. */
	return status == -ETIME || status == -ENODATA
		? R5_CORE_GUILTY : R5_CORE_INNOCENT;
}


void
amdgpu_core_fence_hook(struct r5_core_fence* fence, void (*hook)(void* cookie),
	void* cookie)
{
	r5_drm_fence_hook(&fence->own, hook, cookie);
}


void
amdgpu_core_fence_put(struct r5_core_fence* fence)
{
	r5_drm_fence_put(&fence->own);
	kfree(fence);
}
