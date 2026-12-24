/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What mkdos.cpp of the FAT driver needs from Haiku's kernel headers, for the
 * host test scripts/test-mkdos.cpp. The other headers here include this one.
 */
#ifndef MKDOS_HOST_SUPPORT_DEFS_H
#define MKDOS_HOST_SUPPORT_DEFS_H


#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>


typedef int32_t int32;
typedef int64_t int64;
typedef uint8_t uint8;
typedef uint16_t uint16;
typedef uint32_t uint32;
typedef uint64_t uint64;
typedef unsigned char uchar;
typedef int32 status_t;
typedef int32 partition_id;
typedef int32 disk_job_id;

#define B_PRId32	PRId32
#define B_PRIu32	PRIu32
#define B_PRId64	PRId64
#define B_PRIu64	PRIu64
#define B_PRIdOFF	PRId64

#define B_OK		0
#define B_ERROR		(-1)
#define B_NO_MEMORY	((status_t)0x80000000)
#define B_BAD_VALUE	((status_t)0x80000005)

#if __BYTE_ORDER__ != __ORDER_LITTLE_ENDIAN__
#	error "the test runs on little-endian hosts only"
#endif
#define B_HOST_TO_LENDIAN_INT16(value)	((uint16)(value))
#define B_HOST_TO_LENDIAN_INT32(value)	((uint32)(value))

#define min_c(a, b)	((a) > (b) ? (b) : (a))

// Haiku's dprintf() writes to the syslog; the libc's takes a file descriptor.
#define dprintf(x...) do { if (0) printf(x); } while (0)


struct device_geometry {
	uint32	bytes_per_sector;
	uint32	sectors_per_track;
	uint32	cylinder_count;
	uint32	head_count;
	uchar	device_type;
	bool	removable;
	bool	read_only;
	bool	write_once;
	uint32	bytes_per_physical_sector;
};

struct partition_info {
	off_t	offset;
	off_t	size;
	int32	logical_block_size;
	int32	physical_block_size;
};

struct fs_info {
	off_t	block_size;
};

enum {
	B_GET_GEOMETRY = 1,
	B_GET_BIOS_GEOMETRY,
	B_GET_BIOS_DRIVE_ID,
	B_GET_PARTITION_INFO,
	B_FLUSH_DRIVE_CACHE
};


// in scripts/test-mkdos.cpp
int host_ioctl(int fd, int op, void* buffer = NULL, size_t length = 0);
#define ioctl	host_ioctl

int fs_stat_dev(dev_t device, fs_info* info);
int64 system_time();
void* parse_driver_settings_string(const char* settings);
void unload_driver_settings(void* handle);
bool get_driver_boolean_parameter(void* handle, const char* name,
	bool unknownValue, bool noArgValue);
const char* get_driver_parameter(void* handle, const char* name,
	const char* unknownValue, const char* noArgValue);
status_t scan_partition(partition_id id);
void update_disk_device_job_progress(disk_job_id job, float progress);

static inline ssize_t
write_pos(int fd, off_t position, const void* buffer, size_t size)
{
	return pwrite(fd, buffer, size, position);
}


#endif	// MKDOS_HOST_SUPPORT_DEFS_H
