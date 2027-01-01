/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The host's lock.h for the GPU tests.
 */

#ifndef HOST_LOCK_H
#define HOST_LOCK_H

#include "host_kernel.h"

#ifndef HOST_KERNEL_THREADS

struct mutex {
	benaphore	lock;
};

static inline void mutex_init(mutex* lock, const char*) { lock->lock.ben = 0; }
static inline void mutex_destroy(mutex*) {}
static inline void mutex_lock(mutex* lock) { host_lock(lock->lock); }
static inline status_t
mutex_lock_with_timeout(mutex* lock, uint32, bigtime_t)
{
	mutex_lock(lock);
	return B_OK;
}
static inline void mutex_unlock(mutex* lock) { host_unlock(lock->lock); }

#endif

#endif
