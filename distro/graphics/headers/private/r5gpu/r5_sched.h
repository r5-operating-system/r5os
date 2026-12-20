/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The decisions of the GPU work queue (K14, docs/design/GPU-SUBMIT-QUEUE.md),
 * without the kernel around them, so a host test can run them
 * (scripts/test-r5-sched.cpp). The kernel core keeps the jobs; a job type
 * here needs the fields live, written, owner and sched.
 */

#ifndef R5_SCHED_H
#define R5_SCHED_H

#include <stdint.h>

/* The struct version of r5_gpu_cs and r5_gpu_fence that carries scheduler
 * numbers (R5_GPU_SEQUENCE_VERSION in r5_gpu.h). */
static inline bool
r5_sched_version_ok(uint32_t version, uint32_t wanted)
{
	return version >= wanted;
}


/* Scheduler number sched is done when it was handed out and no live job
 * carries it: that job retired from the ring, or it ended without running.
 * 0 is always done. */
template<typename Job>
static inline bool
r5_sched_done(const Job* jobs, uint32_t count, uint64_t sched,
	uint64_t highest)
{
	if (sched == 0)
		return true;
	if (sched > highest)
		return false;
	for (uint32_t i = 0; i < count; i++) {
		if (jobs[i].live && jobs[i].sched == sched)
			return false;
	}
	return true;
}


/* True when any live job submitted at or before sched is still in flight.
 * Used for buffer parking: ending a newer queued job does not make buffers
 * referenced by an earlier running ring job safe to free (#5630). */
template<typename Job>
static inline bool
r5_sched_any_live_up_to(const Job* jobs, uint32_t count, uint64_t sched)
{
	if (sched == 0)
		return false;
	for (uint32_t i = 0; i < count; i++) {
		if (jobs[i].live && jobs[i].sched != 0 && jobs[i].sched <= sched)
			return true;
	}
	return false;
}


/* The oldest job of one file's queue (live, not on the ring yet), or -1.
 * A file's jobs go to the ring in the order CS_SUBMIT numbered them. */
template<typename Job, typename Owner>
static inline int32_t
r5_queue_head(const Job* jobs, uint32_t count, const Owner* owner)
{
	int32_t head = -1;
	for (uint32_t i = 0; i < count; i++) {
		if (!jobs[i].live || jobs[i].written || jobs[i].owner != owner)
			continue;
		if (head < 0 || jobs[i].sched < jobs[head].sched)
			head = (int32_t)i;
	}
	return head;
}


/* The binary wait point of a queued job, from CS_SUBMIT time: the syncobj's
 * submitted then, or one past its point when it had no fence yet. The
 * job's own signals raise submitted after this, so a job that waits for
 * and signals the same syncobj does not wait for itself. */
static inline uint64_t
r5_wait_at(uint64_t submitted, uint64_t point)
{
	return submitted != 0 ? submitted : point + 1;
}


enum {
	R5_QUEUE_WRITE = 0,		/* write the job to the ring now */
	R5_QUEUE_WAIT = 1,		/* leave it queued, look again later */
	R5_QUEUE_FAIL_WAIT = 2,	/* its waits were not met in time */
	R5_QUEUE_FAIL_ROOM = 3	/* the ring (or a VMID) stayed full */
};

/* One look at the head of a queue. waitsReady: every wait is met. room:
 * the ring has room for it (and, with its own page table, a VMID is
 * free). queued: when CS_SUBMIT queued it. *roomSince: when it first found
 * no room, 0 before that; this function sets it. waitLimit and roomLimit
 * are kFreeWaitUs and kRoomWaitUs, the limits CS_SUBMIT had before the
 * queue. */
static inline int
r5_queue_step(bool waitsReady, bool room, int64_t now, int64_t queued,
	int64_t* roomSince, int64_t waitLimit, int64_t roomLimit)
{
	if (!waitsReady) {
		if (now - queued >= waitLimit)
			return R5_QUEUE_FAIL_WAIT;
		return R5_QUEUE_WAIT;
	}
	if (room)
		return R5_QUEUE_WRITE;
	if (*roomSince == 0) {
		*roomSince = now != 0 ? now : 1;
		return R5_QUEUE_WAIT;
	}
	if (now - *roomSince >= roomLimit)
		return R5_QUEUE_FAIL_ROOM;
	return R5_QUEUE_WAIT;
}


#endif
