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
		return _Refuse("CS_SUBMIT", "mapped", status);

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
			return _Refuse("CS_SUBMIT", "mapped", status);
	}

	// the wait for a place has shown what was new until then
	file->fDirty = true;
	memset(job, 0, sizeof(*job));
	job->owner = file;
	job->ring = in.ring;
	job->sched = ++fHighest;
	job->queued = system_time();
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
	CS_SUBMIT waits for.
*/
status_t
Card::_WaitForPlace(File* file, uint32 ring, Job** _job)
{
	bigtime_t deadline = system_time() + kFreeWait;
	while (true) {
		Job* job = NULL;
		uint32 queued = 0;
		for (uint32 i = 0; i < kMaxJobs; i++) {
			if (!fJobs[i].live)
				job = job != NULL ? job : &fJobs[i];
			else if (!fJobs[i].written && fJobs[i].owner == file
				&& fJobs[i].ring == ring)
				queued++;
		}
		uint32 others = 0;
		for (uint32 i = 1; i < R5_GPU_RING_MAX; i++)
			others += _RingUsable(i) ? 1 : 0;
		if (job != NULL && queued < kMaxQueued
			&& r5_ring_jobs(fJobs, kMaxJobs, ring)
				< r5_ring_job_limit(ring, others, kMaxJobs)) {
			*_job = job;
			return B_OK;
		}

		bigtime_t now = system_time();
		if (now >= deadline)
			return B_BUSY;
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
	bigtime_t now = system_time();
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
	*_why = "mapped";
	status_t status = _CheckJob(file, job->ring, job->ibs, job->ibCount);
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
		// While the ring works it is only full. The core ends a job that hangs.
		if (_RingWorks(job->ring)) {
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


bool
Card::_RingWorks(uint32 ring) const
{
	for (uint32 i = 0; i < kMaxJobs; i++) {
		if (fJobs[i].live && fJobs[i].written && fJobs[i].ring == ring
			&& !_JobDone(&fJobs[i]))
			return true;
	}
	return false;
}


/*!	Gives the core what can go. The files take turns, with the oldest job of
	each ring. Answers how many went.
*/
uint32
Card::_Pump()
{
	uint32 written = 0;
	bool more = !fLost;
	while (more) {
		more = false;
		for (File* file = fFiles; file != NULL; file = file->fNext) {
			for (uint32 ring = 0; ring < R5_GPU_RING_MAX; ring++) {
				int32 index = r5_queue_head(fJobs, kMaxJobs, file, ring);
				if (index < 0)
					continue;
				const char* why;
				const bool old = fJobs[index].sched <= file->fOldContext;
				status_t status = _WriteJob(&fJobs[index], &why);
				if (status == B_WOULD_BLOCK)
					continue;
				if (status == B_OK)
					written++;
				else if (old)
					_EndQueue(file, file->fOldContext);
				else
					_LoseFile(file, false, why);
				more = true;
			}
		}
	}
	return written;
}


/*!	Looks which jobs are done. The card goes on meanwhile: a job that still ran
	may be done now, and then one that waited for it as well. If only that one
	was found, the program would go on and the first would signal its old point
	later. So it looks until a round finds nothing: whatever a job waited for was
	done before that job was found.
*/
void
Card::_FindEnded()
{
	bool found = true;
	while (found) {
		found = false;
		for (uint32 i = 0; i < kMaxJobs; i++) {
			Job& job = fJobs[i];
			if (job.live && !job.ended && _JobDone(&job))
				job.ended = found = true;
		}
	}
}


void
Card::_RetireJobs()
{
	_FindEnded();
	for (uint32 ring = 0; ring < R5_GPU_RING_MAX; ring++)
		_CountBusy(ring);

	bool ended = false;
	for (uint32 i = 0; i < kMaxJobs; i++) {
		Job& job = fJobs[i];
		if (!job.live || !job.ended)
			continue;
		int state = fOps->fence_state(job.fence);
		File* file = job.owner;
		uint64 sched = job.sched;
		_SetPoints(&job);
		_EndJob(&job);
		ended = true;
		if (file == NULL)
			continue;
		if (sched > file->fFinished)
			file->fFinished = sched;
		file->fDirty = true;
		if (state != R5_CORE_DONE && sched <= file->fOldContext)
			file->fStale = true;
		else if (state != R5_CORE_DONE)
			_LoseFile(file, state == R5_CORE_GUILTY, "gpu");
	}
	if (!ended)
		return;
	for (File* file = fFiles; file != NULL; file = file->fNext)
		_UpdateRetired(file);
	_WakeWaiters();
}


/*!	The number up to which all jobs of the file are done, for its fence page. When
	the jobs that ended are off the list.
*/
void
Card::_UpdateRetired(File* file)
{
	if (file->fFinished <= file->fRetired)
		return;
	uint64 retired = r5_sched_retired(fJobs, kMaxJobs, file, file->fFinished);
	if (retired > file->fRetired) {
		file->fRetired = retired;
		file->fDirty = true;
	}
}


/*!	Adds the time that the card worked at the jobs of a ring that are done now.
	A job starts when it was submitted or when the one before it ended, and ends
	when the next one starts at the latest, so no time counts twice.
*/
void
Card::_CountBusy(uint32 ring)
{
	Job* done[kMaxJobs];
	uint32 count = 0;
	for (uint32 i = 0; i < kMaxJobs; i++) {
		Job* job = &fJobs[i];
		if (!job->live || job->ring != ring || !job->ended)
			continue;
		uint32 at = count++;
		for (; at > 0 && done[at - 1]->sched > job->sched; at--)
			done[at] = done[at - 1];
		done[at] = job;
	}
	if (count == 0)
		return;

	bigtime_t now = system_time();
	bigtime_t edge = fBusyEdge[ring];
	for (uint32 i = 0; i < count; i++) {
		bigtime_t start = done[i]->submitted > edge
			? done[i]->submitted : edge;
		bigtime_t end = now;
		if (i + 1 < count && done[i + 1]->submitted < end)
			end = done[i + 1]->submitted;
		if (end < start)
			end = start;
		fBusy[ring] += end - start;
		if (done[i]->owner != NULL)
			done[i]->owner->fBusy[ring] += end - start;
		edge = end;
	}
	if (now > fBusyEdge[ring])
		fBusyEdge[ring] = now;
}


/*! In microseconds, with the job that runs now. */
uint64
Card::_BusyNow(uint32 ring, bigtime_t now) const
{
	bigtime_t oldest = 0;
	for (uint32 i = 0; i < kMaxJobs; i++) {
		const Job& job = fJobs[i];
		if (!job.live || !job.written || job.ring != ring || _JobDone(&job))
			continue;
		if (oldest == 0 || job.submitted < oldest)
			oldest = job.submitted;
	}
	uint64 busy = fBusy[ring];
	if (oldest != 0) {
		bigtime_t start = oldest > fBusyEdge[ring] ? oldest : fBusyEdge[ring];
		if (now > start)
			busy += now - start;
	}
	return busy;
}


void
Card::_SetPoints(Job* job)
{
	for (uint32 i = 0; i < job->signalCount; i++) {
		SyncObject* sync = job->signals[i];
		if (sync == NULL)
			continue;
		if (job->points[i] > sync->point)
			sync->point = job->points[i];
		sync->owner->fDirty = true;
	}
}


void
Card::_EndJob(Job* job)
{
	if (job->fence != NULL)
		fOps->fence_put(job->fence);
	job->fence = NULL;
	job->live = false;
	fRoom.NotifyAll();
}


/*!	Ends what waits in the queue of a file, up to this job. Its sync objects are
	signalled, so nobody waits for ever.
*/
void
Card::_EndQueue(File* file, uint64 last)
{
	for (uint32 i = 0; i < kMaxJobs; i++) {
		Job& job = fJobs[i];
		if (!job.live || job.written || job.owner != file || job.sched > last)
			continue;
		_SetPoints(&job);
		_EndJob(&job);
		if (job.sched > file->fFinished)
			file->fFinished = job.sched;
	}
	_UpdateRetired(file);
	_WakeWaiters();
}


/*!	One of its jobs had no result, or could not be given to the core. The rest of
	its queue ends as well, and every wait of the file says that it is lost.
	Not for a job of a context that is gone: destroying that context is what makes
	a lost file work again.
*/
void
Card::_LoseFile(File* file, bool guilty, const char* why)
{
	if (!file->fLost) {
		dprintf("%s: a job of team %" B_PRId32 " failed, %s\n",
			fSettings.driver, file->fTeam, why);
	}
	file->fLost = true;
	file->fGuilty = file->fGuilty || guilty;
	file->fDirty = true;
	_EndQueue(file, UINT64_MAX);
}


/*! Whether the core still has a job from before the file's last context. */
bool
Card::_OldJobsRun(const File* file) const
{
	for (uint32 i = 0; i < kMaxJobs; i++) {
		const Job& job = fJobs[i];
		if (job.live && job.written && job.owner == file
			&& job.sched <= file->fOldContext)
			return true;
	}
	return false;
}


void
Card::_LoseCard()
{
	dprintf("%s: the card is off until the next start\n", fSettings.driver);
	fLost = true;
	fAllDirty = true;
	for (File* file = fFiles; file != NULL; file = file->fNext)
		file->fLost = true;
	for (uint32 i = 0; i < kMaxJobs; i++) {
		if (fJobs[i].live)
			_EndJob(&fJobs[i]);
	}
	_WakeWaiters();
}


bool
Card::_JobDone(const Job* job) const
{
	return job->written && fOps->fence_state(job->fence) != R5_CORE_RUNS;
}


bool
Card::_Done(uint64 sequence) const
{
	return r5_sched_done(fJobs, kMaxJobs, sequence, fHighest);
}


Job*
Card::_JobOf(uint64 sequence)
{
	for (uint32 i = 0; i < kMaxJobs; i++) {
		if (fJobs[i].live && fJobs[i].sched == sequence)
			return fJobs + i;
	}
	return NULL;
}


void
Card::_Engines(r5_gpu_engine_table* table) const
{
	*table = fFacts.engines;
	table->size = sizeof(*table);
	table->version = R5_GPU_ENGINE_INFO_VERSION;
	for (uint32 i = 0; i < table->ring_count; i++) {
		table->ring[i].flags = !fLost && _RingUsable(table->ring[i].ring)
			? R5_GPU_RING_USABLE : 0;
	}
}


}	// namespace R5Shell
