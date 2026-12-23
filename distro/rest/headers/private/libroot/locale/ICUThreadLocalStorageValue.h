/*
 * Copyright 2011, Oliver Tappe, zooey@hirschkaefer.de.
 * Distributed under the terms of the MIT License.
 */
#ifndef _ICU_THREAD_LOCAL_STORAGE_VALUE_H
#define _ICU_THREAD_LOCAL_STORAGE_VALUE_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <locale.h>
// SPDX-SnippetEnd
#include <pthread.h>

#include <unicode/ucnv.h>

#include <SupportDefs.h>


namespace BPrivate {
namespace Libroot {


struct ICUThreadLocalStorageValue {
			UConverter*			converter;
			char				charset[64];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// What setlocale(category, NULL) and nl_langinfo(CODESET) gave this
			// thread (issue #5620).
			char				localeNames[LC_LAST + 1][128];
			char				localeDescription[1024];
			char				codeset[UCNV_MAX_CONVERTER_NAME_LENGTH];
// SPDX-SnippetEnd

								ICUThreadLocalStorageValue();
								~ICUThreadLocalStorageValue();

	static	status_t			GetInstanceForKey(pthread_key_t tlsKey,
									ICUThreadLocalStorageValue*& instanceOut);
};


}	// namespace Libroot
}	// namespace BPrivate


#endif	// _ICU_THREAD_LOCAL_STORAGE_VALUE_H
