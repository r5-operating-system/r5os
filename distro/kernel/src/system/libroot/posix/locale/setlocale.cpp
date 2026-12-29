/*
 * Copyright 2004-2007, Axel Dörfler, axeld@pinc-software.de
 * Copyright 2010, Oliver Tappe, zooey@hirschkaefer.de
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include <ctype.h>
#include <locale.h>
#include <strings.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <string.h>
// SPDX-SnippetEnd

#include <ErrnoMaintainer.h>

#include "LocaleBackend.h"
#include "LocaleInternal.h"


using BPrivate::Libroot::gGlobalLocaleBackend;
using BPrivate::Libroot::GetLocalesFromEnvironment;
using BPrivate::Libroot::LocaleBackend;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
using BPrivate::Libroot::SetLocaleLocker;
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The string setlocale(LC_ALL, NULL) returns when the categories differ
	("LC_COLLATE=...;LC_CTYPE=...;..." from ICULocaleBackend::_QueryLocale())
	is split into one locale per category, so that setlocale(LC_ALL, ...)
	takes it back, as POSIX asks (Haiku ticket #18980). Like glibc, every
	category must be named once. \a buffer keeps the names that
	\a locales points to; the string may be the backend's own buffer, which
	setting a category overwrites.
*/
static bool
split_composite_locale(const char* composite, char* buffer, size_t bufferSize,
	const char** locales)
{
	// The order of locale.h, as in GetLocalesFromEnvironment().
	static const char* const kCategoryNames[LC_LAST + 1] = {
		"LC_ALL",
		"LC_COLLATE",
		"LC_CTYPE",
		"LC_MONETARY",
		"LC_NUMERIC",
		"LC_TIME",
		"LC_MESSAGES"
	};
	if (strlcpy(buffer, composite, bufferSize) >= bufferSize)
		return false;

	char* next = buffer;
	while (next != NULL && *next != '\0') {
		char* item = next;
		next = strchr(item, ';');
		if (next != NULL)
			*next++ = '\0';

		char* value = strchr(item, '=');
		if (value == NULL || value[1] == '\0')
			return false;
		*value++ = '\0';

		int category = -1;
		for (int lc = 1; lc <= LC_LAST; lc++) {
			if (strcmp(item, kCategoryNames[lc]) == 0) {
				category = lc;
				break;
			}
		}
		if (category < 0 || locales[category] != NULL)
			return false;
		locales[category] = value;
	}

	for (int lc = 1; lc <= LC_LAST; lc++) {
		if (locales[lc] == NULL)
			return false;
	}
	return true;
}
// SPDX-SnippetEnd


extern "C" char*
setlocale(int category, const char* locale)
{
	BPrivate::ErrnoMaintainer errnoMaintainer;

	if (category < 0 || category > LC_LAST)
		return NULL;

	if (locale == NULL)
		return const_cast<char*>(getlocalename_l(category, LC_GLOBAL_LOCALE));

	// we may have to invoke SetLocale once for each category, so we use an
	// array to collect the locale per category
	const char* locales[LC_LAST + 1];
	for (int lc = 0; lc <= LC_LAST; lc++)
		locales[lc] = NULL;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	char compositeBuffer[1024];
		// longer than the longest name of all categories
	if (*locale == '\0')
		GetLocalesFromEnvironment(category, locales);
	else if (category == LC_ALL && strchr(locale, '=') != NULL) {
		if (!split_composite_locale(locale, compositeBuffer,
				sizeof(compositeBuffer), locales)) {
			return NULL;
		}
	} else
		locales[category] = locale;
// SPDX-SnippetEnd

	if (gGlobalLocaleBackend == NULL) {
		// for any locale other than POSIX/C, we try to activate the ICU
		// backend
		bool needBackend = false;
		for (int lc = 0; lc <= LC_LAST; lc++) {
			if (locales[lc] != NULL && strcasecmp(locales[lc], "POSIX") != 0
					&& strcasecmp(locales[lc], "C") != 0) {
				needBackend = true;
				break;
			}
		}
		if (needBackend && LocaleBackend::LoadBackend() != B_OK)
			return NULL;
	}

	if (gGlobalLocaleBackend != NULL) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		SetLocaleLocker locker;
		return const_cast<char*>(
			gGlobalLocaleBackend->SetLocales(category, locales));
		// SPDX-SnippetEnd
	}

	return const_cast<char*>("POSIX");
}
