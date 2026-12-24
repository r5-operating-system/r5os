/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*
 * Memory given back in one thread while others read a file into memory behind
 * it (GitHub #5916). Two threads read 1 MB pieces of a file into the end of a
 * large mapping; the main thread unmaps 2 MB pieces from the middle and maps
 * them back. The kernel splits the area at every piece, and may not unmap the
 * end while a disk is writing into it: a kernel with the fault panics with
 * "get_memory_map() called on unmapped memory!".
 *
 * The file is opened with O_NOCACHE. An ordinary read goes to the file cache
 * and is copied from there, so the disk never sees the program's memory and
 * this fault cannot happen; it takes a file without the cache, or a computer
 * that is low on memory.
 *
 * With "holes" it measures munmap() instead, for pieces of 64 KB that are cut
 * from the high to the low address, every 128 KB: what free() does in a large
 * heap with many small holes. The large front part then stays one area, and a
 * kernel that looks at all of it for every piece takes very long. Over 20
 * seconds is a FAIL.
 *
 * The rounds with reads take turns: a private mapping; a private mapping after fork(),
 * where the pages are in a cache below; and a shared mapping that a child has
 * too, where the split keeps one cache. Each round checks what was read, that
 * the rest of the block kept its contents, and that new memory is empty. At
 * the end one page is cut out of a copy of the screen's memory, if there is
 * one: memory without pages of its own. Prints PASS, FAIL or SKIP lines.
 *
 * Usage: unmap_read_stress [SECONDS [FILE]]
 *        unmap_read_stress holes
 * Without the reads the second form does not reach the panic, so an old kernel
 * can be measured too.
 */

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>


static const size_t kPage = B_PAGE_SIZE;
static const size_t kRead = 1024 * 1024;
static const size_t kPiece = 2 * 1024 * 1024;
static const size_t kBlock = 256 * 1024 * 1024;
static const size_t kFile = 64 * 1024 * 1024;
static const size_t kHole = 64 * 1024;
static const size_t kHoleBlock = 512 * 1024 * 1024;
static const bigtime_t kHoleLimit = 20 * 1000000LL;
static const int kReaders = 2;
static const size_t kTail = 2 * kReaders * kRead;
	// the end of the block: a buffer per reader, each with a gap before it

static const char* const kRoundNames[] = {
	"private", "private after fork", "shared with a child"
};

struct Reader {
	pthread_t	thread;
	int			fd;
	uint8_t*	buffer;
	uint32_t	seed;
	int64_t		reads;
	int64_t		wrong;
};

static int sFailures = 0;
static bool sStop;


static void
fail(const char* format, long long a = 0, long long b = 0)
{
	printf("FAIL ");
	printf(format, a, b);
	printf("\n");
	fflush(stdout);
	sFailures++;
}


static uint64_t
file_word(uint64_t offset)
{
	return (offset + 1) * 0x9e3779b97f4a7c15ULL;
}


static uint64_t
block_word(int round, size_t offset)
{
	return ((uint64_t)(round + 1) << 40) | (offset + 1);
}


static bool
make_file(const char* path)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	uint64_t* data = (uint64_t*)malloc(kRead);
	if (fd < 0 || data == NULL)
		return false;
	bool ok = true;
	for (size_t at = 0; ok && at < kFile; at += kRead) {
		for (size_t i = 0; i < kRead / 8; i++)
			data[i] = file_word(at + i * 8);
		ok = write(fd, data, kRead) == (ssize_t)kRead;
	}
	free(data);
	return fsync(fd) == 0 && close(fd) == 0 && ok;
}


static void*
read_thread(void* _reader)
{
	Reader* reader = (Reader*)_reader;
	while (!__atomic_load_n(&sStop, __ATOMIC_ACQUIRE)) {
		reader->seed = reader->seed * 1103515245 + 12345;
		uint64_t offset = (reader->seed >> 8) % (kFile / kPage - kRead / kPage);
		offset *= kPage;
		uint64_t* data = (uint64_t*)reader->buffer;
		data[0] = data[kRead / 8 - 1] = 0;
		ssize_t got = pread(reader->fd, data, kRead, offset);
		bool ok = got == (ssize_t)kRead;
		for (size_t i = 0; ok && i < kRead / 8; i++)
			ok = data[i] == file_word(offset + i * 8);
		if (!ok)
			reader->wrong++;
		reader->reads++;
	}
	return NULL;
}


/*!	A block with a word in every page, and for the kinds 1 and 2 a child that
	has it too.
*/
static uint8_t*
make_block(int kind, int round, size_t size, pid_t& child)
{
	child = -1;
	uint8_t* block = (uint8_t*)mmap(NULL, size, PROT_READ | PROT_WRITE,
		MAP_ANONYMOUS | (kind == 2 ? MAP_SHARED : MAP_PRIVATE), -1, 0);
	if (block == MAP_FAILED) {
		fail("mmap of the block: errno %lld", errno);
		return NULL;
	}
	for (size_t at = 0; at < size; at += kPage)
		*(uint64_t*)(block + at) = block_word(round, at);
	if (kind == 0)
		return block;

	child = fork();
	if (child == 0) {
		while (true)
			pause();
	}
	if (child < 0) {
		fail("fork: errno %lld", errno);
		munmap(block, size);
		return NULL;
	}
	return block;
}


static void
delete_block(uint8_t* block, size_t size, pid_t child)
{
	if (child > 0) {
		kill(child, SIGKILL);
		waitpid(child, NULL, 0);
	}
	if (munmap(block, size) != 0)
		fail("munmap of the block: errno %lld", errno);
}


/*!	Cuts holes from the end of a block to its start and prints the time. */
static void
test_holes(int kind)
{
	// the time is of interest for the first kind, the others are for the
	// contents and the bookkeeping
	const size_t size = kind == 0 ? kHoleBlock : kHoleBlock / 8;
	pid_t child;
	uint8_t* block = make_block(kind, kind, size, child);
	if (block == NULL)
		return;

	int64_t cuts = 0;
	bigtime_t spent = 0, slowest = 0;
	size_t at = size;
	while (at > 2 * kHole && spent <= 3 * kHoleLimit) {
		at -= 2 * kHole;
		bigtime_t start = system_time();
		if (munmap(block + at, kHole) != 0) {
			fail("munmap of a hole: errno %lld", errno);
			break;
		}
		bigtime_t took = system_time() - start;
		spent += took;
		if (took > slowest)
			slowest = took;
		cuts++;
	}
	printf("INFO holes, %s, %zu MB: %" B_PRId64 " of %zu cuts, munmap() "
		"%" B_PRId64 " ms in total, %" B_PRId64 " us at most\n",
		kRoundNames[kind], size / (1024 * 1024), cuts, size / (2 * kHole) - 1,
		spent / 1000, slowest);
	if (spent > kHoleLimit)
		fail("the holes took more than %lld s", kHoleLimit / 1000000);

	int64_t lost = 0;
	for (size_t i = 0; i < size; i += kPage) {
		if (i >= at && (i - at) % (2 * kHole) < kHole)
			continue;
		if (*(uint64_t*)(block + i) != block_word(kind, i))
			lost++;
	}
	if (lost != 0)
		fail("%lld pages next to a hole lost their contents", lost);
	delete_block(block, size, child);
}


/*!	One block: cut pieces from its front to its end while the readers run.
	The end always stays in the area that is cut, and each piece leaves a page
	in front, so every piece is cut out of the middle.
*/
static bool
run_round(int round, int fd, int64_t& cuts, int64_t& reads, bigtime_t& spent,
	bigtime_t& slowest)
{
	pid_t child;
	uint8_t* block = make_block(round % 3, round, kBlock, child);
	if (block == NULL)
		return false;

	Reader readers[kReaders] = {};
	__atomic_store_n(&sStop, false, __ATOMIC_RELEASE);
	int running = 0;
	for (; running < kReaders; running++) {
		Reader& reader = readers[running];
		reader.fd = fd;
		reader.buffer = block + kBlock - kTail + (2 * running + 1) * kRead;
		reader.seed = round * kReaders + running + 1;
		if (pthread_create(&reader.thread, NULL, read_thread, &reader) != 0) {
			fail("pthread_create");
			break;
		}
	}

	// the first piece starts at page 1, each next one a page after the last
	const size_t step = kPiece + kPage;
	size_t end = kPage;
	bool ok = running == kReaders;
	for (; ok && end + kPiece < kBlock - kTail; end += step) {
		bigtime_t start = system_time();
		if (munmap(block + end, kPiece) != 0) {
			fail("munmap: errno %lld", errno);
			ok = false;
			break;
		}
		bigtime_t took = system_time() - start;
		spent += took;
		if (took > slowest)
			slowest = took;
		cuts++;
		if (mmap(block + end, kPiece, PROT_READ | PROT_WRITE,
				MAP_ANONYMOUS | MAP_PRIVATE | MAP_FIXED, -1, 0)
				!= block + end) {
			fail("mmap of a piece: errno %lld", errno);
			ok = false;
		}
	}

	__atomic_store_n(&sStop, true, __ATOMIC_RELEASE);
	for (int i = 0; i < running; i++) {
		pthread_join(readers[i].thread, NULL);
		reads += readers[i].reads;
		if (readers[i].wrong != 0) {
			fail("%lld of %lld reads gave wrong contents", readers[i].wrong,
				readers[i].reads);
		}
	}

	// Pieces are empty, all else has its word, the readers' buffers excepted.
	int64_t lost = 0, dirty = 0;
	for (size_t at = 0; ok && at < kBlock; at += kPage) {
		uint64_t word = *(uint64_t*)(block + at);
		if (at < end && at >= kPage && (at - kPage) % step < kPiece) {
			if (word != 0)
				dirty++;
		} else if (at < kBlock - kTail
			|| ((at - (kBlock - kTail)) / kRead) % 2 == 0) {
			if (word != block_word(round, at))
				lost++;
		}
	}
	if (lost != 0)
		fail("%lld pages next to a piece lost their contents", lost);
	if (dirty != 0)
		fail("%lld pages of new memory are not empty", dirty);

	delete_block(block, kBlock, child);
	return ok;
}


static sigjmp_buf sFault;


static void
fault_handler(int)
{
	siglongjmp(sFault, 1);
}


/*!	Cuts a page out of the middle of a clone of the frame buffer. The part
	behind it must stay usable and go away without a panic.
*/
static void
test_device_memory()
{
	area_info info;
	ssize_t cookie = 0;
	area_id clone = -1;
	uint8_t* base = NULL;
	while (clone < 0
		&& get_next_area_info(B_SYSTEM_TEAM, &cookie, &info) == B_OK) {
		if (strstr(info.name, "frame buffer") == NULL
			&& strstr(info.name, "framebuffer") == NULL) {
			continue;
		}
		clone = clone_area("unmap_read_stress screen", (void**)&base,
			B_ANY_ADDRESS, B_READ_AREA, info.area);
	}
	if (clone < 0 || get_area_info(clone, &info) != B_OK
		|| info.size < 3 * kPage) {
		printf("SKIP device memory: no frame buffer that may be cloned\n");
		return;
	}

	uint8_t* cut = base + info.size / kPage / 2 * kPage;
	uint8_t* tail = cut + kPage;
	if (munmap(cut, kPage) != 0) {
		fail("device memory: munmap: errno %lld", errno);
		delete_area(clone);
		return;
	}

	struct sigaction action = {}, oldSegv, oldBus;
	action.sa_handler = fault_handler;
	sigaction(SIGSEGV, &action, &oldSegv);
	sigaction(SIGBUS, &action, &oldBus);
	bool readable = false;
	if (sigsetjmp(sFault, 1) == 0) {
		(void)*(volatile uint32_t*)tail;
		(void)*(volatile uint32_t*)(base + info.size - kPage);
		readable = true;
	}
	sigaction(SIGSEGV, &oldSegv, NULL);
	sigaction(SIGBUS, &oldBus, NULL);

	area_id tailArea = area_for(tail);
	bool removed = tailArea >= 0 && tailArea != clone
		&& delete_area(tailArea) == B_OK && delete_area(clone) == B_OK;
	if (!readable)
		fail("device memory: the part behind the piece is gone");
	if (!removed)
		fail("device memory: the two parts could not be deleted");
	if (readable && removed)
		printf("PASS device memory: a page cut out of the frame buffer\n");
}


int
main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc > 1 && strcmp(argv[1], "holes") == 0) {
		for (int kind = 0; kind < 3; kind++)
			test_holes(kind);
		if (sFailures == 0)
			printf("PASS holes\n");
		return sFailures == 0 ? 0 : 1;
	}

	int seconds = argc > 1 ? atoi(argv[1]) : 60;
	const char* path = argc > 2 ? argv[2] : "unmap_read_stress.data";

	if (!make_file(path)) {
		fail("could not write the 64 MB file: errno %lld", errno);
		unlink(path);
		return 1;
	}
	int fd = open(path, O_RDONLY | O_NOCACHE);
	if (fd < 0) {
		fail("could not open the file: errno %lld", errno);
		unlink(path);
		return 1;
	}

	int64_t cuts[3] = {}, reads[3] = {};
	bigtime_t spent[3] = {}, slowest[3] = {};
	const bigtime_t stop = system_time() + seconds * 1000000LL;
	int round = 0;
	// at least one round of each kind
	for (; round < 3 || system_time() < stop; round++) {
		int kind = round % 3;
		if (!run_round(round, fd, cuts[kind], reads[kind], spent[kind],
				slowest[kind])) {
			break;
		}
	}
	close(fd);
	unlink(path);

	for (int i = 0; i < 3; i++) {
		if (cuts[i] == 0)
			continue;
		printf("INFO %s: %" B_PRId64 " pieces, %" B_PRId64 " reads, munmap() "
			"%" B_PRId64 " us on average, %" B_PRId64 " us at most\n",
			kRoundNames[i], cuts[i], reads[i], spent[i] / cuts[i], slowest[i]);
		if (reads[i] == 0)
			fail("nothing was read");
	}
	test_device_memory();

	if (sFailures == 0)
		printf("PASS %d rounds\n", round);
	return sFailures == 0 ? 0 : 1;
}
