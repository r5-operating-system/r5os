/*
 * Copyright 2010-2011, Oliver Tappe, zooey@hirschkaefer.de.
 * Distributed under the terms of the MIT License.
 */
#ifndef _ICU_CATEGORY_DATA_H
#define _ICU_CATEGORY_DATA_H

#include <pthread.h>

#include <unicode/locid.h>
#include <unicode/unistr.h>

#include <SupportDefs.h>

#include "ICUThreadLocalStorageValue.h"


namespace BPrivate {
namespace Libroot {


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The names of locales and charsets that a program ever used, once each. They are
// never freed: programs keep what setlocale() and nl_langinfo(CODESET) gave them
// (issue #5620). There are only as many as a program has asked for.
struct ICUName {
			ICUName*			next;
			char				text[1];

	static	ICUName*			Allocate(size_t size);
			// Takes over \a spare, which has room for \a text. Returns NULL
			// only without a spare, when there is no memory.
	static	const char*			Get(const char* text, ICUName* spare = NULL);
};
// SPDX-SnippetEnd


class ICUCategoryData {
public:
								ICUCategoryData(pthread_key_t tlsKey);
	virtual 					~ICUCategoryData();

	virtual	status_t			SetTo(const U_NAMESPACE_QUALIFIER Locale&
										locale,
									const char* posixLocaleName);
	virtual	status_t			SetToPosix();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			const char*			PosixLocaleName() const
									{ return fPosixLocaleName; }
			// A copy: another thread may be setting the locale.
			U_NAMESPACE_QUALIFIER Locale	ICULocale() const;
// SPDX-SnippetEnd

protected:
			status_t			_ConvertUnicodeStringToLocaleconvEntry(
									const U_NAMESPACE_QUALIFIER UnicodeString&
										string,
									char* destination, int destinationSize,
									const char* defaultValue = "");

			status_t			_GetConverter(UConverter*& converterOut);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t			_GetConverter(UConverter*& converterOut,
									const char* charset);

			// Without a lock: mbrtowc() asks this for every character.
			const char*			_GivenCharset() const
									{ return __atomic_load_n(&fGivenCharset,
										__ATOMIC_ACQUIRE); }
// SPDX-SnippetEnd

	static	const uint16		skMaxPosixLocaleNameLen = 128;
	static	const size_t		skLCBufSize = 16;

			pthread_key_t		fThreadLocalStorageKey;
			U_NAMESPACE_QUALIFIER Locale	fLocale;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// from ICUName, or constants
			const char*			fPosixLocaleName;
			const char*			fGivenCharset;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
private:
			void				_Set(const U_NAMESPACE_QUALIFIER Locale& locale,
									const char* posixLocaleName,
									const char* charset);
// SPDX-SnippetEnd
};


}	// namespace Libroot
}	// namespace BPrivate


#endif	// _ICU_CATEGORY_DATA_H
