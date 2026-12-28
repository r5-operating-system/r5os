/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A program's memory and the files of the system, for the tests: what Haiku
 * does for lx_haiku_user_memcpy() and lx_haiku_read_file().
 */


#include <errno.h>
#include <string.h>

#include <lx/haiku.h>

#include "test.h"

#define PAGE		4096ul
#define USER_END	(TEST_USER_BASE + TEST_USER_PAGES * PAGE)
/* addresses below this are programs', there or not; nothing of the test is */
#define PROGRAMS_END	0x100000000ul

static char sUser[TEST_USER_PAGES * PAGE];


char*
host_user(unsigned long offset)
{
	return sUser + offset;
}


static int
is_users(unsigned long address)
{
	return address < PROGRAMS_END;
}


int
lx_haiku_is_user_address(const void* address, unsigned long size)
{
	unsigned long start = (unsigned long)address;
	unsigned long end = start + size;

	return end >= start && end <= PROGRAMS_END;
}


/* as in Haiku, one of the two is a program's, and what is done stays done */
int
lx_haiku_user_memcpy(void* to, const void* from, unsigned long size)
{
	int write = is_users((unsigned long)to);
	unsigned long user = write ? (unsigned long)to : (unsigned long)from;
	unsigned long i;

	if (size == 0)
		return 0;
	if (is_users((unsigned long)to) == is_users((unsigned long)from)) {
		host_fail("a copy between two addresses of the kernel");
		return -EFAULT;
	}
	for (i = 0; i < size; i++) {
		unsigned long page = (user + i - TEST_USER_BASE) / PAGE;

		if (user + i < TEST_USER_BASE || user + i >= USER_END || page == 3
				|| (write && page == 2)) {
			return -EFAULT;
		}
		if (write)
			sUser[user + i - TEST_USER_BASE] = ((const char*)from)[i];
		else
			((char*)to)[i] = sUser[user + i - TEST_USER_BASE];
	}
	return 0;
}


int
lx_haiku_read_file(const char* path, void** data, unsigned long* size)
{
	static const struct {
		const char* path;
		const char* text;
		int error;
	} kFiles[] = {
		{ "/boot/system/data/firmware/i915/both.bin", "of the system", 0 },
		{ "/boot/system/non-packaged/data/firmware/i915/both.bin", "own", 0 },
		{ "/boot/system/data/firmware/i915/one.bin", "one", 0 },
		{ "/boot/system/data/firmware/i915/empty.bin", "", 0 },
		{ "/boot/system/data/firmware/i915/bad.bin", NULL, -EIO },
		{ "/boot/system/data/secret", "secret", 0 }
	};
	unsigned int i;

	for (i = 0; i < sizeof(kFiles) / sizeof(kFiles[0]); i++) {
		if (strcmp(kFiles[i].path, path) != 0)
			continue;
		if (kFiles[i].error != 0)
			return kFiles[i].error;
		*size = strlen(kFiles[i].text);
		*data = lx_haiku_malloc(*size + 1, 1);
		if (*data == NULL)
			return -ENOMEM;
		memcpy(*data, kFiles[i].text, *size + 1);
		return 0;
	}
	return -ENOENT;
}
