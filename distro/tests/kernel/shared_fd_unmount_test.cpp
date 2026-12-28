/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Two programs share a named pipe after a fork(), and wait for it. Then its
	file system is unmounted by force. Both have to hear that (#6341).

	Run as root, with a mounted file system that can be lost:
		shared_fd_unmount_test /mount/point [last | busy]
	With "last" every program closes the file around the moment of the unmount,
	so that the unmount can be the last one that has it.
	With "busy" nobody waits. The programs copy and move their descriptors, and
	add the file to an event queue and take it off again, until the unmount
	stops them. The unmount has to end while they do.
*/


#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>
#include <fs_volume.h>

#include <event_queue_defs.h>
#include <syscalls.h>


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


//!	Adds the file to an event queue and takes it off, until the file is gone.
static void
keep_queueing(int fd)
{
	int queue = _kern_event_queue_create(0);
	if (queue < 0)
		_exit(2);
	while (true) {
		event_wait_info info = { fd, B_OBJECT_TYPE_FD, B_EVENT_READ, NULL };
		if (_kern_event_queue_select(queue, &info, 1) != B_OK)
			_exit(0);
		info.events = 0;
		_kern_event_queue_select(queue, &info, 1);
	}
}


/*!	Moves a file of its own between a low and a high slot, until it is gone.
	Another file has two slots below those, so that the search stops there and
	unlocks the table while the first one moves.
*/
static void
keep_moving(const char* path)
{
	const int kLow = 30;
	const int kHigh = 60;
	int twice = open(path, O_RDWR);
	if (twice < 0 || dup(twice) < 0)
		_exit(2);
	int own = open(path, O_RDWR);
	if (own < 0 || dup2(own, kHigh) < 0)
		_exit(2);
	close(own);
	while (true) {
		if (dup2(kHigh, kLow) < 0)
			_exit(0);
		close(kHigh);
		if (dup2(kLow, kHigh) < 0)
			_exit(0);
		close(kLow);
	}
}


//!	Copies the shared descriptor and closes the copy, until it is gone.
static void
keep_copying(int fd)
{
	while (true) {
		int copy = dup(fd);
		if (copy < 0)
			_exit(0);
		close(copy);
	}
}


static int
test_busy(const char* mountPoint, const char* path, int fd)
{
	static const int kCount = 6;
	pid_t children[kCount];
	for (int i = 0; i < kCount; i++) {
		children[i] = fork();
		if (children[i] < 0) {
			fprintf(stderr, "fork: %s\n", strerror(errno));
			while (--i >= 0)
				kill(children[i], SIGKILL);
			return 1;
		}
		if (children[i] == 0) {
			if (i % 3 == 0)
				keep_queueing(fd);
			else if (i % 3 == 1)
				keep_moving(path);
			else
				keep_copying(fd);
		}
	}

	snooze(300000);
	// An unmount that never ends is a failure too. It cannot be stopped, so
	// another program says it.
	pid_t watcher = fork();
	if (watcher == 0) {
		snooze(10 * 1000000LL);
		printf("FAIL unmount: not done after 10 s\n");
		fflush(stdout);
		_exit(1);
	}

	const bigtime_t start = system_time();
	status_t status = fs_unmount_volume(mountPoint, B_FORCE_UNMOUNT);
	if (watcher > 0) {
		kill(watcher, SIGKILL);
		waitpid(watcher, NULL, 0);
	}
	int failures = status == B_OK ? 0 : 1;
	printf("%s unmount: %s after %d ms\n", status == B_OK ? "PASS" : "FAIL",
		strerror(status), (int)((system_time() - start) / 1000));

	for (int i = 0; i < kCount; i++) {
		int result = 0;
		waitpid(children[i], &result, 0);
		if (!WIFEXITED(result) || WEXITSTATUS(result) != 0) {
			printf("FAIL program %d: 0x%x\n", i, result);
			failures++;
		}
	}
	close(fd);
	printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
	return failures == 0 ? 0 : 1;
}


int
main(int argc, char** argv)
{
	const bool last = argc == 3 && strcmp(argv[2], "last") == 0;
	const bool busy = argc == 3 && strcmp(argv[2], "busy") == 0;
	if (argc < 2 || argc > 3 || (argc == 3 && !last && !busy)) {
		fprintf(stderr, "usage: %s <mount point> [last | busy]\n", argv[0]);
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

	if (busy)
		return test_busy(argv[1], path, fd);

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
				if (last)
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
	if (last)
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
	if (!last)
		close(fd);
	printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
	return failures == 0 ? 0 : 1;
}
