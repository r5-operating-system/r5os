/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef REMOVED_PAGES_KERNEL_H
#define REMOVED_PAGES_KERNEL_H


// removed_pages.py includes this before the sources of ext2 and NTFS that call
// the kernel, so those calls become those of fs_shell. The C library comes first: fs_shell's macros rename
// its names.

#ifdef __cplusplus
#	include <algorithm>
#	include <new>
#endif

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#ifndef __cplusplus
// fs_shell's headers leave these out in C.
typedef struct fssh_partition_data fssh_partition_data;
typedef struct fssh_selectsync fssh_selectsync;
typedef struct fssh_timespec fssh_timespec;
#	include <stdbool.h>
#endif

#include "fssh_api_wrapper.h"
#ifdef __cplusplus
#	include "fssh_auto_locker.h"

// AutoDeleter.h calls it
extern "C" void debugger(const char* message);
#	include <AutoDeleter.h>
#else
// lowntfs.c sets it, and shares it with libntfs.
#	undef errno
#	define errno (*__errno_location())
#endif


#ifndef ASSERT
#	define ASSERT(x) do { if (!(x)) panic("assert failed: " #x); } while (0)
#endif
#define STATIC_ASSERT(x) static_assert(x, #x)

// Not in fs_shell. The test does not call these.
#define FIOSEEKDATA 0x7fff0001
#define FIOSEEKHOLE 0x7fff0002
#define IS_KERNEL_ADDRESS(x) true
#define is_user_address_range(a, b) false

#ifdef __cplusplus
// NTFS asks for its mount point, for symbolic links.
static inline status_t
vfs_get_mount_point(dev_t, dev_t* _device, ino_t* _node)
{
	*_device = 0;
	*_node = 0;
	return B_OK;
}


static inline status_t
vfs_entry_ref_to_path(dev_t, ino_t, const char*, bool, char* path, size_t size)
{
	strlcpy(path, "/myfs", size);
	return B_OK;
}

#	ifdef HAVE_CONFIG_H
// NTFS makes a volume by its path, which it asks the device for. Like devfs,
// this returns the length.
static inline int
ntfs_ioctl(int, unsigned long op, char* path)
{
	if (op != B_GET_PATH_FOR_DEVICE)
		return -1;
	return strlcpy(path, "volume.img", B_PATH_NAME_LENGTH);
}
#		undef ioctl
#		define ioctl ntfs_ioctl
#	endif
#endif


#endif	// REMOVED_PAGES_KERNEL_H
