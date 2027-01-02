/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The queue of jobs: what goes to the core, and what happens when one is done.
 */


#include "Shell.h"

#include <kernel.h>
#include <KernelExport.h>


namespace R5Shell {


/*!	Gives the core what can go. The files take turns, with the oldest job of
	each ring. Answers how many went.
*/
uint32
Card::_Pump()
{
	uint32 written = 0;
	bool more = !fLost && !fRests;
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
		if (state == R5_CORE_DONE)
			continue;
		// The later jobs of a context that hung have the same answer. So has one
		// that ran when its file was closed, which is no hang.
		const bool old = sched <= file->fOldContext;
		if (state == R5_CORE_GUILTY && !(old ? file->fStale : file->fGuilty))
			_CountHang(file->fTeam);
		if (old)
			file->fStale = true;
		else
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
