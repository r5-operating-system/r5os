/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_FUTEX_H
#define _R5_FUTEX_H


#include <OS.h>


/* Waiting on a memory word (a futex). r5_futex_wait() sleeps while the
   int32 at address still holds value; r5_futex_wake() wakes up to count
   threads sleeping on that address. The word itself is the program's own:
   the kernel only compares it. docs/KERNEL.md, "Futex". */


/* flag for r5_futex_wait() and r5_futex_wake() */
#define R5_FUTEX_SHARED		0x40000000
	/* The word is in an area shared between teams. Every team that waits or
	   wakes on it passes this flag. Without it, the address only means
	   something inside the calling team. */


#ifdef __cplusplus
extern "C" {
#endif

/* B_OK after a wake (or a spurious return), B_WOULD_BLOCK when the word did
   not hold value, B_TIMED_OUT, B_INTERRUPTED, B_BAD_ADDRESS, B_BAD_VALUE.
   flags: 0, B_RELATIVE_TIMEOUT, B_ABSOLUTE_TIMEOUT (system_time() base) or
   B_ABSOLUTE_REAL_TIME_TIMEOUT, optionally with R5_FUTEX_SHARED. */
extern status_t	r5_futex_wait(int32* address, int32 value, uint32 flags,
					bigtime_t timeout);

/* The number of threads woken (0 or more), or B_BAD_ADDRESS, B_BAD_VALUE.
   count is at least 1; INT32_MAX wakes all. flags: 0 or R5_FUTEX_SHARED. */
extern int32	r5_futex_wake(int32* address, int32 count, uint32 flags);

#ifdef __cplusplus
}
#endif


#endif	/* _R5_FUTEX_H */
