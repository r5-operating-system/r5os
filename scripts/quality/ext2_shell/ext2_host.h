/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef EXT2_HOST_H
#define EXT2_HOST_H


// Included before every ext2 source, so the kernel calls become those of
// fs_shell. The C library comes first: fs_shell's macros rename its names.

#include <algorithm>
#include <new>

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

#include "fssh_api_wrapper.h"
#include "fssh_auto_locker.h"

// AutoDeleter.h calls it
extern "C" void debugger(const char* message);
#include <AutoDeleter.h>


#ifndef ASSERT
#	define ASSERT(x) do { if (!(x)) panic("assert failed: " #x); } while (0)
#endif
#define STATIC_ASSERT(x) static_assert(x, #x)

// Not in fs_shell. The test does not call them.
#define FIOSEEKDATA 0x7fff0001
#define FIOSEEKHOLE 0x7fff0002
#define IS_KERNEL_ADDRESS(x) true
#define is_user_address_range(a, b) false

// What the command "fail" lets go wrong.
extern "C" bool test_fails(const char* call);
#undef file_cache_create
#define file_cache_create(mount, node, size) \
	(test_fails("file_cache_create") \
		? NULL : fssh_file_cache_create(mount, node, size))
#undef file_cache_disable
#define file_cache_disable(cache) \
	(test_fails("file_cache_disable") \
		? B_NO_MEMORY : fssh_file_cache_disable(cache))

// fs_shell has no threads, and says so with an error. A volume does not mount
// without its log flusher, so the journal is told that it runs. The log is then
// written when it is full, by sync(), and when the volume is unmounted.
#undef spawn_kernel_thread
#define spawn_kernel_thread(function, name, priority, data) \
	((void)(function), (thread_id)1)
#undef resume_thread
#define resume_thread(thread) ((void)(thread), B_OK)
#undef wait_for_thread
#define wait_for_thread(thread, result) ((void)(thread), B_OK)


#endif	// EXT2_HOST_H
