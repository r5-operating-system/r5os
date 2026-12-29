/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The decisions of the GPU work queue (K14, docs/design/GPU-SUBMIT-QUEUE.md),
 * without the kernel around them, so a host test can run them
 * (scripts/test-r5-sched.cpp). The kernel core keeps the jobs; a job type
 * here needs the fields live, written, owner, sched and ring.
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


/* The oldest job of one file's queue for one ring (live, not on the ring
 * yet), or -1. A file has a queue per ring; its jobs for a ring go there in
 * the order CS_SUBMIT numbered them. Between two rings only sync objects
 * give an order. */
template<typename Job, typename Owner>
static inline int32_t
r5_queue_head(const Job* jobs, uint32_t count, const Owner* owner,
	uint32_t ring)
{
	int32_t head = -1;
	for (uint32_t i = 0; i < count; i++) {
		if (!jobs[i].live || jobs[i].written || jobs[i].owner != owner
			|| jobs[i].ring != ring)
			continue;
		if (head < 0 || jobs[i].sched < jobs[head].sched)
			head = (int32_t)i;
	}
	return head;
}


/* The fence page's retired: every job of the file up to this number is
 * done. finished is the highest number of the file's jobs that retired. On
 * one ring that is the answer; with two rings a later job can retire first,
 * and then the answer stops before the oldest job that is still live. */
template<typename Job, typename Owner>
static inline uint64_t
r5_sched_retired(const Job* jobs, uint32_t count, const Owner* owner,
	uint64_t finished)
{
	uint64_t lowest = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (!jobs[i].live || jobs[i].owner != owner || jobs[i].sched == 0)
			continue;
		if (lowest == 0 || jobs[i].sched < lowest)
			lowest = jobs[i].sched;
	}
	if (lowest == 0 || finished < lowest)
		return finished;
	return lowest - 1;
}


/* One number that stands for a file's last job on each ring (numbers, 0
 * for none): the highest one that is not done yet, or the highest of all
 * when every one is done. A reader that asks again after each wait ends
 * with all of them done. */
template<typename Job>
static inline uint64_t
r5_sched_last(const Job* jobs, uint32_t count, const uint64_t* numbers,
	uint32_t rings, uint64_t highest)
{
	uint64_t last = 0;
	uint64_t running = 0;
	for (uint32_t i = 0; i < rings; i++) {
		if (numbers[i] > last)
			last = numbers[i];
		if (numbers[i] > running
			&& !r5_sched_done(jobs, count, numbers[i], highest))
			running = numbers[i];
	}
	return running != 0 ? running : last;
}


/* Whether a place in the job table still holds the kernel's own job on ring 0
 * with this ring sequence. Each ring has its own numbers and the place may
 * have gone to another job, so the number alone does not say so. */
template<typename Job>
static inline bool
r5_sched_kernel_job(const Job& job, uint64_t sequence)
{
	return job.live && job.ring == 0 && job.owner == nullptr
		&& job.sequence == sequence;
}


/* The live jobs of all files on one ring. */
template<typename Job>
static inline uint32_t
r5_ring_jobs(const Job* jobs, uint32_t count, uint32_t ring)
{
	uint32_t live = 0;
	for (uint32_t i = 0; i < count; i++) {
		if (jobs[i].live && jobs[i].ring == ring)
			live++;
	}
	return live;
}


/* How many of the device's maxJobs live jobs one ring may have. others: the
 * usable rings next to ring 0. Each of those has R5_RING_JOBS places of its
 * own, and ring 0 has the rest, so neither can take the other's. Without
 * another ring, ring 0 has them all. */
#define R5_RING_JOBS 16u

static inline uint32_t
r5_ring_job_limit(uint32_t ring, uint32_t others, uint32_t maxJobs)
{
	if (ring != 0)
		return R5_RING_JOBS;
	if (others * R5_RING_JOBS >= maxJobs)
		return R5_RING_JOBS;
	return maxJobs - others * R5_RING_JOBS;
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


/* The sync objects that a job signals: those of its CS_SUBMIT, and
 * R5_JOB_FOLLOWERS that joined it later (SYNCOBJ_TRANSFER, SYNCOBJ_FENCE).
 * Only the file that gave the job may take the last R5_JOB_OWN_PLACES. */
#define R5_JOB_FOLLOWERS 8u
#define R5_JOB_OWN_PLACES 4u

/* Where sync goes in the list syncs of a job, which has places entries, of
 * which count were used: the place it has already, the first one whose object
 * is gone (NULL), the next one, or -1 when there is none for it. own: the
 * object is of the file that gave the job. */
template<typename Sync>
static inline int32_t
r5_sync_place(Sync* const* syncs, uint32_t count, uint32_t places,
	const Sync* sync, bool own)
{
	int32_t place = -1;
	uint32_t free = places - count;
	for (uint32_t i = 0; i < count; i++) {
		if (syncs[i] == sync)
			return (int32_t)i;
		if (syncs[i] != nullptr)
			continue;
		free++;
		if (place < 0)
			place = (int32_t)i;
	}
	if (free == 0 || (!own && free <= R5_JOB_OWN_PLACES))
		return -1;
	return place >= 0 ? place : (int32_t)count;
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
