/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-job.cpp: only what Job.cpp uses. */
#pragma once

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

typedef int32_t int32;
typedef uint32_t uint32;
typedef int32_t status_t;
typedef int32 team_id;
typedef int32 thread_id;
typedef int32 port_id;

#define B_OK 0
#define B_ERROR (-1)
#define B_GENERAL_ERROR_BASE INT32_MIN
#define B_NO_MEMORY (B_GENERAL_ERROR_BASE + 0)
#define B_NAME_NOT_FOUND (B_GENERAL_ERROR_BASE + 7)
#define B_NO_INIT (B_GENERAL_ERROR_BASE + 13)
#define B_BAD_VALUE (B_GENERAL_ERROR_BASE + 5)
#define B_NOT_ALLOWED (B_GENERAL_ERROR_BASE + 15)

#define debug_printf printf


inline port_id create_port(int32, const char*) { return 7; }
inline status_t set_port_owner(port_id, team_id) { return B_OK; }
inline status_t delete_port(port_id) { return B_OK; }
inline status_t resume_thread(thread_id) { return B_OK; }
inline status_t kill_thread(thread_id) { return B_OK; }
