/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_WIN_DISK_H
#define R5_WIN_DISK_H

/*!	A window of a physical disk (\\.\PhysicalDriveN) for fs_shell on
	Windows: the R5 partition, and nothing else.

	A disk is opened only after r5_win_set_disk_window() named its window.
	Every read and write is checked against that window here, before
	Windows sees it; fs_shell's own file restriction (partition_support.cpp)
	moves offsets into the window but does not cut a write that runs past
	its end. I/O is done in whole sectors through an aligned buffer, as
	FILE_FLAG_NO_BUFFERING needs.
*/

#include <stddef.h>
#include <stdint.h>

#include "win_compat.h"


#ifdef __cplusplus
extern "C" {
#endif

/*!	Allows \a path (\\.\PhysicalDriveN) to be opened, for the bytes from
	\a start up to \a end only. Both must be whole sectors. Returns 0, or -1
	with errno set.
*/
int		r5_win_set_disk_window(const char* path, int64_t start, int64_t end);

/*!	Opens the disk and checks that reads of the sector just before the
	window, at its end, across its end and of an impossible size are refused.
	Returns 0 when all are.
*/
int		r5_win_disk_guard_test(const char* path);

/*!	The sector size of the disk of the window, 0 before the disk was opened
	once (r5_win_disk_guard_test() opens it).
*/
uint32_t	r5_win_disk_sector_size(void);

#ifdef __cplusplus
}
#endif


bool	r5_disk_is_path(const char* path);
bool	r5_disk_is_fd(int fd);
int		r5_disk_open(const char* path, int openMode);
ssize_t	r5_disk_io(int fd, int64_t pos, void* buffer, size_t count,
			bool write);
int		r5_disk_stat_path(const char* path, struct r5_win_stat* st);
int		r5_disk_fstat(int fd, struct r5_win_stat* st);
// False (with errno) when a copy of a disk's FD cannot get its window: that FD
// must be closed, a write through it would not be checked. True for a file.
bool	r5_disk_duped(int oldFD, int newFD);
void	r5_disk_closed(int fd);


#endif	// R5_WIN_DISK_H
