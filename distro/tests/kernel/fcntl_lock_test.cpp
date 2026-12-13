// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// POSIX record locks (fcntl F_SETLK) of one process as another process
// sees them (GitHub #3898, Haiku ticket #20225): a new lock replaces the
// caller's own lock in its range, so a write lock becomes a read lock
// (SQLite WAL) and the other way around, and an unlock in the middle of a
// lock keeps both ends. Prints one PASS or FAIL line per check; the exit
// status is the number of failures.

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>


static int sFailures = 0;


static int
set_lock(int fd, short type, off_t start, off_t length)
{
	struct flock lock;
	memset(&lock, 0, sizeof(lock));
	lock.l_type = type;
	lock.l_whence = SEEK_SET;
	lock.l_start = start;
	lock.l_len = length;
	return fcntl(fd, F_SETLK, &lock);
}


// Asks from a child process what blocks a lock of type on the range, and
// checks it against expectedType (F_UNLCK: nothing blocks it). For a
// blocking lock, expectedStart and expectedLength are checked too
// (expectedLength -1 skips that).
static void
check_from_child(const char* name, int fd, short type, off_t start,
	off_t length, short expectedType, off_t expectedStart,
	off_t expectedLength)
{
	pid_t child = fork();
	if (child < 0) {
		printf("FAIL %s: fork: %s\n", name, strerror(errno));
		sFailures++;
		return;
	}
	if (child == 0) {
		struct flock lock;
		memset(&lock, 0, sizeof(lock));
		lock.l_type = type;
		lock.l_whence = SEEK_SET;
		lock.l_start = start;
		lock.l_len = length;
		if (fcntl(fd, F_GETLK, &lock) != 0) {
			printf("FAIL %s: F_GETLK: %s\n", name, strerror(errno));
			fflush(stdout);
			_exit(1);
		}
		bool ok = lock.l_type == expectedType;
		if (ok && expectedType != F_UNLCK && expectedLength >= 0) {
			ok = lock.l_start == expectedStart
				&& lock.l_len == expectedLength;
		}
		printf("%s %s: type %d start %lld length %lld\n", ok ? "PASS" : "FAIL",
			name, lock.l_type, (long long)lock.l_start,
			(long long)lock.l_len);
		fflush(stdout);
		_exit(ok ? 0 : 1);
	}

	int status = 0;
	if (waitpid(child, &status, 0) != child || !WIFEXITED(status)
		|| WEXITSTATUS(status) != 0) {
		sFailures++;
	}
}


static void
check_set(const char* name, int result)
{
	if (result != 0) {
		printf("FAIL %s: %s\n", name, strerror(errno));
		sFailures++;
	}
}


int
main()
{
	char path[] = "/tmp/fcntl_lock_test.XXXXXX";
	int fd = mkstemp(path);
	if (fd < 0) {
		printf("FAIL mkstemp: %s\n", strerror(errno));
		return 1;
	}
	unlink(path);
	char data[200];
	memset(data, 'x', sizeof(data));
	if (write(fd, data, sizeof(data)) != (ssize_t)sizeof(data))
		printf("note: short write\n");

	// 1. write lock, then read lock on the same range: others may read
	check_set("write lock 0-99", set_lock(fd, F_WRLCK, 0, 100));
	check_from_child("write lock blocks a reader", fd, F_RDLCK, 0, 100,
		F_WRLCK, 0, 100);
	check_set("read lock 0-99", set_lock(fd, F_RDLCK, 0, 100));
	check_from_child("downgrade lets a reader in", fd, F_RDLCK, 0, 100,
		F_UNLCK, 0, 0);
	check_from_child("downgrade still blocks a writer", fd, F_WRLCK, 0, 100,
		F_RDLCK, 0, 100);

	// 2. read lock, then write lock: others may not read
	check_set("write lock 0-99 again", set_lock(fd, F_WRLCK, 0, 100));
	check_from_child("upgrade blocks a reader", fd, F_RDLCK, 0, 100,
		F_WRLCK, 0, 100);
	check_set("unlock 0-99", set_lock(fd, F_UNLCK, 0, 100));
	check_from_child("unlock frees the range", fd, F_WRLCK, 0, 100,
		F_UNLCK, 0, 0);

	// 3. read lock in the middle of a write lock
	check_set("write lock 0-99 (middle)", set_lock(fd, F_WRLCK, 0, 100));
	check_set("read lock 40-59", set_lock(fd, F_RDLCK, 40, 20));
	check_from_child("middle lets a reader in", fd, F_RDLCK, 40, 20,
		F_UNLCK, 0, 0);
	check_from_child("front stays a write lock", fd, F_RDLCK, 0, 10,
		F_WRLCK, 0, 40);
	check_from_child("back stays a write lock", fd, F_RDLCK, 70, 10,
		F_WRLCK, 60, 40);

	// 4. unlock in the middle keeps both ends
	check_set("unlock 0-99 (middle)", set_lock(fd, F_UNLCK, 0, 100));
	check_set("write lock 0-99 (split)", set_lock(fd, F_WRLCK, 0, 100));
	check_set("unlock 40-59", set_lock(fd, F_UNLCK, 40, 20));
	check_from_child("unlocked middle is free", fd, F_WRLCK, 40, 20,
		F_UNLCK, 0, 0);
	check_from_child("unlock keeps the back", fd, F_RDLCK, 70, 10,
		F_WRLCK, 60, 40);

	close(fd);
	printf("%s: %d failures\n", sFailures == 0 ? "PASS" : "FAIL", sFailures);
	return sFailures;
}
