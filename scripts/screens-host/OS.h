/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What scripts/test-r5-screens.cpp needs of Haiku's OS.h on a PC.
 */
#ifndef SCREENS_HOST_OS_H
#define SCREENS_HOST_OS_H


#include <errno.h>
#include <inttypes.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;
typedef int8_t int8;
typedef int32_t int32;
typedef int64_t int64;
typedef int32 status_t;
typedef int32 thread_id;
typedef int32 sem_id;
typedef int32 area_id;
typedef int64 bigtime_t;

#define B_PRId32			PRId32
#define B_PRIu32			PRIu32
#define B_PRIx32			PRIx32
#define B_PRId64			PRId64
#define B_PRIu64			PRIu64
#define B_PRIx64			PRIx64

#define B_COUNT_OF(array)	(sizeof(array) / sizeof((array)[0]))

enum {
	B_OK = 0,
	B_ERROR = -1,
	B_BAD_VALUE = -2,
	B_BAD_INDEX = -3,
	B_NOT_ALLOWED = -4,
	B_NO_MEMORY = -5,
	B_NOT_SUPPORTED = -6,
	B_UNSUPPORTED = B_NOT_SUPPORTED,
	B_DEV_NOT_READY = -7,
	B_ENTRY_NOT_FOUND = -8
};

enum {
	B_RELATIVE_TIMEOUT = 8,
	B_DO_NOT_RESCHEDULE = 2,
	B_RELEASE_ALL = 8
};

// the test has one thread
static inline int32 atomic_get(int32* value) { return *value; }
static inline void atomic_set(int32* value, int32 to) { *value = to; }


static inline int32
atomic_add(int32* value, int32 add)
{
	int32 before = *value;
	*value += add;
	return before;
}


bigtime_t system_time();
status_t snooze(bigtime_t time);
status_t snooze_until(bigtime_t time, int base);
status_t acquire_sem_etc(sem_id sem, int32 count, uint32 flags, bigtime_t timeout);
status_t release_sem(sem_id sem);
status_t release_sem_etc(sem_id sem, int32 count, uint32 flags);
status_t get_sem_count(sem_id sem, int32* count);
status_t delete_sem(sem_id sem);
status_t wait_for_thread(thread_id thread, status_t* result);


#endif	// SCREENS_HOST_OS_H
