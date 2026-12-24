/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef FIRST_BOOT_FILE_H
#define FIRST_BOOT_FILE_H


#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


/*!	The file in a volume's administrative directory that asks for the first
	boot processing of its packages (#5887). The installer writes it, with a
	line of text. It stays until the work is done, so that work which was cut
	off, by a power cut or a restart, is done at the next start. The number of
	attempts is in it, so a package that stops the computer every time cannot
	do that forever.

	The administrative directory of a person's packages belongs to that
	person, and package_daemon is root: every call works from the open
	directory \a directory and never follows a link.
*/
static const int kMaxFirstBootAttempts = 3;


//!	The attempts so far: 0 for the installer's file, -1 without a file.
static inline int
read_first_boot_attempts(int directory, const char* name)
{
	int fd = openat(directory, name,
		O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return errno == ENOENT ? -1 : 0;

	char buffer[32];
	struct stat st;
	ssize_t length = 0;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode))
		length = read(fd, buffer, sizeof(buffer) - 1);
	close(fd);
	buffer[length > 0 ? length : 0] = '\0';

	int attempts = 0;
	if (sscanf(buffer, "attempt %d", &attempts) != 1 || attempts < 0)
		return 0;
	return attempts;
}


static inline void
remove_first_boot_file(int directory, const char* name)
{
	unlinkat(directory, name, 0);
}


/*!	Writes the file with \a attempts in it. It is on the disk when this
	returns: the work that follows may stop the computer. Returns 0 or an
	errno.
*/
static inline int
write_first_boot_attempts(int directory, const char* name, int attempts)
{
	char temporary[128];
	if (snprintf(temporary, sizeof(temporary), "%s.tmp", name)
			>= (int)sizeof(temporary)) {
		return ENAMETOOLONG;
	}

	unlinkat(directory, temporary, 0);
	int fd = openat(directory, temporary,
		O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
	if (fd < 0)
		return errno;

	char text[32];
	ssize_t length = snprintf(text, sizeof(text), "attempt %d\n", attempts);
	int error = 0;
	errno = 0;
	if (write(fd, text, length) != length || fsync(fd) != 0)
		error = errno != 0 ? errno : EIO;
	close(fd);

	if (error == 0 && renameat(directory, temporary, directory, name) != 0)
		error = errno;
	if (error != 0) {
		unlinkat(directory, temporary, 0);
		return error;
	}

	// The new name too.
	sync();
	return 0;
}


#endif	// FIRST_BOOT_FILE_H
