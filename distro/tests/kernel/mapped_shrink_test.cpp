/*
 * Copyright 2026-2027 R5 Operating System Contributors.
 * Distributed under the terms of the MIT License.
 *
 * SPDX-License-Identifier: MIT
 */

// Some threads read a file through mmap() while another one makes it shorter.
// Shortening has the lock of the file, and reading a page from the disk needs
// that lock, so neither may wait for the other (#5929). Every round first takes
// the pages out of the cache, or there would be nothing to read from the disk.
//
//   mapped_shrink_test <file> <seconds>


#include <fcntl.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <OS.h>


static const size_t kPages = 64;
static const size_t kKeptPages = 16;
static const int kReaders = 6;
static const bigtime_t kStuckAfter = 15000000;

static int sFile;
static volatile bool sQuit = false;
static volatile bool sLastRound = false;
static pthread_barrier_t sMapped;
static pthread_barrier_t sStart;
static pthread_barrier_t sEnd;
static int32 sRounds = 0;
static int32 sReads = 0;
static int32 sPastEnd = 0;
static int32 sWrong = 0;
static __thread sigjmp_buf sPastEndJump;


static void
past_end(int)
{
	siglongjmp(sPastEndJump, 1);
}


static uint8
content_of(size_t page)
{
	return (uint8)(page + 1);
}


static void*
read_mapped(void* data)
{
	// Only once: mmap() itself reads the start of the file into the cache, and
	// then there is nothing left for a page fault to read.
	const size_t reader = (size_t)data;
	uint8* map = (uint8*)mmap(NULL, kPages * B_PAGE_SIZE, PROT_READ, MAP_SHARED,
		sFile, 0);
	if (map == MAP_FAILED) {
		perror("mmap");
		exit(1);
	}
	pthread_barrier_wait(&sMapped);

	while (true) {
		pthread_barrier_wait(&sStart);
		if (sLastRound)
			return NULL;

		// each one in another order, so that more pages are on their way
		for (size_t i = 0; i < kPages; i++) {
			const size_t page = kPages - 1 - (i * 7 + reader * 11) % kPages;
			if (sigsetjmp(sPastEndJump, 1) != 0) {
				atomic_add(&sPastEnd, 1);
				continue;
			}
			uint8 value = *(volatile uint8*)(map + page * B_PAGE_SIZE + 100);
			atomic_add(&sReads, 1);
			if (value != content_of(page))
				atomic_add(&sWrong, 1);
		}
		pthread_barrier_wait(&sEnd);
	}
}


static bool
write_pages()
{
	uint8 buffer[B_PAGE_SIZE];
	for (size_t page = 0; page < kPages; page++) {
		memset(buffer, content_of(page), sizeof(buffer));
		if (pwrite(sFile, buffer, sizeof(buffer), page * B_PAGE_SIZE)
				!= (ssize_t)sizeof(buffer)) {
			perror("pwrite");
			return false;
		}
	}
	return true;
}


/*!	The file must not have pages that a thread has mapped, so it was cut to
	nothing before.
*/
static bool
empty_cache(const char* path)
{
	if (fsync(sFile) != 0)
		return false;
	int file = open(path, O_RDONLY | O_NOCACHE);
	if (file < 0)
		return false;
	close(file);
	return true;
}


static void*
change_size(void* path)
{
	pthread_barrier_wait(&sMapped);
	while (true) {
		// the same answer for all threads in this round
		sLastRound = sQuit;
		if (!sLastRound && (ftruncate(sFile, 0) != 0 || !write_pages()
				|| !empty_cache((const char*)path))) {
			perror("preparing");
			atomic_add(&sWrong, 1);
		}

		pthread_barrier_wait(&sStart);
		if (sLastRound)
			return NULL;

		snooze(sRounds % 20 * 100);
		if (ftruncate(sFile, kKeptPages * B_PAGE_SIZE) != 0) {
			perror("ftruncate");
			atomic_add(&sWrong, 1);
		}
		pthread_barrier_wait(&sEnd);
		atomic_add(&sRounds, 1);
	}
}


int
main(int argc, char** argv)
{
	if (argc != 3) {
		fprintf(stderr, "usage: %s <file> <seconds>\n", argv[0]);
		return 2;
	}
	setvbuf(stdout, NULL, _IOLBF, 0);

	sFile = open(argv[1], O_RDWR | O_CREAT | O_TRUNC, 0644);
	if (sFile < 0 || !write_pages()) {
		perror(argv[1]);
		return 2;
	}
	signal(SIGBUS, past_end);
	signal(SIGSEGV, past_end);

	pthread_barrier_init(&sMapped, NULL, kReaders + 1);
	pthread_barrier_init(&sStart, NULL, kReaders + 1);
	pthread_barrier_init(&sEnd, NULL, kReaders + 1);
	pthread_t threads[kReaders + 1];
	for (int i = 0; i < kReaders; i++)
		pthread_create(&threads[i], NULL, read_mapped, (void*)(addr_t)i);
	pthread_create(&threads[kReaders], NULL, change_size, argv[1]);

	const bigtime_t end = system_time() + atoi(argv[2]) * 1000000LL;
	bigtime_t lastChange = system_time();
	int32 lastRounds = -1;
	while (system_time() < end) {
		snooze(500000);
		const int32 rounds = atomic_get(&sRounds);
		if (rounds != lastRounds) {
			lastRounds = rounds;
			lastChange = system_time();
		} else if (system_time() - lastChange > kStuckAfter) {
			// The threads are stuck in the kernel, so this never ends either.
			printf("trtest: 5929 FAIL stands still after %" B_PRId32 " rounds and %"
				B_PRId32 " reads\n", rounds, atomic_get(&sReads));
			pause();
		}
	}

	sQuit = true;
	for (int i = 0; i <= kReaders; i++)
		pthread_join(threads[i], NULL);

	printf("trtest: 5929 %s %" B_PRId32 " rounds, %" B_PRId32 " reads, %" B_PRId32
		" past the end, %" B_PRId32 " wrong\n", sWrong == 0 ? "ok" : "FAIL",
		sRounds, sReads, sPastEnd, sWrong);
	close(sFile);
	unlink(argv[1]);
	return sWrong == 0 ? 0 : 1;
}
