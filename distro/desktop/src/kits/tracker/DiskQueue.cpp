/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One copy queue per disk (docs/design/TRACKER-2027.md, section 3c).
 */


#include "DiskQueue.h"

#include <Autolock.h>
#include <Catalog.h>
#include <Locker.h>

#include <list>

#include "FSUtils.h"
#include "StatusWindow.h"




#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StatusWindow"


namespace BPrivate {


struct QueuedJob {
	thread_id			thread;
	std::set<dev_t>		devices;
	BString				title;
	bool				running;
	bool				checking;
		// in CheckCanceledOrPaused(), where a paused job is suspended: it
		// does not hold up later jobs meanwhile
	sem_id				wake;
};


static BLocker sLock("disk queue");
static std::list<QueuedJob> sJobs;
static const bigtime_t kWaitCheck = 250000;


static bool
shares_device(const QueuedJob& a, const QueuedJob& b)
{
	for (std::set<dev_t>::const_iterator it = a.devices.begin();
			it != a.devices.end(); ++it) {
		if (b.devices.find(*it) != b.devices.end())
			return true;
	}
	return false;
}


// The job that `job` waits for: a running job on one of its disks, or an
// earlier waiting one. NULL when it may start.
static const QueuedJob*
blocker_of(std::list<QueuedJob>::iterator job)
{
	const QueuedJob* earlierWaiting = NULL;
	for (std::list<QueuedJob>::iterator it = sJobs.begin(); it != sJobs.end();
			++it) {
		if (it == job)
			continue;
		if (!shares_device(*it, *job))
			continue;
		if (it->running)
			return &*it;
		if (it->checking)
			continue;
		if (earlierWaiting == NULL) {
			// an earlier waiting job on the same disk goes first
			bool earlier = false;
			for (std::list<QueuedJob>::iterator check = sJobs.begin();
					check != job; ++check) {
				if (check == it) {
					earlier = true;
					break;
				}
			}
			if (earlier)
				earlierWaiting = &*it;
		}
	}
	return earlierWaiting;
}


static std::list<QueuedJob>::iterator
find_job(thread_id thread)
{
	for (std::list<QueuedJob>::iterator it = sJobs.begin(); it != sJobs.end();
			++it) {
		if (it->thread == thread)
			return it;
	}
	return sJobs.end();
}


// Wakes the waiting jobs that share a disk with `changed` (a job that left,
// moved or paused). A job already woken is not woken again: its semaphore
// count stays at most 1. Called with sLock held.
static void
wake_waiting(const QueuedJob& changed)
{
	for (std::list<QueuedJob>::iterator it = sJobs.begin(); it != sJobs.end();
			++it) {
		if (it->running || it->wake < 0 || &*it == &changed
			|| !shares_device(*it, changed)) {
			continue;
		}
		int32 count;
		if (get_sem_count(it->wake, &count) == B_OK && count > 0)
			continue;
		release_sem_etc(it->wake, 1, B_DO_NOT_RESCHEDULE);
	}
}


status_t
DiskQueue::Enter(thread_id job, const std::set<dev_t>& devices,
	const char* title)
{
	sem_id wake = create_sem(0, "disk queue wait");
	{
		BAutolock lock(sLock);
		QueuedJob entry;
		entry.thread = job;
		entry.devices = devices;
		entry.title = title;
		entry.running = false;
		entry.checking = false;
		entry.wake = wake;
		sJobs.push_back(entry);
	}

	// The status window redraws a waiting job on its pulse.
	while (true) {
		{
			BAutolock lock(sLock);
			std::list<QueuedJob>::iterator self = find_job(job);
			if (self == sJobs.end())
				break;
			if (blocker_of(self) == NULL) {
				self->running = true;
				self->wake = -1;
				break;
			}
		}

		bool canceled = false;
		if (gStatusWindow != NULL) {
			// asked before sLock: the status window takes sLock from its
			// own lock when it draws a waiting job
			bool paused = gStatusWindow->IsPaused(job);
			{
				BAutolock lock(sLock);
				std::list<QueuedJob>::iterator self = find_job(job);
				if (self != sJobs.end()) {
					self->checking = true;
					// paused: the jobs behind it on its disks go first
					if (paused)
						wake_waiting(*self);
				}
			}
			canceled = gStatusWindow->CheckCanceledOrPaused(job);
			BAutolock lock(sLock);
			std::list<QueuedJob>::iterator self = find_job(job);
			if (self != sJobs.end())
				self->checking = false;
		}
		if (canceled) {
			BAutolock lock(sLock);
			std::list<QueuedJob>::iterator self = find_job(job);
			if (self != sJobs.end()) {
				QueuedJob gone = *self;
				sJobs.erase(self);
				wake_waiting(gone);
			}
			if (wake >= 0)
				delete_sem(wake);
			return B_CANCELED;
				// FSUtils.cpp turns this into its own kUserCanceled
		}
		acquire_sem_etc(wake, 1, B_RELATIVE_TIMEOUT, kWaitCheck);
	}

	if (wake >= 0)
		delete_sem(wake);
	return B_OK;
}


void
DiskQueue::Leave(thread_id job)
{
	BAutolock lock(sLock);
	std::list<QueuedJob>::iterator self = find_job(job);
	if (self != sJobs.end()) {
		QueuedJob gone = *self;
		sJobs.erase(self);
		wake_waiting(gone);
	}
}


bool
DiskQueue::IsWaiting(thread_id job, BString* _waitingFor)
{
	BAutolock lock(sLock);
	std::list<QueuedJob>::iterator self = find_job(job);
	if (self == sJobs.end() || self->running)
		return false;
	if (_waitingFor != NULL) {
		const QueuedJob* blocker = blocker_of(self);
		*_waitingFor = "";
		if (blocker != NULL) {
			_waitingFor->SetTo(B_TRANSLATE("Waiting for '%job' (same disk)"));
			_waitingFor->ReplaceFirst("%job", blocker->title);
		}
	}
	return true;
}


void
DiskQueue::MoveToFront(thread_id job)
{
	BAutolock lock(sLock);
	std::list<QueuedJob>::iterator self = find_job(job);
	if (self == sJobs.end() || self->running)
		return;
	// before every other waiting job: it runs as soon as its disks are free
	sJobs.splice(sJobs.begin(), sJobs, self);
	// it may start now: wake it, and the jobs on its disks re-check order
	release_sem_etc(self->wake, 1, B_DO_NOT_RESCHEDULE);
	wake_waiting(*self);
}


} // namespace BPrivate
