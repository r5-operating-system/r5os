/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _TRACKER_DISK_QUEUE_H
#define _TRACKER_DISK_QUEUE_H


// One copy queue (docs/design/TRACKER-2027.md, section 3c): jobs that read
// from or write to the same disk run one at a time, in the order they were
// started; a job on other disks starts at once. A waiting job shows "Waiting
// for '...' (same disk)" in the status window, with ↑ (run it next) in place
// of Pause and ■ (remove it) as Stop.


#include <OS.h>
#include <String.h>

#include <set>


namespace BPrivate {


class DiskQueue {
public:
	// Blocks the job thread until no earlier job uses one of `devices`.
	// B_OK to start; kUserCanceled when the job was stopped while waiting.
	static	status_t			Enter(thread_id job,
									const std::set<dev_t>& devices,
									const char* title);
	static	void				Leave(thread_id job);

	static	bool				IsWaiting(thread_id job,
									BString* _waitingFor = NULL);
	static	void				MoveToFront(thread_id job);
};


// Leaves the queue when the job is done, whichever way it ends.
class DiskQueueTicket {
public:
								DiskQueueTicket(thread_id job)
									: fJob(job), fEntered(false) {}
								~DiskQueueTicket()
									{ if (fEntered) DiskQueue::Leave(fJob); }

			status_t			Enter(const std::set<dev_t>& devices,
									const char* title)
								{
									status_t status = DiskQueue::Enter(fJob,
										devices, title);
									fEntered = status == B_OK;
									return status;
								}

private:
			thread_id			fJob;
			bool				fEntered;
};


} // namespace BPrivate

using namespace BPrivate;


#endif	// _TRACKER_DISK_QUEUE_H
