/*
 * Copyright 2026, R5OS Contributors.
 * SPDX-License-Identifier: MIT
 */


//!	CodyCam's own notes. printf from a Deskbar launch never reaches the
//!	syslog the stick reader copies, so the same line goes there and to
//!	codycam.log in the home folder of the person who runs CodyCam.


#include <stdio.h>
#include <string.h>
#include <syslog.h>

#include <fcntl.h>
#include <stdarg.h>
#include <unistd.h>

#include <FindDirectory.h>


static inline void
codycam_log(const char* format, ...)
{
	char line[512];
	va_list args;
	va_start(args, format);
	vsnprintf(line, sizeof(line), format, args);
	va_end(args);

	size_t length = strlen(line);
	while (length > 0 && line[length - 1] == '\n')
		line[--length] = '\0';

	syslog(LOG_INFO, "CodyCam: %s", line);

	// Home layout (owner, 9 Dec 2026): /boot/home is a system folder, so
	// the log goes to the home folder of whoever runs CodyCam.
	char path[B_PATH_NAME_LENGTH];
	if (find_directory(B_USER_DIRECTORY, -1, false, path, sizeof(path)) != B_OK
		|| strlcat(path, "/codycam.log", sizeof(path)) >= sizeof(path)) {
		return;
	}
	int fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
	if (fd < 0)
		return;
	write(fd, line, length);
	write(fd, "\n", 1);
	close(fd);
}
