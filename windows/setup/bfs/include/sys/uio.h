/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_WIN_SYS_UIO_H
#define R5_WIN_SYS_UIO_H

/*!	POSIX <sys/uio.h> for the Windows build of fs_shell; readv() and
	writev() are in win_host.cpp (see win_compat.h).
*/

#include <stddef.h>


struct iovec {
	void*	iov_base;
	size_t	iov_len;
};


#endif	// R5_WIN_SYS_UIO_H
