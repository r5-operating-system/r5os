/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Regression test for GitHub #5924: a write into an existing file that stops
 * early cut off the end of the file.
 *
 * The buffer of the write is readable at the start only. The kernel copies up
 * to there, and pwrite() returns how much that was. That is the same way out
 * of the file system as for a write that a signal interrupts, but it always
 * happens, and always at about the same place.
 *
 * With "write" the program makes the files, looks at them, and keeps what
 * each write returned in the file "results". With "check" it looks at them
 * again, after the volume was mounted again. With "signals" it interrupts
 * real writes with a timer. It says how many were interrupted, because that
 * depends on the disk and the memory: it can be none.
 *
 * Usage: short_write_test write|check|signals DIRECTORY
 * The exit status is 1 for wrong contents, and 2 when no write stopped before
 * the old end of the file, so that nothing was tested.
 */

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include <string>
#include <vector>

#ifdef __HAIKU__
#	include <TypeConstants.h>
#	include <fs_attr.h>
#endif


static const size_t kKilo = 1024;
static const size_t kMega = 1024 * 1024;

struct write_case {
	const char*	name;
	size_t		oldSize;
	size_t		position;
	size_t		length;
	size_t		readable;
	bool		attribute;
};

static const write_case kCases[] = {
	{"before the old end", kMega, 0, 2 * kMega, 40 * kKilo, false},
	{"before the old end, not aligned", kMega, 5000, 2 * kMega, 40 * kKilo,
		false},
	{"after the old end", kMega, 0, 4 * kMega, 3 * kMega, false},
	{"append", kMega + 100, kMega + 100, 2 * kMega, kMega, false},
	{"behind the end", kMega + 100, kMega + 300 * kKilo, 2 * kMega, kMega,
		false},
	{"nothing readable", kMega, 0, 2 * kMega, 0, false},
	{"nothing readable, append", kMega, kMega, 2 * kMega, 0, false},
#ifdef __HAIKU__
	{"attribute, before the old end", kMega, 0, 2 * kMega, 40 * kKilo, true},
	{"attribute, after the old end", kMega, 0, 4 * kMega, 3 * kMega, true},
#endif
};
static const int kCaseCount = sizeof(kCases) / sizeof(kCases[0]);

static int sFailures = 0;


static void
fail(const char* name, const char* what, long long value, long long expected)
{
	printf("FAIL %s: %s %lld, expected %lld\n", name, what, value, expected);
	sFailures++;
}


/*!	The old contents. They differ from page to page, so that a page in the
	wrong place shows as well.
*/
static char
old_byte(size_t at)
{
	return 'a' + (at / 4096 + at) % 23;
}


static int
open_stream(int file, bool attribute, int openMode)
{
#ifdef __HAIKU__
	if (attribute)
		return fs_fopen_attr(file, "R5:short_write", B_RAW_TYPE, openMode);
#endif
	return dup(file);
}


static bool
write_all(int fd, const char* data, size_t size)
{
	size_t done = 0;
	while (done < size) {
		ssize_t written = pwrite(fd, data + done, size - done, done);
		if (written <= 0)
			return false;
		done += written;
	}
	return true;
}


/*!	Compares the stream with what a write that returned \a result must have
	left. The bytes that the write could still have reached may be old or new:
	the kernel copies a part of the next page before it finds the buffer's end,
	and does not count that.
*/
static void
check_stream(int fd, const write_case& info, ssize_t result)
{
	const size_t end = result > 0 ? info.position + result : 0;
	const size_t expectedSize = end > info.oldSize ? end : info.oldSize;

	std::vector<char> data(expectedSize + 2 * kMega);
	size_t size = 0;
	ssize_t bytes;
	while (size < data.size()
		&& (bytes = pread(fd, &data[size], data.size() - size, size)) > 0) {
		size += bytes;
	}
	if (size != expectedSize)
		fail(info.name, "size", size, expectedSize);

	size_t wrong = 0;
	size_t first = 0;
	for (size_t i = 0; i < size && i < expectedSize; i++) {
		char expected = 0;
		if (i >= info.position && i < end)
			expected = '#';
		else if (i < info.oldSize)
			expected = old_byte(i);
		if (data[i] == expected)
			continue;
		if (data[i] == '#' && i >= info.position
			&& i < info.position + info.readable && i < info.oldSize) {
			continue;
		}
		if (wrong++ == 0)
			first = i;
	}
	if (wrong != 0) {
		printf("FAIL %s: %zu wrong bytes, the first at %zu\n", info.name, wrong,
			first);
		sFailures++;
	}
}


static ssize_t
short_write(int fd, const write_case& info)
{
	const size_t page = sysconf(_SC_PAGESIZE);
	const size_t readable = info.readable / page * page;
	char* buffer = (char*)mmap(NULL, info.length, PROT_READ | PROT_WRITE,
		MAP_ANONYMOUS | MAP_PRIVATE, -1, 0);
	if (buffer == MAP_FAILED)
		return -2;
	memset(buffer, '#', info.length);
	// (not PROT_NONE: the kernel can read such a page of a program anyway)
	if (munmap(buffer + readable, info.length - readable) != 0)
		return -2;

	ssize_t result = pwrite(fd, buffer, info.length, info.position);
	if (readable > 0)
		munmap(buffer, readable);
	return result;
}


static int
run_cases(const std::string& directory, bool write)
{
	const std::string resultsPath = directory + "/results";
	FILE* results = fopen(resultsPath.c_str(), write ? "w" : "r");
	if (results == NULL) {
		printf("FAIL %s: %s\n", resultsPath.c_str(), strerror(errno));
		return 1;
	}

	bool reached = false;
	for (int i = 0; i < kCaseCount; i++) {
		const write_case& info = kCases[i];
		char name[32];
		snprintf(name, sizeof(name), "/case%d", i);
		int file = open((directory + name).c_str(),
			write ? O_RDWR | O_CREAT | O_TRUNC : O_RDONLY, 0644);
		int fd = file < 0 ? -1 : open_stream(file, info.attribute,
			write ? O_RDWR | O_CREAT : O_RDONLY);
		if (fd < 0) {
			fail(info.name, "open, errno", errno, 0);
			continue;
		}

		long long result = -1;
		if (write) {
			std::vector<char> old(info.oldSize);
			for (size_t at = 0; at < old.size(); at++)
				old[at] = old_byte(at);
			if (!write_all(fd, old.data(), old.size())) {
				fail(info.name, "writing the old contents, errno", errno, 0);
				continue;
			}
			result = short_write(fd, info);
			if (result == -2) {
				fail(info.name, "mmap, errno", errno, 0);
				continue;
			}
			printf("INFO %s: the write returned %lld of %zu\n", info.name,
				result, info.length);
			fprintf(results, "%lld\n", result);
		} else if (fscanf(results, "%lld", &result) != 1) {
			fail(info.name, "results are missing", 0, 0);
			continue;
		}

		if (result == (long long)info.length)
			fail(info.name, "the write did not stop:", result, info.readable);
		if (result > 0 && info.position + result < info.oldSize)
			reached = true;

		check_stream(fd, info, result);
		close(fd);
		close(file);
	}
	fclose(results);

	if (sFailures != 0)
		return 1;
	if (!reached) {
		printf("FAIL no write stopped before the old end, nothing tested\n");
		return 2;
	}
	printf("PASS %s, %d writes\n", write ? "write" : "check", kCaseCount);
	return 0;
}


static void
on_alarm(int)
{
}


static int
run_signals(const std::string& directory)
{
	write_case info = {"signals", 48 * kMega, 0, 96 * kMega, 96 * kMega, false};
	std::vector<char> old(info.oldSize);
	for (size_t at = 0; at < old.size(); at++)
		old[at] = old_byte(at);
	std::vector<char> data(info.length, '#');

	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_handler = on_alarm;
		// without SA_RESTART
	sigaction(SIGALRM, &action, NULL);

	const std::string path = directory + "/signals";
	const int kRounds = 12;
	int stopped = 0;
	int before = 0;
	for (int round = 0; round < kRounds; round++) {
		int fd = open(path.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
		if (fd < 0 || !write_all(fd, old.data(), old.size())) {
			fail(info.name, "making the file, errno", errno, 0);
			return 1;
		}

		struct itimerval timer;
		timer.it_interval.tv_sec = 0;
		timer.it_interval.tv_usec = 2000 + 1500 * round;
		timer.it_value = timer.it_interval;
		setitimer(ITIMER_REAL, &timer, NULL);
		ssize_t result = pwrite(fd, data.data(), data.size(), 0);
		memset(&timer, 0, sizeof(timer));
		setitimer(ITIMER_REAL, &timer, NULL);

		if (result != (ssize_t)info.length)
			stopped++;
		if (result > 0 && (size_t)result < info.oldSize)
			before++;
		check_stream(fd, info, result);

		// Setting a larger size writes zeros. Only a signal that ends the
		// program stops those: with this timer it might never get done.
		struct stat stat;
		fstat(fd, &stat);
		const off_t size = stat.st_size;
		timer.it_interval.tv_usec = 2000 + 1500 * round;
		timer.it_value = timer.it_interval;
		setitimer(ITIMER_REAL, &timer, NULL);
		const int status = ftruncate(fd, size + 64 * kMega);
		const int error = errno;
		memset(&timer, 0, sizeof(timer));
		setitimer(ITIMER_REAL, &timer, NULL);
		fstat(fd, &stat);
		if (status != 0) {
			fail("ftruncate", "errno", error, 0);
			if (stat.st_size != size)
				fail("ftruncate stopped", "size", stat.st_size, size);
		} else if (stat.st_size != size + (off_t)(64 * kMega))
			fail("ftruncate", "size", stat.st_size, size + 64 * kMega);
		close(fd);
	}
	unlink(path.c_str());

	printf("INFO signals: %d of %d writes stopped, %d before the old end\n",
		stopped, kRounds, before);
	return sFailures == 0 ? 0 : 1;
}


int
main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc == 3 && strcmp(argv[1], "signals") == 0)
		return run_signals(argv[2]);
	if (argc == 3 && strcmp(argv[1], "write") == 0)
		return run_cases(argv[2], true);
	if (argc == 3 && strcmp(argv[1], "check") == 0)
		return run_cases(argv[2], false);
	fprintf(stderr, "usage: %s write|check|signals DIRECTORY\n", argv[0]);
	return 1;
}
