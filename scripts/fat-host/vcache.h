/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the FAT driver's vcache.cpp needs of the kernel, for the host test
 * scripts/test-fat-vcache.cpp. malloc() fails when the test says so.
 */
#ifndef FAT_HOST_VCACHE_H
#define FAT_HOST_VCACHE_H


#include <errno.h>
#include <inttypes.h>
#include <string.h>

// the driver's own headers, which need the BSD layer
#define FAT_DEBUG_H
#define DOSFS_H_

#undef DEBUG
#define DEBUG 0


typedef int32_t status_t;
typedef int32_t int32;
typedef int64_t int64;
typedef uint32_t uint32;
typedef int64_t host_ino_t;
#define ino_t host_ino_t

#define B_OK			0
#define B_BAD_VALUE		(-2)
#undef ENOMEM
#undef ENOENT
#define ENOMEM			(-3)
#define ENOENT			(-4)
#define ARTIFICIAL_VNID_BITS	(0x6LL << 60)

#define B_PRIu32		PRIu32
#define B_PRIdINO		PRId64
#define B_PRIdDEV		"d"

#define FUNCTION()
#define FUNCTION_START(...)
#define PRINT(...)
#define INFORM(...)
#define kprintf			printf
#define ASSERT(x) \
	do { \
		if (!(x)) { \
			printf("FAIL ASSERT(%s) in line %d\n", #x, __LINE__); \
			exit(1); \
		} \
	} while (false)

struct rw_lock {
	int count;
};

inline void rw_lock_init(rw_lock* lock, const char*) { lock->count = 0; }
inline void rw_lock_destroy(rw_lock*) {}
inline void rw_lock_read_lock(rw_lock* lock) { lock->count++; }
inline void rw_lock_write_lock(rw_lock* lock) { lock->count++; }
inline void rw_lock_read_unlock(rw_lock* lock) { lock->count--; }
inline void rw_lock_write_unlock(rw_lock* lock) { lock->count--; }

inline int64
atomic_add64(int64* value, int64 add)
{
	int64 old = *value;
	*value += add;
	return old;
}

struct vcache_entry;

struct fs_volume {
	int32	id;
};

struct mount {
	fs_volume*	mnt_fsvolume;
	struct {
		rw_lock			lock;
		int64			cur_vnid;
		uint32			cache_size;
		vcache_entry**	by_vnid;
		vcache_entry**	by_loc;
	} vcache;
};

extern bool gNoMemory;

inline void*
host_malloc(size_t size)
{
	return gNoMemory ? NULL : malloc(size);
}
#define malloc host_malloc

status_t vcache_set_constructed(mount* vol, ino_t vnid, bool constructed = true);
status_t vcache_get_constructed(mount* vol, ino_t vnid, bool* constructed);


#endif	// FAT_HOST_VCACHE_H
