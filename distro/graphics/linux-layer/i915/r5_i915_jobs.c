/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Jobs and fences of i915 under R5's shell; r5_i915.c has the rest.
 */


#include <drm/drm_file.h>
#include <drm/drm_syncobj.h>
#include <drm/i915_drm.h>
#include <linux/dma-fence.h>
#include <linux/dma-fence-array.h>

#include "gem/i915_gem_context.h"
#include "gem/i915_gem_ioctls.h"
#include "gt/intel_gpu_commands.h"
#include "gt/intel_gt.h"
#include "i915_drv.h"

#include <r5_layer_haiku.h>

#include "r5_i915.h"
#include "r5_i915_card.h"
#include "r5_i915_private.h"


/*	Stands for a fence of another file. i915 gives the error of a fence to the job
	that waits for it, and does not run that job. In R5 a program does not pay for
	the mistake of another one. */
struct stand_in {
	struct dma_fence fence;
	struct dma_fence_cb callback;
	struct dma_fence* real;
	spinlock_t lock;
};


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
wait_fence(const struct i915_gem_context* context,
	const struct r5_core_job* job)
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
		if (wait->context == context)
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


int
i915_submit(struct r5_core_file* file, const struct r5_core_job* job,
	struct r5_core_fence** _fence)
{
	struct r5_core_card* card = file->card;
	struct i915_gem_context* context;
	struct drm_i915_gem_execbuffer2 exec = {
		.buffer_count = job->mapping_count,
		.flags = I915_EXEC_NO_RELOC | I915_EXEC_BATCH_FIRST,
	};
	struct drm_i915_gem_exec_object2* list;
	struct r5_core_fence* fence;
	struct dma_fence* wait;
	int status;

	/* the shell refused these already (max_ibs, and its list of rings) */
	if (job->ib_count != 1)
		return R5_CORE_NOT_SUPPORTED;
	if (job->ring >= card->ringCount)
		return R5_CORE_BAD_VALUE;
	context = file->ring[job->ring].context;
	exec.rsvd1 = file->ring[job->ring].number;
	exec.flags |= card->ring[job->ring].flags;
	exec.batch_len = job->ibs[0].dwords * 4;
	if (intel_gt_is_wedged(to_gt(card->i915)))
		return R5_CORE_LOST;

	fence = kzalloc_obj(*fence);
	list = kvcalloc(job->mapping_count + 1, sizeof(*list), GFP_KERNEL);
	wait = wait_fence(context, job);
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
	drm_syncobj_replace_fence(context->syncobj, wait);
	do {
		status = r5_i915_execbuffer(&card->i915->drm, file->drm, &exec, list);
	} while (try_again(status));
	if (status != 0)
		goto out;
	fence->fence = drm_syncobj_fence_get(context->syncobj);
	fence->context = i915_gem_context_get(context);
	*_fence = fence;
	fence = NULL;

out:
	dma_fence_put(wait);
	kvfree(list);
	kfree(fence);
	return to_answer(status);
}


int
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


void
i915_fence_hook(struct r5_core_fence* fence, void (*hook)(void* cookie),
	void* cookie)
{
	fence->hook = hook;
	fence->cookie = cookie;
	if (dma_fence_add_callback(fence->fence, &fence->callback, fence_done)
			!= 0)
		hook(cookie);
}


void
i915_fence_put(struct r5_core_fence* fence)
{
	if (fence->hook != NULL)
		dma_fence_remove_callback(fence->fence, &fence->callback);
	dma_fence_put(fence->fence);
	i915_gem_context_put(fence->context);
	kfree(fence);
}
