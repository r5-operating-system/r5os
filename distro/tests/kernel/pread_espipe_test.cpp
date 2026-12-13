// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// pread() and pwrite() on files that cannot seek fail with ESPIPE (POSIX;
// GitHub #3293, Haiku ticket #18836): sockets, pipes and FIFOs. A negative
// offset fails with EINVAL, and on a regular file they read and write at
// the offset without moving the file position. Plain read() and write()
// on the socket still work. Prints one PASS or FAIL line per check; the
// exit status is the number of failures.

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <unistd.h>


static int sFailures = 0;


static void
check(bool ok, const char* name, const char* detail = "")
{
	printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", name, detail[0] ? ": " : "",
		detail);
	if (!ok)
		sFailures++;
}


//! Checks that result is -1 with errno expected.
static void
check_error(ssize_t result, int expected, const char* name)
{
	int error = errno;
	char detail[128];
	snprintf(detail, sizeof(detail), "result %zd, errno %s", result,
		result < 0 ? strerror(error) : "-");
	check(result == -1 && error == expected, name, detail);
}


//! pread, pwrite, readv_pos and writev_pos with an offset on fd.
static void
check_not_seekable(const char* kind, int readFd, int writeFd)
{
	char buffer[16] = "data";
	char name[128];

	errno = 0;
	snprintf(name, sizeof(name), "%s: pwrite fails with ESPIPE", kind);
	check_error(pwrite(writeFd, buffer, 4, 0), ESPIPE, name);

	errno = 0;
	snprintf(name, sizeof(name), "%s: pread fails with ESPIPE", kind);
	check_error(pread(readFd, buffer, sizeof(buffer), 0), ESPIPE, name);

	struct iovec vecs[2] = { { buffer, 2 }, { buffer + 2, 2 } };
	errno = 0;
	snprintf(name, sizeof(name), "%s: writev_pos fails with ESPIPE", kind);
	check_error(writev_pos(writeFd, 0, vecs, 2), ESPIPE, name);

	errno = 0;
	snprintf(name, sizeof(name), "%s: readv_pos fails with ESPIPE", kind);
	check_error(readv_pos(readFd, 0, vecs, 2), ESPIPE, name);

	errno = 0;
	snprintf(name, sizeof(name), "%s: lseek fails with ESPIPE", kind);
	check_error(lseek(readFd, 0, SEEK_CUR), ESPIPE, name);

	// Plain write() and read() still work, and the failed calls above
	// moved no data.
	snprintf(name, sizeof(name), "%s: write and read still work", kind);
	ssize_t written = write(writeFd, "ping", 4);
	char got[8] = {};
	ssize_t bytesRead = read(readFd, got, sizeof(got));
	char detail[96];
	snprintf(detail, sizeof(detail), "wrote %zd, read %zd \"%.*s\"", written,
		bytesRead, bytesRead > 0 ? (int)bytesRead : 0, got);
	check(written == 4 && bytesRead == 4 && memcmp(got, "ping", 4) == 0, name,
		detail);
}


int
main(int argc, char** argv)
{
	// 1. A socket pair (AF_UNIX stream).
	int sockets[2];
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0) {
		check_not_seekable("socket", sockets[1], sockets[0]);
		close(sockets[0]);
		close(sockets[1]);
	} else
		check(false, "socketpair", strerror(errno));

	// 2. A pipe (already ESPIPE before #3293: a check that it stays so).
	int pipeFds[2];
	if (pipe(pipeFds) == 0) {
		check_not_seekable("pipe", pipeFds[0], pipeFds[1]);
		close(pipeFds[0]);
		close(pipeFds[1]);
	} else
		check(false, "pipe", strerror(errno));

	// 3. A regular file: pread/pwrite at an offset, the position stays.
	const char* folder = argc > 1 ? argv[1] : "/tmp";
	char path[512];
	snprintf(path, sizeof(path), "%s/pread-espipe-%d", folder, (int)getpid());
	int fd = open(path, O_CREAT | O_TRUNC | O_RDWR, 0644);
	if (fd >= 0) {
		check(write(fd, "0123456789", 10) == 10, "file: write");
		check(lseek(fd, 2, SEEK_SET) == 2, "file: lseek");
		check(pwrite(fd, "AB", 2, 5) == 2, "file: pwrite at 5");
		char got[4] = {};
		check(pread(fd, got, 3, 4) == 3 && memcmp(got, "4AB", 3) == 0,
			"file: pread at 4 sees the pwrite");
		check(lseek(fd, 0, SEEK_CUR) == 2,
			"file: pread and pwrite keep the position");

		errno = 0;
		check_error(pread(fd, got, 1, -1), EINVAL,
			"file: pread at -1 fails with EINVAL");
		errno = 0;
		check_error(pwrite(fd, got, 1, -5), EINVAL,
			"file: pwrite at -5 fails with EINVAL");
		close(fd);
		unlink(path);
	} else
		check(false, "file: create", strerror(errno));

	printf("pread_espipe_test: %d failure(s)\n", sFailures);
	return sFailures;
}
