/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host stand-in for the DHCPv6 host test, not the Haiku header.
 */
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <sys/types.h>
#include <inttypes.h>
typedef int8_t int8; typedef uint8_t uint8; typedef int16_t int16; typedef uint16_t uint16;
typedef int32_t int32; typedef uint32_t uint32; typedef int64_t int64; typedef uint64_t uint64;
typedef int32 status_t; typedef int64 bigtime_t; typedef int32 thread_id;
#define B_PRIu32 PRIu32
#define B_PRId32 PRId32
enum { B_OK = 0, B_ERROR = -1, B_BAD_VALUE = -2147483643, B_FILE_EXISTS = -2147459070,
	B_CANCELED = -2147483641, B_TIMED_OUT = -2147483647, B_NAME_IN_USE = -2147483638 };
