/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Jobs: the queue in front of the core, and what happens when one is done.
 *
 * A program may give a job that waits for something nobody has submitted yet.
 * The core cannot keep such a job, so it stays here, and everything that the
 * file gives for the same ring after it. What has been submitted is the core's
 * to wait for.
 */


#include "Shell.h"

#include <errno.h>
#include <string.h>

#include <kernel.h>
#include <KernelExport.h>


namespace R5Shell {


/*!	For the log: what _CheckJob() found. */
static const char*
why_not(status_t status)
{
	return status == B_BAD_VALUE ? "size or place of the commands" : "mapped";
}


status_t
Card::_Submit(File* file, void* buffer, size_t length)
{
	if (_Gone(file))
		return _Refuse("CS_SUBMIT", "lost", ECANCELED);
	r5_gpu_cs in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return _Refuse("CS_SUBMIT", "copy", status);
	if (_OldVersion(file, "CS_SUBMIT", in.version))
		return B_MISMATCHED_VALUES;
	if (in.context != 1 || !_RingUsable(in.ring))
		return _Refuse("CS_SUBMIT", "context", B_BAD_VALUE);
	if (in.ib_count == 0 || in.ib_count > kMaxList
		|| in.wait_count > kMaxList || in.signal_count > kMaxList)
		return _Refuse("CS_SUBMIT", "count", B_BAD_VALUE);
	if (fFacts.max_ibs != 0 && in.ib_count > fFacts.max_ibs)
		return _Refuse("CS_SUBMIT", "ibs", B_NOT_SUPPORTED);

	r5_gpu_ib ibs[kMaxList];
	r5_gpu_cs_sync waits[kMaxList];
	r5_gpu_cs_sync signals[kMaxList];
	status = copy_list_in(ibs, in.ibs, sizeof(ibs[0]) * in.ib_count);
	if (status == B_OK) {
		status = copy_list_in(waits, in.waits,
			sizeof(waits[0]) * in.wait_count);
	}
	if (status == B_OK) {
		status = copy_list_in(signals, in.signals,
			sizeof(signals[0]) * in.signal_count);
	}
	if (status != B_OK)
		return _Refuse("CS_SUBMIT", "copy", status);
	for (uint32 i = 0; i < in.ib_count; i++) {
		if (ibs[i].flags != 0)
			return _Refuse("CS_SUBMIT", "flags", B_BAD_VALUE);
	}
	status = _CheckJob(file, in.ring, ibs, in.ib_count);
	if (status != B_OK)
		return _Refuse("CS_SUBMIT", why_not(status), status);

	const uint32 context = file->fContextNumber;
	Job* job = NULL;
	while (true) {
		// again after each wait: the lock was free then
		for (uint32 i = 0; i < in.wait_count; i++) {
			if (file->SyncFor(waits[i].handle) == NULL)
				return _Refuse("CS_SUBMIT", "sync", B_BAD_VALUE);
		}
		for (uint32 i = 0; i < in.signal_count; i++) {
			if (file->SyncFor(signals[i].handle) == NULL)
				return _Refuse("CS_SUBMIT", "sync", B_BAD_VALUE);
		}
		if (file->fContexts <= 0 || file->fContextNumber != context)
			return _Refuse("CS_SUBMIT", "context", B_BAD_VALUE);
		if (job != NULL)
			break;
		status = _WaitForPlace(file, in.ring, &job);
		if (status != B_OK)
			return _Refuse("CS_SUBMIT", "job", status);
		status = _CheckJob(file, in.ring, ibs, in.ib_count);
		if (status != B_OK)
			return _Refuse("CS_SUBMIT", why_not(status), status);
	}

	// the wait for a place has shown what was new until then
	file->fDirty = true;
	memset(job, 0, sizeof(*job));
	job->owner = file;
	job->ring = in.ring;
	job->sched = ++fHighest;
	job->queued = _AwakeTime();
	job->ibCount = in.ib_count;
	memcpy(job->ibs, ibs, sizeof(ibs[0]) * in.ib_count);
	job->waitCount = in.wait_count;
	for (uint32 i = 0; i < in.wait_count; i++) {
		SyncObject* sync = file->SyncFor(waits[i].handle);
		job->waits[i].sync = sync;
		job->waits[i].point = waits[i].point;
		job->waits[i].binary = (waits[i].flags & R5_GPU_CS_SYNC_BINARY) != 0
			|| waits[i].point == 0;
		// before its own signals change it: a job never waits for itself
		if (job->waits[i].binary)
			job->waits[i].point = r5_wait_at(sync->submitted, sync->point);
	}
	job->signalCount = in.signal_count;
	for (uint32 i = 0; i < in.signal_count; i++) {
		SyncObject* sync = file->SyncFor(signals[i].handle);
		job->signals[i] = sync;
		job->points[i] = signals[i].point;
		if ((signals[i].flags & R5_GPU_CS_SYNC_BINARY) != 0
			|| signals[i].point == 0)
			job->points[i] = job->sched;
		if (job->points[i] > sync->submitted)
			sync->submitted = job->points[i];
	}
	job->live = true;
	file->fLast = job->sched;
	file->fLastOnRing[job->ring] = job->sched;
	in.sequence = job->sched;

	_Pump();
	if (job->live && _JobDone(job))
		_RetireJobs();
	// somebody may wait until a point is submitted
	_WakeWaiters();
	_Wake();
	return copy_out(buffer, length, &in, sizeof(in));
}


status_t
Card::_CheckJob(File* file, uint32 ring, const r5_gpu_ib* ibs, uint32 ibCount)
{
	const r5_gpu_ring* rules = _Ring(ring);
	bool aligned = true;
	for (uint32 i = 0; i < ibCount; i++) {
		uint64 va = ibs[i].gpu_va;
		uint64 bytes = (uint64)ibs[i].dwords * 4;
		if (bytes == 0 || (va & 3) != 0 || va + bytes < va
			|| !file->Covers(va, bytes))
			return B_BAD_ADDRESS;
		if (fFacts.whole_buffers != 0) {
			const r5_core_mapping& mapping
				= file->fMappings[file->FirstAfter(va)];
			if (va + bytes > mapping.va + mapping.bytes)
				return B_NOT_SUPPORTED;
		}
		if ((rules->address_align != 0 && va % rules->address_align != 0)
			|| (rules->size_align != 0 && bytes % rules->size_align != 0))
			aligned = false;
	}
	return aligned ? B_OK : B_BAD_VALUE;
}


/*!	A place for one more job, of those that this ring has. The only thing that
	CS_SUBMIT waits for. The last places of ring 0 are only for app_server.
*/
status_t
Card::_WaitForPlace(File* file, uint32 ring, Job** _job)
{
	bigtime_t deadline = _AwakeTime() + kFreeWait;
	while (true) {
		Job* job = NULL;
		uint32 queued = 0;
		uint32 teamQueued = 0;
		for (uint32 i = 0; i < kMaxJobs; i++) {
			if (!fJobs[i].live)
				job = job != NULL ? job : &fJobs[i];
			else if (!fJobs[i].written && fJobs[i].ring == ring) {
				// it has an owner: a file that closes ends what waits
				queued += fJobs[i].owner == file ? 1 : 0;
				teamQueued += fJobs[i].owner->fTeam == file->fTeam ? 1 : 0;
			}
		}
		uint32 limit = ring == 0 ? kProgramJobs : R5_RING_JOBS;
		if (ring == 0 && file->fDesktop)
			limit += kDesktopJobs;
		if (job != NULL && queued < kMaxQueued && teamQueued < kMaxTeamQueued
			&& r5_ring_jobs(fJobs, kMaxJobs, ring) < limit) {
			*_job = job;
			return B_OK;
		}

		bigtime_t now = _AwakeTime();
		if (now >= deadline) {
			// Full of the jobs of others that hang, while the ring works: the core
			// ends each of them, so there will be a place.
			if (!_Works(file, ring))
				return B_BUSY;
			deadline = now + kFreeWait;
		}
		ConditionVariableEntry entry;
		fRoom.Add(&entry);
		_Unlock();
		status_t status = entry.Wait(B_CAN_INTERRUPT | B_RELATIVE_TIMEOUT,
			deadline - now);
		_Lock();
		if (_Gone(file))
			return ECANCELED;
		if (status == B_INTERRUPTED)
			return status;
		// A job ended, so the card goes on with those of others.
		if (status == B_OK)
			deadline = _AwakeTime() + kFreeWait;
		if (!_RingUsable(ring))
			return B_BAD_VALUE;
	}
}


const r5_gpu_ring*
Card::_Ring(uint32 ring) const
{
	for (uint32 i = 0; i < fFacts.engines.ring_count; i++) {
		if (fFacts.engines.ring[i].ring == ring)
			return fFacts.engines.ring + i;
	}
	return NULL;
}


bool
Card::_RingUsable(uint32 ring) const
{
	if (ring >= R5_GPU_RING_MAX || _Ring(ring) == NULL)
		return false;
	return ring == 0 || fOps->ring_usable == NULL
		|| fOps->ring_usable(fCore, ring) != 0;
}


static void
add_fence(r5_core_fence** fences, uint32* _count, r5_core_fence* fence)
{
	for (uint32 i = 0; i < *_count; i++) {
		if (fences[i] == fence)
			return;
	}
	fences[(*_count)++] = fence;
}


/*!	Whether everything has been submitted that this wait of a queued job stands
	for. Then what still runs of it is added to the list. Only jobs from before
	this one count.
*/
bool
Card::_WaitMet(const Job* job, uint32 index, r5_core_fence** fences,
	uint32* _count) const
{
	const SyncObject* sync = job->waits[index].sync;
	const uint64 target = job->waits[index].point;
	const bool binary = job->waits[index].binary;

	bool reached = sync == NULL || sync->point >= target;
	const Job* first = NULL;
	for (uint32 i = 0; i < kMaxJobs; i++) {
		const Job& other = fJobs[i];
		if (!other.live)
			continue;
		if (sync == NULL) {
			// see _ForgetSync()
			if (other.sched == target) {
				if (!other.written)
					return false;
				add_fence(fences, _count, other.fence);
			}
			continue;
		}
		if (other.sched >= job->sched)
			continue;
		for (uint32 k = 0; k < other.signalCount; k++) {
			if (other.signals[k] != sync)
				continue;
			if (binary) {
				// it follows all of them
				if (!other.written)
					return false;
				add_fence(fences, _count, other.fence);
				if (other.points[k] >= target)
					reached = true;
			} else if (other.written && other.points[k] >= target
				&& (first == NULL || other.sched < first->sched))
				first = &other;
		}
	}
	if (!reached && first != NULL) {
		add_fence(fences, _count, first->fence);
		reached = true;
	}
	return reached;
}


/*!	Gives a job to the core. B_WOULD_BLOCK: not yet. Any other error: never, and
	"why" says it.
*/
status_t
Card::_WriteJob(Job* job, const char** _why)
{
	File* file = job->owner;
	*_why = "lost";
	if (_Gone(file))
		return ECANCELED;

	*_why = "sync";
	for (uint32 i = 0; i < job->waitCount; i++) {
		// see _ForgetSync()
		if (job->waits[i].sync == NULL && job->waits[i].point == job->sched)
			return B_BAD_VALUE;
	}

	r5_core_fence* fences[kMaxJobs];
	uint32 fenceCount = 0;
	bool ready = true;
	for (uint32 i = 0; i < job->waitCount && ready; i++)
		ready = _WaitMet(job, i, fences, &fenceCount);
	bigtime_t now = _AwakeTime();
	if (!ready) {
		*_why = "wait";
		return r5_queue_step(false, false, now, job->queued, &job->roomSince,
			kFreeWait, kRoomWait) == R5_QUEUE_FAIL_WAIT
			? B_TIMED_OUT : B_WOULD_BLOCK;
	}

	*_why = "ring";
	if (!_RingUsable(job->ring))
		return B_ERROR;
	// the program may have changed it since
	status_t status = _CheckJob(file, job->ring, job->ibs, job->ibCount);
	*_why = why_not(status);
	if (status != B_OK)
		return status;

	r5_core_job out;
	memset(&out, 0, sizeof(out));
	out.ring = job->ring;
	out.ib_count = job->ibCount;
	out.ibs = job->ibs;
	if (fOps->va_map == NULL) {
		out.mapping_count = file->fMappingCount;
		out.mappings = file->fMappings;
	}
	out.wait_count = fenceCount;
	out.waits = fences;

	*_why = "core";
	int answer = fOps->submit(file->fCore, &out, &job->fence);
	if (answer == R5_CORE_LOST) {
		// A job of the context before may have done that.
		if (file->fStale) {
			file->fStale = false;
			if (fOps->file_renew(file->fCore) == R5_CORE_OK)
				answer = fOps->submit(file->fCore, &out, &job->fence);
		} else if (_OldJobsRun(file))
			return B_WOULD_BLOCK;
	}
	if (answer == R5_CORE_BUSY) {
		*_why = "room";
		// While the ring works it is only full, and while the file works a buffer
		// may still have a place that this job needs. The core ends a job that
		// hangs.
		if (_Works(file, job->ring)) {
			job->roomSince = 0;
			return B_WOULD_BLOCK;
		}
		return r5_queue_step(true, false, now, job->queued, &job->roomSince,
			kFreeWait, kRoomWait) == R5_QUEUE_FAIL_ROOM
			? B_BUSY : B_WOULD_BLOCK;
	}
	if (answer != R5_CORE_OK)
		return to_status(answer);
	job->written = true;
	job->submitted = system_time();
	fOps->fence_hook(job->fence, _FenceHook, this);
	return B_OK;
}


//! Whether the core has a job of this file, or one for this ring.
bool
Card::_Works(const File* file, uint32 ring) const
{
	for (uint32 i = 0; i < kMaxJobs; i++) {
		const Job& job = fJobs[i];
		if (job.live && job.written && (job.ring == ring || job.owner == file)
			&& !_JobDone(&job))
			return true;
	}
	return false;
}


}	// namespace R5Shell
