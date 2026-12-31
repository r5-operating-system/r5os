/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_guc_submit.c as it is, with two things for Lunar Lake and Arc B
 * (r5_xe_safe.h).
 *
 * R5 asks GuC not to reset one engine (r5_xe_guc_ads.c), but the name of that request
 * speaks only of a job that does not stop. When GuC says that it did reset one, for
 * instance after a wrong address of a program, the whole half of the card is reset
 * right after it. So a second reset of one engine does not follow the first.
 *
 * And a hang is not the fault of those who wait. Without a reset of one engine a job
 * that hangs keeps it for up to ten seconds, so that the jobs behind it are too late as
 * well. All that is too late and the reset itself stand in one row. xe takes a queue
 * that has its turn there just before the reset for one that hangs, and that queue is
 * lost. Here it waits for the reset, which gives its jobs to the card again. A job that
 * had begun cannot begin again: its queue is lost, but not as the guilty one.
 */


#include "xe_guc_submit.h"

#include "xe_gpu_scheduler.h"
#include "xe_sched_job.h"
#include "xe_trace.h"

/* in the flags of a queue: only a reset for another one stopped it. xe has 0 to 7. */
#define R5_QUEUE_IS_INNOCENT	BIT(30)

static int sched_init(struct xe_gpu_scheduler* scheduler,
	const struct drm_sched_backend_ops* hooks,
	const struct xe_sched_backend_ops* xeHooks, struct workqueue_struct* submitQueue,
	uint32_t submissions, unsigned int hangLimit, long timeout,
	struct workqueue_struct* timeoutQueue, atomic_t* score, const char* name,
	struct device* device);
static void job_set_error(struct xe_sched_job* job, int error);
static void reset_bans(struct xe_sched_job* job);


#define xe_guc_exec_queue_reset_handler linux_xe_guc_exec_queue_reset_handler
#define xe_sched_init sched_init
#define xe_sched_job_set_error job_set_error
/* guc_exec_queue_stop() says this just before it bans the queue of a job */
#undef trace_xe_sched_job_ban
#define trace_xe_sched_job_ban(job) reset_bans(job)

#include "xe_guc_submit.c"

#undef xe_guc_exec_queue_reset_handler
#undef xe_sched_init
#undef xe_sched_job_set_error

#include "r5_xe_safe.h"


/*	Whether a job that is too late only waits: it did not begin, or its clock stands
	still since the last time. A job that hangs has the engine, and its clock runs. */
static bool
job_waits(struct xe_exec_queue* q, struct xe_sched_job* job)
{
	if (exec_queue_reset(q) || exec_queue_killed_or_banned_or_wedged(q))
		return false;
	return !xe_sched_job_started(job)
		|| lower_32_bits(xe_lrc_timestamp(q->lrc[0])) == job->sample_timestamp;
}


static enum drm_gpu_sched_stat
job_timed_out(struct drm_sched_job* drmJob)
{
	struct xe_sched_job* job = to_xe_sched_job(drmJob);
	struct xe_exec_queue* q = job->q;
	struct xe_guc* guc = exec_queue_to_guc(q);
	enum drm_gpu_sched_stat status;

	if (!r5_xe_is_safe_way(guc_to_xe(guc))
		|| drm_dev_is_unplugged(&guc_to_xe(guc)->drm) || !job_waits(q, job))
		return guc_exec_queue_timedout_job(drmJob);
	/* the reset is behind this in the row, and starts the queue again */
	if (xe_guc_read_stopped(guc))
		return DRM_GPU_SCHED_STAT_NO_HANG;

	status = guc_exec_queue_timedout_job(drmJob);

	/*	A reset was asked for in the middle of that, and the job has not ended: xe
		banned the queue and then left it to the reset. How often a job can come here is
		counted in guc_exec_queue_stop(), but not for xe's own queues; those stay as
		they are. */
	if ((q->flags & (EXEC_QUEUE_FLAG_KERNEL | EXEC_QUEUE_FLAG_VM)) == 0
		&& xe_guc_read_stopped(guc) && exec_queue_banned(q)
		&& !exec_queue_killed(q) && job->fence->error == 0) {
		q->guc->sched.base.timeout = guc_exec_queue_job_timeout(q);
		clear_exec_queue_banned(q);
	}
	return status;
}


static const struct drm_sched_backend_ops kSchedulerHooks = {
	.run_job = guc_exec_queue_run_job,
	.free_job = guc_exec_queue_free_job,
	.timedout_job = job_timed_out,
};


static int
sched_init(struct xe_gpu_scheduler* scheduler,
	const struct drm_sched_backend_ops* hooks,
	const struct xe_sched_backend_ops* xeHooks, struct workqueue_struct* submitQueue,
	uint32_t submissions, unsigned int hangLimit, long timeout,
	struct workqueue_struct* timeoutQueue, atomic_t* score, const char* name,
	struct device* device)
{
	/* the only one of this file; another that Linux adds is not replaced unseen */
	if (WARN_ON(hooks != &drm_sched_ops))
		return -EINVAL;
	return xe_sched_init(scheduler, &kSchedulerHooks, xeHooks, submitQueue,
		submissions, hangLimit, timeout, timeoutQueue, score, name, device);
}


static void
reset_bans(struct xe_sched_job* job)
{
	struct xe_exec_queue* q = job->q;

	/* the one that hung was banned before, when its time was up */
	if (r5_xe_is_safe_way(gt_to_xe(q->gt)) && !exec_queue_banned(q))
		q->flags |= R5_QUEUE_IS_INNOCENT;
}


/* -ETIME is for the job that hung (xe_core_fence_state() in r5_xe.c) */
static void
job_set_error(struct xe_sched_job* job, int error)
{
	struct xe_exec_queue* q = job->q;

	if (error == -ETIME && r5_xe_is_safe_way(gt_to_xe(q->gt))
		&& ((q->flags & R5_QUEUE_IS_INNOCENT) != 0 || !xe_sched_job_started(job)))
		error = -ECANCELED;
	xe_sched_job_set_error(job, error);
}


int
xe_guc_exec_queue_reset_handler(struct xe_guc* guc, u32* message, u32 length)
{
	int status = linux_xe_guc_exec_queue_reset_handler(guc, message, length);

	/* also when the message was no good: an engine was reset */
	if (r5_xe_is_safe_way(guc_to_xe(guc)))
		xe_gt_reset_async(guc_to_gt(guc));
	return status;
}
