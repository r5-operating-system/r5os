/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host stand-in: the bus part of the HID drivers and the kernel.
 */
#ifndef TOUCH_HOST_DRIVER_H
#define TOUCH_HOST_DRIVER_H


#include "HostKits.h"
#include "util/AutoLock.h"


#define DEVICE_PATH_SUFFIX	"host"
#define DEVICE_NAME			"Host"
#define TRACE(x...)
#define TRACE_ALWAYS(x...)	printf(x)

#define B_PRId32			"d"
#define B_PRIu32			"u"
#define B_PRIx32			"x"

#define IS_USER_ADDRESS(x)	true

#define B_DEVICE_OP_CODES_END	9999
#define B_GET_DEVICE_NAME	1


inline status_t
user_memcpy(void* to, const void* from, size_t size)
{
	memcpy(to, from, size);
	return B_OK;
}


#endif	// TOUCH_HOST_DRIVER_H
