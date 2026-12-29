/*
 * Copyright 2022, Trung Nguyen, trungnt282910@gmail.com
 * All rights reserved. Distributed under the terms of the MIT License.
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */


#include <new>
#include <errno.h>
#include <locale.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <stdlib.h>
// SPDX-SnippetEnd
#include <strings.h>

#include <ErrnoMaintainer.h>

#include "LocaleBackend.h"
#include "LocaleInternal.h"


using BPrivate::Libroot::gGlobalLocaleBackend;
using BPrivate::Libroot::gGlobalLocaleDataBridge;
using BPrivate::Libroot::GetCurrentLocaleInfo;
using BPrivate::Libroot::GetLocalesFromEnvironment;
using BPrivate::Libroot::LocaleBackend;
using BPrivate::Libroot::LocaleBackendData;
using BPrivate::Libroot::LocaleDataBridge;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
using BPrivate::Libroot::SetLocaleLocker;
// SPDX-SnippetEnd


extern "C" locale_t
duplocale(locale_t l)
{
	LocaleBackendData* locObj = (LocaleBackendData*)l;

	LocaleBackendData* newObj = new (std::nothrow) LocaleBackendData;
	if (newObj == NULL) {
		errno = ENOMEM;
		return (locale_t)0;
	}
	newObj->magic = LOCALE_T_MAGIC;
	newObj->backend = NULL;
	newObj->databridge = NULL;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	LocaleBackend* backend = l == LC_GLOBAL_LOCALE ? gGlobalLocaleBackend
		: __atomic_load_n(&locObj->backend, __ATOMIC_ACQUIRE);
	// SPDX-SnippetEnd

	if (backend == NULL)
		return (locale_t)newObj;

	// Check if everything is set to "C" or "POSIX",
	// and avoid making a backend.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The names stay valid, so only asking for them has to be one step: another
	// thread may be setting the global locale (issue #5620).
	const char* names[LC_LAST + 1];
	{
		SetLocaleLocker locker;
		for (int lc = 0; lc <= LC_LAST; lc++)
			names[lc] = backend->SetLocale(lc, NULL);
	}
	const char* localeDescription = names[LC_ALL];
	// SPDX-SnippetEnd

	if ((strcasecmp(localeDescription, "POSIX") == 0)
			|| (strcasecmp(localeDescription, "C") == 0)) {
		return (locale_t)newObj;
	}

	LocaleBackend*& newBackend = newObj->backend;
	LocaleDataBridge*& newDataBridge = newObj->databridge;

	status_t status = LocaleBackend::CreateBackend(newBackend);

	if (newBackend == NULL) {
		errno = status;
		delete newObj;
		return (locale_t)0;
	}

	newDataBridge = new (std::nothrow) LocaleDataBridge(false);

	if (newDataBridge == NULL) {
		errno = ENOMEM;
		LocaleBackend::DestroyBackend(newBackend);
		delete newObj;
		return (locale_t)0;
	}

	newBackend->Initialize(newDataBridge);

	// Skipping LC_ALL. Asking for LC_ALL would force the backend
	// to query each other value once, anyway.
	for (int lc = 1; lc <= LC_LAST; ++lc) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (newBackend->SetLocale(lc, names[lc]) == NULL) {
			LocaleBackend::DestroyBackend(newBackend);
			delete newDataBridge;
			delete newObj;
			errno = ENOMEM;
			return (locale_t)0;
		}
		// SPDX-SnippetEnd
	}

	return (locale_t)newObj;
}


extern "C" void
freelocale(locale_t l)
{
	LocaleBackendData* locobj = (LocaleBackendData*)l;

	if (locobj->backend) {
		LocaleBackend::DestroyBackend(locobj->backend);
		LocaleDataBridge* databridge = locobj->databridge;
		delete databridge;
	}
	delete locobj;
}


extern "C" locale_t
newlocale(int category_mask, const char* locale, locale_t base)
{
	if (((category_mask | LC_ALL_MASK) != LC_ALL_MASK) || (locale == NULL)) {
		errno = EINVAL;
		return (locale_t)0;
	}

	bool newObject = false;
	LocaleBackendData* localeObject = (LocaleBackendData*)base;

	if (localeObject == NULL) {
		localeObject = new (std::nothrow) LocaleBackendData;
		if (localeObject == NULL) {
			errno = ENOMEM;
			return (locale_t)0;
		}
		localeObject->magic = LOCALE_T_MAGIC;
		localeObject->backend = NULL;
		localeObject->databridge = NULL;

		newObject = true;
	}

	LocaleBackend*& backend = localeObject->backend;
	LocaleDataBridge*& databridge = localeObject->databridge;

	const char* locales[LC_LAST + 1];
	for (int lc = 0; lc <= LC_LAST; lc++)
		locales[lc] = NULL;

	if (*locale == '\0') {
		if (category_mask == LC_ALL_MASK) {
			GetLocalesFromEnvironment(LC_ALL, locales);
		} else {
			for (int lc = 1; lc <= LC_LAST; ++lc) {
				if (category_mask & (1 << (lc - 1)))
					GetLocalesFromEnvironment(lc, locales);
			}
		}
	} else {
		if (category_mask == LC_ALL_MASK) {
			locales[LC_ALL] = locale;
		}
		for (int lc = 1; lc <= LC_LAST; ++lc) {
			if (category_mask & (1 << (lc - 1)))
				locales[lc] = locale;
		}
	}

	if (backend == NULL) {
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
		if (needBackend) {
			status_t status = LocaleBackend::CreateBackend(backend);
			if (backend == NULL) {
				errno = status;
				if (newObject) {
					delete localeObject;
				}
				return (locale_t)0;
			}
			databridge = new (std::nothrow) LocaleDataBridge(false);
			if (databridge == NULL) {
				errno = ENOMEM;
				LocaleBackend::DestroyBackend(backend);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// base stays valid, and freelocale() must not free this again
				backend = NULL;
				// SPDX-SnippetEnd
				if (newObject) {
					delete localeObject;
				}
				return (locale_t)0;
			}
			backend->Initialize(databridge);
		}
	}

	BPrivate::ErrnoMaintainer errnoMaintainer;

	if (backend != NULL) {
		for (int lc = 0; lc <= LC_LAST; lc++) {
			if (locales[lc] != NULL) {
				locale = backend->SetLocale(lc, locales[lc]);
				if (lc == LC_ALL) {
					// skip the rest, LC_ALL overrides
					break;
				}
			}
		}
	}

	return (locale_t)localeObject;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Makes the backend of a locale that was made without one, the C locale.
	Several threads can be the first to use it at the same time (issue #5620),
	so it is made apart and put in place in one step, or thrown away when
	another thread was faster. The lock is not held while it is made: that can
	load the add-on, and take the lock of the runtime loader.
*/
static status_t
create_c_backend(LocaleBackendData* locale)
{
	LocaleBackend* backend = NULL;
	status_t status = LocaleBackend::CreateBackend(backend);
	if (backend == NULL)
		return status;

	LocaleDataBridge* databridge = new (std::nothrow) LocaleDataBridge(false);
	if (databridge == NULL) {
		LocaleBackend::DestroyBackend(backend);
		return ENOMEM;
	}
	backend->Initialize(databridge);

	{
		SetLocaleLocker locker;
		if (locale->databridge == NULL) {
			__atomic_store_n(&locale->backend, backend, __ATOMIC_RELEASE);
			__atomic_store_n(&locale->databridge, databridge,
				__ATOMIC_RELEASE);
			return B_OK;
		}
	}
	LocaleBackend::DestroyBackend(backend);
	delete databridge;
	return B_OK;
}
// SPDX-SnippetEnd


extern "C" locale_t
uselocale(locale_t newLoc)
{
	locale_t oldLoc = (locale_t)GetCurrentLocaleInfo();
	if (oldLoc == NULL) {
		oldLoc = LC_GLOBAL_LOCALE;
	}

	if (newLoc != (locale_t)0) {
		// Avoid expensive TLS reads with a local variable.
		locale_t appliedLoc = oldLoc;

		if (newLoc == LC_GLOBAL_LOCALE) {
			appliedLoc = NULL;
		} else {
			if (((LocaleBackendData*)newLoc)->magic != LOCALE_T_MAGIC) {
				errno = EINVAL;
				return (locale_t)0;
			}
			appliedLoc = newLoc;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// First the backend, so that a failure leaves the thread's locale.
		LocaleBackendData* applied = (LocaleBackendData*)appliedLoc;
		if (applied != NULL && __atomic_load_n(&applied->databridge,
				__ATOMIC_ACQUIRE) == NULL) {
			status_t status = create_c_backend(applied);
			if (status != B_OK && status != B_MISSING_LIBRARY) {
				errno = status;
				return (locale_t)0;
			}
		}

		SetCurrentLocaleInfo(applied);

		if (applied != NULL) {
			LocaleDataBridge* databridge = __atomic_load_n(
				&applied->databridge, __ATOMIC_ACQUIRE);
			// Without libroot-addon-icu the global locale is still the C
			// locale, and cannot be set to any other: nothing to do.
			if (databridge != NULL)
				databridge->ApplyToCurrentThread();
		} else
			gGlobalLocaleDataBridge.ApplyToCurrentThread();
		// SPDX-SnippetEnd
	}

	return oldLoc;
}


extern "C" const char*
getlocalename_l(int category, locale_t l)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	LocaleBackend* backend = l == LC_GLOBAL_LOCALE ? gGlobalLocaleBackend
		: __atomic_load_n(&((LocaleBackendData*)l)->backend, __ATOMIC_ACQUIRE);
	// SPDX-SnippetEnd
	if (backend == NULL)
		return "POSIX";
	return backend->SetLocale(category, NULL);
}


extern "C" locale_t
__posix_locale_t()
{
	static LocaleBackendData posix_locale_t;
	posix_locale_t.backend = NULL;
	posix_locale_t.databridge = NULL;
	return &posix_locale_t;
}


extern "C" locale_t
__current_locale_t()
{
	locale_t locale = (locale_t)GetCurrentLocaleInfo();
	if (locale == NULL) {
		// If we're called during initialization, the globals might not have
		// been set up yet.
		if (gGlobalLocaleDataBridge.posixLanginfo == NULL)
			return __posix_locale_t();

		static LocaleBackendData global_locale_t;
		global_locale_t.backend = gGlobalLocaleBackend;
		global_locale_t.databridge = &gGlobalLocaleDataBridge;
		return (locale_t)&global_locale_t;
	}

	return locale;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Runs one of strtod(), strtof() or strtold() in the given locale (#3235):
	it becomes the thread's locale for the call, as with uselocale(), and the
	thread's previous locale comes back afterwards. strtod() reads the
	decimal point of the thread's locale. errno is the conversion's.
*/
template<typename Type, Type (*Convert)(const char*, char**)>
static Type
convert_in_locale(const char* string, char** end, locale_t locale)
{
	locale_t previous = uselocale(locale);
	if (previous == (locale_t)0) {
		// not a locale: uselocale() has set errno to EINVAL
		if (end != NULL)
			*end = const_cast<char*>(string);
		return 0;
	}

	Type value = Convert(string, end);

	BPrivate::ErrnoMaintainer errnoMaintainer;
	uselocale(previous);
	return value;
}


extern "C" double
strtod_l(const char* string, char** end, locale_t locale)
{
	return convert_in_locale<double, strtod>(string, end, locale);
}


extern "C" float
strtof_l(const char* string, char** end, locale_t locale)
{
	return convert_in_locale<float, strtof>(string, end, locale);
}


extern "C" long double
strtold_l(const char* string, char** end, locale_t locale)
{
	return convert_in_locale<long double, strtold>(string, end, locale);
}
// SPDX-SnippetEnd
