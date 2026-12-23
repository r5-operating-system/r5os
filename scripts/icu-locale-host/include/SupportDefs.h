// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef LOCALE_HOST_SUPPORT_DEFS_H
#define LOCALE_HOST_SUPPORT_DEFS_H

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef int32_t int32;
typedef uint32_t uint32;
typedef uint16_t uint16;
typedef int32_t status_t;
enum {
	B_OK = 0, B_ERROR = -1, B_BAD_VALUE = -2, B_NO_MEMORY = -3,
	B_NAME_NOT_FOUND = -4, B_NAME_TOO_LONG = -5, B_BAD_DATA = -6
};

#endif
