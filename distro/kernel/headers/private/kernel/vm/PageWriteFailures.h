/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _KERNEL_VM_PAGE_WRITE_FAILURES_H
#define _KERNEL_VM_PAGE_WRITE_FAILURES_H


#ifdef R5_PAGE_WRITE_RETRY_HOST_TEST
#	include <stdint.h>
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t bigtime_t;
typedef int32 status_t;
#else
#	include <SupportDefs.h>
#endif


/*!	When a write-back that somebody waits for (fsync(), sync(), an unmount)
	gives up on a disk that refuses its writes (#5823).

	A write can take many seconds to fail, and a file can have thousands of
	pages. So a write-back of one file ends after kMaxInARow writes in a row
	that failed. A write-back of many files shares one object: it goes on with
	the next file, unless nothing at all could be written for kMaxFailingTime.
	What was not written stays modified.

	A file system can also write a page only in part and ask for another call:
	exFAT has to fill the space before it with zeros first, and that can be many
	GB. That is not a failure. But who shares one object for many files spends
	no more than kMaxPartialTime on such pages, for all files together. fsync()
	and the like, for one file, have no object and go on until a signal comes.

	Used by one thread only, no locking.
*/
class PageWriteFailures {
public:
	static const uint32 kMaxInARow = 16;
	static const bigtime_t kMaxFailingTime = 30 * 1000 * 1000;
	static const bigtime_t kMaxPartialTime = 30 * 1000 * 1000;

	/*!	\param skipFailedPages Leave pages alone whose last write failed, and
			do not go on with those that are written only in part.
	*/
	PageWriteFailures(bool skipFailedPages = false)
		:
		fSkipFailedPages(skipFailedPages),
		fInARow(0),
		fSinceSuccess(0),
		fFirstStarted(0),
		fFailingTime(0),
		fPartialTime(0),
		fError(0)
	{
	}

	bool SkipsFailedPages() const
	{
		return fSkipFailedPages;
	}

	void BeginFile()
	{
		fInARow = 0;
	}

	void Written()
	{
		fInARow = 0;
		fSinceSuccess = 0;
		fFailingTime = 0;
	}

	//! A write that began at \a started failed at \a now.
	void Failed(status_t error, bigtime_t started, bigtime_t now)
	{
		if (fSinceSuccess == 0)
			fFirstStarted = started;
		fInARow++;
		fSinceSuccess++;
		fFailingTime = now - fFirstStarted;
		fError = error;
	}

	//! That much time went into pages that are still not written.
	void WrittenInPart(bigtime_t duration)
	{
		fPartialTime += duration;
	}

	//! Whether to go on with a page that was written only in part.
	bool MayGoOn() const
	{
		return !fSkipFailedPages && fPartialTime < kMaxPartialTime;
	}

	//! Whether to leave the rest of this file.
	bool ShouldStop() const
	{
		return fInARow >= kMaxInARow || IsDiskGone();
	}

	/*!	Whether to leave the other files, too. (One write that takes long to
		fail is not enough: the next one may work.)
	*/
	bool IsDiskGone() const
	{
		return fSinceSuccess >= 2 && fFailingTime >= kMaxFailingTime;
	}

	//! Of the last write that failed.
	status_t Error() const
	{
		return fError;
	}

private:
	bool		fSkipFailedPages;
	uint32		fInARow;
	uint32		fSinceSuccess;
	bigtime_t	fFirstStarted;
	bigtime_t	fFailingTime;
	bigtime_t	fPartialTime;
	status_t	fError;
};


#endif	// _KERNEL_VM_PAGE_WRITE_FAILURES_H
