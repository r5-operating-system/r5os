// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef LOCALE_HOST_SUPPORT_DEFS_H
#define LOCALE_HOST_SUPPORT_DEFS_H

// The host's headers first: names are changed below.
#include <ctype.h>
#include <errno.h>
#include <langinfo.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <thread>
#include <time.h>
#include <vector>
#include <wchar.h>
#include <wctype.h>

typedef int32_t int32;
typedef uint32_t uint32;
typedef uint16_t uint16;
typedef int32_t status_t;
enum {
	B_OK = 0, B_ERROR = -1, B_BAD_VALUE = -2, B_NO_MEMORY = -3,
	B_NAME_NOT_FOUND = -4, B_NAME_TOO_LONG = -5, B_BAD_DATA = -6,
	B_MISSING_LIBRARY = -7
};

// So that the test can make one fail.
extern "C" void* host_malloc(size_t size);
#define malloc(size) host_malloc(size)

// libroot's functions next to the host's, with Haiku's locale_t
typedef void* host_locale_t;
#define locale_t host_locale_t
#define setlocale r5_setlocale
#define newlocale r5_newlocale
#define duplocale r5_duplocale
#define freelocale r5_freelocale
#define uselocale r5_uselocale
#define strtod_l r5_strtod_l
#define strtof_l r5_strtof_l
#define strtold_l r5_strtold_l
#define dlopen host_dlopen
#define dlsym host_dlsym
#define dlclose host_dlclose

#include "locale.h"

#endif
