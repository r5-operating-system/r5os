/*
** Copyright 2011, Oliver Tappe, zooey@hirschkaefer.de. All rights reserved.
** Distributed under the terms of the MIT License.
*/

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
#include <pthread.h>
// SPDX-SnippetEnd

#include <wchar_private.h>


size_t
__wcstombs(char* s, const wchar_t* pwcs, size_t n)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// One state for every thread: with the ICU locale backend it holds the
	// converter, which must not be used by two threads at once (POSIX does
	// not allow this function to be unsafe in threads).
	static mbstate_t internalMbState;
	static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
	size_t result;

	pthread_mutex_lock(&lock);
	result = __wcsrtombs(s, &pwcs, n, &internalMbState);
	pthread_mutex_unlock(&lock);
	return result;
	// SPDX-SnippetEnd
}


B_DEFINE_WEAK_ALIAS(__wcstombs, wcstombs);
