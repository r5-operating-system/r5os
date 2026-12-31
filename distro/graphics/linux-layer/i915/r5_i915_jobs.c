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
#include "gt/intel_context.h"
#include "gt/intel_gpu_commands.h"
#include "gt/intel_gt.h"
#include "i915_drv.h"
#include "i915_request.h"

#include <r5_layer_haiku.h>

#include "r5_i915.h"
#include "r5_i915_card.h"
#include "r5_i915_private.h"


/*	How long a job may run, as in R5's own drivers. The time that it waits for the
	engine, or for another job, does not count. */
#define JOB_LIMIT	(10 * NSEC_PER_SEC)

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
		fences[count] = stand_in_for(wait->own.fence);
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


/* #pragma mark - the limit of a job */


/*	Whether this job ran longer than it may: twice after each other, because i915
	counts a moment double while a context leaves the engine. Not once more after
	that. The caller has the card's lock. */
static bool
runs_too_long(struct r5_core_fence* fence, struct intel_context* context)
{
	const u64 ran = intel_context_get_total_runtime_ns(context);
	bool before = fence->ranTooLong;

	if (!fence->hasTurn) {
		fence->hasTurn = true;
		fence->ranBefore = ran;
	}
	fence->ranTooLong = ran > fence->ranBefore
		&& ran - fence->ranBefore > JOB_LIMIT;
	return before && fence->ranTooLong;
}


/*	Whether an older job of the same context still has to end; then this one does
	not run yet. */
static bool
is_behind(const struct r5_core_card* card, struct r5_core_fence* fence)
{
	struct i915_gem_context* context = fence->context;

	list_for_each_entry_continue_reverse(fence, &card->jobs, link) {
		if (fence->context == context && !dma_fence_is_signaled(fence->own.fence))
			return true;
	}
	return false;
}


/*	Ends a job that ran too long. The processor on the card that hands out the jobs
	may end the same job by itself at that moment. i915_request_cancel() then switches
	the context on again, and a later job of it runs. So with that processor the
	context ends, as after a hang; the program has to make a new one anyway. */
static void
end_job(struct i915_gem_context* program, struct i915_request* request)
{
	struct intel_context* context = request->context;

	if (!intel_uc_uses_guc_submission(&context->engine->gt->uc)) {
		i915_request_cancel(request, -EINTR);
		return;
	}
	if (!i915_request_set_error_once(request, -EINTR))
		return;
	/* before the jobs behind it end: i915_fence_state() looks at it */
	atomic_inc(&program->guilty_count);
	intel_context_ban(context, request);
}


/*	Once a second while there are jobs. i915 knows how long each context was on an
	engine, and its jobs run one after the other. A job that lets nobody go first is
	not for this: i915 finds that by itself. */
void
i915_watch_jobs(struct work_struct* work)
{
	struct r5_core_card* card = container_of(work, struct r5_core_card,
		watch.work);
	struct i915_gem_context* program = NULL;
	struct i915_request* tooLong = NULL;
	struct r5_core_fence* fence;
	bool more = false;

	mutex_lock(&card->lock);
	list_for_each_entry(fence, &card->jobs, link) {
		struct i915_request* request = to_request(fence->own.fence);

		if (dma_fence_is_signaled(fence->own.fence))
			continue;
		more = true;
		/*	Until a job is done it keeps its context, and no context that was there
			goes before the unlock. One that has an error was ended already. */
		rcu_read_lock();
		if (!i915_request_completed(request) && !is_behind(card, fence)
				&& runs_too_long(fence, request->context) && tooLong == NULL
				&& READ_ONCE(request->fence.error) == 0
				&& kref_get_unless_zero(&request->context->ref)) {
			tooLong = i915_request_get(request);
			program = i915_gem_context_get(fence->context);
		}
		rcu_read_unlock();
	}
	if (more && !card->resting)
		schedule_delayed_work(&card->watch, HZ);
	mutex_unlock(&card->lock);

	if (tooLong != NULL) {
		struct intel_context* context = tooLong->context;

		if (!i915_request_completed(tooLong))
			end_job(program, tooLong);
		i915_request_put(tooLong);
		i915_gem_context_put(program);
		intel_context_put(context);
	}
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
		status = r5_drm_name_of(&file->own, &bo->own, &list[i].handle);
		if (status != 0)
			return status;
		list[i].offset = gen8_canonical_addr(mapping->va);
		list[i].flags = EXEC_OBJECT_PINNED | EXEC_OBJECT_SUPPORTS_48B_ADDRESS
			| EXEC_OBJECT_ASYNC;
		if (commands->gpu_va >= mapping->va
				&& commands->gpu_va - mapping->va < mapping->bytes) {
			/* i915 has 32 bits for the place of the commands */
			if (commands->gpu_va - mapping->va > U32_MAX)
				return -EINVAL;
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
submit(struct r5_core_file* file, const struct r5_core_job* job,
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
	/* i915 has 32 bits for the bytes, and 0 is "to the end of the buffer" */
	if (job->ibs[0].dwords == 0 || job->ibs[0].dwords > U32_MAX / 4)
		return R5_CORE_BAD_VALUE;
	context = file->ring[job->ring].context;
	exec.rsvd1 = file->ring[job->ring].number;
	exec.flags |= card->ring[job->ring].flags;
	exec.batch_len = job->ibs[0].dwords * 4;
	if (card->resting || r5_i915_gave_up(card->i915))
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
		status = r5_i915_execbuffer(&card->i915->drm, file->own.drm, &exec, list);
	} while (r5_drm_try_again(status));
	if (status != 0)
		goto out;
	fence->own.fence = drm_syncobj_fence_get(context->syncobj);
	fence->context = i915_gem_context_get(context);
	fence->card = card;
	mutex_lock(&card->lock);
	list_add_tail(&fence->link, &card->jobs);
	schedule_delayed_work(&card->watch, HZ);
	mutex_unlock(&card->lock);
	*_fence = fence;
	fence = NULL;

out:
	dma_fence_put(wait);
	kvfree(list);
	kfree(fence);
	return r5_drm_answer(status);
}


int
i915_submit(struct r5_core_file* file, const struct r5_core_job* job,
	struct r5_core_fence** _fence)
{
	int answer;

	/* for r5_i915_rest(): the shell gives one job at a time */
	mutex_lock(&file->card->submitting);
	answer = submit(file, job, _fence);
	mutex_unlock(&file->card->submitting);
	return answer;
}


int
i915_fence_state(struct r5_core_fence* fence)
{
	int status = dma_fence_get_status(fence->own.fence);

	if (status == 0)
		return R5_CORE_RUNS;
	if (status > 0)
		return R5_CORE_DONE;
	/*	-EINTR: it ran longer than a job may (i915_watch_jobs()). -EIO: it hung, or
		a job of the same context before it did; or the whole card was given up. */
	if (status == -EINTR || (status == -EIO
			&& atomic_read(&fence->context->guilty_count) != 0))
		return R5_CORE_GUILTY;
	return R5_CORE_INNOCENT;
}


void
i915_fence_hook(struct r5_core_fence* fence, void (*hook)(void* cookie),
	void* cookie)
{
	r5_drm_fence_hook(&fence->own, hook, cookie);
}


void
i915_fence_put(struct r5_core_fence* fence)
{
	struct r5_core_card* card = fence->card;

	mutex_lock(&card->lock);
	list_del(&fence->link);
	mutex_unlock(&card->lock);
	r5_drm_fence_put(&fence->own);
	i915_gem_context_put(fence->context);
	kfree(fence);
}
