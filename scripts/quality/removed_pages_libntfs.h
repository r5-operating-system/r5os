/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef REMOVED_PAGES_LIBNTFS_H
#define REMOVED_PAGES_LIBNTFS_H


// removed_pages.py includes this before every source of libntfs and mkntfs.
// They read and write the image file with the C library of the host.

#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>

#define dprintf(...) printf(__VA_ARGS__)
#define panic(...) (printf(__VA_ARGS__), abort())
#define atoul(string) strtoul(string, NULL, 10)

// A file does not know these two, so libntfs looks for the end of the file.
typedef struct { off_t size; } partition_info;
typedef struct {
	unsigned bytes_per_sector, sectors_per_track, cylinder_count, head_count;
} device_geometry;
#define B_GET_PARTITION_INFO 0x7fff0003
#define B_GET_GEOMETRY 0x7fff0004


#endif	// REMOVED_PAGES_LIBNTFS_H
