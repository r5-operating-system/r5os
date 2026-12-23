// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef LOCALE_HOST_INTERNAL_H
#define LOCALE_HOST_INTERNAL_H

#include <SupportDefs.h>

#define LOCALE_T_MAGIC 'LOCA'

namespace BPrivate {
namespace Libroot {
status_t GetLocalesFromEnvironment(int category, const char** locales);
struct ThreadLocale { struct LocaleBackendData* threadLocaleInfo; };
ThreadLocale* GetCurrentThreadLocale();
}
}

#endif
