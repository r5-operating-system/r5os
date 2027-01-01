/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test for GitHub #6577: BFS reads a page of a file that it has locked for
 * writing itself.
 *
 * A program writes the first large attribute of a file, and the data for it
 * comes from a mapped part of the same file. BFS makes the folder for the
 * attributes, which locks the file, and then read the data a second time for
 * the index. Another thread maps the next part of the file in that place all
 * the time, so that this second read finds a page that is not in memory. The
 * request then took a read lock that another thread had to release, which a
 * lock does not allow when the first thread has it for writing. A kernel with
 * the fault should stop with "rw_lock_read_unlock(): lock ... not read-locked".
 *
 * Usage: bfs_attr_mapped_test FILE [SECONDS]
 * FILE is made on a BFS volume and removed again. Prints PASS or FAIL; the
 * exit code is 1 after a FAIL. It needs two processors.
 * How to run it: scripts/bfs-attr-mapped-root.sh
 */


#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <OS.h>
#include <TypeConstants.h>
#include <fs_attr.h>


static const size_t kPage = B_PAGE_SIZE;
static const size_t kFileSize = 256 * 1024 * 1024;
static const size_t kChunk = 1024 * 1024;
static const size_t kAttributeSize = 3000;
	// more than fits in the inode, so it gets a file

static int sFile;
static uint8* sWindow;
static volatile bool sStop;
static volatile int32 sMapped;


static void*
map_thread(void*)
{
	for (off_t offset = 0; !sStop; offset = (offset + kPage) % kFileSize) {
		if (mmap(sWindow, kPage, PROT_READ, MAP_SHARED | MAP_FIXED, sFile,
				offset) == MAP_FAILED) {
			printf("FAIL mmap: %s\n", strerror(errno));
			break;
		}
		atomic_add((int32*)&sMapped, 1);
	}
	return NULL;
}


/*!	With O_NOCACHE: the pages must not be in memory. */
static bool
make_file(const char* path)
{
	int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY | O_NOCACHE, 0644);
	if (fd < 0)
		return false;
	uint8* chunk = NULL;
	bool ok = posix_memalign((void**)&chunk, kPage, kChunk) == 0;
	if (ok) {
		memset(chunk, 'x', kChunk);
		for (size_t done = 0; ok && done < kFileSize; done += kChunk)
			ok = write(fd, chunk, kChunk) == (ssize_t)kChunk;
	}
	free(chunk);
	return close(fd) == 0 && ok;
}


int
main(int argc, char** argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: bfs_attr_mapped_test FILE [SECONDS]\n");
		return 2;
	}
	const char* path = argv[1];
	const int seconds = argc > 2 ? atoi(argv[2]) : 30;

	if (!make_file(path)) {
		printf("FAIL could not make %s: %s\n", path, strerror(errno));
		unlink(path);
		return 1;
	}
	sFile = open(path, O_RDWR);
	sWindow = (uint8*)mmap(NULL, kPage, PROT_READ, MAP_SHARED, sFile, 0);
	pthread_t thread;
	if (sFile < 0 || sWindow == MAP_FAILED
		|| pthread_create(&thread, NULL, map_thread, NULL) != 0) {
		printf("FAIL could not start: %s\n", strerror(errno));
		unlink(path);
		return 1;
	}

	int32 written = 0;
	int32 refused = 0;
	int32 wrong = 0;
	uint8 data[kAttributeSize];
	const bigtime_t end = system_time() + seconds * 1000000LL;
	while (system_time() < end) {
		ssize_t bytes = fs_write_attr(sFile, "test:mapped", B_RAW_TYPE, 0,
			sWindow, kAttributeSize);
		if (bytes != (ssize_t)kAttributeSize) {
			// between two mappings there is nothing at the address
			refused++;
		} else {
			written++;
			memset(data, 0, sizeof(data));
			if (fs_read_attr(sFile, "test:mapped", B_RAW_TYPE, 0, data,
					sizeof(data)) != (ssize_t)sizeof(data)
				|| data[0] != 'x' || data[kAttributeSize - 1] != 'x')
				wrong++;
		}
		// The folder of the attributes goes with the last one, so that the
		// next write makes it again.
		fs_remove_attr(sFile, "test:mapped");
	}

	sStop = true;
	pthread_join(thread, NULL);
	munmap(sWindow, kPage);
	close(sFile);
	unlink(path);

	printf("INFO %" B_PRId32 " attributes written, %" B_PRId32 " refused, %"
		B_PRId32 " times mapped\n", written, refused, sMapped);
	const bool ok = written >= 100 && wrong == 0;
	printf("%s %s\n", ok ? "PASS" : "FAIL", wrong != 0
		? "an attribute had other data" : "attributes from the file itself");
	return ok ? 0 : 1;
}
