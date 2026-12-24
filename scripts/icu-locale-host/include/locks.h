// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef LOCALE_HOST_LOCKS_H
#define LOCALE_HOST_LOCKS_H

#include <pthread.h>

// Not recursive, as Haiku's: taking it twice hangs the test.
typedef pthread_mutex_t mutex;
#define MUTEX_INITIALIZER(name) PTHREAD_MUTEX_INITIALIZER
#define mutex_init(lock, name) pthread_mutex_init(lock, NULL)
#define mutex_lock(lock) pthread_mutex_lock(lock)
#define mutex_unlock(lock) pthread_mutex_unlock(lock)

#endif
