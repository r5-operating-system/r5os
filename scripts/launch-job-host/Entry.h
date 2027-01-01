/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-job.cpp: only what Job.cpp uses. */
#pragma once

#include <OS.h>


struct entry_ref {
};

inline status_t get_ref_for_path(const char*, entry_ref*) { return B_OK; }
