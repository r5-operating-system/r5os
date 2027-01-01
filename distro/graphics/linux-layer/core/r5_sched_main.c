/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Linux's scheduler of jobs as it is, for amdgpu and xe, with one thing more.
 *
 * Who stops a scheduler goes through its list of jobs without the lock of the list,
 * because nothing changes it then. But the end of a job asks whether the scheduler is
 * stopped, and puts the work that frees it in the queue after that. When the
 * scheduler stops between those two, the work runs all the same, and the list loses
 * a job under the hands of the other. In Linux the end of a job is an interrupt,
 * so that it takes a moment only. In R5 it is a thread, which can wait there for as
 * long as others have the processor. So here the work asks once more.
 * drm_sched_wqueue_start() puts it in the queue again.
 */


#include <drm/gpu_scheduler.h>

static int linux_sched_init(struct drm_gpu_scheduler* scheduler,
	const struct drm_sched_init_args* args);

#define drm_sched_init linux_sched_init
#include "scheduler/sched_main.c"
#undef drm_sched_init


static void
run_unless_stopped(struct work_struct* work)
{
	struct drm_gpu_scheduler* scheduler
		= container_of(work, struct drm_gpu_scheduler, work_run_job);

	if (!drm_sched_is_stopped(scheduler))
		drm_sched_run_job_work(work);
}


static void
free_unless_stopped(struct work_struct* work)
{
	struct drm_gpu_scheduler* scheduler
		= container_of(work, struct drm_gpu_scheduler, work_free_job);

	if (!drm_sched_is_stopped(scheduler))
		drm_sched_free_job_work(work);
}


int
drm_sched_init(struct drm_gpu_scheduler* scheduler,
	const struct drm_sched_init_args* args)
{
	int status = linux_sched_init(scheduler, args);

	/* a scheduler that was there already has R5's */
	if (status == 0 && scheduler->work_run_job.func == drm_sched_run_job_work) {
		scheduler->work_run_job.func = run_unless_stopped;
		scheduler->work_free_job.func = free_unless_stopped;
	}
	return status;
}
