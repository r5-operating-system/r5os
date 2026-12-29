// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The categories that the locale test does not look into: they keep a name
// and a charset, as every category does, and nothing else.
#ifndef LOCALE_HOST_DATA_H
#define LOCALE_HOST_DATA_H

#include <locale.h>
#include <time.h>
#include <wctype.h>

#include "ICUCategoryData.h"
#include "LocaleBackend.h"

struct lc_time_t { int unused; };

namespace BPrivate {
namespace Libroot {

struct HostData : ICUCategoryData {
	HostData(pthread_key_t key) : ICUCategoryData(key) {}
	void Initialize(void*) {}
	const char* GetLanginfo(int) { return fGivenCharset; }
};

struct ICUCtypeData : HostData {
	ICUCtypeData(pthread_key_t key) : HostData(key) {}
	int IsWCType(wint_t, wctype_t) { return 0; }
	status_t ToWCTrans(wint_t, wctrans_t, wint_t&) { return B_ERROR; }
	// What the real one does for every character before it calls ICU.
	status_t MultibyteToWchar(wchar_t* out, const char* in, size_t, mbstate_t*,
		size_t& length)
	{
		UConverter* converter;
		status_t status = _GetConverter(converter);
		if (status != B_OK)
			return status;
		*out = *in + (converter->name[0] == '\0');
		length = 1;
		return B_OK;
	}
	status_t MultibyteStringToWchar(wchar_t*, size_t, const char**, size_t,
		mbstate_t*, size_t&) { return B_ERROR; }
	status_t WcharToMultibyte(char*, wchar_t, mbstate_t*, size_t&)
		{ return B_ERROR; }
	status_t WcharStringToMultibyte(char*, size_t, const wchar_t**, size_t,
		mbstate_t*, size_t&) { return B_ERROR; }
};

struct ICUMessagesData : HostData {
	ICUMessagesData(pthread_key_t key) : HostData(key) {}
};
struct ICUMonetaryData : HostData {
	ICUMonetaryData(pthread_key_t key, struct lconv&) : HostData(key) {}
};
struct ICUNumericData : HostData {
	ICUNumericData(pthread_key_t key, struct lconv&) : HostData(key) {}
};
struct ICUTimeData : HostData {
	ICUTimeData(pthread_key_t key, lc_time_t&, const ICUMessagesData&)
		: HostData(key) {}
};

struct ICUTimeConversion {
	ICUTimeConversion(const ICUTimeData&) {}
	void Initialize(void*) {}
	static void Fork(int) {}
	status_t TZSet(const char*, const char*) { return B_OK; }
	status_t Localtime(const time_t*, struct tm*) { return B_ERROR; }
	status_t Gmtime(const time_t*, struct tm*) { return B_ERROR; }
	status_t Mktime(struct tm*, time_t&) { return B_ERROR; }
	status_t Timegm(struct tm*, time_t&) { return B_ERROR; }
};

}
}

#endif
