// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// Fills memory on purpose, for the out-of-memory test (docs/KERNEL.md,
// "Out of memory"; scripts/oom-measure.py).
//
// It allocates anonymous memory in 16 MB blocks and writes every page, so
// each page is committed and mapped. It never frees. Expected on R5: the
// out-of-memory killer closes this team, the person sees a notification,
// and the kernel does not panic. Progress goes to /dev/dprintf (the serial
// log) every 256 MB.
//
// Build: x86_64-unknown-haiku-g++ -O2 -o oom_hog oom_hog.cpp

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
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
	const size_t kBlock = 16 * 1024 * 1024;
	size_t limitMB = 0;
	if (argc > 1)
		limitMB = strtoul(argv[1], NULL, 10);

	char line[128];
	snprintf(line, sizeof(line), "start team %" B_PRId32 ", limit %zu MB",
		getpid(), limitMB);
	say(line);

	size_t total = 0;
	while (limitMB == 0 || total / (1024 * 1024) < limitMB) {
		char* block = (char*)malloc(kBlock);
		if (block == NULL) {
			// The allocation itself was refused: that is not the case under
			// test (a fault without memory), so say so and stop.
			snprintf(line, sizeof(line), "malloc failed at %zu MB",
				total / (1024 * 1024));
			say(line);
			return 2;
		}
		for (size_t offset = 0; offset < kBlock; offset += B_PAGE_SIZE)
			block[offset] = (char)offset;
		total += kBlock;
		if (total % (256 * 1024 * 1024) == 0) {
			snprintf(line, sizeof(line), "%zu MB", total / (1024 * 1024));
			say(line);
		}
	}

	say("limit reached, still alive");
	return 0;
}
