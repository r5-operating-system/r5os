/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Two programs share a named pipe after a fork(), and wait for it. Then its
	file system is unmounted by force. Both have to hear that (#6341).

	Run as root, with a mounted file system that can be lost:
		shared_fd_unmount_test /mount/point [last]
	With "last" every program closes the file around the moment of the unmount,
	so that the unmount can be the last one that has it.
*/


#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>
#include <fs_volume.h>


static const int kTimeout = 5000;
	// milliseconds


static int
wait_for_end(const char* who, int fd, bool useObjects)
{
	const bigtime_t start = system_time();
	bool told = false;
	if (useObjects) {
		object_wait_info info = { fd, B_OBJECT_TYPE_FD, B_EVENT_READ };
		ssize_t count = wait_for_objects_etc(&info, 1, B_RELATIVE_TIMEOUT,
			kTimeout * 1000LL);
		told = count == 1 && (info.events & B_EVENT_INVALID) != 0;
	} else {
		pollfd info = { fd, POLLIN, 0 };
		int count = poll(&info, 1, kTimeout);
		told = count == 1 && (info.revents & POLLNVAL) != 0;
	}
	printf("%s %s: %s after %d ms\n", told ? "PASS" : "FAIL", who,
		told ? "told" : "not told", (int)((system_time() - start) / 1000));
	fflush(stdout);

	// This used the closed file.
	close(fd);
	return told ? 0 : 1;
}


int
main(int argc, char** argv)
{
	if (argc < 2 || argc > 3 || (argc == 3 && strcmp(argv[2], "last") != 0)) {
		fprintf(stderr, "usage: %s <mount point> [last]\n", argv[0]);
		return 1;
	}

	char path[B_PATH_NAME_LENGTH];
	snprintf(path, sizeof(path), "%s/shared pipe", argv[1]);
	unlink(path);
	if (mkfifo(path, 0600) != 0) {
		fprintf(stderr, "mkfifo: %s\n", strerror(errno));
		return 1;
	}
	int fd = open(path, O_RDWR);
	if (fd < 0) {
		fprintf(stderr, "open: %s\n", strerror(errno));
		return 1;
	}

	// The waiters, and one that has the same descriptor twice and just exits.
	pid_t children[3];
	for (int i = 0; i < 3; i++) {
		children[i] = fork();
		if (children[i] < 0) {
			fprintf(stderr, "fork: %s\n", strerror(errno));
			return 1;
		}
		if (children[i] == 0) {
			if (i == 2) {
				dup(fd);
				if (argc == 3)
					_exit(0);
				snooze(1000000);
				_exit(0);
			}
			_exit(wait_for_end(i == 0 ? "poll()" : "wait_for_objects()", fd,
				i == 1));
		}
	}

	snooze(1000000);
	// The waiters close the file as soon as they are told, so the unmount can
	// be the last one that has it.
	if (argc == 3)
		close(fd);
	status_t status = fs_unmount_volume(argv[1], B_FORCE_UNMOUNT);
	printf("%s unmount: %s\n", status == B_OK ? "PASS" : "FAIL",
		strerror(status));

	int failures = status == B_OK ? 0 : 1;
	for (int i = 0; i < 3; i++) {
		int result = 0;
		waitpid(children[i], &result, 0);
		if (!WIFEXITED(result) || WEXITSTATUS(result) != 0)
			failures++;
	}
	if (argc == 2)
		close(fd);
	printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
	return failures == 0 ? 0 : 1;
}
