/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What r5_gpu_core.cpp takes from the kernel, for the host tests of the GPU:
 * one thread, no real lock, a clock the test sets, and user memory that is
 * the test's own. A wait lets the test go on through gHostWait.
 *
 * HOST_KERNEL_AREAS gives areas, teams and users as well (host_areas.h), and
 * HOST_KERNEL_THREADS real threads, locks and time (host_threads.h).
 */

#ifndef R5_GPU_HOST_KERNEL_H
#define R5_GPU_HOST_KERNEL_H

#include <errno.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
/* glibc has a dprintf() of its own. */
#define dprintf host_libc_dprintf
#include <stdio.h>
#undef dprintf
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>

typedef int8_t int8;
typedef uint8_t uint8;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef int32 status_t;
typedef int64 bigtime_t;
typedef int32 area_id;
typedef int32 sem_id;
typedef int32 thread_id;
typedef int32 team_id;
typedef uintptr_t addr_t;
typedef uint64 phys_addr_t;
typedef uint64 phys_size_t;

#ifndef B_PRId32
#	define B_PRId32 "d"
#	define B_PRIu32 "u"
#	define B_PRIx32 "x"
#	define B_PRId64 "ld"
#	define B_PRIu64 "lu"
#	define B_PRIx64 "lx"
#endif

/* Only that they differ matters here. */
enum {
	B_OK = 0,
	B_ERROR = -1,
	B_NO_MEMORY = -1000,
	B_BAD_VALUE,
	B_BAD_ADDRESS,
	B_NOT_ALLOWED,
	B_NOT_SUPPORTED,
	B_UNSUPPORTED,
	B_TIMED_OUT,
	B_INTERRUPTED,
	B_WOULD_BLOCK,
	B_BUSY,
	B_NO_INIT,
	B_MISMATCHED_VALUES,
	B_ENTRY_NOT_FOUND,
	B_NO_MORE_FDS,
	B_IO_ERROR,
	B_NAME_NOT_FOUND,
	B_BUFFER_OVERFLOW,
	B_BAD_DATA
};

#define B_INFINITE_TIMEOUT INT64_MAX
#define B_RELATIVE_TIMEOUT 0x8
#define B_ABSOLUTE_TIMEOUT 0x10
#define B_CAN_INTERRUPT 0x1
#define B_DO_NOT_RESCHEDULE 0x2
#define B_NORMAL_PRIORITY 10
#define B_PAGE_SIZE 4096
#define B_OS_NAME_LENGTH 32

#define B_REAL_TIME_DISPLAY_PRIORITY 100
#define B_CURRENT_TEAM 0
#define B_ANY_ADDRESS 0
#define B_KILL_CAN_INTERRUPT 0x20
#define B_COUNT_OF(a) (sizeof(a) / sizeof(a[0]))
#define min_c(a, b) ((a) > (b) ? (b) : (a))
#define max_c(a, b) ((a) > (b) ? (a) : (b))
#define B_ANY_KERNEL_ADDRESS 4
#define B_EXACT_ADDRESS 1
#define B_SYSTEM_TEAM 1
#define CREATE_AREA_DONT_WAIT 1
#define B_FULL_LOCK 2
#define B_READ_AREA 1
#define B_WRITE_AREA 2
#define B_KERNEL_READ_AREA 16
#define B_KERNEL_WRITE_AREA 32
#define B_WRITE_COMBINING_MEMORY 0x20000000

extern "C" void dprintf(const char* format, ...);

#ifdef HOST_KERNEL_THREADS
#include "host_threads.h"
#else

extern bigtime_t gHostNow;
/* Called for every wait, instead of sleeping: the test moves the clock, and
 * may let the GPU do something. */
extern void (*gHostWait)(bigtime_t timeout);

static inline bigtime_t system_time() { return gHostNow; }
static inline void snooze(bigtime_t time) { gHostNow += time; }


static inline int32
atomic_add(int32* value, int32 add)
{
	int32 old = *value;
	*value += add;
	return old;
}


static inline int32
atomic_or(int32* value, int32 bits)
{
	int32 old = *value;
	*value |= bits;
	return old;
}


static inline int32 atomic_get(int32* value) { return *value; }
static inline void atomic_set(int32* value, int32 to) { *value = to; }


static inline int32
atomic_get_and_set(int32* value, int32 to)
{
	int32 old = *value;
	*value = to;
	return old;
}


static inline int64
atomic_get_and_set64(int64* value, int64 to)
{
	int64 old = *value;
	*value = to;
	return old;
}


static inline int32
atomic_test_and_set(int32* value, int32 to, int32 from)
{
	int32 old = *value;
	if (old == from)
		*value = to;
	return old;
}


static inline int64
atomic_test_and_set64(int64* value, int64 to, int64 from)
{
	int64 old = *value;
	if (old == from)
		*value = to;
	return old;
}


/* The GPU lock: taking it twice, or giving back what is not held, ends the
 * test. */
struct benaphore {
	int32	ben;
};


static inline void
host_lock(benaphore& ben)
{
	if (ben.ben++ != 0) {
		fprintf(stderr, "fail rings: the GPU lock is taken twice\n");
		abort();
	}
}


static inline void
host_unlock(benaphore& ben)
{
	if (--ben.ben != 0) {
		fprintf(stderr, "fail rings: the GPU lock was not held\n");
		abort();
	}
}

#define INIT_BEN(x, name) ((x).ben = 0)
#define ACQUIRE_BEN(x) host_lock(x)
#define RELEASE_BEN(x) host_unlock(x)


struct ConditionVariableEntry {
	status_t
	Wait(uint32 flags, bigtime_t timeout)
	{
		(void)flags;
		if (gHostWait != NULL)
			gHostWait(timeout);
		return B_OK;
	}
};


struct ConditionVariable {
	void Init(const void*, const char*) {}
	void Add(ConditionVariableEntry*) {}
	void NotifyOne() {}
	void NotifyAll() {}
};

#endif	/* !HOST_KERNEL_THREADS */


struct team_info {
	char	args[64];
};

struct area_info {
	team_id	team;
	void*	address;
	size_t	size;
};

struct system_info {
	uint64	max_pages;
};

struct physical_entry {
	phys_addr_t	address;
	phys_size_t	size;
};

typedef status_t (*device_open_hook)(const char*, uint32, void**);
typedef status_t (*device_close_hook)(void*);
typedef status_t (*device_free_hook)(void*);
typedef status_t (*device_control_hook)(void*, uint32, void*, size_t);
typedef status_t (*device_read_hook)(void*, off_t, void*, size_t*);
typedef status_t (*device_write_hook)(void*, off_t, const void*, size_t*);

struct device_hooks {
	device_open_hook	open;
	device_close_hook	close;
	device_free_hook	free;
	device_control_hook	control;
	device_read_hook	read;
	device_write_hook	write;
	void*				select;
	void*				deselect;
	void*				readv;
	void*				writev;
};

#ifdef HOST_KERNEL_AREAS
#include "host_areas.h"
#else

static inline bool is_user_address_range(const void* at, size_t) { return at != NULL; }


static inline status_t
user_memcpy(void* to, const void* from, size_t bytes)
{
	memcpy(to, from, bytes);
	return B_OK;
}


static inline status_t
_get_team_info(team_id, team_info* info, size_t)
{
	memset(info, 0, sizeof(*info));
	return B_OK;
}


static inline area_id
create_area(const char*, void**, uint32, size_t, uint32, uint32)
{
	return B_NO_MEMORY;
}


static inline status_t delete_area(area_id) { return B_OK; }
static inline status_t get_area_info(area_id, area_info*) { return B_ERROR; }


static inline status_t
get_memory_map_etc(team_id, const void*, size_t, physical_entry*, uint32*)
{
	return B_ERROR;
}

#endif	/* !HOST_KERNEL_AREAS */


struct virtual_address_restrictions {
	void*	address;
	uint32	address_specification;
};

struct physical_address_restrictions {
	uint64	low_address;
};


/* Addresses without memory. */
static inline status_t
vm_reserve_address_range(team_id, void** address, uint32, size_t size, uint32)
{
	void* at = mmap(NULL, size, PROT_NONE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	if (at == MAP_FAILED)
		return B_NO_MEMORY;
	*address = at;
	return B_OK;
}


/* Only for memory in such a range, which stays until the end. */
static inline area_id
create_area_etc(team_id, const char*, size_t size, uint32, uint32, uint32,
	uint32, const virtual_address_restrictions* where,
	const physical_address_restrictions*, void** address)
{
	if (mprotect(where->address, size, PROT_READ | PROT_WRITE) != 0)
		return B_NO_MEMORY;
	*address = where->address;
	return INT32_MAX;
}


static inline status_t
get_system_info(system_info* info)
{
	info->max_pages = 1u << 20;
	return B_OK;
}


static inline bool
get_driver_boolean_parameter(void*, const char*, bool unknown, bool)
{
	return unknown;
}


static inline const char*
get_driver_parameter(void*, const char*, const char* unknown, const char*)
{
	return unknown;
}


#ifndef HOST_KERNEL_THREADS

/* No retire thread: the test runs its pass itself. */
static inline sem_id create_sem(int32, const char*) { return B_ERROR; }
static inline status_t delete_sem(sem_id) { return B_OK; }
static inline status_t acquire_sem(sem_id) { return B_ERROR; }
static inline status_t acquire_sem_etc(sem_id, int32, uint32, bigtime_t) { return B_ERROR; }
static inline status_t release_sem(sem_id) { return B_OK; }
static inline status_t release_sem_etc(sem_id, int32, uint32) { return B_OK; }


static inline thread_id
spawn_kernel_thread(status_t (*)(void*), const char*, int32, void*)
{
	return B_ERROR;
}


static inline status_t resume_thread(thread_id) { return B_OK; }
static inline status_t set_thread_priority(thread_id, int32) { return B_OK; }
static inline status_t wait_for_thread(thread_id, status_t*) { return B_OK; }

#endif	/* !HOST_KERNEL_THREADS */

#endif
