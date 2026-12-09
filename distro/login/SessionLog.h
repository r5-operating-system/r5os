/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SESSION_LOG_H
#define R5_SESSION_LOG_H


#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <OS.h>


static inline void
r5_session_log(const char* format, ...)
{
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);

	// Accounts and privilege audit P7 (9 Dec 2026): only root writes it,
	// and only in /boot/system/var/log, which belongs to root. /tmp is
	// everybody's: a link put there as /tmp/r5-session.log made Login append
	// to a system file and set it to 0600. Also a regular file with one
	// name only, never through a link.
	if (geteuid() != 0)
		return;
	int fd = open("/boot/system/var/log/r5-session.log",
		O_WRONLY | O_CREAT | O_APPEND | O_NOFOLLOW | O_CLOEXEC, 0600);
	if (fd < 0)
		return;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_nlink != 1
		|| st.st_uid != 0) {
		close(fd);
		return;
	}
	if ((st.st_mode & 07777) != 0600)
		fchmod(fd, 0600);
	FILE* file = fdopen(fd, "a");
	if (file == NULL) {
		close(fd);
		return;
	}
	fprintf(file, "%lld uid=%d euid=%d %s\n",
		(long long)system_time(), (int)getuid(), (int)geteuid(), line);
	fclose(file);
}


#endif	// R5_SESSION_LOG_H
