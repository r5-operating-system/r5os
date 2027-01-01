/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef PAGE_WRITE_RETRY_H
#define PAGE_WRITE_RETRY_H


#ifdef R5_PAGE_WRITE_RETRY_HOST_TEST
#	include <stdint.h>
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef int64_t bigtime_t;
#else
#	include <SupportDefs.h>
#endif


/*!	When the page writer tries pages again whose write failed (#5808).

	A page that cannot be written stays modified and stays in its queue: it is
	the only copy of what a program wrote. The page writer must neither try it
	without a pause, nor let it hold up the pages that can be written.

	The tries go in rounds. A round covers the pages that had failed when it
	began, each once, but it ends early when none of the last
	kMaxTriesWithoutSuccess could be written; the next round goes on with the
	others. After a round, the page writer leaves them alone for a while, and
	longer after each round, up to kMaxDelay. A page that can be written after
	all (the disk is back) makes the pauses short again.

	Used by one page writer thread only, no locking.
*/
class PageWriteRetry {
public:
	static const bigtime_t kMinDelay = 500 * 1000;
	static const bigtime_t kMaxDelay = 5 * 1000 * 1000;
	static const uint64 kMaxFailedPages = 32768;
		// 128 MB with pages of 4 kB
	static const uint32 kMaxTriesWithoutSuccess = 128;
	static const uint32 kMaxTriesPerRun = 32;
	static const uint32 kFewTriesPerRun = 4;
		// Of the 256 pages of a page writer run: a disk can take long to
		// fail, and the others must not wait for it. So it is only a few,
		// until one of them was written.

	PageWriteRetry()
		:
		fPagesLeft(0),
		fNextRound(0),
		fDelay(kMinDelay),
		fTriesWithoutSuccess(0),
		fRecovering(false)
	{
	}

	//! Begins a round when it is time for one.
	void Update(uint64 failedPages, bigtime_t now)
	{
		if (failedPages == 0) {
			fPagesLeft = 0;
			fNextRound = 0;
			fDelay = kMinDelay;
			fRecovering = false;
		} else if (fPagesLeft == 0 && now >= fNextRound) {
			fPagesLeft = failedPages;
			fTriesWithoutSuccess = 0;
		}
	}

	/*!	Whether a page that had failed may be written again now.
		\param triesInRun How many the current run of the page writer has.
	*/
	bool MayTry(uint32 triesInRun = 0) const
	{
		return fPagesLeft > 0
			&& triesInRun < (fRecovering ? kMaxTriesPerRun : kFewTriesPerRun);
	}

	//! One page that had failed is being written again.
	void Tried(bigtime_t now)
	{
		if (fPagesLeft == 0)
			return;

		fPagesLeft--;
		fTriesWithoutSuccess++;
		if (fTriesWithoutSuccess >= kMaxTriesWithoutSuccess) {
			fPagesLeft = 0;
			fRecovering = false;
		}
		if (fPagesLeft == 0)
			_EndRound(now);
	}

	//! The whole queue was looked through, and held none to try again.
	void NoneFound(bigtime_t now)
	{
		if (fPagesLeft > 0) {
			fPagesLeft = 0;
			_EndRound(now);
		}
	}

	//! A page that had failed was written.
	void Recovered(bigtime_t now)
	{
		fRecovering = true;
		fTriesWithoutSuccess = 0;
		fDelay = kMinDelay;
		if (fNextRound > now + kMinDelay)
			fNextRound = now + kMinDelay;
	}

	//! How long the page writer may sleep without missing a round.
	bigtime_t TimeLeft(uint64 failedPages, bigtime_t now,
		bigtime_t maximum) const
	{
		if (failedPages == 0)
			return maximum;
		if (fPagesLeft > 0 || now >= fNextRound)
			return 0;
		return fNextRound - now < maximum ? fNextRound - now : maximum;
	}

	/*!	How many pages of one disk may be waiting for a write that keeps
		failing. They cannot be used for anything else, so when there are more,
		programs that write to that disk get an error.
	*/
	static uint64 FailedPagesLimit(uint64 totalPages)
	{
		const uint64 share = totalPages / 32;
		return share < kMaxFailedPages ? share : (uint64)kMaxFailedPages;
	}

private:
	void _EndRound(bigtime_t now)
	{
		fNextRound = now + fDelay;
		fDelay = fDelay * 2 < kMaxDelay ? fDelay * 2 : (bigtime_t)kMaxDelay;
	}

private:
	uint64		fPagesLeft;
	bigtime_t	fNextRound;
	bigtime_t	fDelay;
	uint32		fTriesWithoutSuccess;
	bool		fRecovering;
};


/*!	Whether the page writer sleeps before its next run.

	A page that was written only in part (VM_PAGE_WRITTEN_IN_PART) is still
	modified, and the page writer goes on with it at once. That holds for one
	round: by then somebody else may have written the page, or its file may be
	gone, and with an empty queue no run comes that would say so.

	Used by one page writer thread only, no locking.
*/
class PageWriterSleep {
public:
	PageWriterSleep()
		:
		fGoOn(false)
	{
	}

	//! A run ended. \a partial: some of its pages were written only in part.
	void RunEnded(bool partial)
	{
		fGoOn = partial;
	}

	/*!	To be called once at the begin of each round.
		\param pages The pages in the queue.
		\param runPages How many are enough for a run.
		\param failedPages Those in the queue whose last write failed.
		\param mayTryFailed Whether it is time to try these again.
		\param isWaitedFor Whether programs wait for the quota.
	*/
	bool MaySleep(uint64 pages, uint64 runPages, uint64 failedPages,
		bool mayTryFailed, bool isWaitedFor)
	{
		const bool goOn = fGoOn;
		fGoOn = false;
		return !goOn && pages < runPages + failedPages && !mayTryFailed
			&& !isWaitedFor;
	}

private:
	bool	fGoOn;
};


/*!	How long a program that writes has to wait for the page writer: the pages
	that are modified already must not take longer to write than the quotas.
*/
class PageWriteQuota {
public:
	static const bigtime_t kLocal = 3 * 1000 * 1000;
	static const bigtime_t kGlobal = 5 * 1000 * 1000;
		// target maximum time needed to write out all modified pages, in one
		// queue and in all queues that count for the others

	/*!	What a queue adds to the time of all queues.
		The queue of a disk image adds nothing. Its pages are written to a file
		on another disk, and that write waits for the quota as well. It would
		wait for the pages it has to write itself, or keep a lock of that disk
		that their writer needs. So who writes to an image waits for the image
		and for the disks, and who writes to a disk never waits for an image.
	*/
	static bigtime_t GlobalShare(uint64 writablePages,
		bigtime_t averageDuration, bool isDiskImage)
	{
		return isDiskImage ? 0 : (bigtime_t)(writablePages * averageDuration);
	}

	/*!	\param writablePages The modified pages of the queue, without those
			whose write failed.
		\param averageDuration What writing one page of it takes.
		\param additionalPages The pages a program wants to add.
		\param globalDuration The GlobalShare() of all queues.
	*/
	static bool IsOver(uint64 writablePages, bigtime_t averageDuration,
		uint64 additionalPages, bigtime_t globalDuration)
	{
		// The new pages only count when there is something to wait for in the
		// queue. Otherwise more pages than the quota allows at once, on a
		// slow disk, would wait without an end.
		bigtime_t additionalDuration = 0;
		if (writablePages > 0)
			additionalDuration = averageDuration * additionalPages;

		return (bigtime_t)(writablePages * averageDuration)
				+ additionalDuration > kLocal
			|| globalDuration + additionalDuration > kGlobal;
	}

	/*!	The new average after \a pages were written in \a duration.
		\param anyFailed A write failed among them, even when its pages were
			written after all. How long a disk takes to fail says nothing about
			how fast it writes.
	*/
	static bigtime_t NewAverage(bigtime_t average, bigtime_t duration,
		uint32 pages, bool anyFailed)
	{
		if (anyFailed || pages < 8)
			return average;
		return duration / pages > 1 ? duration / pages : 1;
	}
};


#endif	// PAGE_WRITE_RETRY_H
