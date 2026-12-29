/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Waiting, and R5's own sync objects. The core has no part in these: it only
 * says when a job is done.
 *
 * "submitted" rises when a job that signals the object is given, "point" when it
 * is done. A binary object is signalled when "point" has caught up and no job
 * that signals it still runs.
 */


#include "Shell.h"

#include <errno.h>
#include <string.h>

#include <KernelExport.h>
#include <StackOrHeapArray.h>


namespace R5Shell {


static bool
is_binary(uint64 target, uint32 flags)
{
	return (flags & R5_GPU_WAIT_BINARY) != 0 || target == 0;
}


static bool
is_submitted(const SyncObject* sync, uint64 target, uint32 flags)
{
	return is_binary(target, flags)
		? sync->submitted > 0 : sync->submitted >= target;
}


// #pragma mark - how it stands


/*! Whether a job still runs that this point waits for. */
bool
Card::_Blocked(const SyncObject* sync, uint64 target, bool binary) const
{
	if (!binary && sync->point >= target)
		return false;
	for (uint32 i = 0; i < kMaxJobs; i++) {
		const Job& job = fJobs[i];
		if (!job.live)
			continue;
		for (uint32 k = 0; k < job.signalCount; k++) {
			if (job.signals[k] == sync && (binary || job.points[k] >= target)
				&& !_JobDone(&job))
				return true;
		}
	}
	return false;
}


/*! "target" 0 is a binary object. */
bool
Card::_Reached(const SyncObject* sync, uint64 target) const
{
	if (_Blocked(sync, target, target == 0))
		return false;
	if (target == 0)
		return sync->submitted > 0 && sync->point >= sync->submitted;
	return sync->point >= target;
}


bool
Card::_WaitReady(const SyncObject* sync, uint64 target, uint32 flags) const
{
	if ((flags & R5_GPU_WAIT_AVAILABLE) != 0)
		return is_submitted(sync, target, flags);
	return _Reached(sync, is_binary(target, flags) ? 0 : target);
}


/*! B_WOULD_BLOCK as long as there is nothing to say. */
status_t
Card::_WaiterState(const Waiter* waiter, uint32* _first) const
{
	if ((waiter->flags & kWaitForPoint) != 0 || waiter->count == 0) {
		// A lost file gets no result, also not of a job that was done.
		if (waiter->file->fLost)
			return ECANCELED;
		if (waiter->count == 0) {
			if (_Done(waiter->sequence))
				return B_OK;
		} else if (!waiter->syncs[0]->live)
			return B_BAD_VALUE;
		else if (waiter->syncs[0]->point >= waiter->points[0])
			return B_OK;
		return fLost ? ECANCELED : B_WOULD_BLOCK;
	}

	const bool all = (waiter->flags & R5_GPU_WAIT_ALL) != 0;
	uint32 ready = 0;
	for (uint32 i = 0; i < waiter->count; i++) {
		if (!waiter->syncs[i]->live)
			return B_BAD_VALUE;
		if (!_WaitReady(waiter->syncs[i], waiter->points[i], waiter->flags))
			continue;
		ready++;
		if (!all) {
			*_first = i;
			return B_OK;
		}
	}
	if (all && ready == waiter->count) {
		*_first = 0;
		return B_OK;
	}
	return _Gone(waiter->file) ? ECANCELED : B_WOULD_BLOCK;
}


void
Card::_WakeWaiters()
{
	uint32 first;
	for (Waiter* waiter = fWaiters; waiter != NULL; waiter = waiter->next) {
		if (_WaiterState(waiter, &first) != B_WOULD_BLOCK)
			waiter->condition.NotifyOne();
	}
}


status_t
Card::_WaitFor(Waiter* waiter, uint64 timeout, uint32 waitFlags, uint32* _first)
{
	bigtime_t start = system_time();
	bigtime_t deadline = B_INFINITE_TIMEOUT;
	if (timeout < (uint64)(B_INFINITE_TIMEOUT - start))
		deadline = start + timeout;

	waiter->condition.Init(waiter, "r5 gpu wait");
	bool hurried = false;
	while (true) {
		status_t status = _WaiterState(waiter, _first);
		if (status != B_WOULD_BLOCK)
			return status;
		bigtime_t now = system_time();
		if (now >= deadline)
			return B_TIMED_OUT;
		if (!hurried) {
			hurried = true;
			_Hurry(waiter);
		}

		ConditionVariableEntry entry;
		waiter->condition.Add(&entry);
		waiter->next = fWaiters;
		fWaiters = waiter;
		_Unlock();
		status = entry.Wait(waitFlags | B_RELATIVE_TIMEOUT,
			deadline == B_INFINITE_TIMEOUT ? deadline : deadline - now);
		_Lock();
		Waiter** link = &fWaiters;
		while (*link != waiter)
			link = &(*link)->next;
		*link = waiter->next;
		if (status == B_INTERRUPTED)
			return status;
	}
}


/*! The core may let the card run faster while a program waits. */
void
Card::_Hurry(const Waiter* waiter)
{
	if (fOps->fence_hurry == NULL)
		return;
	for (uint32 i = 0; i < kMaxJobs; i++) {
		const Job& job = fJobs[i];
		if (!job.live || !job.written)
			continue;
		bool wanted = waiter->count == 0 && job.sched == waiter->sequence;
		for (uint32 k = 0; k < job.signalCount && !wanted; k++) {
			for (uint32 n = 0; n < waiter->count && !wanted; n++)
				wanted = job.signals[k] == waiter->syncs[n];
		}
		if (wanted)
			fOps->fence_hurry(job.fence);
	}
}


// #pragma mark - changing it


void
Card::_SetPoint(SyncObject* sync, uint64 point)
{
	if (point > sync->submitted)
		sync->submitted = point;
	if (point > sync->point)
		sync->point = point;
	_WakeWaiters();
	// a job in a queue may have waited for this
	_Wake();
}


/*! Signals it as a binary object, whatever still runs. */
void
Card::_SetNow(SyncObject* sync)
{
	uint64 point = max_c(sync->submitted, sync->point);
	_SetPoint(sync, max_c(point, max_c(fHighest, 1)));
}


/*! The object also signals this point when the job is done. */
status_t
Card::_Follow(Job* job, SyncObject* sync, uint64 point)
{
	int32 place = r5_sync_place(job->signals, job->signalCount, kMaxSignals,
		sync, sync->owner == job->owner);
	if (place < 0)
		return B_NO_MEMORY;
	if ((uint32)place == job->signalCount)
		job->signalCount++;
	if (job->signals[place] != sync) {
		job->signals[place] = sync;
		job->points[place] = point;
	} else if (point > job->points[place])
		job->points[place] = point;
	if (point > sync->submitted)
		sync->submitted = point;
	// somebody may wait until it is submitted
	_WakeWaiters();
	return B_OK;
}


/*!	A program may destroy an object as soon as it gave the jobs that use it. A
	wait that is still in a queue then stands for the job that it meant.
*/
void
Card::_ForgetSync(SyncObject* sync)
{
	for (uint32 i = 0; i < kMaxJobs; i++) {
		Job& job = fJobs[i];
		if (!job.live || job.written)
			continue;
		for (uint32 k = 0; k < job.waitCount; k++) {
			if (job.waits[k].sync != sync)
				continue;
			const uint64 target = job.waits[k].point;
			const bool binary = job.waits[k].binary;
			uint64 meant = 0;
			for (uint32 n = 0; n < kMaxJobs; n++) {
				const Job& other = fJobs[n];
				if (!other.live || other.sched >= job.sched)
					continue;
				for (uint32 m = 0; m < other.signalCount; m++) {
					if (other.signals[m] != sync || other.points[m] < target)
						continue;
					if (meant == 0
						|| (binary ? other.sched > meant : other.sched < meant))
						meant = other.sched;
				}
			}
			// Nobody can signal it any more. Its own number says so.
			if (meant == 0 && sync->point < target)
				meant = job.sched;
			job.waits[k].sync = NULL;
			job.waits[k].point = sync->point >= target && !binary ? 0 : meant;
		}
	}
	for (uint32 i = 0; i < kMaxJobs; i++) {
		if (!fJobs[i].live)
			continue;
		for (uint32 k = 0; k < fJobs[i].signalCount; k++) {
			if (fJobs[i].signals[k] == sync)
				fJobs[i].signals[k] = NULL;
		}
	}
	memset(sync, 0, sizeof(*sync));
	_WakeWaiters();
}


// #pragma mark - the calls


status_t
Card::_WaitFence(File* file, void* buffer, size_t length)
{
	r5_gpu_fence in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (_OldVersion(file, "FENCE_WAIT", in.version))
		return B_MISMATCHED_VALUES;

	Waiter waiter;
	waiter.file = file;
	waiter.count = 0;
	waiter.sequence = in.sequence;
	waiter.flags = 0;
	waiter.syncs = NULL;
	waiter.points = NULL;
	uint32 first;
	return _WaitFor(&waiter, in.timeout_us, B_KILL_CAN_INTERRUPT, &first);
}


/*! The calls about one object. */
status_t
Card::_SyncCall(File* file, uint32 op, void* buffer, size_t length)
{
	r5_gpu_syncobj in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;

	if (op == R5_GPU_SYNCOBJ_CREATE) {
		in.handle = 1;
		while (in.handle <= kMaxSync && file->fSyncs[in.handle - 1].live)
			in.handle++;
		if (in.handle > kMaxSync)
			return _Refuse("SYNCOBJ_CREATE", "limit", B_NO_MEMORY);
		SyncObject& made = file->fSyncs[in.handle - 1];
		made.live = true;
		made.point = (in.flags & R5_GPU_SYNCOBJ_SIGNALED) != 0 ? 1 : 0;
		made.submitted = made.point;
		made.owner = file;
		status = copy_out(buffer, length, &in, sizeof(in));
		if (status != B_OK)
			made.live = false;
		return status;
	}

	SyncObject* sync = file->SyncFor(in.handle);
	if (sync == NULL)
		return B_BAD_VALUE;
	const bool binary = (in.flags & R5_GPU_SYNCOBJ_BINARY) != 0;
	switch (op) {
		case R5_GPU_SYNCOBJ_DESTROY:
			_ForgetSync(sync);
			return B_OK;
		case R5_GPU_SYNCOBJ_SIGNAL:
			if (binary)
				_SetNow(sync);
			else
				_SetPoint(sync, in.point);
			return B_OK;
		case R5_GPU_SYNCOBJ_RESET:
			sync->point = 0;
			sync->submitted = 0;
			return B_OK;
		case R5_GPU_SYNCOBJ_QUERY:
			in.point = sync->point;
			return copy_out(buffer, length, &in, sizeof(in));
	}

	// SYNCOBJ_WAIT
	uint64 target = in.point;
	if (binary) {
		target = sync->submitted;
		if (target == 0)
			return B_TIMED_OUT;
	}
	Waiter waiter;
	waiter.file = file;
	waiter.count = 1;
	waiter.sequence = 0;
	waiter.flags = kWaitForPoint;
	waiter.syncs = &sync;
	waiter.points = &target;
	uint32 first;
	return _WaitFor(&waiter, in.timeout_us, B_KILL_CAN_INTERRUPT, &first);
}


status_t
Card::_WaitList(File* file, void* buffer, size_t length)
{
	r5_gpu_syncobj_wait in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.count == 0 || in.count > kMaxSync)
		return B_BAD_VALUE;

	BStackOrHeapArray<uint32, 8> handles(in.count);
	BStackOrHeapArray<uint64, 8> points(in.count);
	BStackOrHeapArray<SyncObject*, 8> syncs(in.count);
	if (!handles.IsValid() || !points.IsValid() || !syncs.IsValid())
		return B_NO_MEMORY;
	memset(points, 0, in.count * sizeof(uint64));
	status = copy_list_in(handles, in.handles, in.count * sizeof(uint32));
	if (status == B_OK && in.points != 0)
		status = copy_list_in(points, in.points, in.count * sizeof(uint64));
	if (status != B_OK)
		return status;

	for (uint32 i = 0; i < in.count; i++) {
		syncs[i] = file->SyncFor(handles[i]);
		if (syncs[i] == NULL)
			return B_BAD_VALUE;
	}
	// About all of them, before one that is ready answers.
	for (uint32 i = 0; i < in.count
			&& (in.flags & R5_GPU_WAIT_FOR_SUBMIT) == 0; i++) {
		if (!is_submitted(syncs[i], points[i], in.flags))
			return B_BAD_VALUE;
	}

	Waiter waiter;
	waiter.file = file;
	waiter.count = in.count;
	waiter.sequence = 0;
	waiter.flags = in.flags & ~kWaitForPoint;
	waiter.syncs = syncs;
	waiter.points = points;
	status = _WaitFor(&waiter, in.timeout_us, B_CAN_INTERRUPT,
		&in.first_signaled);
	if (status != B_OK)
		return status;
	return copy_out(buffer, length, &in, sizeof(in));
}


status_t
Card::_SyncBatch(File* file, void* buffer, size_t length)
{
	r5_gpu_syncobj_batch in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.count == 0 || in.count > kMaxSync || in.handles == 0)
		return B_BAD_VALUE;

	BStackOrHeapArray<uint32, 8> handles(in.count);
	BStackOrHeapArray<uint64, 8> points(in.count);
	if (!handles.IsValid() || !points.IsValid())
		return B_NO_MEMORY;
	status = copy_list_in(handles, in.handles, in.count * sizeof(uint32));
	if (status != B_OK)
		return status;
	const bool sets = in.op == R5_GPU_SYNCOBJ_OP_SIGNAL
		&& (in.flags & R5_GPU_SYNCOBJ_BINARY) == 0;
	if ((sets || in.op == R5_GPU_SYNCOBJ_OP_QUERY) && in.points == 0)
		return B_BAD_VALUE;
	if (sets) {
		status = copy_list_in(points, in.points, in.count * sizeof(uint64));
		if (status != B_OK)
			return status;
	}
	for (uint32 i = 0; i < in.count; i++) {
		if (file->SyncFor(handles[i]) == NULL)
			return B_BAD_VALUE;
	}

	for (uint32 i = 0; i < in.count; i++) {
		SyncObject* sync = file->SyncFor(handles[i]);
		switch (in.op) {
			case R5_GPU_SYNCOBJ_OP_RESET:
				sync->point = 0;
				sync->submitted = 0;
				break;
			case R5_GPU_SYNCOBJ_OP_SIGNAL:
				if (sets)
					_SetPoint(sync, points[i]);
				else
					_SetNow(sync);
				break;
			case R5_GPU_SYNCOBJ_OP_QUERY:
				points[i] = sync->point;
				break;
			default:
				return B_BAD_VALUE;
		}
	}
	if (in.op == R5_GPU_SYNCOBJ_OP_QUERY)
		return copy_list_out(in.points, points, in.count * sizeof(uint64));
	return B_OK;
}


/*! One object follows another. */
status_t
Card::_Transfer(File* file, void* buffer, size_t length)
{
	r5_gpu_syncobj_transfer in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.flags != 0)
		return B_BAD_VALUE;
	SyncObject* from = file->SyncFor(in.src_handle);
	SyncObject* to = file->SyncFor(in.dst_handle);
	if (from == NULL || to == NULL)
		return B_ENTRY_NOT_FOUND;
	const bool binary = in.src_point == 0;
	if (binary && from->submitted == 0)
		return B_BAD_VALUE;

	if (_Reached(from, in.src_point)) {
		if (in.dst_point == 0)
			_SetNow(to);
		else
			_SetPoint(to, in.dst_point);
		return B_OK;
	}
	if (_Gone(file))
		return ECANCELED;

	// the job that brings it there
	Job* job = NULL;
	uint64 lowest = 0;
	for (uint32 i = 0; i < kMaxJobs; i++) {
		if (!fJobs[i].live)
			continue;
		for (uint32 k = 0; k < fJobs[i].signalCount; k++) {
			const uint64 point = fJobs[i].points[k];
			if (fJobs[i].signals[k] != from)
				continue;
			if (binary ? point == from->submitted : point >= in.src_point
					&& (job == NULL || point < lowest)) {
				job = &fJobs[i];
				lowest = point;
			}
		}
	}
	if (job == NULL)
		return B_BAD_VALUE;
	return _Follow(job, to, in.dst_point == 0 ? job->sched : in.dst_point);
}


/*! The number of the job that an object waits for, or the other way round. */
status_t
Card::_SyncFence(File* file, void* buffer, size_t length)
{
	r5_gpu_syncobj_fence in;
	status_t status = copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (in.flags != 0 || in._pad != 0
		|| (in.op != R5_GPU_SYNC_FENCE_GET && in.op != R5_GPU_SYNC_FENCE_SET))
		return B_BAD_VALUE;
	SyncObject* sync = file->SyncFor(in.handle);
	if (sync == NULL)
		return B_ENTRY_NOT_FOUND;
	const bool binary = in.point == 0;

	if (in.op == R5_GPU_SYNC_FENCE_SET) {
		if (in.sequence > fHighest)
			return B_BAD_VALUE;
		Job* job = in.sequence != 0 ? _JobOf(in.sequence) : NULL;
		if (job != NULL)
			return _Follow(job, sync, binary ? job->sched : in.point);
		if (_Gone(file))
			return ECANCELED;
		if (binary)
			_SetNow(sync);
		else
			_SetPoint(sync, in.point);
		return B_OK;
	}

	if (binary && sync->submitted == 0)
		return B_BAD_VALUE;
	in.sequence = 0;
	if (_Reached(sync, in.point))
		return copy_out(buffer, length, &in, sizeof(in));
	if (_Gone(file))
		return ECANCELED;
	// A binary object follows its last job, a point the first that reaches it.
	// A job may be done that nobody has taken off the list yet.
	uint64 lowest = 0;
	bool reached = false;
	const uint64 target = binary ? sync->submitted : in.point;
	for (uint32 i = 0; i < kMaxJobs; i++) {
		const Job& job = fJobs[i];
		if (!job.live)
			continue;
		const bool done = _JobDone(&job);
		for (uint32 k = 0; k < job.signalCount; k++) {
			if (job.signals[k] != sync)
				continue;
			const uint64 point = job.points[k];
			if (done)
				reached = reached || point >= target;
			else if (binary)
				in.sequence = max_c(in.sequence, job.sched);
			else if (point >= in.point && (in.sequence == 0 || point < lowest
					|| (point == lowest && job.sched < in.sequence))) {
				in.sequence = job.sched;
				lowest = point;
			}
		}
	}
	if (reached && !binary)
		in.sequence = 0;
	if (in.sequence == 0 && !reached)
		return B_BAD_VALUE;
	return copy_out(buffer, length, &in, sizeof(in));
}


}	// namespace R5Shell
