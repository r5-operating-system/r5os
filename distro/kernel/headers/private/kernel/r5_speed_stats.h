/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5 speed counters: page fault kinds (vm.cpp) and the file cache read-ahead
 * (file_cache.cpp). Off unless the kernel settings say r5_speed_stats true;
 * the report is a syslog line "R5 speed: ..." at most every 30 s.
 */
#ifndef _KERNEL_R5_SPEED_STATS_H
#define _KERNEL_R5_SPEED_STATS_H


#include <OS.h>


#ifdef __cplusplus
extern "C" {
#endif

/* Reads the setting once; called from file_cache_init_post_boot_device(). */
void r5_speed_stats_init(void);
/* Read-ahead calls that started a read, and the pages they asked for. */
void r5_read_ahead_counts(int32* _calls, int32* _pages);

#ifdef __cplusplus
}
#endif


#endif	/* _KERNEL_R5_SPEED_STATS_H */
