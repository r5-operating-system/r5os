/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test for GitHub #6579: a forced unmount of a volume that something uses
 * without an open file. That is a program that was started from the volume, or
 * a file of the volume that is mapped. The unmount has to give up after about
 * 10 seconds, and the volume has to work after that. Killing the program that
 * unmounts has to end the wait at once. With the fault the unmount never ends,
 * and nothing else can be mounted or unmounted.
 *
 * It ends with the volume unmounted. Prints PASS, FAIL and INFO lines; the exit
 * code is 1 after a FAIL.
 *
 * Usage, as root: forced_unmount_test MOUNT_POINT
 * How to run it: scripts/kernel-fork-timer-unmount-root.sh
 */


#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>
#include <fs_volume.h>


static const bigtime_t kSecond = 1000000;
static const status_t kStillRuns = 1;
	// no error code: those are negative

static int sFailures;


static void
check(bool ok, const char* user, const char* what)
{
	printf("%s %s: %s\n", ok ? "PASS" : "FAIL", user, what);
	fflush(stdout);
	if (!ok)
		sFailures++;
}


static bool
copy_file(const char* from, const char* to)
{
	int in = open(from, O_RDONLY);
	int out = open(to, O_CREAT | O_TRUNC | O_WRONLY, 0755);
	bool ok = in >= 0 && out >= 0;
	static char buffer[65536];
	ssize_t bytes = 0;
	while (ok && (bytes = read(in, buffer, sizeof(buffer))) > 0)
		ok = write(out, buffer, bytes) == bytes;
	if (in >= 0)
		close(in);
	if (out >= 0 && close(out) != 0)
		ok = false;
	return ok && bytes == 0;
}


//!	Starts a program that uses the file without having it open.
static pid_t
start_user(const char* path, bool mapped)
{
	int ready[2];
	if (pipe(ready) != 0)
		return -1;
	pid_t child = fork();
	if (child == 0) {
		close(ready[0]);
		if (!mapped) {
			char number[16];
			snprintf(number, sizeof(number), "%d", ready[1]);
			execl(path, path, "--wait", number, (char*)NULL);
			_exit(1);
		}
		int fd = open(path, O_RDONLY);
		void* address = mmap(NULL, B_PAGE_SIZE, PROT_READ, MAP_SHARED, fd, 0);
		close(fd);
		if (address == MAP_FAILED || write(ready[1], "r", 1) != 1)
			_exit(1);
		while (true)
			pause();
	}
	close(ready[1]);
	char byte;
	bool ok = child > 0 && read(ready[0], &byte, 1) == 1;
	close(ready[0]);
	if (!ok && child > 0) {
		kill(child, SIGKILL);
		waitpid(child, NULL, 0);
	}
	return ok ? child : -1;
}


//!	Starts a program that unmounts the volume by force, and says how that went.
static pid_t
start_unmount(const char* mountPoint, int* _result)
{
	int result[2];
	if (pipe(result) != 0)
		return -1;
	pid_t child = fork();
	if (child == 0) {
		close(result[0]);
		status_t status = fs_unmount_volume(mountPoint, B_FORCE_UNMOUNT);
		if (status == -1)
			status = errno;
		_exit(write(result[1], &status, sizeof(status))
			== (ssize_t)sizeof(status) ? 0 : 1);
	}
	close(result[1]);
	*_result = result[0];
	return child;
}


//!	Waits for the program to end; returns false when it still runs.
static bool
wait_for(pid_t child, bigtime_t timeout)
{
	const bigtime_t end = system_time() + timeout;
	while (waitpid(child, NULL, WNOHANG) != child) {
		if (system_time() >= end)
			return false;
		snooze(50000);
	}
	return true;
}


static status_t
unmount(const char* mountPoint, bigtime_t timeout, bigtime_t* _took)
{
	int result;
	const bigtime_t start = system_time();
	pid_t child = start_unmount(mountPoint, &result);
	if (child < 0)
		return B_ERROR;
	status_t status = kStillRuns;
	if (wait_for(child, timeout)
		&& read(result, &status, sizeof(status)) != (ssize_t)sizeof(status))
		status = B_ERROR;
	close(result);
	*_took = system_time() - start;
	return status;
}


static bool
volume_works(const char* mountPoint, dev_t device)
{
	char path[B_PATH_NAME_LENGTH];
	snprintf(path, sizeof(path), "%s/after", mountPoint);
	struct stat info;
	if (stat(mountPoint, &info) != 0 || info.st_dev != device)
		return false;
	char text[6] = {};
	int fd = open(path, O_CREAT | O_TRUNC | O_RDWR, 0644);
	bool ok = fd >= 0 && write(fd, "after", 5) == 5
		&& pread(fd, text, 5, 0) == 5 && strcmp(text, "after") == 0;
	if (fd >= 0)
		close(fd);
	return unlink(path) == 0 && ok;
}


static bool
test_user(const char* mountPoint, const char* program, dev_t device, bool mapped)
{
	const char* user = mapped ? "a mapped file" : "a running program";
	pid_t child = start_user(program, mapped);
	if (child < 0) {
		check(false, user, "could not start");
		return true;
	}

	// Killing the program that unmounts ends the wait.
	int result;
	pid_t unmounter = start_unmount(mountPoint, &result);
	snooze(2 * kSecond);
	bool waits = unmounter > 0 && waitpid(unmounter, NULL, WNOHANG) == 0;
	check(waits, user, "the unmount waits for it");
	bool ended = true;
	if (waits) {
		kill(unmounter, SIGKILL);
		ended = wait_for(unmounter, 3 * kSecond);
		check(ended, user, "the unmount can be killed");
	}
	close(result);

	if (ended) {
		check(volume_works(mountPoint, device), user,
			"the volume works after that");
		bigtime_t took = 0;
		status_t status = unmount(mountPoint, 30 * kSecond, &took);
		ended = status != kStillRuns;
		printf("INFO %s: unmount: %s after %d ms\n", user,
			ended ? strerror(status) : "still busy", (int)(took / 1000));
		check(status == B_BUSY && took >= 9 * kSecond && took <= 15 * kSecond,
			user, "the unmount gives up after about 10 s");
		if (ended) {
			check(volume_works(mountPoint, device), user,
				"the volume works after that too");
		}
	}

	// With the fault this is what lets the unmount end.
	kill(child, SIGKILL);
	waitpid(child, NULL, 0);
	return ended;
}


int
main(int argc, char** argv)
{
	if (argc == 3 && strcmp(argv[1], "--wait") == 0) {
		// started from the volume
		if (write(atoi(argv[2]), "r", 1) != 1)
			return 1;
		close(atoi(argv[2]));
		while (true)
			pause();
	}
	if (argc != 2) {
		fprintf(stderr, "usage: %s MOUNT_POINT\n", argv[0]);
		return 1;
	}

	const char* mountPoint = argv[1];
	struct stat root;
	struct stat volume;
	if (stat("/boot", &root) != 0 || stat(mountPoint, &volume) != 0
		|| root.st_dev == volume.st_dev) {
		printf("FAIL %s is not a volume of its own\n", mountPoint);
		return 1;
	}

	char program[B_PATH_NAME_LENGTH];
	snprintf(program, sizeof(program), "%s/forced_unmount_user", mountPoint);
	if (!copy_file(argv[0], program)) {
		printf("FAIL copy the program to the volume: %s\n", strerror(errno));
		return 1;
	}
	sync();
	if (chdir("/") != 0)
		return 1;

	if (test_user(mountPoint, program, volume.st_dev, true)
		&& test_user(mountPoint, program, volume.st_dev, false)) {
		bigtime_t took = 0;
		status_t status = unmount(mountPoint, 30 * kSecond, &took);
		printf("INFO nobody: unmount: %s after %d ms\n",
			status == kStillRuns ? "still busy" : strerror(status),
			(int)(took / 1000));
		check(status == B_OK, "nobody", "the unmount works");
		check(stat(mountPoint, &volume) != 0 || volume.st_dev != root.st_dev
				|| access(program, F_OK) != 0,
			"nobody", "the volume is gone");
	}

	printf("%s %d failures\n", sFailures == 0 ? "PASS all," : "FAIL",
		sFailures);
	return sFailures == 0 ? 0 : 1;
}
