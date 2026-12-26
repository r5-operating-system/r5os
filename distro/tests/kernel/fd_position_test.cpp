/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test for GitHub #6156: threads and programs that share one descriptor, and
 * so one position in the file, do not write over each other or read the same
 * part twice. A pipe must not make anybody wait.
 *
 * Usage: fd_position_test DIRECTORY
 * It prints one line per part and returns 1 when one of them failed.
 */


#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>


static const int kThreads = 4;
static const int kRecords = 3000;
static const int kTotal = kThreads * kRecords;

struct Record {
	int32	number;
	char	fill[508];
};

struct Arguments {
	int		fd;
	int		first;
	int		mode;
};

enum {
	WRITE,
	WRITEV,
	READ
};

static int32 sFailures;
static int32 sSeen[kTotal];


static void
result(const char* what, bool ok, const char* detail = "")
{
	printf("%s %s %s\n", ok ? "ok" : "FAIL", what, detail);
	fflush(stdout);
	if (!ok)
		sFailures++;
}


static void*
worker(void* data)
{
	Arguments* arguments = (Arguments*)data;
	Record record;
	memset(&record, 'x', sizeof(record));

	for (int i = 0; i < kRecords; i++) {
		if (arguments->mode == READ) {
			if (read(arguments->fd, &record, sizeof(record)) != sizeof(record))
				break;
			if (record.number >= 0 && record.number < kTotal)
				atomic_add(&sSeen[record.number], 1);
			continue;
		}

		record.number = arguments->first + i;
		ssize_t written;
		if (arguments->mode == WRITEV) {
			iovec vecs[2] = {{&record, 100},
				{(char*)&record + 100, sizeof(record) - 100}};
			written = writev(arguments->fd, vecs, 2);
		} else
			written = write(arguments->fd, &record, sizeof(record));
		if (written != sizeof(record)) {
			printf("FAIL write: %s\n", strerror(errno));
			atomic_add(&sFailures, 1);
			break;
		}
	}
	return NULL;
}


static void
run_threads(int fd, int mode)
{
	pthread_t threads[kThreads];
	Arguments arguments[kThreads];
	for (int i = 0; i < kThreads; i++) {
		arguments[i].fd = fd;
		arguments[i].first = i * kRecords;
		arguments[i].mode = mode;
		pthread_create(&threads[i], NULL, &worker, &arguments[i]);
	}
	for (int i = 0; i < kThreads; i++)
		pthread_join(threads[i], NULL);
}


/*!	Every record must have been seen exactly once. */
static void
check_seen(const char* what)
{
	int lost = 0;
	int twice = 0;
	for (int i = 0; i < kTotal; i++) {
		if (sSeen[i] == 0)
			lost++;
		else if (sSeen[i] > 1)
			twice++;
	}
	char detail[80];
	snprintf(detail, sizeof(detail), "(%d of %d missing, %d double)", lost,
		kTotal, twice);
	result(what, lost == 0 && twice == 0, detail);
}


static void
check_file(int fd, const char* what)
{
	memset(sSeen, 0, sizeof(sSeen));
	Record record;
	for (off_t pos = 0; pread(fd, &record, sizeof(record), pos)
			== sizeof(record); pos += sizeof(record)) {
		if (record.number >= 0 && record.number < kTotal)
			sSeen[record.number]++;
	}
	check_seen(what);
}


static void*
block_on_pipe(void* data)
{
	char byte;
	ssize_t bytes = read(*(int*)data, &byte, 1);
	return (void*)(addr_t)(bytes == 1);
}


static void
test_pipe()
{
	int fds[2];
	if (pipe(fds) != 0)
		return result("pipe", false, strerror(errno));

	pthread_t thread;
	pthread_create(&thread, NULL, &block_on_pipe, &fds[0]);
	snooze(200000);

	// these use the descriptor another thread waits on
	bigtime_t start = system_time();
	bool ok = lseek(fds[0], 0, SEEK_CUR) == -1 && errno == ESPIPE;
	ok = ok && write(fds[1], "x", 1) == 1;
	void* got = NULL;
	pthread_join(thread, &got);
	ok = ok && got != NULL && system_time() - start < 2000000;
	result("pipe", ok);
	close(fds[0]);
	close(fds[1]);
}


int
main(int argc, char** argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s DIRECTORY\n", argv[0]);
		return 2;
	}

	char path[512];
	snprintf(path, sizeof(path), "%s/fd_position", argv[1]);

	for (int mode = WRITE; mode <= WRITEV; mode++) {
		int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
		if (fd < 0) {
			result("open", false, strerror(errno));
			return 1;
		}
		run_threads(fd, mode);
		check_file(fd, mode == WRITE ? "threads write" : "threads writev");

		if (mode == WRITEV) {
			memset(sSeen, 0, sizeof(sSeen));
			lseek(fd, 0, SEEK_SET);
			run_threads(fd, READ);
			check_seen("threads read");
		}
		close(fd);
	}

	// programs that got the descriptor from the same parent
	int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
	pid_t children[kThreads];
	for (int i = 0; i < kThreads; i++) {
		children[i] = fork();
		if (children[i] == 0) {
			Arguments arguments = {fd, i * kRecords, WRITE};
			worker(&arguments);
			_exit(sFailures != 0);
		}
	}
	for (int i = 0; i < kThreads; i++) {
		int status;
		if (waitpid(children[i], &status, 0) < 0 || status != 0)
			result("child", false);
	}
	check_file(fd, "programs write");

	// a killed thread must not keep the position, or leave a waiter behind
	for (int i = 0; i < 40; i++) {
		pid_t child = fork();
		if (child == 0) {
			lseek(fd, 0, SEEK_SET);
			run_threads(fd, WRITE);
			_exit(0);
		}
		snooze(2000 + i * 500);
		kill(child, SIGKILL);
		waitpid(child, NULL, 0);
	}
	// Only a kill signal ends a wait for the position, so not alarm().
	pid_t child = fork();
	if (child == 0)
		_exit(lseek(fd, 0, SEEK_SET) == 0 ? 0 : 1);
	int status = -1;
	for (int i = 0; i < 200 && waitpid(child, &status, WNOHANG) == 0; i++)
		snooze(100000);
	const bool ended = status == 0;
	if (!ended) {
		kill(child, SIGKILL);
		waitpid(child, NULL, 0);
	}
	result("after kill", ended);
	close(fd);
	unlink(path);

	test_pipe();

	printf("%s\n", sFailures == 0 ? "PASS" : "FAIL");
	return sFailures == 0 ? 0 : 1;
}
