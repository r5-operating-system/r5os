/*
 * Copyright 2010-2013, Ingo Weinhold, ingo_weinhold@gmx.de.
 * Copyright 2024, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT license.
 */
#ifndef CACHE_SUPPORT_H
#define CACHE_SUPPORT_H


static void
cache_get_pages(VMCache* cache, off_t offset, off_t length, bool isWrite, vm_page** pages)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Gets the pages, and marks them busy. For a write the pages that are missing
	// are made, and go into the cache at once: busy, so that a page fault on a
	// mapping of the cache waits for the data instead of making its own page.
	const size_t pageCount = length / B_PAGE_SIZE;
	vm_page_reservation reservation;
	size_t reserved = 0;

	AutoLocker<VMCache> locker(cache);

	size_t index = 0;
	while (index < pageCount) {
		const off_t pageOffset = offset + (off_t)index * B_PAGE_SIZE;
		vm_page* page = cache->LookupPage(pageOffset);
		if (page != NULL) {
			if (page->busy) {
				cache->WaitForPageEvents(page, PAGE_EVENT_NOT_BUSY, true);
				continue;
			}

			page->busy = true;
		} else if (isWrite) {
			if (reserved == 0) {
				// Count what is missing, and look again with the reservation.
				size_t missing = 0;
				for (size_t i = index; i < pageCount; i++) {
					if (cache->LookupPage(offset + (off_t)i * B_PAGE_SIZE) == NULL)
						missing++;
				}
				locker.Unlock();
				vm_page_reserve_pages(&reservation, missing, VM_PRIORITY_SYSTEM);
				reserved = missing;
				locker.Lock();
				continue;
			}

			page = vm_page_allocate_page(&reservation, VM_PAGE_ALLOC_CLEAR
				| PAGE_STATE_WIRED | VM_PAGE_ALLOC_BUSY);
			reserved--;
			cache->InsertPage(page, pageOffset);
			DEBUG_PAGE_ACCESS_END(page);
		}

		pages[index++] = page;
	}

	locker.Unlock();

	if (reserved > 0)
		vm_page_unreserve_pages(&reservation);
	// SPDX-SnippetEnd
}


static void
cache_put_pages(VMCache* cache, off_t offset, off_t length, vm_page** pages, bool success)
{
	AutoLocker<VMCache> locker(cache);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Mark all pages unbusy. After an error a new page stays: where nothing was
	// written it is zero, as a missing page is.
	const size_t pageCount = length / B_PAGE_SIZE;
	for (size_t index = 0; index < pageCount; index++) {
		if (pages[index] != NULL)
			cache->MarkPageUnbusy(pages[index]);
	}
	// SPDX-SnippetEnd
}


#endif	// CACHE_SUPPORT_H
