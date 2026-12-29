/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host stand-in: the test has one thread.
 */
#ifndef TOUCH_HOST_LOCK_H
#define TOUCH_HOST_LOCK_H


typedef int mutex;


static inline void mutex_init(mutex* lock, const char*) { *lock = 0; }
static inline void mutex_destroy(mutex*) {}


#endif	// TOUCH_HOST_LOCK_H
