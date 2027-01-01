// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Stands in for Haiku's <OS.h> and <Drivers.h> in scripts/test-amd-sfh.sh.
#ifndef AMD_SFH_HOST_OS_H
#define AMD_SFH_HOST_OS_H

#include <stddef.h>
#include <stdint.h>

typedef uint8_t uint8;
typedef uint32_t uint32;
typedef int32_t int32;
typedef uint64_t uint64;
typedef int64_t int64;
typedef int64 bigtime_t;
typedef int32 status_t;

enum {
	B_OK = 0,
	B_INTERRUPTED = -10,
	B_TIMED_OUT = -9,
	B_NOT_SUPPORTED = -11,
	B_DEV_NOT_READY = -12
};
enum { B_DEVICE_OP_CODES_END = 9999 };

#endif
