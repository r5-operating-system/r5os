/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef PAGE_WRITE_RETRY_H
#define PAGE_WRITE_RETRY_H


#ifdef R5_PAGE_WRITE_RETRY_HOST_TEST
#	include <stdint.h>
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
	began, each once. After it, the page writer leaves them alone for a while,
	and longer after each round, up to kMaxDelay. A page that can be written
	after all (the disk is back) makes the pauses short again.

	Used by one page writer thread only, no locking.
*/
class PageWriteRetry {
public:
	static const bigtime_t kMinDelay = 500 * 1000;
	static const bigtime_t kMaxDelay = 5 * 1000 * 1000;
	static const uint64 kMaxFailedPages = 32768;
		// 128 MB with pages of 4 kB

	PageWriteRetry()
		:
		fPagesLeft(0),
		fNextRound(0),
		fDelay(kMinDelay)
	{
	}

	//! Begins a round when it is time for one.
	void Update(uint64 failedPages, bigtime_t now)
	{
		if (failedPages == 0) {
			fPagesLeft = 0;
			fNextRound = 0;
			fDelay = kMinDelay;
		} else if (fPagesLeft == 0 && now >= fNextRound)
			fPagesLeft = failedPages;
	}

	bool MayTry() const
	{
		return fPagesLeft > 0;
	}

	//! One page that had failed is being written again.
	void Tried(bigtime_t now)
	{
		if (fPagesLeft > 0 && --fPagesLeft == 0)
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
	void Recovered()
	{
		fDelay = kMinDelay;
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
};


#endif	// PAGE_WRITE_RETRY_H
