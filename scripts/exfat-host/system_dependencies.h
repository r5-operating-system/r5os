/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stand-ins for the kernel declarations that DirectoryIterator.cpp and
 * exfat_transfer.cpp need. Only for scripts/exfat-write-test.sh.
 */
#ifndef EXFAT_HOST_SYSTEM_DEPENDENCIES_H
#define EXFAT_HOST_SYSTEM_DEPENDENCIES_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/uio.h>

typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;
typedef int32_t int32;
typedef int64_t int64;
typedef int32 status_t;
typedef int64 bigtime_t;
typedef int64 ino_t_r5;

#define _PACKED __attribute__((packed))
#define B_PRId32 "d"
#define B_PRIu32 "u"
#define B_PRIu8 "u"
#define B_PRId64 "ld"
#define B_PRIu64 "lu"
#define B_PRIdOFF "ld"
#define B_PRIdINO "lu"

#define B_OK				0
#define B_NO_MEMORY			(-1)
#define B_IO_ERROR			(-2)
#define B_BAD_VALUE			(-3)
#define B_BAD_DATA			(-4)
#define B_ENTRY_NOT_FOUND	(-5)
#define B_NAME_TOO_LONG		(-6)
#define B_BUFFER_OVERFLOW	(-7)
#define B_NO_INIT			(-8)
#define B_FILE_NAME_LENGTH	256

#define B_LENDIAN_TO_HOST_INT16(x) (x)
#define B_LENDIAN_TO_HOST_INT32(x) (x)
#define B_LENDIAN_TO_HOST_INT64(x) (x)
#define B_HOST_TO_LENDIAN_INT16(x) (x)
#define B_HOST_TO_LENDIAN_INT32(x) (x)

struct mutex { int unused; };
struct MutexLocker { MutexLocker(mutex&) {} };

struct fs_volume_ops { int unused; };
struct fs_vnode_ops { int unused; };

struct file_io_vec {
	off_t	offset;
	off_t	length;
};

status_t read_file_io_vec_pages(int fd, const file_io_vec* fileVecs,
	size_t fileVecCount, const iovec* vecs, size_t vecCount, uint32* _vecIndex,
	size_t* _vecOffset, size_t* _bytes);
status_t write_file_io_vec_pages(int fd, const file_io_vec* fileVecs,
	size_t fileVecCount, const iovec* vecs, size_t vecCount, uint32* _vecIndex,
	size_t* _vecOffset, size_t* _bytes);

status_t block_cache_get_etc(void* cache, off_t block, const void** _data);
void block_cache_put(void* cache, off_t block);
void block_cache_discard(void* cache, off_t block, size_t count);

ssize_t utf16le_to_utf8(const uint16* source, size_t units, char* target,
	size_t targetLength);

inline void dprintf(const char*, ...) {}
inline int32 atomic_get(int32* value) { return *value; }


inline int32 atomic_or(int32* value, int32 bits)
{
	int32 old = *value;
	*value |= bits;
	return old;
}


inline int32 atomic_add(int32* value, int32 add)
{
	int32 old = *value;
	*value += add;
	return old;
}

#endif
