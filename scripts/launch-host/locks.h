/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-log.cpp: only what Log.cpp uses. */
#pragma once

#include <OS.h>

typedef pthread_mutex_t mutex;


static inline void
mutex_init(mutex* lock, const char*)
{
	pthread_mutex_init(lock, NULL);
}


class MutexLocker {
public:
	MutexLocker(mutex& lock) : fLock(lock) { pthread_mutex_lock(&fLock); }
	~MutexLocker() { pthread_mutex_unlock(&fLock); }

private:
	mutex& fLock;
};
