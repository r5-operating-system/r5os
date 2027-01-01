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

/* each of the two programs has its own */
static char sUser[2][TEST_USER_PAGES * PAGE];


/* NULL for a thread that is not one of a program's */
static char*
own_memory(void)
{
	int team = lx_haiku_current_team();

	return team == HOST_FIRST_PROGRAM ? sUser[0]
		: team == HOST_SECOND_PROGRAM ? sUser[1] : NULL;
}


char*
host_user(unsigned long offset)
{
	char* memory = own_memory();

	if (memory == NULL) {
		host_fail("a thread without a program asks for its memory");
		return sUser[0] + offset;
	}
	return memory + offset;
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
	char* memory = own_memory();
	unsigned long i;

	if (size == 0)
		return 0;
	if (is_users((unsigned long)to) == is_users((unsigned long)from)) {
		host_fail("a copy between two addresses of the kernel");
		return -EFAULT;
	}
	if (memory == NULL)
		return -EFAULT;
	for (i = 0; i < size; i++) {
		unsigned long page = (user + i - TEST_USER_BASE) / PAGE;

		if (user + i < TEST_USER_BASE || user + i >= USER_END || page == 3
				|| (write && page == 2)) {
			return -EFAULT;
		}
		if (write)
			memory[user + i - TEST_USER_BASE] = ((const char*)from)[i];
		else
			((char*)to)[i] = memory[user + i - TEST_USER_BASE];
	}
	return 0;
}


int
lx_haiku_user_clear(void* address, unsigned long size)
{
	static const char kZeros[TEST_USER_PAGES * PAGE];

	if (size > sizeof(kZeros))
		return -EFAULT;
	return lx_haiku_user_memcpy(address, kZeros, size);
}


/* a test with files of its own */
int (*gHostReadFile)(const char* path, void** data, unsigned long* size);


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
		{ "/boot/system/data/firmware/i915/stranger.bin", "one", 0 },
		{ "/boot/system/data/firmware/i915/old.bin", "own", 0 },
		{ "/boot/system/non-packaged/data/firmware/i915/old.bin", "older", 0 },
		{ "/boot/system/data/firmware/i915/other.bin", "other", 0 },
		{ "/boot/system/data/firmware/i915/empty.bin", "", 0 },
		{ "/boot/system/data/firmware/i915/bad.bin", NULL, -EIO },
		{ "/boot/system/data/secret", "secret", 0 }
	};
	unsigned int i;

	if (gHostReadFile != NULL)
		return gHostReadFile(path, data, size);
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
