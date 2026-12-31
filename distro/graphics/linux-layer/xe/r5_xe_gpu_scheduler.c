/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_gpu_scheduler.c as it is, with another way to stop a queue of jobs.
 *
 * xe stops the work of a queue first, and then waits for the work with its letters.
 * When the small processor does not answer such a letter, that work gives up after 5
 * seconds and starts the queue again (disable_scheduling_deregister()). A
 * card that is lost is given up at just that time. xe then goes through the jobs of
 * a queue that it takes for stopped, while others are freed.
 */


#include "xe_gpu_scheduler.h"

static void linux_submission_stop(struct xe_gpu_scheduler* scheduler);

#define xe_sched_submission_stop linux_submission_stop
#define xe_sched_fini linux_sched_fini
static __maybe_unused void linux_sched_fini(struct xe_gpu_scheduler* scheduler);
#include "xe_gpu_scheduler.c"
#undef xe_sched_submission_stop
#undef xe_sched_fini


void
xe_sched_submission_stop(struct xe_gpu_scheduler* scheduler)
{
	/* the work with the letters is not queued again while the queue is stopped */
	do {
		linux_submission_stop(scheduler);
	} while (!drm_sched_is_stopped(&scheduler->base));
}


void
xe_sched_fini(struct xe_gpu_scheduler* scheduler)
{
	xe_sched_submission_stop(scheduler);
	drm_sched_fini(&scheduler->base);
}
