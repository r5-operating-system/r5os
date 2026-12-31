/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the host tests of the graphics drivers need of Haiku's header on a PC.
 */
#ifndef START_HOST_SUPPORT_DEFS_H
#define START_HOST_SUPPORT_DEFS_H


#include <errno.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef int32_t int32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef int32 status_t;

#define B_OK				0
#define B_IO_ERROR			EIO
#define B_NOT_ALLOWED		EPERM
#define B_PRId64			PRId64

#define B_COUNT_OF(a) (sizeof(a) / sizeof(a[0]))


#endif	// START_HOST_SUPPORT_DEFS_H
