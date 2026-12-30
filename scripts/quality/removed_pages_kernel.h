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
#endif

#ifndef __cplusplus
// lowntfs.c sets it, and shares it with libntfs.
#	undef errno
#	define errno (*__errno_location())
#elif defined(HAVE_CONFIG_H)
// kernel_interface.cpp shares it as well. What libntfs leaves there is an error
// of the host, which is above zero; an error of Haiku is below.
struct SharedErrno {
	operator int() const
	{
		return *__errno_location() > 0 ? fssh_get_errno() : *__errno_location();
	}

	SharedErrno& operator=(int error)
	{
		*__errno_location() = error;
		return *this;
	}
};
#	undef errno
#	define errno (SharedErrno())
#endif


#ifndef ASSERT
#	define ASSERT(x) do { if (!(x)) panic("assert failed: " #x); } while (0)
#endif
#ifndef B_COUNT_OF
#	define B_COUNT_OF(a) (sizeof(a) / sizeof((a)[0]))
#endif
#define STATIC_ASSERT(x) static_assert(x, #x)

// Not in fs_shell. The test does not call these.
#define FIOSEEKDATA 0x7fff0001
#define FIOSEEKHOLE 0x7fff0002
#define IS_KERNEL_ADDRESS(x) true
#define is_user_address_range(a, b) false
#ifndef IS_USER_ADDRESS
#	define IS_USER_ADDRESS(x) false
#endif

#ifdef __cplusplus
// haiku/src/tools/fs_shell/vfs.h
namespace FSShell {
fssh_status_t vfs_get_vnode(fssh_mount_id mountID, fssh_vnode_id vnodeID,
	void** _vnode);
void vfs_put_vnode(void* vnode);
}


static inline status_t
vfs_get_vnode(dev_t mountID, ino_t id, bool, struct vnode** _vnode)
{
	return FSShell::vfs_get_vnode(mountID, id, (void**)_vnode);
}


static inline void
vfs_put_vnode(struct vnode* vnode)
{
	FSShell::vfs_put_vnode(vnode);
}


// NTFS asks whether a file is mapped. Nothing is, in fs_shell;
// scripts/test-ntfs.sh tests what happens when a file is.
struct VMCache {
	struct List {
		bool IsEmpty() const { return true; }
	};

	List	areas;
	List	consumers;

	void Lock() {}
	void ReleaseRefAndUnlock() {}
};


static inline status_t
vfs_get_vnode_cache(struct vnode*, VMCache** _cache, bool)
{
	static VMCache sCache;
	*_cache = &sCache;
	return B_OK;
}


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
