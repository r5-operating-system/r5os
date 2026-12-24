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


#endif	// EXT2_HOST_H
