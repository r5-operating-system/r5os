/*
 * Copyright 2011, Oliver Tappe, zooey@hirschkaefer.de.
 * Distributed under the terms of the MIT License.
 */
#ifndef _ICU_THREAD_LOCAL_STORAGE_VALUE_H
#define _ICU_THREAD_LOCAL_STORAGE_VALUE_H


#include <pthread.h>

#include <unicode/ucnv.h>

#include <SupportDefs.h>


namespace BPrivate {
namespace Libroot {


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Guards the ICU locale and the collator of every category, the list of names
// and the list of the values below (issue #5620). Hold it for a few copies only:
// ICU must not be called with it, since ICU may ask for the locale itself.
struct ICUDataLocker {
								ICUDataLocker();
								~ICUDataLocker();

	static	void				Fork(int phase);
									// one of LOCALE_FORK_*
};
// SPDX-SnippetEnd


struct ICUThreadLocalStorageValue {
			UConverter*			converter;
			char				charset[64];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// pthread_key_delete() runs no destructors, so the backend has to
			// find the values of all its threads (issue #5620).
			ICUThreadLocalStorageValue*	next;
			pthread_key_t		key;
			pthread_t			thread;
// SPDX-SnippetEnd

								ICUThreadLocalStorageValue();
								~ICUThreadLocalStorageValue();

	static	status_t			GetInstanceForKey(pthread_key_t tlsKey,
									ICUThreadLocalStorageValue*& instanceOut);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	static	void				DeleteForThread(void* value);
									// the destructor of the key
	static	void				DeleteKey(pthread_key_t tlsKey);
// SPDX-SnippetEnd
};


}	// namespace Libroot
}	// namespace BPrivate


#endif	// _ICU_THREAD_LOCAL_STORAGE_VALUE_H
