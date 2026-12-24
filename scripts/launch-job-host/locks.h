/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-job.cpp: only what Job.cpp uses. */
#pragma once

typedef int mutex;

inline void mutex_init(mutex*, const char*) {}


class MutexLocker {
public:
	MutexLocker(mutex&) {}
	void Unlock() {}
};
