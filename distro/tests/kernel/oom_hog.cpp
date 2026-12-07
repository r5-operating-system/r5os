// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// Fills memory on purpose, for the out-of-memory test (docs/KERNEL.md,
// "Out of memory"; scripts/oom-measure.py).
//
// It maps anonymous memory in 64 MB blocks with MAP_NORESERVE and writes
// every page. Such memory is committed one page at a time, when the page is
// first touched, so running out happens in a page fault: the case the
// out-of-memory handling is for (a malloc() that is refused up front is not).
// It never frees. Expected on R5: the out-of-memory killer closes this
// team, the person sees a notification, and the kernel does not panic.
// Progress goes to /dev/dprintf (the serial log) every 256 MB.
//
// Usage: oom_hog [<limit MB, 0 = none> [<delay ms>]]
//
// Build: x86_64-unknown-haiku-g++ -O2 -o oom_hog oom_hog.cpp

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <OS.h>


static void
say(const char* text)
{
	FILE* out = fopen("/dev/dprintf", "w");
	if (out != NULL) {
		fprintf(out, "oom_hog: %s\n", text);
		fclose(out);
	}
	printf("oom_hog: %s\n", text);
	fflush(stdout);
}


int
main(int argc, char** argv)
{
	const size_t kBlock = 64 * 1024 * 1024;
	size_t limitMB = 0;
	if (argc > 1)
		limitMB = strtoul(argv[1], NULL, 10);
	// a delay before filling, so a test can start several hogs at once and
	// need no fork() while memory is full
	if (argc > 2)
		snooze((bigtime_t)strtoul(argv[2], NULL, 10) * 1000);

	char line[128];
	snprintf(line, sizeof(line), "start team %" B_PRId32 ", limit %zu MB",
		getpid(), limitMB);
	say(line);

	size_t total = 0;
	while (limitMB == 0 || total / (1024 * 1024) < limitMB) {
		char* block = (char*)mmap(NULL, kBlock, PROT_READ | PROT_WRITE,
			MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
		if (block == MAP_FAILED) {
			// Address space or areas ran out, not memory: say so and stop.
			snprintf(line, sizeof(line), "mmap failed at %zu MB",
				total / (1024 * 1024));
			say(line);
			return 2;
		}
		for (size_t offset = 0; offset < kBlock; offset += B_PAGE_SIZE) {
			block[offset] = (char)offset;
			total += B_PAGE_SIZE;
			if (total % (256 * 1024 * 1024) == 0) {
				snprintf(line, sizeof(line), "%zu MB", total / (1024 * 1024));
				say(line);
			}
		}
	}

	say("limit reached, still alive");
	return 0;
}
