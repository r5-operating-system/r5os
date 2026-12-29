/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test for the GPU work queue (r5_sched.h, K14 of
 * docs/design/GPU-SUBMIT-QUEUE.md). A small model of the kernel core: jobs
 * with scheduler numbers, one queue per file, a ring with a few places
 * that retires in ring order, and the pump that writes each file's oldest
 * job. Run from the repository root:
 *
 *   g++ -std=c++17 -Wall -Wextra -Werror \
 *     -Idistro/graphics/headers/private/r5gpu \
 *     scripts/test-r5-sched.cpp -o /tmp/test-r5-sched && /tmp/test-r5-sched
 *
 * Pass line: ok sched <n> cases. Fail line: fail sched <case>.
 */

#include "r5_sched.h"

#include <stdio.h>
#include <string.h>


static int sCases = 0;


static int
fail(const char* what)
{
	fprintf(stderr, "fail sched %s\n", what);
	return 1;
}


#define CHECK(cond, what) \
	do { \
		sCases++; \
		if (!(cond)) \
			return fail(what); \
	} while (0)


static const uint32_t kJobs = 16;
static const uint32_t kRing = 3;			/* places on the ring */
static const int64_t kWaitLimit = 15000000;	/* kFreeWaitUs */
static const int64_t kRoomLimit = 100000;	/* kRoomWaitUs */

struct File {
	bool		lost;
	uint64_t	retired;	/* the fence page's retired */
};

struct Sync {
	uint64_t	submitted;
	uint64_t	point;
};

struct Job {
	bool		live;
	bool		written;
	const File*	owner;
	uint64_t	sched;
	uint32_t	ring;		/* 0: this model has one ring */
	uint64_t	sequence;	/* the ring's number, once written */
	int64_t		queued;
	int64_t		roomSince;
	Sync*		wait;		/* one binary wait, or NULL */
	uint64_t	waitAt;
	Sync*		signal;		/* one binary signal, or NULL */
	uint64_t	signalPoint;
};

struct Model {
	Job			jobs[kJobs];
	uint64_t	highestSched;
	uint64_t	ringNext;	/* the next ring number */
	uint64_t	ringSeen;	/* the ring retired up to here */
	bool		ringStuck;	/* the GPU does not retire */
	int64_t		now;
	uint32_t	failed;
};


static uint32_t
ring_used(const Model& m)
{
	uint32_t used = 0;
	for (uint32_t i = 0; i < kJobs; i++) {
		if (m.jobs[i].live && m.jobs[i].written
			&& m.jobs[i].sequence > m.ringSeen)
			used++;
	}
	return used;
}


static bool
wait_ready(const Model& m, const Job& job)
{
	if (job.wait == NULL)
		return true;
	/* gpu_job_blocks() with before: an earlier live job that signals it */
	for (uint32_t i = 0; i < kJobs; i++) {
		const Job& other = m.jobs[i];
		if (!other.live || other.sched >= job.sched)
			continue;
		if (other.signal == job.wait)
			return false;
	}
	return job.wait->point >= job.waitAt;
}


/* gpu_job_end() */
static void
job_end(Model& m, Job& job, bool lost)
{
	if (job.signal != NULL && job.signalPoint > job.signal->point)
		job.signal->point = job.signalPoint;
	if (lost) {
		const_cast<File*>(job.owner)->lost = true;
		m.failed++;
	}
	job.live = false;
}


/* gpu_job_fail(): the job and the rest of its file's queue. */
static void
job_fail(Model& m, Job& job)
{
	const File* owner = job.owner;
	job_end(m, job, true);
	for (uint32_t i = 0; i < kJobs; i++) {
		if (m.jobs[i].live && !m.jobs[i].written && m.jobs[i].owner == owner)
			job_end(m, m.jobs[i], true);
	}
}


/* gpu_queue_pump() over the given files. */
static uint32_t
pump(Model& m, File* const* files, uint32_t fileCount)
{
	uint32_t written = 0;
	bool progress = true;
	while (progress) {
		progress = false;
		for (uint32_t f = 0; f < fileCount; f++) {
			int32_t index = r5_queue_head(m.jobs, kJobs, files[f], 0);
			if (index < 0)
				continue;
			Job& job = m.jobs[index];
			if (files[f]->lost) {
				job_fail(m, job);
				progress = true;
				continue;
			}
			int step = r5_queue_step(wait_ready(m, job),
				ring_used(m) < kRing, m.now, job.queued, &job.roomSince,
				kWaitLimit, kRoomLimit);
			if (step == R5_QUEUE_WAIT)
				continue;
			progress = true;
			if (step != R5_QUEUE_WRITE) {
				job_fail(m, job);
				continue;
			}
			job.written = true;
			job.sequence = ++m.ringNext;
			written++;
		}
	}
	return written;
}


/* CS_SUBMIT: number the job, queue it, write what can go now. */
static uint64_t
submit(Model& m, File* file, Sync* wait, Sync* signal, File* const* files,
	uint32_t fileCount)
{
	Job* job = NULL;
	for (uint32_t i = 0; i < kJobs && job == NULL; i++) {
		if (!m.jobs[i].live)
			job = &m.jobs[i];
	}
	if (job == NULL || file->lost)
		return 0;
	memset(job, 0, sizeof(*job));
	job->owner = file;
	job->sched = ++m.highestSched;
	job->queued = m.now;
	job->wait = wait;
	if (wait != NULL)
		job->waitAt = r5_wait_at(wait->submitted, wait->point);
	job->signal = signal;
	if (signal != NULL) {
		job->signalPoint = job->sched;
		if (job->signalPoint > signal->submitted)
			signal->submitted = job->signalPoint;
	}
	job->live = true;
	pump(m, files, fileCount);
	return job->sched;
}


/* r5_gpu_eop(): the ring retires one more job, in ring order. */
static void
retire_one(Model& m)
{
	if (m.ringStuck || m.ringSeen >= m.ringNext)
		return;
	m.ringSeen++;
	for (uint32_t i = 0; i < kJobs; i++) {
		Job& job = m.jobs[i];
		if (!job.live || !job.written || job.sequence > m.ringSeen)
			continue;
		if (job.signal != NULL && job.signalPoint > job.signal->point)
			job.signal->point = job.signalPoint;
		File* owner = const_cast<File*>(job.owner);
		if (job.sched > owner->retired)
			owner->retired = job.sched;
		job.live = false;
	}
}


static bool
done(const Model& m, uint64_t sched)
{
	return r5_sched_done(m.jobs, kJobs, sched, m.highestSched);
}


/* A full ring: CS_SUBMIT returns at once, the rest waits in the queue and
 * goes to the ring as places free up, in order. */
static int
test_full_ring()
{
	Model m;
	memset(&m, 0, sizeof(m));
	File a;
	memset(&a, 0, sizeof(a));
	File* files[] = { &a };
	uint64_t n[5];
	for (int i = 0; i < 5; i++)
		n[i] = submit(m, &a, NULL, NULL, files, 1);
	CHECK(n[0] == 1 && n[4] == 5, "full ring numbers");
	CHECK(ring_used(m) == kRing, "full ring places");
	CHECK(!done(m, 1) && !done(m, 5), "full ring nothing done");
	CHECK(!done(m, 6), "full ring number not handed out");
	CHECK(done(m, 0), "full ring 0 is done");
	retire_one(m);
	CHECK(done(m, 1) && !done(m, 2), "full ring first retired");
	CHECK(pump(m, files, 1) == 1, "full ring one written after retire");
	CHECK(a.retired == 1, "full ring fence page");
	for (int i = 0; i < 4; i++) {
		retire_one(m);
		pump(m, files, 1);
	}
	CHECK(done(m, 5) && a.retired == 5, "full ring all done");
	CHECK(m.failed == 0 && !a.lost, "full ring nothing failed");
	/* The ring stays full: after the room limit the head fails, with the
	 * rest of its file's queue, and the file is lost. */
	m.ringStuck = true;
	for (int i = 0; i < 5; i++)
		submit(m, &a, NULL, NULL, files, 1);
	CHECK(ring_used(m) == kRing, "stuck ring places");
	m.now += kRoomLimit / 2;
	pump(m, files, 1);
	CHECK(!a.lost, "stuck ring not yet");
	m.now += kRoomLimit;
	pump(m, files, 1);
	CHECK(a.lost && m.failed == 2, "stuck ring queued jobs fail");
	CHECK(done(m, 9) && done(m, 10), "stuck ring failed jobs are done");
	CHECK(!done(m, 6), "stuck ring written job still runs");
	CHECK(submit(m, &a, NULL, NULL, files, 1) == 0, "stuck ring lost file");
	return 0;
}


/* Two files: A's job waits for B's later job, so B's job reaches the ring
 * first. Scheduler numbers then finish out of order; each file's own
 * numbers still finish in order. */
static int
test_out_of_order()
{
	Model m;
	memset(&m, 0, sizeof(m));
	File a;
	File b;
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	File* files[] = { &a, &b };
	Sync s;
	memset(&s, 0, sizeof(s));
	/* A host signal gave s a fence earlier: submitted 1, point 0. */
	s.submitted = 1;
	uint64_t a1 = submit(m, &a, &s, NULL, files, 2);
	uint64_t a2 = submit(m, &a, NULL, NULL, files, 2);
	uint64_t b1 = submit(m, &b, NULL, NULL, files, 2);
	CHECK(a1 == 1 && a2 == 2 && b1 == 3, "out of order numbers");
	CHECK(!m.jobs[0].written && !m.jobs[1].written, "out of order A waits");
	CHECK(m.jobs[2].written, "out of order B goes first");
	retire_one(m);
	CHECK(done(m, b1) && !done(m, a1) && !done(m, a2),
		"out of order B done, A not");
	CHECK(b.retired == b1 && a.retired == 0, "out of order fence pages");
	s.point = 1;		/* the host signal arrives */
	CHECK(pump(m, files, 2) == 2, "out of order A written in order");
	CHECK(m.jobs[0].sequence < m.jobs[1].sequence, "out of order A ring order");
	retire_one(m);
	CHECK(done(m, a1) && !done(m, a2) && a.retired == a1,
		"out of order A first");
	retire_one(m);
	CHECK(done(m, a2) && a.retired == a2, "out of order A second");
	/* A job that waits for and signals the same binary syncobj (RADV's
	 * queue syncobj) does not wait for itself. */
	Sync q;
	memset(&q, 0, sizeof(q));
	q.submitted = a2;
	q.point = a2;
	uint64_t a3 = submit(m, &a, &q, &q, files, 2);
	CHECK(a3 != 0 && m.jobs[0].written, "own syncobj written at once");
	uint64_t a4 = submit(m, &a, &q, &q, files, 2);
	CHECK(!m.jobs[1].written, "own syncobj next waits for the one before");
	retire_one(m);
	pump(m, files, 2);
	CHECK(done(m, a3) && m.jobs[1].written, "own syncobj next written");
	retire_one(m);
	CHECK(done(m, a4) && q.point == a4, "own syncobj point");
	CHECK(m.failed == 0, "out of order nothing failed");
	return 0;
}


/* A queued job whose wait is never met fails after the wait limit: its
 * signal point is set (no waiter hangs), its file is lost with the rest of
 * its queue, and another file goes on. */
static int
test_late_failure()
{
	Model m;
	memset(&m, 0, sizeof(m));
	File a;
	File b;
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	File* files[] = { &a, &b };
	Sync never;
	Sync out;
	memset(&never, 0, sizeof(never));
	memset(&out, 0, sizeof(out));
	never.submitted = 7;
	uint64_t a1 = submit(m, &a, &never, &out, files, 2);
	uint64_t a2 = submit(m, &a, NULL, NULL, files, 2);
	CHECK(a1 != 0 && !done(m, a1) && !a.lost, "late failure queued");
	m.now += kWaitLimit - 1;
	pump(m, files, 2);
	CHECK(!a.lost, "late failure not yet");
	m.now += 1;
	uint64_t b1 = submit(m, &b, NULL, NULL, files, 2);
	CHECK(a.lost && m.failed == 2, "late failure lost with its queue");
	CHECK(done(m, a1) && done(m, a2), "late failure jobs are done");
	CHECK(out.point == a1, "late failure signal point set");
	CHECK(!b.lost && ring_used(m) == 1 && !done(m, b1),
		"late failure other file goes on");
	retire_one(m);
	CHECK(done(m, b1) && b.retired == b1, "late failure other file done");
	CHECK(submit(m, &a, NULL, NULL, files, 2) == 0,
		"late failure lost file refused");
	return 0;
}


/* Struct version 1 (ring numbers) is refused, version 2 taken. */
static int
test_version()
{
	CHECK(!r5_sched_version_ok(0, 2), "version 0");
	CHECK(!r5_sched_version_ok(1, 2), "version 1");
	CHECK(r5_sched_version_ok(2, 2), "version 2");
	CHECK(r5_wait_at(5, 3) == 5, "wait at submitted");
	CHECK(r5_wait_at(0, 3) == 4, "wait at no fence");
	int64_t since = 0;
	CHECK(r5_queue_step(true, true, 10, 0, &since, 100, 10) == R5_QUEUE_WRITE
		&& since == 0, "step write");
	CHECK(r5_queue_step(true, false, 10, 0, &since, 100, 10) == R5_QUEUE_WAIT
		&& since == 10, "step first full");
	CHECK(r5_queue_step(true, false, 20, 0, &since, 100, 10)
		== R5_QUEUE_FAIL_ROOM, "step room limit");
	since = 0;
	CHECK(r5_queue_step(true, false, 0, 0, &since, 100, 10) == R5_QUEUE_WAIT
		&& since != 0, "step full at time 0");
	CHECK(r5_queue_step(false, true, 99, 0, &since, 100, 10) == R5_QUEUE_WAIT,
		"step wait");
	CHECK(r5_queue_step(false, true, 100, 0, &since, 100, 10)
		== R5_QUEUE_FAIL_WAIT, "step wait limit");
	return 0;
}


/* More than one ring (video decoding, step A2). The core itself with two
 * rings is scripts/test-r5-rings.cpp. */
static int
test_rings()
{
	Job jobs[4];
	memset(jobs, 0, sizeof(jobs));
	File a = { false, 0 };
	File b = { false, 0 };
	for (uint32_t i = 0; i < 4; i++) {
		jobs[i].live = true;
		jobs[i].owner = &a;
		jobs[i].sched = 4 - i;		/* the slots are in no order */
		jobs[i].ring = i & 1;
	}
	/* Numbers 2 and 4 are on ring 0, 1 and 3 on ring 1. */
	CHECK(r5_queue_head(jobs, 4, &a, 0) == 2, "rings head of ring 0");
	CHECK(r5_queue_head(jobs, 4, &a, 1) == 3, "rings head of ring 1");
	CHECK(r5_queue_head(jobs, 4, &a, 2) == -1, "rings no head");
	CHECK(r5_queue_head(jobs, 4, &b, 0) == -1, "rings other file");
	jobs[3].written = true;
	CHECK(r5_queue_head(jobs, 4, &a, 1) == 1, "rings next head");
	CHECK(r5_ring_jobs(jobs, 4, 0) == 2 && r5_ring_jobs(jobs, 4, 1) == 2
		&& r5_ring_jobs(jobs, 4, 2) == 0, "rings jobs");

	/* The numbers of ring 0 retire first. */
	jobs[2].live = false;
	CHECK(r5_sched_retired(jobs, 4, &a, 2) == 0, "rings 1 still runs");
	jobs[0].live = false;
	CHECK(r5_sched_retired(jobs, 4, &a, 4) == 0, "rings 1 and 3 run");
	CHECK(r5_sched_retired(jobs, 4, &b, 4) == 4, "rings other file's own");
	uint64_t last[2] = { 4, 3 };
	CHECK(r5_sched_last(jobs, 4, last, 2, 4) == 3, "rings last is not done");
	jobs[3].live = false;
	CHECK(r5_sched_retired(jobs, 4, &a, 4) == 2, "rings up to the live one");
	jobs[1].live = false;
	CHECK(r5_sched_retired(jobs, 4, &a, 4) == 4, "rings all");
	CHECK(r5_sched_last(jobs, 4, last, 2, 4) == 4, "rings last of all");
	last[0] = 0;
	last[1] = 0;
	CHECK(r5_sched_last(jobs, 4, last, 2, 4) == 0, "rings no last");

	/* The kernel's own job on ring 0, and what may look like it. */
	Job kernel = jobs[0];
	kernel.live = true;
	kernel.ring = 0;
	kernel.owner = NULL;
	kernel.sequence = 7;
	CHECK(r5_sched_kernel_job(kernel, 7), "kernel job");
	CHECK(!r5_sched_kernel_job(kernel, 8), "kernel job other number");
	Job other = kernel;
	other.ring = 1;
	CHECK(!r5_sched_kernel_job(other, 7), "kernel job other ring");
	other = kernel;
	other.owner = &a;
	CHECK(!r5_sched_kernel_job(other, 7), "kernel job a program's");
	other = kernel;
	other.live = false;
	CHECK(!r5_sched_kernel_job(other, 7), "kernel job gone");

	CHECK(r5_ring_job_limit(0, 0, 64) == 64, "rings limit one ring");
	CHECK(r5_ring_job_limit(0, 1, 64) == 48, "rings limit ring 0");
	CHECK(r5_ring_job_limit(1, 1, 64) == R5_RING_JOBS, "rings limit ring 1");
	CHECK(r5_ring_job_limit(0, 3, 64) == 16, "rings limit three more");
	CHECK(r5_ring_job_limit(0, 9, 64) == R5_RING_JOBS, "rings limit floor");
	return 0;
}


/* The places for the sync objects of a job. */
static int
test_places()
{
	int objects[9] = {};
	int* list[8] = {};
	CHECK(r5_sync_place(list, 0, 8, &objects[0], true) == 0, "place first");
	for (uint32_t i = 0; i < 8; i++)
		list[i] = &objects[i];
	CHECK(r5_sync_place(list, 4, 8, &objects[8], true) == 4
		&& r5_sync_place(list, 8, 8, &objects[8], true) == -1,
		"place until it is full");
	CHECK(r5_sync_place(list, 3, 8, &objects[8], false) == 3
		&& r5_sync_place(list, 4, 8, &objects[8], false) == -1,
		"place kept for the owner");
	CHECK(r5_sync_place(list, 8, 8, &objects[6], false) == 6,
		"place it has already");
	list[2] = NULL;
	list[5] = NULL;
	CHECK(r5_sync_place(list, 8, 8, &objects[8], true) == 2
		&& r5_sync_place(list, 8, 8, &objects[6], true) == 6,
		"place of one that is gone");
	CHECK(r5_sync_place(list, 8, 8, &objects[8], false) == -1
		&& r5_sync_place(list, 5, 8, &objects[8], false) == -1
		&& r5_sync_place(list, 4, 8, &objects[8], false) == 2,
		"place counts what is free");
	return 0;
}


int
main()
{
	if (test_full_ring() != 0 || test_out_of_order() != 0
		|| test_late_failure() != 0 || test_version() != 0
		|| test_rings() != 0 || test_places() != 0)
		return 1;
	printf("ok sched %d cases\n", sCases);
	return 0;
}
