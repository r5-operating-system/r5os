// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef R5_DISK_HOST_H
#define R5_DISK_HOST_H

/*!	What the SCSI, AHCI and USB disk sources need from the kernel, for
	scripts/test-disk-errors.cpp.
*/

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/uio.h>

#include <new>

#include "haiku/headers/os/support/Errors.h"


typedef int8_t int8;
typedef uint8_t uint8;
typedef int16_t int16;
typedef uint16_t uint16;
typedef int32_t int32;
typedef uint32_t uint32;
typedef int64_t int64;
typedef uint64_t uint64;
typedef unsigned char uchar;
typedef int32 status_t;
typedef int32 sem_id;
typedef int64 bigtime_t;
typedef uint64 phys_addr_t;
typedef phys_addr_t phys_size_t;

#ifndef B_HOST_IS_LENDIAN
#define B_HOST_IS_LENDIAN 1
#define B_HOST_IS_BENDIAN 0
#endif
#define _PACKED __attribute__((packed))
#define min_c(a, b) ((a) > (b) ? (b) : (a))
#define ASSERT(x)
#define dprintf(x...) do { if (false) printf(x); } while (false)
#define SHOW_FLOW(x...)
#define SHOW_FLOW0(x...)
#define SHOW_INFO(x...)
#define SHOW_INFO0(x...)
#define SHOW_ERROR(x...)
#define SHOW_ERROR0(x...)

struct physical_entry {
	phys_addr_t	address;
	phys_size_t	size;
};

struct mutex {
	bool	locked = false;
};

struct ConditionVariable {
};

struct module_info {
};

struct driver_module_info {
};

struct pci_info {
};

struct pci_device_module_info;
struct pci_device;
struct device_node;
struct dma_resource;
struct IOOperation;
struct device_manager_info;


static bigtime_t sHostTime;
	// only goes on when the test, or a snooze(), says so
static inline bigtime_t system_time() { return sHostTime; }
static inline void snooze(bigtime_t time) { sHostTime += time; }
static inline void mutex_init(mutex*, const char*) {}
static inline void mutex_destroy(mutex*) {}

static inline void
mutex_lock(mutex* lock)
{
	if (lock->locked) {
		printf("deadlock\n");
		abort();
	}
	lock->locked = true;
}


static inline void mutex_unlock(mutex* lock) { lock->locked = false; }
static inline sem_id create_sem(int32, const char*) { return 1; }
static inline status_t delete_sem(sem_id) { return B_OK; }
static inline status_t acquire_sem(sem_id) { return B_OK; }
static inline status_t release_sem(sem_id) { return B_OK; }


static inline void
atomic_set(int32* value, int32 newValue)
{
	*value = newValue;
}


static inline int32
atomic_get(int32* value)
{
	return *value;
}


static inline int32
atomic_add(int32* value, int32 add)
{
	int32 oldValue = *value;
	*value += add;
	return oldValue;
}


static inline int32
atomic_get_and_set(int32* value, int32 newValue)
{
	int32 oldValue = *value;
	*value = newValue;
	return oldValue;
}


#endif	// R5_DISK_HOST_H
