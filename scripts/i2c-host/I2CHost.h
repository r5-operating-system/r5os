/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host stand-in, for scripts/test-i2c-sleep.sh.
 */
#ifndef I2C_HOST_H
#define I2C_HOST_H


#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <unistd.h>

#include "HostKits.h"
#include "util/AutoLock.h"


#define B_DEVICE_NOT_FOUND	(-20)
#define B_IO_ERROR			(-21)
#define B_TIMED_OUT			ETIMEDOUT
#define B_WOULD_BLOCK		(-22)
#define B_SYSTEM_TIMEBASE	0
#define B_COUNT_OF(array)	(sizeof(array) / sizeof(array[0]))
#define B_DEVICE_OP_CODES_END	9999
#define B_JOYSTICK_DRIVER_BASE	2000
#define B_UNHANDLED_INTERRUPT	0
#define B_HANDLED_INTERRUPT		1
#define B_INVOKE_SCHEDULER		2

#define B_PRId32			PRId32
#define B_PRIu32			PRIu32
#define B_PRIx32			PRIx32
#define B_PRIuSIZE			"zu"
#define B_PRIdBIGTIME		PRId64

typedef uint64 addr_t;
typedef uint64 phys_addr_t;
typedef uint8 uchar;
typedef int32 area_id;
typedef int32 (*interrupt_handler)(void* data);

// lines of the syslog
extern int gLogLines;
#define dprintf(x...)		((void)gLogLines++)

// when a program is stopped, as by a signal
extern bigtime_t gSignalTime;

// (the numbers do not matter here)
enum {
	B_CAPS_LOCK_KEY = 1000,
	B_SCROLL_KEY,
	B_PAUSE_KEY,
	B_NUMPAD_EQUAL_KEY
};


inline void
atomic_set(int32* value, int32 to)
{
	*value = to;
}


inline int32
atomic_get_and_set(int32* value, int32 to)
{
	int32 old = *value;
	*value = to;
	return old;
}


inline status_t
snooze_etc(bigtime_t time, int, uint32)
{
	if (gNow + time >= gSignalTime) {
		gNow = max_c(gNow, gSignalTime);
		return B_INTERRUPTED;
	}
	snooze(time);
	return B_OK;
}


inline void
spin(bigtime_t time)
{
	snooze(time);
}


class SpinLocker {
public:
	SpinLocker(spinlock&) {}
};


#endif	// I2C_HOST_H
