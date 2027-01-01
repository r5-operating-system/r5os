/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The test keeps the log, to look for the reasons in it.
 */
#ifndef START_HOST_KERNEL_EXPORT_H
#define START_HOST_KERNEL_EXPORT_H


#include <stdio.h>
#include <string.h>

static char sLog[65536];

static inline size_t
host_strlcpy(char* to, const char* from, size_t size)
{
	return snprintf(to, size, "%s", from);
}

#define strlcpy host_strlcpy
// glibc has a dprintf() of its own
#define dprintf(...) \
	snprintf(sLog + strlen(sLog), sizeof(sLog) - strlen(sLog), __VA_ARGS__)


#endif	// START_HOST_KERNEL_EXPORT_H
