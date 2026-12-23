// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The part of the locale backend that setlocale.cpp uses, with one category.
#ifndef LOCALE_HOST_BACKEND_H
#define LOCALE_HOST_BACKEND_H

#include <locale.h>
#include <SupportDefs.h>

namespace BPrivate {
namespace Libroot {
struct LocaleBackend {
	const char* SetLocale(int category, const char* name);
	static status_t LoadBackend() { return B_OK; }
};
extern LocaleBackend* gGlobalLocaleBackend;
status_t GetLocalesFromEnvironment(int category, const char** locales);
}
}

extern "C" const char* host_getlocalename(int category);
#define getlocalename_l(category, locale) host_getlocalename(category)

#endif
