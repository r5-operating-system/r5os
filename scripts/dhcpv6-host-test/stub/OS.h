/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host stand-in for the DHCPv6 host test, not the Haiku header.
 */
#pragma once
#include "SupportDefs.h"
#include <time.h>
#define B_NORMAL_PRIORITY 10
#define B_INFINITE_TIMEOUT INT64_MAX
typedef status_t (*thread_func)(void*);
inline bigtime_t system_time() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000LL + t.tv_nsec / 1000; }
inline status_t snooze(bigtime_t) { return B_OK; }
inline thread_id find_thread(const char*) { return 42; }
inline thread_id spawn_thread(thread_func, const char*, int32, void*) { return -1; }
inline status_t resume_thread(thread_id) { return B_ERROR; }
inline status_t wait_for_thread(thread_id, status_t*) { return B_OK; }
