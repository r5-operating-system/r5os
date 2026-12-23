/*
 * Copyright 2010-2011, Oliver Tappe, zooey@hirschkaefer.de.
 * Distributed under the terms of the MIT License.
 */


#include "ICUCategoryData.h"

#include <string.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <locks.h>
// SPDX-SnippetEnd

#include <unicode/uchar.h>


U_NAMESPACE_USE


namespace BPrivate {
namespace Libroot {


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Setting a locale replaced these strings and objects while other threads used
// or replaced them too (issue #5620). As in ICUTimeConversion.cpp.
static mutex sDataLock = MUTEX_INITIALIZER("ICU locale data");
static pthread_once_t sForkHookOnce = PTHREAD_ONCE_INIT;


static void
reinit_lock_after_fork()
{
	mutex_init(&sDataLock, "ICU locale data");
}


static void
register_fork_hook()
{
	pthread_atfork(NULL, NULL, &reinit_lock_after_fork);
}


ICUCategoryData::DataLocker::DataLocker()
{
	mutex_lock(&sDataLock);
}


ICUCategoryData::DataLocker::~DataLocker()
{
	mutex_unlock(&sDataLock);
}
// SPDX-SnippetEnd


ICUCategoryData::ICUCategoryData(pthread_key_t tlsKey)
	:
	fThreadLocalStorageKey(tlsKey)
{
	*fPosixLocaleName = '\0';
	*fGivenCharset = '\0';

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	pthread_once(&sForkHookOnce, &register_fork_hook);
	// SPDX-SnippetEnd
}


ICUCategoryData::~ICUCategoryData()
{
}


status_t
ICUCategoryData::SetTo(const Locale& locale, const char* posixLocaleName)
{
	if (!posixLocaleName)
		return B_BAD_VALUE;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	char posixName[skMaxPosixLocaleNameLen];
	char charset[UCNV_MAX_CONVERTER_NAME_LENGTH];
	strlcpy(posixName, posixLocaleName, sizeof(posixName));
	*charset = '\0';
	// SPDX-SnippetEnd

	// POSIX locales often contain an embedded charset, but ICU does not
	// handle these within locales (that part of the name is simply
	// ignored).
	// We need to fetch the charset specification and lookup an appropriate
	// ICU charset converter. This converter will later be used to get info
	// about ctype properties.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const char* charsetStart = strchr(posixName, '.');
	if (charsetStart) {
		++charsetStart;
		int l = 0;
		while (charsetStart[l] != '\0' && charsetStart[l] != '@')
			++l;
		snprintf(charset, sizeof(charset), "%.*s", l, charsetStart);
	}
	if (!strlen(charset))
		strcpy(charset, "utf-8");

	{
		DataLocker locker;
		fLocale = locale;
		strlcpy(fPosixLocaleName, posixName, sizeof(fPosixLocaleName));
		strlcpy(fGivenCharset, charset, sizeof(fGivenCharset));
	}
	// SPDX-SnippetEnd

	return _SetupConverter();
}


status_t
ICUCategoryData::SetToPosix()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	Locale locale = Locale::createFromName("en_US_POSIX");
	{
		DataLocker locker;
		fLocale = locale;
		strcpy(fPosixLocaleName, "POSIX");
		strcpy(fGivenCharset, "US-ASCII");
	}
	// SPDX-SnippetEnd

	return _SetupConverter();
}


status_t
ICUCategoryData::_ConvertUnicodeStringToLocaleconvEntry(
	const UnicodeString& string, char* destination, int destinationSize,
	const char* defaultValue)
{
	UConverter* converter;
	status_t result = _GetConverter(converter);
	if (result != B_OK)
		return result;

	UErrorCode icuStatus = U_ZERO_ERROR;
	ucnv_fromUChars(converter, destination, destinationSize, string.getBuffer(),
		string.length(), &icuStatus);
	if (!U_SUCCESS(icuStatus)) {
		switch (icuStatus) {
			case U_BUFFER_OVERFLOW_ERROR:
				result = B_NAME_TOO_LONG;
				break;
			case U_INVALID_CHAR_FOUND:
			case U_TRUNCATED_CHAR_FOUND:
			case U_ILLEGAL_CHAR_FOUND:
				result = B_BAD_DATA;
				break;
			default:
				result = B_ERROR;
				break;
		}
		strlcpy(destination, defaultValue, destinationSize);
	}

	return result;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
ICUCategoryData::CopyPosixLocaleName(char* name, size_t size) const
{
	DataLocker locker;
	strlcpy(name, fPosixLocaleName, size);
}


Locale
ICUCategoryData::ICULocale() const
{
	DataLocker locker;
	return fLocale;
}


void
ICUCategoryData::_CopyGivenCharset(char* charset) const
{
	DataLocker locker;
	strlcpy(charset, fGivenCharset, UCNV_MAX_CONVERTER_NAME_LENGTH);
}


status_t
ICUCategoryData::_GetConverter(UConverter*& converterOut)
{
	char charset[UCNV_MAX_CONVERTER_NAME_LENGTH];
	_CopyGivenCharset(charset);
	return _GetConverter(converterOut, charset);
}


status_t
ICUCategoryData::_GetConverter(UConverter*& converterOut, const char* charset)
{
	// we use different converters per thread to avoid concurrent accesses
	ICUThreadLocalStorageValue* tlsValue = NULL;
	status_t result = ICUThreadLocalStorageValue::GetInstanceForKey(
		fThreadLocalStorageKey, tlsValue);
	if (result != B_OK)
		return result;

	if (tlsValue->converter != NULL) {
		if (strcmp(tlsValue->charset, charset) == 0) {
			converterOut = tlsValue->converter;
			return B_OK;
		}

		// charset no longer matches the converter, we need to dump it and
		// create a new one
		ucnv_close(tlsValue->converter);
		tlsValue->converter = NULL;
	}

	// create a new converter for the current charset
	UErrorCode icuStatus = U_ZERO_ERROR;
	UConverter* icuConverter = ucnv_open(charset, &icuStatus);
	if (icuConverter == NULL)
		return B_NAME_NOT_FOUND;

	// setup the new converter to stop upon any errors
	icuStatus = U_ZERO_ERROR;
	ucnv_setToUCallBack(icuConverter, UCNV_TO_U_CALLBACK_STOP, NULL, NULL, NULL,
		&icuStatus);
	if (!U_SUCCESS(icuStatus)) {
		ucnv_close(icuConverter);
		return B_ERROR;
	}
	icuStatus = U_ZERO_ERROR;
	ucnv_setFromUCallBack(icuConverter, UCNV_FROM_U_CALLBACK_STOP, NULL, NULL,
		NULL, &icuStatus);
	if (!U_SUCCESS(icuStatus)) {
		ucnv_close(icuConverter);
		return B_ERROR;
	}

	tlsValue->converter = icuConverter;
	strlcpy(tlsValue->charset, charset, sizeof(tlsValue->charset));

	converterOut = icuConverter;

	return B_OK;
}
// SPDX-SnippetEnd


status_t
ICUCategoryData::_SetupConverter()
{
	UConverter* converter;
	return _GetConverter(converter);
}


}	// namespace Libroot
}	// namespace BPrivate
