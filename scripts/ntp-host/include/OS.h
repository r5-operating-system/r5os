// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Just enough of the Haiku headers to build ntp.cpp on Linux.
#ifndef NTP_HOST_OS_H
#define NTP_HOST_OS_H

#include <arpa/inet.h>
#include <errno.h>
#include <stdint.h>
#include <sys/socket.h>
#include <time.h>

typedef int8_t int8;
typedef uint8_t uint8;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t bigtime_t;
typedef int32_t status_t;

enum { B_OK = 0, B_ERROR = -1, B_BAD_VALUE = -2, B_ENTRY_NOT_FOUND = -3 };

bigtime_t real_time_clock_usecs();
void set_real_time_clock_usecs(bigtime_t time);

#endif
