/*
 * Copyright 2005-2007, Haiku Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Author(s):
 *   Ingo Weinhold <bonefish@users.sourceforge.net>
 *
 * Copyright 2001-2002, Travis Geiselbrecht. All rights reserved.
 * Distributed under the terms of the NewOS License.
 */


#include <debug.h>

#include <Drivers.h>
#include <KernelExport.h>

#include <string.h>
#include <termios.h>


#define DEVICE_NAME "dprintf"

int32 api_version = B_CUR_DRIVER_API_VERSION;


static status_t
dprintf_open(const char *name, uint32 flags, void **cookie)
{
	*cookie = NULL;
	return B_OK;
}


static status_t
dprintf_close(void *cookie)
{
	return B_OK;
}


static status_t
dprintf_freecookie(void *cookie)
{
	return B_OK;
}


static status_t
dprintf_ioctl(void *cookie, uint32 op, void *buffer, size_t length)
{
	if (op == TCGETA) {
		// let isatty() think we are a terminal
		// (this lets libroot use unbuffered I/O)
		return B_OK;
	}

	return EPERM;
}


static status_t
dprintf_read(void *cookie, off_t pos, void *buffer, size_t *length)
{
	*length = 0;
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Writes the text between the null bytes of \a buffer. Only a copy of the
	program's buffer is looked at: the kernel may not read user memory
	directly, and the program can change it at any time.
*/
static status_t
dprintf_write(void *cookie, off_t pos, const void *buffer, size_t *_length)
{
	const char* source = (const char*)buffer;
	size_t bytesLeft = *_length;

	while (bytesLeft > 0) {
		char localBuffer[512];
		const size_t size = min_c(bytesLeft, sizeof(localBuffer) - 1);
		if (user_memcpy(localBuffer, source, size) < B_OK)
			return B_BAD_ADDRESS;
		localBuffer[size] = '\0';

		size_t offset = 0;
		while (offset < size) {
			const size_t chunkSize = strlen(localBuffer + offset);
			if (chunkSize > 0)
				debug_puts(localBuffer + offset, chunkSize);
			offset += chunkSize + 1;
		}

		source += size;
		bytesLeft -= size;
	}

	return B_OK;
}
// SPDX-SnippetEnd


//	#pragma mark -


status_t
init_hardware(void)
{
	return B_OK;
}


const char **
publish_devices(void)
{
	static const char *devices[] = {
		DEVICE_NAME, 
		NULL
	};

	return devices;
}


device_hooks *
find_device(const char *name)
{
	static device_hooks hooks = {
		&dprintf_open,
		&dprintf_close,
		&dprintf_freecookie,
		&dprintf_ioctl,
		&dprintf_read,
		&dprintf_write,
		/* Leave select/deselect/readv/writev undefined. The kernel will
		 * use its own default implementation. The basic hooks above this
		 * line MUST be defined, however. */
		NULL,
		NULL,
		NULL,
		NULL
	};

	if (!strcmp(name, DEVICE_NAME))
		return &hooks;

	return NULL;
}


status_t
init_driver(void)
{
	return B_OK;
}


void
uninit_driver(void)
{
}

