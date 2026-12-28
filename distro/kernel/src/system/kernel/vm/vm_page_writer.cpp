/*
 * Copyright 2010-2011, Ingo Weinhold, ingo_weinhold@gmx.de.
 * Copyright 2002-2010, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 *
 * Copyright 2001-2002, Travis Geiselbrecht. All rights reserved.
 * Distributed under the terms of the NewOS License.
 */

/*
 * The R5 change in this file is the SPDX snippet. It is haiku-pi
 * 1539d29eee (star row 18), copyright 2026 Witold Bołt. The Haiku copyright
 * and the licenses above still cover the original work. The snippet is
 * MIT.
 */


#include <string.h>
#include <stdlib.h>

#include <algorithm>

#include <KernelExport.h>
#include <OS.h>

#include <AutoDeleter.h>
#include <util/AutoLock.h>

#include <heap.h>
#include <low_resource_manager.h>
#include <thread.h>
#include <vfs.h>
#include <vm/vm.h>
#include <vm/vm_priv.h>
#include <vm/vm_page.h>
#include <vm/VMCache.h>

#include "IORequest.h"
#include "PageCacheLocker.h"
#include "ModifiedPageQueue.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <vm/PageWriteFailures.h>
#include "PageWriteRetry.h"
// SPDX-SnippetEnd


//#define TRACE_VM_PAGE_WRITER
#ifdef TRACE_VM_PAGE_WRITER
#	define TRACE(x) dprintf x
#else
#	define TRACE(x) ;
#endif

#define MAX_PAGE_WRITER_IO_PRIORITY				B_URGENT_DISPLAY_PRIORITY
	// maximum I/O priority of the page writer
#define MAX_PAGE_WRITER_IO_PRIORITY_THRESHOLD	10000
	// the maximum I/O priority shall be reached when this many pages need to
	// be written

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const bigtime_t kNothingToWriteBreak = 100 * 1000;
	// how long the page writer rests when it cannot write any page now
static const bigtime_t kWrittenInPartBreak = 1000;
	// how long it leaves a page alone that it wrote only in part
static const bigtime_t kFailureLogInterval = 10 * 1000 * 1000;
// SPDX-SnippetEnd

ConditionVariable ModifiedPageQueue::sUnderQuotaCondition;
int64 ModifiedPageQueue::sGlobalModifiedCount = 0;
bigtime_t ModifiedPageQueue::sGlobalEstimatedWriteDuration = -1;


#if PAGE_WRITER_TRACING

namespace PageWriterTracing {

class WritePage : public AbstractTraceEntry {
	public:
		WritePage(vm_page* page)
			:
			fCache(page->Cache()),
			fPage(page)
		{
			Initialized();
		}

		virtual void AddDump(TraceOutput& out)
		{
			out.Print("page write: %p, cache: %p", fPage, fCache);
		}

	private:
		VMCache*	fCache;
		vm_page*	fPage;
};

}	// namespace PageWriterTracing

#	define TPW(x)	new(std::nothrow) PageWriterTracing::x

#else
#	define TPW(x)
#endif	// PAGE_WRITER_TRACING



class PageWriteTransfer;
class PageWriteWrapper;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! How the writes of a number of pages ended.
struct PageWriteResult {
	uint32		written = 0;
		// or otherwise handled: the cache removed the page meanwhile
	uint32		recovered = 0;
		// of those written: the write before had failed
	uint32		failed = 0;
	status_t	error = B_OK;
		// of the last page that failed
	bool		transferFailed = false;
		// a write failed, even if its pages were written one by one after all
	bool		skippedFailedPages = false;
		// there are pages whose last write failed, and they were not tried
	bool		partial = false;
		// there are pages the file system wrote only in part (VM_PAGE_WRITTEN_IN_PART)
	uint32		firstPartialPage = UINT32_MAX;
		// the first of them, when all are of one cache
	PageWriteFailures* failures = NULL;
		// when to give up; NULL: Finish() decides for its run
};
// SPDX-SnippetEnd


class PageWriterRun {
public:
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	PageWriterRun()
		:
		fWrappers(NULL),
		fTransfers(NULL)
	{
	}

	status_t Init(uint32 maxPages, uint32 maxTransfers,
		uint32 allocationFlags, bool holdsReferences);
	// SPDX-SnippetEnd
	~PageWriterRun();

	void PrepareNextRun();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	bool AddPage(vm_page* page);
	uint32 PageCount() const { return fWrapperCount; }

	void Start(uint32 flags);
	void Finish(PageWriteResult& result);
	// SPDX-SnippetEnd

	void PageWritten(PageWriteTransfer* transfer, status_t status,
		bool partialTransfer, size_t bytesTransferred);

private:
	uint32				fMaxPages;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	uint32				fMaxTransfers;
	bool				fHoldsReferences;
		// a cache and a store reference for each page, released when done
	// SPDX-SnippetEnd
	uint32				fWrapperCount;
	uint32				fTransferCount;
	int32				fPendingTransfers;
	PageWriteWrapper*	fWrappers;
	PageWriteTransfer*	fTransfers;
	ConditionVariable	fAllFinishedCondition;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	ConditionVariableEntry fWaitEntry;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	uint32				fFlags;
		// what Start() was called with
	bigtime_t			fStartTime;
	// SPDX-SnippetEnd
};


class PageWriteTransfer : public AsyncIOCallback {
public:
	void SetTo(PageWriterRun* run, vm_page* page, int32 maxPages);
	bool AddPage(vm_page* page);

	status_t Schedule(uint32 flags);

	void SetStatus(status_t status, size_t transferred);

	status_t Status() const	{ return fStatus; }
	struct VMCache* Cache() const { return fCache; }
	uint32 PageCount() const { return fPageCount; }

	virtual void IOFinished(status_t status, bool partialTransfer,
		generic_size_t bytesTransferred);

private:
	PageWriterRun*		fRun;
	struct VMCache*		fCache;
	off_t				fOffset;
	uint32				fPageCount;
	int32				fMaxPages;
	status_t			fStatus;
	uint32				fVecCount;
	generic_io_vec		fVecs[32]; // TODO: make dynamic/configurable
};


class PageWriteWrapper {
public:
	PageWriteWrapper();
	~PageWriteWrapper();
	void SetTo(vm_page* page);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	void Done(status_t result, PageWriteResult& counts);

	//! False when the cache removed the page while it was being written.
	bool IsInCache() const { return fPage->busy_io; }
	vm_page* Page() const { return fPage; }

	//! After Done(), when no cache is locked anymore.
	void ReleaseMovedCaches();
	// SPDX-SnippetEnd

private:
	vm_page*			fPage;
	struct VMCache*		fCache;
	bool				fIsActive;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	VMMovedPage*		fMovedEntries;
	// SPDX-SnippetEnd
};


PageWriteWrapper::PageWriteWrapper()
	:
	fIsActive(false)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fMovedEntries = NULL;
	// SPDX-SnippetEnd
}


PageWriteWrapper::~PageWriteWrapper()
{
	if (fIsActive)
		panic("page write wrapper going out of scope but isn't completed");
}


/*!	The page's cache must be locked.
*/
void
PageWriteWrapper::SetTo(vm_page* page)
{
	DEBUG_PAGE_ACCESS_CHECK(page);

	if (page->busy)
		panic("setting page write wrapper to busy page");

	if (fIsActive)
		panic("re-setting page write wrapper that isn't completed");

	fPage = page;
	fCache = page->Cache();
	fIsActive = true;

	fPage->busy = true;
	fPage->busy_io = true;

	// We have a modified page -- however, while we're writing it back,
	// the page might still be mapped. In order not to lose any changes to the
	// page, we mark it clean before actually writing it back; if
	// writing the page fails for some reason, we'll just keep it in the
	// modified page list, but that should happen only rarely.

	// If the page is changed after we cleared the dirty flag, but before we
	// had the chance to write it back, then we'll write it again later -- that
	// will probably not happen that often, though.

	vm_clear_map_flags(fPage, PAGE_MODIFIED);
}


/*! Moves a previously modified page into a now appropriate queue.
	The page queues must not be locked.
*/
static void
move_page_to_appropriate_queue(vm_page *page)
{
	DEBUG_PAGE_ACCESS_CHECK(page);

	// Note, this logic must be in sync with what the page daemon does.
	int32 state;
	if (page->IsMapped())
		state = PAGE_STATE_ACTIVE;
	else if (page->modified)
		state = PAGE_STATE_MODIFIED;
	else
		state = PAGE_STATE_CACHED;

// TODO: If free + cached pages are low, we might directly want to free the
// page.
	vm_page_set_state(page, state);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static ModifiedPageQueue*
modified_queue_of(VMCache* cache)
{
	ModifiedPageQueue* queue = cache->ModifiedQueue();
	return queue != NULL ? queue : vm_page_default_modified_queue();
}


/*!	The page's cache must be locked.
	The page queues must not be locked.
	\param counts What happened to the page is added to this.
*/
void
PageWriteWrapper::Done(status_t result, PageWriteResult& counts)
// SPDX-SnippetEnd
{
	if (!fIsActive)
		panic("completing page write wrapper that is not active");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// cut_area() can have moved the page to another cache meanwhile. Who waits
	// for it does so there, and there it was removed.
	VMCache* transferCache = fCache;
	if (fCache->type == CACHE_TYPE_RAM) {
		VMCache* movedCache = vm_cache_lock_moved_page(fPage, fCache,
			fMovedEntries);
		if (movedCache != NULL)
			fCache = movedCache;
	}
	// SPDX-SnippetEnd

	DEBUG_PAGE_ACCESS_START(fPage);

	fPage->busy = false;
		// Set unbusy and notify later by hand.

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (result == VM_PAGE_WRITTEN_IN_PART && fPage->busy_io
		&& !fCache->temporary) {
		counts.partial = true;
		counts.firstPartialPage = min_c(counts.firstPartialPage,
			(uint32)fPage->cache_offset);

		// It stays modified, behind the others, so that they are written in
		// between.
		fPage->modified = true;
		vm_page_set_state(fPage, PAGE_STATE_MODIFIED);
		vm_page_requeue(fPage, true, NULL);

		fPage->busy_io = false;
		DEBUG_PAGE_ACCESS_END(fPage);

		fCache->NotifyPageEvents(fPage,
			PAGE_EVENT_NOT_BUSY | PAGE_EVENT_WRITTEN_IN_PART);
		fIsActive = false;
		return;
	}
	// SPDX-SnippetEnd

	if (!fPage->busy_io) {
		// The busy_io flag was cleared. That means the cache tried to remove
		// the page while we were trying to write it. Let the cache handle the rest.
		fCache->FreeRemovedPage(fPage);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		counts.written++;
		// SPDX-SnippetEnd
	} else if (result == B_OK) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		counts.written++;
		if (fPage->write_failed) {
			counts.recovered++;
			fPage->write_failed = false;
			modified_queue_of(fCache)->AddFailedPages(-1);
		}
		// SPDX-SnippetEnd
		// put it into the active/inactive queue
		move_page_to_appropriate_queue(fPage);
		fPage->busy_io = false;
		DEBUG_PAGE_ACCESS_END(fPage);

		fCache->NotifyPageEvents(fPage, PAGE_EVENT_NOT_BUSY);
	} else {
		// Writing the page failed -- mark the page modified and move it to
		// an appropriate queue other than the modified queue, so we don't
		// keep trying to write it over and over again. We keep
		// non-temporary pages in the modified queue, though, so they don't
		// get lost in the inactive queue.
		fPage->modified = true;
		if (!fCache->temporary)
			vm_page_set_state(fPage, PAGE_STATE_MODIFIED);
		else if (fPage->IsMapped())
			vm_page_set_state(fPage, PAGE_STATE_ACTIVE);
		else
			vm_page_set_state(fPage, PAGE_STATE_INACTIVE);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		counts.failed++;
		counts.error = result;
		if (!fCache->temporary) {
			if (!fPage->write_failed && result != B_NO_MEMORY) {
				// From now on it is written alone, does not count for the
				// quota, and the page writer decides when to try it again.
				// (Without memory the write did not get to the disk, which
				// says nothing about the page.)
				fPage->write_failed = true;
				modified_queue_of(fCache)->AddFailedPages(1);
			}
			// behind those that were not tried yet
			vm_page_requeue(fPage, true, NULL);
		}
		// SPDX-SnippetEnd

		fPage->busy_io = false;
		DEBUG_PAGE_ACCESS_END(fPage);

		fCache->NotifyPageEvents(fPage, PAGE_EVENT_NOT_BUSY);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fCache != transferCache)
		fCache->Unlock();
	// SPDX-SnippetEnd
	fIsActive = false;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
PageWriteWrapper::ReleaseMovedCaches()
{
	vm_cache_release_moved_page(fMovedEntries);
	fMovedEntries = NULL;
}
// SPDX-SnippetEnd


/*!	The page's cache must be locked.
*/
void
PageWriteTransfer::SetTo(PageWriterRun* run, vm_page* page, int32 maxPages)
{
	fRun = run;
	fCache = page->Cache();
	fOffset = page->cache_offset;
	fPageCount = 1;
	fMaxPages = maxPages;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (page->write_failed) {
		// together with others it would only make them fail too
		fMaxPages = 1;
	}
	// SPDX-SnippetEnd
	fStatus = B_OK;

	fVecs[0].base = (phys_addr_t)page->physical_page_number << PAGE_SHIFT;
	fVecs[0].length = B_PAGE_SIZE;
	fVecCount = 1;
}


/*!	The page's cache must be locked.
*/
bool
PageWriteTransfer::AddPage(vm_page* page)
{
	if (page->Cache() != fCache
		|| (fMaxPages >= 0 && fPageCount >= (uint32)fMaxPages))
		return false;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (page->write_failed)
		return false;
	// SPDX-SnippetEnd

	phys_addr_t nextBase = fVecs[fVecCount - 1].base
		+ fVecs[fVecCount - 1].length;

	if ((phys_addr_t)page->physical_page_number << PAGE_SHIFT == nextBase
		&& (off_t)page->cache_offset == fOffset + fPageCount) {
		// append to last iovec
		fVecs[fVecCount - 1].length += B_PAGE_SIZE;
		fPageCount++;
		return true;
	}

	nextBase = fVecs[0].base - B_PAGE_SIZE;
	if ((phys_addr_t)page->physical_page_number << PAGE_SHIFT == nextBase
		&& (off_t)page->cache_offset == fOffset - 1) {
		// prepend to first iovec and adjust offset
		fVecs[0].base = nextBase;
		fVecs[0].length += B_PAGE_SIZE;
		fOffset = page->cache_offset;
		fPageCount++;
		return true;
	}

	if (((off_t)page->cache_offset == fOffset + fPageCount
			|| (off_t)page->cache_offset == fOffset - 1)
		&& fVecCount < sizeof(fVecs) / sizeof(fVecs[0])) {
		// not physically contiguous or not in the right order
		uint32 vectorIndex;
		if ((off_t)page->cache_offset < fOffset) {
			// we are pre-pending another vector, move the other vecs
			for (uint32 i = fVecCount; i > 0; i--)
				fVecs[i] = fVecs[i - 1];

			fOffset = page->cache_offset;
			vectorIndex = 0;
		} else
			vectorIndex = fVecCount;

		fVecs[vectorIndex].base
			= (phys_addr_t)page->physical_page_number << PAGE_SHIFT;
		fVecs[vectorIndex].length = B_PAGE_SIZE;

		fVecCount++;
		fPageCount++;
		return true;
	}

	return false;
}


status_t
PageWriteTransfer::Schedule(uint32 flags)
{
	off_t writeOffset = (off_t)fOffset << PAGE_SHIFT;
	generic_size_t writeLength = (phys_size_t)fPageCount << PAGE_SHIFT;

	if (fRun != NULL) {
		return fCache->WriteAsync(writeOffset, fVecs, fVecCount, writeLength,
			flags | B_PHYSICAL_IO_REQUEST, this);
	}

	status_t status = fCache->Write(writeOffset, fVecs, fVecCount,
		flags | B_PHYSICAL_IO_REQUEST, &writeLength);

	SetStatus(status, writeLength);
	return fStatus;
}


void
PageWriteTransfer::SetStatus(status_t status, size_t transferred)
{
	// only succeed if all pages up to the last one have been written fully
	// and the last page has at least been written partially
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (B_IO_ERROR: fsync() hands this to the program)
	if (status == B_OK && transferred <= (fPageCount - 1) * B_PAGE_SIZE)
		status = B_IO_ERROR;
	// SPDX-SnippetEnd

	fStatus = status;
}


void
PageWriteTransfer::IOFinished(status_t status, bool partialTransfer,
	generic_size_t bytesTransferred)
{
	SetStatus(status, bytesTransferred);
	fRun->PageWritten(this, fStatus, partialTransfer, bytesTransferred);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static void
note_write(PageWriteFailures& failures, status_t status, bigtime_t started)
{
	if (status == B_OK)
		failures.Written();
	else if (status != B_NO_MEMORY && status != VM_PAGE_WRITTEN_IN_PART)
		failures.Failed(status, started, system_time());
}


/*!	Marks the pages of a transfer that is done, depending on the outcome.
	One bad block fails the write of up to 256 pages. So when the write of more
	than one page failed, each is written again alone: the good ones get to the
	disk, and only what really cannot be written is left. That ends when so many
	of them fail as well that the disk itself must be gone.
	The transfer's cache must be locked; it is unlocked while pages are written.
	\param flags The flags the transfer was scheduled with.
	\param started When it was scheduled.
	\param failures When to give up writing the pages alone.
*/
static void
finish_transfer(PageWriteTransfer& transfer, PageWriteWrapper* wrappers,
	uint32 flags, bigtime_t started, PageWriteFailures& failures,
	PageWriteResult& result)
{
	VMCache* cache = transfer.Cache();
	const uint32 count = transfer.PageCount();
	const bool writeAlone = transfer.Status() != B_OK
		&& transfer.Status() != VM_PAGE_WRITTEN_IN_PART && count > 1
		&& !cache->temporary;

	if (transfer.Status() != B_OK)
		result.transferFailed = true;
	if (!writeAlone && wrappers[0].IsInCache())
		note_write(failures, transfer.Status(), started);

	for (uint32 i = 0; i < count; i++) {
		status_t status = transfer.Status();
		if (writeAlone && wrappers[i].IsInCache() && !failures.ShouldStop()) {
			PageWriteTransfer single;
			single.SetTo(NULL, wrappers[i].Page(), 1);

			cache->Unlock();
			const bigtime_t singleStarted = system_time();
			status = single.Schedule(flags);
			note_write(failures, status, singleStarted);
			cache->Lock();
		}

		wrappers[i].Done(status, result);
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
status_t
PageWriterRun::Init(uint32 maxPages, uint32 maxTransfers,
	uint32 allocationFlags, bool holdsReferences)
{
	fMaxPages = maxPages;
	fMaxTransfers = maxTransfers;
	fHoldsReferences = holdsReferences;
	fWrapperCount = 0;
	fTransferCount = 0;
	fPendingTransfers = 0;

	fWrappers = new(malloc_flags(allocationFlags)) PageWriteWrapper[maxPages];
	fTransfers
		= new(malloc_flags(allocationFlags)) PageWriteTransfer[maxTransfers];
	if (fWrappers == NULL || fTransfers == NULL)
		return B_NO_MEMORY;

	return B_OK;
}
// SPDX-SnippetEnd


PageWriterRun::~PageWriterRun()
{
	delete[] fWrappers;
	delete[] fTransfers;
}


void
PageWriterRun::PrepareNextRun()
{
	fWrapperCount = 0;
	fTransferCount = 0;
	fPendingTransfers = 0;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
/*!	The page's cache must be locked.
	\return \c false when the run has no room for the page; then it is left
		alone.
*/
bool
PageWriterRun::AddPage(vm_page* page)
{
	if (fWrapperCount == fMaxPages)
		return false;

	if (fTransferCount == 0 || !fTransfers[fTransferCount - 1].AddPage(page)) {
		if (fTransferCount == fMaxTransfers)
			return false;
		fTransfers[fTransferCount++].SetTo(this, page,
			page->Cache()->MaxPagesPerAsyncWrite());
	}

	fWrappers[fWrapperCount++].SetTo(page);
	return true;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Schedules the writes of all pages previously added; Finish() waits for
	them. The same thread has to call both.
*/
void
PageWriterRun::Start(uint32 flags)
{
	fFlags = flags;
	fStartTime = system_time();
	atomic_set(&fPendingTransfers, fTransferCount);

	fAllFinishedCondition.Init(this, "page writer wait for I/O");
	fAllFinishedCondition.Add(&fWaitEntry);

	// schedule writes
	for (uint32 i = 0; i < fTransferCount; i++)
		fTransfers[i].Schedule(flags);
}

// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Waits for the writes Start() scheduled, and marks the pages depending on
	the outcome, which is added to \a result.
*/
void
PageWriterRun::Finish(PageWriteResult& result)
{
	// wait until all pages have been written
	fWaitEntry.Wait();

	// A woken waiter can run before NotifyAll() has finished with the
	// condition variable. We may reuse or delete this run immediately.
	fAllFinishedCondition.WaitForNotifications();

	// The page writer's runs have pages of many files of one disk. When that
	// fails each write after a long time, the first two are enough: fsync(),
	// sync() and an unmount wait for the pages of this run.
	PageWriteFailures runFailures;
	PageWriteFailures& failures
		= result.failures != NULL ? *result.failures : runFailures;

	// mark pages depending on whether they could be written or not

	uint32 wrapperIndex = 0;
	for (uint32 i = 0; i < fTransferCount; i++) {
		PageWriteTransfer& transfer = fTransfers[i];
		transfer.Cache()->Lock();

		runFailures.BeginFile();
		finish_transfer(transfer, &fWrappers[wrapperIndex], fFlags, fStartTime,
			failures, result);
		wrapperIndex += transfer.PageCount();

		transfer.Cache()->Unlock();
	}

	ASSERT(wrapperIndex == fWrapperCount);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	for (uint32 i = 0; i < fWrapperCount; i++)
		fWrappers[i].ReleaseMovedCaches();
	// SPDX-SnippetEnd

	for (uint32 i = 0; fHoldsReferences && i < fTransferCount; i++) {
		PageWriteTransfer& transfer = fTransfers[i];
		struct VMCache* cache = transfer.Cache();

		// We've acquired a references for each page
		for (uint32 j = 0; j < transfer.PageCount(); j++) {
			// We release the cache references after all pages were made
			// unbusy again - otherwise releasing a vnode could deadlock.
			cache->ReleaseStoreRef();
			cache->ReleaseRef();
		}
	}
}
// SPDX-SnippetEnd


void
PageWriterRun::PageWritten(PageWriteTransfer* transfer, status_t status,
	bool partialTransfer, size_t bytesTransferred)
{
	if (atomic_add(&fPendingTransfers, -1) == 1)
		fAllFinishedCondition.NotifyAll();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	\param maxPagesToSee Counts down for each page that was looked at.
	\param unmarkedPagesToSee Counts down for each of them that is not marked
		with vm_page::write_failed.
*/
static vm_page*
next_modified_page(VMPageQueue& queue, page_num_t& maxPagesToSee,
	page_num_t& unmarkedPagesToSee)
{
	InterruptsSpinLocker locker(queue.GetLock());

	while (maxPagesToSee > 0) {
		vm_page* page = queue.Head();
		if (page == NULL)
			return NULL;

		queue.Requeue(page, true);

		maxPagesToSee--;
		if (!page->write_failed && unmarkedPagesToSee > 0)
			unmarkedPagesToSee--;

		if (!page->busy)
			return page;
	}

	return NULL;
}
// SPDX-SnippetEnd


/*!	The page writer continuously takes some pages from the modified
	queue, writes them back, and moves them back to the active queue.
	It runs in its own thread, and is only there to keep the number
	of modified pages low, so that more pages can be reused with
	fewer costs.
*/
status_t
ModifiedPageQueue::_PageWriter()
{
	ModifiedPageQueue& queue = *this;

	const uint32 kNumPages = 256;
#ifdef TRACE_VM_PAGE_WRITER
	uint32 writtenPages = 0;
	bigtime_t lastWrittenTime = 0;
	bigtime_t pageCollectionTime = 0;
#endif

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// Two runs: one is written while the next is collected and scheduled,
	// so that the device does not go idle between them.
	PageWriterRun runs[2];
	if (runs[0].Init(kNumPages, kNumPages, 0, true) != B_OK
		|| runs[1].Init(kNumPages, kNumPages, 0, true) != B_OK) {
		panic("page writer: Failed to init PageWriterRun!");
		return B_ERROR;
	}
	uint32 nextRun = 0;

	PageWriterRun* pendingRun = NULL;
	uint32 pendingPages = 0;
	page_num_t pendingPagesSeen = 0;
	bigtime_t pendingStart = 0;
	bigtime_t lastFinished = 0;
	// SPDX-SnippetEnd

	page_num_t pagesSinceLastSuccessfulWrite = 0;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	PageWriteRetry retry;
	uint32 unloggedFailures = 0;
	PageWriterSleep writerSleep;
	status_t lastError = B_OK;
	bigtime_t lastFailureLog = -kFailureLogInterval;

	// One line for all writes that failed, not one for each page: a page that
	// cannot be written is tried again and again.
	auto logFailures = [&]() {
		bigtime_t now = system_time();
		if (unloggedFailures == 0 || now - lastFailureLog < kFailureLogInterval)
			return;

		dprintf("page writer: %" B_PRIu32 " writes failed (%s), %"
			B_PRIuPHYSADDR " pages wait to be tried again\n", unloggedFailures,
			strerror(lastError), FailedPages());
		unloggedFailures = 0;
		lastFailureLog = now;
	};
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// waits for the run in flight, and does all the cleanup
	auto finishPendingRun = [&]() {
		if (pendingRun == NULL)
			return;

		PageWriteResult result;
		pendingRun->Finish(result);
		pendingRun = NULL;
		writerSleep.RunEnded(result.partial);

		if (result.recovered > 0)
			retry.Recovered(system_time());
		if (result.failed > 0) {
			unloggedFailures += result.failed;
			lastError = result.error;
			logFailures();
		}

		if (result.written == 0 && !result.partial)
			pagesSinceLastSuccessfulWrite += pendingPagesSeen;
		else
			pagesSinceLastSuccessfulWrite = 0;

		// (the part of its time it had the device to itself, or shared it
		// with the next run only)
		bigtime_t now = system_time();
		fLastAveragePageWriteDuration = PageWriteQuota::NewAverage(
			fLastAveragePageWriteDuration,
			now - max_c(pendingStart, lastFinished), pendingPages,
			result.transferFailed);
		lastFinished = now;

		// (those who wait for a disk that fails too much get an error)
		if (!IsOverQuota() || HasTooManyFailedPages())
			sUnderQuotaCondition.NotifyAll();

		// Who waits for such a page has its turn now. Otherwise the page is
		// busy again before that thread has the lock of the cache.
		if (result.partial)
			snooze(kWrittenInPartBreak);
	};

	// SPDX-SnippetEnd
	while (fWriterThread >= 0) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		logFailures();

		// Pages that failed do not count: they wait for their next round.
		page_num_t failedPages = FailedPages();
		retry.Update(failedPages, system_time());

		if (writerSleep.MaySleep(queue.Count(), kNumPages, failedPages,
				retry.MayTry(), sUnderQuotaCondition.EntriesCount() > 0)) {
			// nothing urgent: complete the writes before sleeping
			if (pendingRun != NULL) {
				finishPendingRun();
				continue;
			}

			// wait the full amount when nobody's waiting for us (or until
			// pages that failed are to be tried again)
			fPageWriterCondition.Wait(retry.TimeLeft(failedPages, system_time(),
				PageWriteQuota::kLocal), true);
			retry.Update(FailedPages(), system_time());
		}
		// SPDX-SnippetEnd

		page_num_t modifiedPages = queue.Count();
		if (modifiedPages == 0) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			finishPendingRun();
			// SPDX-SnippetEnd
			if (!IsOverQuota()) {
				// If write_modified_page_range() wrote out pages, or if
				// modified pages were discarded, there could be waiters.
				sUnderQuotaCondition.NotifyAll();
			}
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (sUnderQuotaCondition.EntriesCount() > 0) {
				// Programs wait for another disk. There is nothing to do for them
				// here, so do not come back at once.
				fPageWriterCondition.Wait(kNothingToWriteBreak, true);
			}
			// SPDX-SnippetEnd
			continue;
		}

		if (modifiedPages <= pagesSinceLastSuccessfulWrite) {
			// We ran through the whole queue without being able to write a
			// single page. Take a break.
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (But first see how the last run ended: programs may wait for it,
			// and it may have written something.)
			finishPendingRun();
			// SPDX-SnippetEnd
			if (!IsOverQuota())
				sUnderQuotaCondition.NotifyAll();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (pagesSinceLastSuccessfulWrite > 0)
				snooze(500000);
			// SPDX-SnippetEnd
			pagesSinceLastSuccessfulWrite = 0;
		}

#if ENABLE_SWAP_SUPPORT
		const bool activePaging = vm_page_should_do_active_paging();
#endif

		// depending on how urgent it becomes to get pages to disk, we adjust
		// our I/O priority
		uint32 lowPagesState = low_resource_state(B_KERNEL_RESOURCE_PAGES);
		int32 ioPriority = B_IDLE_PRIORITY;
		if (lowPagesState >= B_LOW_RESOURCE_CRITICAL
			|| modifiedPages > MAX_PAGE_WRITER_IO_PRIORITY_THRESHOLD) {
			ioPriority = MAX_PAGE_WRITER_IO_PRIORITY;
		} else {
			ioPriority = (uint64)MAX_PAGE_WRITER_IO_PRIORITY * modifiedPages
				/ MAX_PAGE_WRITER_IO_PRIORITY_THRESHOLD;
		}

		thread_set_io_priority(ioPriority);

		uint32 numPages = 0;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		PageWriterRun& run = runs[nextRun];
		// SPDX-SnippetEnd
		run.PrepareNextRun();

		// collect pages to be written
#ifdef TRACE_VM_PAGE_WRITER
		pageCollectionTime -= system_time();
#endif

		page_num_t maxPagesToSee = modifiedPages;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		uint32 retriedPages = 0;
		// The marked pages can be most of the queue. When it is not their turn,
		// the search ends after the others, not after the whole queue.
		page_num_t unmarkedPagesToSee = FailedPages();
		unmarkedPagesToSee = modifiedPages > unmarkedPagesToSee
			? modifiedPages - unmarkedPagesToSee : 0;
		// SPDX-SnippetEnd

		while (numPages < kNumPages && maxPagesToSee > 0) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			const bool mayRetry = retry.MayTry(retriedPages);
			if (unmarkedPagesToSee == 0 && !mayRetry)
				break;

			vm_page* page = next_modified_page(queue, maxPagesToSee,
				unmarkedPagesToSee);
			// SPDX-SnippetEnd
			if (page == NULL)
				break;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (without the lock of its cache this is only a hint, which is
			// enough: a page that failed is written alone in any case)
			if (page->write_failed && !mayRetry)
				continue;
			// SPDX-SnippetEnd

			PageCacheLocker cacheLocker(page, false);
			if (!cacheLocker.IsLocked())
				continue;

			VMCache *cache = page->Cache();

			// If the page is busy or its state has changed while we were
			// locking the cache, just ignore it.
			if (page->busy || page->State() != PAGE_STATE_MODIFIED)
				continue;

			ModifiedPageQueue* pageQueue = cache->ModifiedQueue();
			if (pageQueue == NULL)
				pageQueue = vm_page_default_modified_queue();
			if (pageQueue != this)
				continue;

			DEBUG_PAGE_ACCESS_START(page);

			// Don't write back wired (locked) pages.
			if (page->WiredCount() > 0) {
				vm_page_set_state(page, PAGE_STATE_ACTIVE);
				DEBUG_PAGE_ACCESS_END(page);
				continue;
			}

			// Write back temporary pages only when we're actively paging.
			if (cache->temporary
#if ENABLE_SWAP_SUPPORT
				&& (!activePaging
					|| !cache->CanWritePage(
							(off_t)page->cache_offset << PAGE_SHIFT))
#endif
				) {
				// We can't/don't want to do anything with this page, so move it
				// to one of the other queues.
				if (page->mappings.IsEmpty())
					vm_page_set_state(page, PAGE_STATE_INACTIVE);
				else
					vm_page_set_state(page, PAGE_STATE_ACTIVE);

				DEBUG_PAGE_ACCESS_END(page);
				continue;
			}

			// We need our own reference to the store, as it might currently be
			// destroyed.
			status_t status = cache->AcquireUnreferencedStoreRef();
			if (status != B_OK) {
				DEBUG_PAGE_ACCESS_END(page);
				cacheLocker.Unlock();
				if (status == B_BUSY)
					thread_yield();
				continue;
			}

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (page->write_failed) {
				retriedPages++;
				retry.Tried(system_time());
			}
			// SPDX-SnippetEnd
			run.AddPage(page);

			DEBUG_PAGE_ACCESS_END(page);
			//dprintf("write page %p, cache %p (%ld)\n", page, page->cache, page->cache->ref_count);
			TPW(WritePage(page));

			cache->AcquireRefLocked();
			numPages++;

			// Write adjacent pages at the same time, if they're also modified.
			if (cache->temporary)
				continue;
			while (page->cache_next != NULL && numPages < kNumPages) {
				page = page->cache_next;
				if (page->busy || page->State() != PAGE_STATE_MODIFIED)
					break;
				if (page->WiredCount() > 0)
					break;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				if (page->write_failed)
					break;
				// SPDX-SnippetEnd

				DEBUG_PAGE_ACCESS_START(page);
				queue.RequeueUnlocked(page, true);
				run.AddPage(page);
				DEBUG_PAGE_ACCESS_END(page);

				cache->AcquireStoreRef();
				cache->AcquireRefLocked();
				numPages++;
				if (maxPagesToSee > 0)
					maxPagesToSee--;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				if (unmarkedPagesToSee > 0)
					unmarkedPagesToSee--;
				// SPDX-SnippetEnd
			}
		}

#ifdef TRACE_VM_PAGE_WRITER
		pageCollectionTime += system_time();
#endif
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (retriedPages == 0 && maxPagesToSee == 0)
			retry.NoneFound(system_time());

		if (numPages == 0) {
			if (pendingRun != NULL) {
				finishPendingRun();
				continue;
			}

			// Nothing in the queue can be written now. Tell those who wait
			// for the quota, and rest: with many such pages we would be back
			// here at once.
			if (!IsOverQuota() || HasTooManyFailedPages())
				sUnderQuotaCondition.NotifyAll();
			fPageWriterCondition.Wait(kNothingToWriteBreak, true);
			continue;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// write pages to disk, then finish the previous run while these are
		// written
		bigtime_t runStart = system_time();
		run.Start(B_VIP_IO_REQUEST);
		finishPendingRun();

		pendingRun = &run;
		pendingPages = numPages;
		pendingPagesSeen = modifiedPages - maxPagesToSee;
		pendingStart = runStart;
		nextRun ^= 1;
		// SPDX-SnippetEnd

#ifdef TRACE_VM_PAGE_WRITER
		// debug output only...
		writtenPages += numPages;
		if (writtenPages >= 1024) {
			bigtime_t now = system_time();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			TRACE(("page writer: scheduled 1024 pages (total: %" B_PRIu64
				" ms, collect: %" B_PRIu64 " ms)\n",
				(now - lastWrittenTime) / 1000, pageCollectionTime / 1000));
			// SPDX-SnippetEnd
			lastWrittenTime = now;

			writtenPages -= 1024;
			pageCollectionTime = 0;
		}
#endif
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	finishPendingRun();
	// SPDX-SnippetEnd
	return B_OK;
}


/*static*/ status_t
ModifiedPageQueue::_WriterThreadEntry(void* _this)
{
	return ((ModifiedPageQueue*)_this)->_PageWriter();
}


//	#pragma mark - private kernel API


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether \a page is to be written: see vm_page_write_modified_page_range().
	The page's cache must be locked.
	\param failedPages Look for the pages whose last write failed, instead of
		the others.
*/
static bool
page_needs_write(vm_page* page, bool testMapModifications, bool failedPages,
	PageWriteResult& result)
{
	if (page->busy)
		return false;
	if (page->write_failed != failedPages) {
		if (page->write_failed)
			result.skippedFailedPages = true;
		return false;
	}
	return page->modified
		|| (testMapModifications && vm_test_map_modification(page));
}


/*!	vm_page_write_modified_page_range() one transfer at a time, waited for:
	what it does when it cannot get the memory for more.
*/
static void
write_modified_page_range_synchronously(struct VMCache* cache,
	uint32 firstPage, uint32 endPage, bool testMapModifications,
	bool failedPages, PageWriteResult& result)
{
	static const uint32 kMaxPages = 256;
	uint32 maxPages = kMaxPages;
	if (cache->MaxPagesPerWrite() >= 0)
		maxPages = min_c((uint32)cache->MaxPagesPerWrite(), kMaxPages);

	const uint32 allocationFlags = HEAP_DONT_WAIT_FOR_MEMORY
		| HEAP_DONT_LOCK_KERNEL_SPACE;

	PageWriteWrapper stackWrapper;
	PageWriteWrapper* wrappers
		= new(malloc_flags(allocationFlags)) PageWriteWrapper[maxPages];
	if (wrappers == NULL) {
		// don't fail, just limit our capabilities
		wrappers = &stackWrapper;
		maxPages = 1;
	}

	uint32 position = firstPage;
	while (!result.failures->ShouldStop() && !result.partial) {
		// Always look the position up again: the pages may have changed while
		// the cache was unlocked.
		PageWriteTransfer transfer;
		uint32 count = 0;
		VMCachePagesTree::Iterator it
			= cache->pages.GetIterator(position, true, true);
		while (vm_page* page = it.Next()) {
			if (page->cache_offset >= endPage)
				break;

			if (page_needs_write(page, testMapModifications, failedPages,
					result)) {
				DEBUG_PAGE_ACCESS_START(page);
				bool added = true;
				if (count == 0)
					transfer.SetTo(NULL, page, maxPages);
				else
					added = transfer.AddPage(page);
				if (added)
					wrappers[count++].SetTo(page);
				DEBUG_PAGE_ACCESS_END(page);
				if (!added)
					break;
			}
			position = page->cache_offset + 1;
		}

		if (count == 0)
			break;

		cache->Unlock();
		const bigtime_t started = system_time();
		transfer.Schedule(0);
		cache->Lock();

		finish_transfer(transfer, wrappers, 0, started, *result.failures,
			result);
	}

	if (wrappers != &stackWrapper)
		delete[] wrappers;
}


/*!	vm_page_write_modified_page_range() with asynchronous writes, in two runs:
	one is written while the next is collected and scheduled. (The caller's
	reference to the cache keeps its store, which may be on its way out: no
	references of our own.)
*/
static void
write_modified_page_range_in_runs(PageWriterRun* runs, struct VMCache* cache,
	uint32 firstPage, uint32 endPage, bool testMapModifications,
	bool failedPages, PageWriteResult& result)
{
	PageWriterRun* pendingRun = NULL;
	uint32 nextRun = 0;
	uint32 position = firstPage;
	bool atEnd = false;
	bool lastRunWritten = false;
	while (!atEnd && !result.failures->ShouldStop() && !result.partial) {
		PageWriterRun& run = runs[nextRun];
		run.PrepareNextRun();

		// Pages that failed go one by one until the disk writes them again:
		// each of them can take long to fail.
		const uint32 maxPages = failedPages && !lastRunWritten ? 1 : UINT32_MAX;

		atEnd = true;
		VMCachePagesTree::Iterator it
			= cache->pages.GetIterator(position, true, true);
		while (vm_page* page = it.Next()) {
			if (page->cache_offset >= endPage)
				break;

			if (page_needs_write(page, testMapModifications, failedPages,
					result)) {
				DEBUG_PAGE_ACCESS_START(page);
				const bool added
					= run.PageCount() < maxPages && run.AddPage(page);
				DEBUG_PAGE_ACCESS_END(page);
				if (!added) {
					// the run is full: the next one starts with this page
					atEnd = false;
					break;
				}
			}
			position = page->cache_offset + 1;
		}

		if (run.PageCount() == 0)
			break;

		cache->Unlock();
		run.Start(0);
		if (pendingRun != NULL) {
			const uint32 failedBefore = result.failed;
			pendingRun->Finish(result);
			lastRunWritten = result.failed == failedBefore;
		}
		cache->Lock();

		pendingRun = &run;
		nextRun ^= 1;
	}

	if (pendingRun != NULL) {
		cache->Unlock();
		pendingRun->Finish(result);
		cache->Lock();
	}
}


/*!	Writes a range of modified pages of a cache to disk.
	You need to hold the VMCache lock when calling this function.
	Note that the cache lock is released in this function.
	The pages whose last write failed come last: when the disk refuses them
	again, the others are written.
	\param cache The cache.
	\param firstPage Offset (in page size units) of the first page in the range.
	\param endPage End offset (in page size units) of the page range. The page
		at this offset is not included.
	\param testMapModifications Whether to invoke vm_test_map_modification()
		to find modified pages that haven't yet been marked as modified.
	\param _failures When to give up. Can be \c NULL; who writes back many
		caches of one disk uses the same object for all of them.
	\return An error when a page of the range could not be written. That page
		is still modified, so the next call tries it again and fails again.
		After too many errors the rest of the range is not tried at all.
		B_INTERRUPTED or B_TIMED_OUT when a page was written only in part and
		this did not go on with it, see PageWriteFailures.
		Pages that \a _failures wants to be skipped are no error.
		Pages that are busy are skipped: the page writer may be writing them.
		Who must know how that ends calls vm_page_write_back_range() instead,
		without a file system lock held.
*/
status_t
vm_page_write_modified_page_range(struct VMCache* cache, uint32 firstPage,
	uint32 endPage, bool testMapModifications, PageWriteFailures* _failures)
{
	if (cache->writing_given_up) {
		return vm_page_has_unwritten_pages(cache, firstPage, endPage)
			? B_IO_ERROR : B_OK;
	}

	static const uint32 kMaxPages = 256;
	static const uint32 kMaxTransfers = 32;
	const uint32 allocationFlags = HEAP_DONT_WAIT_FOR_MEMORY
		| HEAP_DONT_LOCK_KERNEL_SPACE;

	PageWriteFailures ownFailures;
	PageWriteResult result;
	result.failures = _failures != NULL ? _failures : &ownFailures;
	result.failures->BeginFile();
	if (result.failures->ShouldStop())
		return result.failures->Error();

	PageWriterRun* runs = new(malloc_flags(allocationFlags)) PageWriterRun[2];
	if (runs != NULL
		&& (runs[0].Init(kMaxPages, kMaxTransfers, allocationFlags, false)
				!= B_OK
			|| runs[1].Init(kMaxPages, kMaxTransfers, allocationFlags, false)
				!= B_OK)) {
		delete[] runs;
		runs = NULL;
	}

	for (int32 pass = 0; pass < 2; pass++) {
		const bool failedPages = pass == 1;
		if (failedPages && (!result.skippedFailedPages
				|| result.failures->SkipsFailedPages())) {
			break;
		}

		uint32 position = firstPage;
		bool again = false;
		while (true) {
			const bigtime_t started = system_time();
			result.partial = false;
			result.firstPartialPage = UINT32_MAX;

			if (runs != NULL) {
				write_modified_page_range_in_runs(runs, cache, position,
					endPage, testMapModifications, failedPages, result);
			} else {
				write_modified_page_range_synchronously(cache, position,
					endPage, testMapModifications, failedPages, result);
			}

			if (!result.partial || result.failures->ShouldStop())
				break;

			// Go on with the first page that needs more work. It can take very
			// long until it is written, so not without an end.
			if (_failures != NULL) {
				if (again)
					_failures->WrittenInPart(system_time() - started);
				if (!_failures->MayGoOn()) {
					result.error = B_TIMED_OUT;
					break;
				}
			}
			if (thread_is_interrupted(thread_get_current_thread(),
					B_CAN_INTERRUPT)) {
				result.error = B_INTERRUPTED;
				break;
			}
			position = result.firstPartialPage;
			again = true;
		}
		if (result.partial)
			break;
	}

	delete[] runs;
	return result.error;
}


/*!	Like vm_page_write_modified_page_range(), but when this returns B_OK, all
	pages of the range that were modified at the time of the call are on the
	disk. That includes those that were busy and that the other function skips:
	the page writer was writing them, or a program was reading them.
	The cache must be locked; it is unlocked while this writes and waits.
	The caller must not hold a lock that writing or reading a page needs.
	It ends, because it writes each page once: what a program changes after
	that, through mmap(), is not waited for.
	Only a page that somebody else writes in parts can take very long, see
	PageWriteFailures. So who has waited for one part, and finds the page busy
	again, looks for a signal (B_INTERRUPTED) and at the limit of \a failures
	(B_TIMED_OUT). Other pages always end, and neither counts for them.
*/
status_t
vm_page_write_back_range(struct VMCache* cache, uint32 firstPage,
	uint32 endPage, PageWriteFailures* failures)
{
	status_t status = vm_page_write_modified_page_range(cache, firstPage,
		endPage, true, failures);

	uint32 position = firstPage;
	bool partial = false;
		// the page at the position was written only in part while this waited
	while (status == B_OK) {
		// what is on its way to or from the disk, or is still (or again)
		// modified
		VMCachePagesTree::Iterator it
			= cache->pages.GetIterator(position, true, true);
		vm_page* page;
		while ((page = it.Next()) != NULL && page->cache_offset < endPage) {
			if ((page->busy && page->busy_io) || page->write_failed
				|| vm_test_map_modification(page)) {
				break;
			}
		}
		if (page == NULL || page->cache_offset >= endPage)
			break;

		if (page->cache_offset != position)
			partial = false;
		position = page->cache_offset;
		if (page->busy) {
			if (partial && failures != NULL && !failures->MayGoOn())
				return B_TIMED_OUT;
			if (partial && thread_is_interrupted(thread_get_current_thread(),
					B_CAN_INTERRUPT)) {
				return B_INTERRUPTED;
			}

			// Look at it again after that: whether it was written shows only
			// then.
			const bigtime_t started = system_time();
			const bool again = partial;
			const uint32 events
				= cache->WaitForPageEvents(page, PAGE_EVENT_NOT_BUSY, true);
			partial = (events & PAGE_EVENT_WRITTEN_IN_PART) != 0;
			if (partial && again && failures != NULL)
				failures->WrittenInPart(system_time() - started);
			continue;
		}

		if (page->write_failed && failures != NULL
			&& failures->SkipsFailedPages()) {
			return B_IO_ERROR;
		}
		status = vm_page_write_modified_page_range(cache, position,
			position + 1, true, failures);
		position++;
	}

	return status;
}


/*!	Whether a page of the range is modified, or being written (or read).
	The cache must be locked.
*/
bool
vm_page_has_unwritten_pages(struct VMCache* cache, uint32 firstPage,
	uint32 endPage)
{
	VMCachePagesTree::Iterator it
		= cache->pages.GetIterator(firstPage, true, true);
	while (vm_page* page = it.Next()) {
		if (page->cache_offset >= endPage)
			break;
		if (page->busy || page->write_failed || vm_test_map_modification(page))
			return true;
	}
	return false;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	You need to hold the VMCache lock when calling this function.
	Note that the cache lock is released in this function.
	See vm_page_write_modified_page_range().
*/
status_t
vm_page_write_modified_pages(VMCache* cache, PageWriteFailures* failures)
{
	return vm_page_write_modified_page_range(cache, 0,
		(cache->virtual_end + B_PAGE_SIZE - 1) >> PAGE_SHIFT, true, failures);
}
// SPDX-SnippetEnd


/*!	Schedules the page writer to write back the specified \a page.
	Note, however, that it might not do this immediately, and it can well
	take several seconds until the page is actually written out.
*/
void
vm_page_schedule_write_page(vm_page *page)
{
	ASSERT(page->State() == PAGE_STATE_MODIFIED);

	VMPageQueue* queue = NULL;
	vm_page_requeue(page, false, &queue);

	((ModifiedPageQueue*)queue)->NotifyWriter();
}


/*!	Cache must be locked.
*/
void
vm_page_schedule_write_page_range(struct VMCache *cache, uint32 firstPage,
	uint32 endPage)
{
	VMPageQueue* queue = NULL;

	uint32 modified = 0;
	for (VMCachePagesTree::Iterator it
				= cache->pages.GetIterator(firstPage, true, true);
			vm_page *page = it.Next();) {
		if (page->cache_offset >= endPage)
			break;

		if (!page->busy && page->State() == PAGE_STATE_MODIFIED) {
			DEBUG_PAGE_ACCESS_START(page);
			vm_page_requeue(page, false, &queue);
			modified++;
			DEBUG_PAGE_ACCESS_END(page);
		}
	}

	if (modified > 0)
		((ModifiedPageQueue*)queue)->NotifyWriter();
}


ModifiedPageQueue::~ModifiedPageQueue()
{
	thread_id writerThread = fWriterThread;
	if (writerThread >= 0) {
		fWriterThread = -1;
		fPageWriterCondition.WakeUp();
		wait_for_thread(writerThread, NULL);
	}

	atomic_add64(&sGlobalModifiedCount, -fLastReportedModifiedCount);
	fLastReportedModifiedCount = 0;

	atomic_add64(&sGlobalEstimatedWriteDuration, -fLastReportedEstimatedWriteDuration);
	fLastReportedEstimatedWriteDuration = 0;
}


status_t
ModifiedPageQueue::StartWriter(const char* name)
{
	if (sGlobalEstimatedWriteDuration == -1) {
		sUnderQuotaCondition.Init(this, "pguq");
		sGlobalEstimatedWriteDuration = 0;
	}

	fPageWriterCondition.Init("pgwr");
	fLastAveragePageWriteDuration = 1000;

	char threadName[B_OS_NAME_LENGTH];
	snprintf(threadName, sizeof(threadName), "page writer: %s", name);
	fWriterThread = spawn_kernel_thread(&_WriterThreadEntry, threadName,
		B_NORMAL_PRIORITY + 1, this);
	if (fWriterThread < 0)
		return fWriterThread;

	return resume_thread(fWriterThread);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether so many pages failed to be written that no more should be added.
*/
bool
ModifiedPageQueue::HasTooManyFailedPages()
{
	return FailedPages()
		> PageWriteRetry::FailedPagesLimit(vm_page_num_pages());
}
// SPDX-SnippetEnd


bool
ModifiedPageQueue::IsOverQuota(page_num_t additionalPages)
{
	InterruptsSpinLocker _(fLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Pages whose write failed do not count. Nobody knows when they can be
	// written, and who waits for the quota waits without a limit.
	const page_num_t failedPages = FailedPages();
	const page_num_t writablePages
		= fCount > failedPages ? fCount - failedPages : 0;
	bigtime_t estimatedWriteDuration
		= writablePages * fLastAveragePageWriteDuration;
	// SPDX-SnippetEnd
	if ((int64)fCount != fLastReportedModifiedCount
			|| estimatedWriteDuration != fLastReportedEstimatedWriteDuration) {
		atomic_add64(&sGlobalModifiedCount, fCount - fLastReportedModifiedCount);
		fLastReportedModifiedCount = fCount;

		atomic_add64(&sGlobalEstimatedWriteDuration,
			estimatedWriteDuration - fLastReportedEstimatedWriteDuration);
		fLastReportedEstimatedWriteDuration = estimatedWriteDuration;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return PageWriteQuota::IsOver(writablePages, fLastAveragePageWriteDuration,
		additionalPages, atomic_get64(&sGlobalEstimatedWriteDuration));
	// SPDX-SnippetEnd
}


status_t
ModifiedPageQueue::WaitIfOverQuota(page_num_t additionalPages,
	bigtime_t timeout, uint32 flags)
{
	if ((flags & B_RELATIVE_TIMEOUT) != 0) {
		// Convert to an absolute timeout, so that we can wait multiple times if needed.
		timeout += system_time();
		flags = (flags & ~B_RELATIVE_TIMEOUT) | B_ABSOLUTE_TIMEOUT;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (HasTooManyFailedPages())
		return B_IO_ERROR;
	// SPDX-SnippetEnd

	while (IsOverQuota(additionalPages)) {
		ConditionVariableEntry waitEntry;
		sUnderQuotaCondition.Add(&waitEntry);

		if (!IsOverQuota(additionalPages))
			return B_OK;

		fPageWriterCondition.WakeUp();
		status_t status = waitEntry.Wait(flags, timeout);
		if (status != B_OK)
			return status;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (HasTooManyFailedPages())
			return B_IO_ERROR;

		// SPDX-SnippetEnd
		// The queue itself is now under-quota, but it may still be over
		// when considering additionalPages. So, we loop again.
	}

	return B_OK;
}
