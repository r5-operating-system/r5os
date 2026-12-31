/*
 * Copyright 2003-2009, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
#ifndef _KERNEL_TLS_H
#define _KERNEL_TLS_H


#include <support/TLS.h>


#define TLS_SIZE (TLS_MAX_KEYS * sizeof(void *))
#define TLS_COMPAT_SIZE (TLS_MAX_KEYS * sizeof(uint32))

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// What the kernel gives every thread from its thread pointer on (#6615), a
// page boundary: the slots, and from the next page on the static TLS block,
// where the runtime loader puts the thread-local data of images
// (runtime_loader, elf_tls.cpp). Only the pages that are used take memory.
#define TLS_STATIC_BLOCK_OFFSET	B_PAGE_SIZE
#ifdef B_HAIKU_64_BIT
#	define TLS_STATIC_BLOCK_SIZE	((size_t)1024 * 1024)
#else
#	define TLS_STATIC_BLOCK_SIZE	((size_t)64 * 1024)
#endif
#define TLS_AREA_SIZE	(TLS_STATIC_BLOCK_OFFSET + TLS_STATIC_BLOCK_SIZE)
// SPDX-SnippetEnd

enum {
	TLS_BASE_ADDRESS_SLOT = 0,
		// contains the address of the local storage space

	TLS_THREAD_ID_SLOT,
	TLS_ERRNO_SLOT,
	TLS_ON_EXIT_THREAD_SLOT,
	TLS_USER_THREAD_SLOT,
	TLS_DYNAMIC_THREAD_VECTOR,
	TLS_MALLOC_SLOT,
	TLS_LOCALE_SLOT,

	// Note: these entries can safely be changed between
	// releases; 3rd party code always calls tls_allocate()
	// to get a free slot

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// The static-TLS snapshot this thread has copied
	// (runtime_loader, elf_tls.cpp). Not handed out by tls_allocate():
	// runtime_loader links its own tls.o, so its gNextSlot is not
	// libroot's. This index is where TLS_FIRST_FREE_SLOT used to be.
	TLS_STATIC_TLS_READY,
	// The thread_local destructors of this thread, newest first
	// (__cxa_thread_atexit_impl() in libroot's thread.c).
	TLS_THREAD_DTORS_SLOT,
	// SPDX-SnippetEnd

	TLS_FIRST_FREE_SLOT
		// the first free slot for user allocations
};

#endif	/* _KERNEL_TLS_H */
