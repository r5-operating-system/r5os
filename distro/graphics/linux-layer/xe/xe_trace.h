/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In the place of Linux's file of this name, which is GPL and was not opened.
 * There it tells Linux's log of events what xe does; R5 has no such log. Written
 * from the calls in the files of xe that are MIT. A macro takes whatever such a
 * call hands over and looks at none of it.
 */
#ifndef R5_XE_TRACE_H
#define R5_XE_TRACE_H


/* what the callers count on this header for */
#include <linux/types.h>

#include "xe_exec_queue_types.h"
#include "xe_gpu_scheduler_types.h"
#include "xe_guc_exec_queue_types.h"
#include "xe_sched_job.h"
#include "xe_tlb_inval_types.h"
#include "xe_vm.h"


/* the compiler still sees every argument, so that none is "not used" */
static inline void
r5_xe_no_trace(int first, ...)
{
}


#define R5_XE_NO_TRACE(...)	r5_xe_no_trace(0, __VA_ARGS__)


#define trace_xe_eu_stall_data_read(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_cgp_context_error(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_cleanup_entity(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_close(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_create(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_create_multi_queue(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_deregister(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_deregister_done(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_destroy(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_kill(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_memory_cat_error(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_reach_max_job_count(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_register(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_reset(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_resubmit(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_scheduling_disable(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_scheduling_done(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_scheduling_enable(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_stop(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_exec_queue_submit(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_guc_uncorrectable_error(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_hw_fence_create(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_hw_fence_signal(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_hw_fence_try_signal(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_pm_resume(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_pm_runtime_get(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_pm_runtime_get_ioctl(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_pm_runtime_put(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_pm_runtime_resume(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_pm_runtime_suspend(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_pm_suspend(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_reg_rw(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_sched_job_ban(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_sched_job_create(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_sched_job_exec(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_sched_job_free(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_sched_job_run(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_sched_job_set_error(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_sched_job_timedout(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_sched_msg_add(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_sched_msg_recv(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_tlb_inval_fence_recv(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_tlb_inval_fence_send(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_tlb_inval_fence_signal(...)	R5_XE_NO_TRACE(__VA_ARGS__)
#define trace_xe_tlb_inval_fence_timeout(...)	R5_XE_NO_TRACE(__VA_ARGS__)


#endif	/* R5_XE_TRACE_H */
