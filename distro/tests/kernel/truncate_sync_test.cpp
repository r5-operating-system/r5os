/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test for GitHub #5937: files that are made shorter and written again while
 * another thread calls sync() all the time.
 *
 * With "write" three threads fill 12 files, cut them (ftruncate() to 0 and to
 * 5000 bytes, open() with O_TRUNC) and fill them again. "check" compares every
 * byte, after the volume was mounted again. "times" looks at the size and the
 * times after ftruncate(), "attr" writes the first attribute of a file from
 * memory that is gone (BFS).
 *
 * Usage: truncate_sync_test write|check|times|attr DIRECTORY
 * How to run it: scripts/truncate-sync-guest.sh
 */


#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <OS.h>
#include <TypeConstants.h>
#include <fs_attr.h>


static const int kFiles = 12;
static const int kRounds = 12;
static const int kWriters = 3;
static const size_t kSize = 3 * 1024 * 1024 + 777;
static const size_t kWriteSize = 65536;
static const size_t kAttributeSize = 20000;

static const char* sDirectory;
static volatile bool sStop;
static int32 sFailures;


static void
fail(const char* format, ...)
{
	char text[256];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	printf("FAIL %s\n", text);
	atomic_add(&sFailures, 1);
}


static void
get_path(char* path, size_t size, const char* name, int number)
{
	snprintf(path, size, "%s/%s%d", sDirectory, name, number);
}


static void
fill(char* buffer, int file, int round)
{
	for (size_t i = 0; i < kSize; i++)
		buffer[i] = (char)(file * 31 + round * 7 + (i >> 9) * 13 + i);
}


static void*
sync_thread(void*)
{
	while (!sStop) {
		sync();
		snooze(3000);
	}
	return NULL;
}


static bool
write_all(int fd, const char* buffer)
{
	size_t offset = 0;
	while (offset < kSize) {
		size_t bytes = kSize - offset < kWriteSize ? kSize - offset : kWriteSize;
		ssize_t written = pwrite(fd, buffer + offset, bytes, offset);
		if (written <= 0) {
			fail("pwrite: %s", strerror(errno));
			return false;
		}
		offset += written;
	}
	return true;
}


static void
write_file(int file, char* buffer, unsigned int* seed)
{
	char path[B_PATH_NAME_LENGTH];
	get_path(path, sizeof(path), "t", file);
	int fd = open(path, O_CREAT | O_RDWR | O_TRUNC, 0644);
	for (int round = 0; fd >= 0; round++) {
		fill(buffer, file, round);
		if (!write_all(fd, buffer) || round == kRounds - 1)
			break;
		snooze(rand_r(seed) % 25000);

		// smaller, in each of the ways, while pages are being written
		if (round % 3 == 2) {
			close(fd);
			fd = open(path, O_RDWR | O_TRUNC);
		} else {
			off_t size = round % 3 == 0 ? 0 : 5000;
			if (ftruncate(fd, size) != 0)
				fail("ftruncate to %d: %s", (int)size, strerror(errno));
		}
	}
	if (fd < 0)
		fail("open %s: %s", path, strerror(errno));
	else
		close(fd);
}


static void*
write_thread(void* argument)
{
	int first = (int)(addr_t)argument;
	unsigned int seed = first + 1;
	char* buffer = (char*)malloc(kSize);
	for (int file = first; file < kFiles; file += kWriters)
		write_file(file, buffer, &seed);
	free(buffer);
	return NULL;
}


static void
write_files()
{
	pthread_t threads[kWriters];
	for (int i = 0; i < kWriters; i++)
		pthread_create(&threads[i], NULL, write_thread, (void*)(addr_t)i);
	for (int i = 0; i < kWriters; i++)
		pthread_join(threads[i], NULL);
}


static void
check_file(int file, char* buffer, char* expected)
{
	char path[B_PATH_NAME_LENGTH];
	get_path(path, sizeof(path), "t", file);
	struct stat stat;
	int fd = open(path, O_RDONLY);
	if (fd < 0 || fstat(fd, &stat) != 0 || stat.st_size != (off_t)kSize) {
		fail("t%d: missing, or the wrong size", file);
		if (fd >= 0)
			close(fd);
		return;
	}

	size_t bytes = 0;
	while (bytes < kSize) {
		ssize_t bytesRead = read(fd, buffer + bytes, kSize - bytes);
		if (bytesRead <= 0)
			break;
		bytes += bytesRead;
	}
	close(fd);

	fill(expected, file, kRounds - 1);
	size_t wrong = 0;
	size_t first = 0;
	for (size_t i = 0; i < kSize; i++) {
		if (i < bytes && buffer[i] == expected[i])
			continue;
		if (wrong++ == 0)
			first = i;
	}
	if (wrong != 0)
		fail("t%d: %lu bytes differ, first at %lu", file, wrong, first);
}


static void
check_files()
{
	char* buffer = (char*)malloc(kSize);
	char* expected = (char*)malloc(kSize);
	for (int file = 0; file < kFiles; file++)
		check_file(file, buffer, expected);
	free(buffer);
	free(expected);
	if (sFailures == 0)
		printf("INFO %d files right after a new mount\n", kFiles);
}


static void
check_times()
{
	static char sBuffer[9000];
	char path[B_PATH_NAME_LENGTH];
	snprintf(path, sizeof(path), "%s/times", sDirectory);
	int fd = open(path, O_CREAT | O_RDWR | O_TRUNC, 0644);
	memset(sBuffer, 7, sizeof(sBuffer));
	if (fd < 0 || write(fd, sBuffer, sizeof(sBuffer)) != (ssize_t)sizeof(sBuffer)) {
		fail("times: %s", strerror(errno));
		return;
	}
	fsync(fd);
	snooze(3000000);

	time_t now = time(NULL);
	if (ftruncate(fd, 100) != 0)
		fail("ftruncate: %s", strerror(errno));
	struct stat stat;
	fstat(fd, &stat);
	long modified = (long)(stat.st_mtime - now);
	long changed = (long)(stat.st_ctime - now);
	printf("INFO size %ld, mtime %+ld s, ctime %+ld s from now\n", (long)stat.st_size, modified,
		changed);
	if (stat.st_size != 100)
		fail("size");
	// (LAX is for an image from before #5937)
	if (labs(modified) > 2) {
		if (getenv("LAX") != NULL)
			printf("INFO old mtime\n");
		else
			fail("mtime");
	}
	if (labs(changed) > 100000)
		fail("ctime is not a time");

	if (ftruncate(fd, 8000) != 0)
		fail("grow: %s", strerror(errno));
	memset(sBuffer, 1, sizeof(sBuffer));
	pread(fd, sBuffer, 8000, 0);
	for (int i = 0; i < 8000; i++) {
		if (sBuffer[i] != (i < 100 ? 7 : 0)) {
			fail("byte %d is %d", i, sBuffer[i]);
			break;
		}
	}
	close(fd);

	if (truncate(path, 50) != 0)
		fail("truncate: %s", strerror(errno));
	fd = open(path, O_RDONLY);
	if (ftruncate(fd, 10) == 0)
		fail("a file that is open for reading was cut");
	close(fd);
}


/*!	The first attribute of a file with modified pages, whose write fails. */
static void
write_attributes()
{
	static char sBuffer[kWriteSize];
	static char sRead[kAttributeSize];
	void* gone = mmap(NULL, kWriteSize, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1,
		0);
	munmap(gone, kWriteSize);
	memset(sBuffer, 5, sizeof(sBuffer));

	const int kCount = 150;
	int refused = 0;
	for (int i = 0; i < kCount; i++) {
		char path[B_PATH_NAME_LENGTH];
		get_path(path, sizeof(path), "a", i);
		int fd = open(path, O_CREAT | O_RDWR | O_TRUNC, 0644);
		if (fd < 0 || write(fd, sBuffer, kWriteSize) != (ssize_t)kWriteSize)
			fail("a%d: %s", i, strerror(errno));
		if (fs_write_attr(fd, "big", B_RAW_TYPE, 1024 * 1024, gone, kWriteSize) < 0)
			refused++;
		ssize_t bytes = fs_write_attr(fd, "good", B_RAW_TYPE, 0, sBuffer, kAttributeSize);
		if (bytes != (ssize_t)kAttributeSize)
			fail("write attribute %d", i);
		bytes = fs_read_attr(fd, "good", B_RAW_TYPE, 0, sRead, kAttributeSize);
		if (bytes != (ssize_t)kAttributeSize || memcmp(sBuffer, sRead, kAttributeSize) != 0)
			fail("read attribute %d", i);
		close(fd);
	}
	printf("INFO %d of %d attribute writes refused\n", refused, kCount);
	if (refused != kCount)
		fail("the bad buffer was not refused");
}


int
main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc != 3) {
		fprintf(stderr, "usage: %s write|check|times|attr DIRECTORY\n", argv[0]);
		return 2;
	}
	const char* step = argv[1];
	sDirectory = argv[2];

	if (strcmp(step, "check") == 0)
		check_files();
	else {
		pthread_t thread;
		pthread_create(&thread, NULL, sync_thread, NULL);
		if (strcmp(step, "write") == 0)
			write_files();
		else if (strcmp(step, "times") == 0)
			check_times();
		else if (strcmp(step, "attr") == 0)
			write_attributes();
		else
			fail("no step %s", step);
		sStop = true;
		pthread_join(thread, NULL);
	}
	printf("%s %s\n", sFailures != 0 ? "FAIL" : "PASS", step);
	return sFailures != 0 ? 1 : 0;
}
