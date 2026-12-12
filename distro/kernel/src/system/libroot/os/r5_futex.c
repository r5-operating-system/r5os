/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include <R5Futex.h>

#include <syscalls.h>


status_t
r5_futex_wait(int32* address, int32 value, uint32 flags, bigtime_t timeout)
{
	return _kern_r5_futex_wait(address, value, flags, timeout);
}


int32
r5_futex_wake(int32* address, int32 count, uint32 flags)
{
	return _kern_r5_futex_wake(address, count, flags);
}
