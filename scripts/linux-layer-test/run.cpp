/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The program that starts the tests of kernel.cpp. The layer reads and writes
	its memory and it gets a signal, as the program of a graphics driver would.
	A second thread uses the buffers that the driver shows in its memory. A second
	program shares buffers with it.
	Usage: linux_layer_run [seconds of the crowded test, default 20] [repeats]
	The other ways to use it are in scripts/linux-layer-root.sh.
*/


#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <setjmp.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>

extern "C" {
#include "test.h"
#include "amd_clocks.h"
}
#include "test_device.h"


static const int kCrowd = 4;

static volatile sig_atomic_t sSignals;
static LayerTestOrder* sOrder;

// a thread that may touch what is not there goes on from here
static __thread sigjmp_buf tAfterFault;
static __thread volatile sig_atomic_t tMayFault;

static thread_id sCrowdThreads[kCrowd];
static int32 sCrowdStop;
static int32 sCrowdWrong;


// of <syscalls.h> and <user_mutex_defs.h>, which are Haiku's own
extern "C" status_t _kern_mutex_lock(int32* mutex, const char* name,
	uint32 flags, bigtime_t timeout);
static const uint32 kSharedMutex = 0x40000000;
static const int32 kMutexLocked = 1;


static void
count_signal(int /*signal*/)
{
	sSignals = sSignals + 1;
}


static void
memory_fault(int /*signal*/)
{
	if (tMayFault)
		siglongjmp(tAfterFault, 1);
	static const char kText[] = "FAIL a page of a buffer is not there\n";
	write(STDERR_FILENO, kText, sizeof(kText) - 1);
	_exit(1);
}


/*!	Whether the program can read this word, or write it. */
static bool
can_use(volatile uint32* word, bool write)
{
	if (sigsetjmp(tAfterFault, 1) != 0) {
		tMayFault = 0;
		return false;
	}
	tMayFault = 1;
	uint32 value = *word;
	if (write)
		*word = value;
	tMayFault = 0;
	return true;
}


static void
fill(volatile uint32* words, size_t size, uint32 seed)
{
	for (size_t i = 0; i < size / 4; i++)
		words[i] = seed + i;
}


static int32
count_wrong(const volatile uint32* words, size_t size, uint32 seed, bool zero)
{
	int32 wrong = 0;
	for (size_t i = 0; i < size / 4; i++) {
		if (words[i] != (zero ? 0 : seed + i))
			wrong++;
	}
	return wrong;
}


/*!	The child sees the same buffer, and the parent what the child writes. */
static int32
fork_and_use(uint32* words, size_t size, uint32 seed)
{
	pid_t child = fork();
	if (child < 0)
		return -1;
	if (child == 0) {
		if (count_wrong(words, size, seed, false) != 0)
			_exit(2);
		fill(words, size, seed + 1);
		_exit(0);
	}
	int status;
	if (waitpid(child, &status, 0) != child || !WIFEXITED(status))
		return -1;
	return WEXITSTATUS(status);
}


static int32
set_rights(void* address, uint32 rights)
{
	return set_area_protection(area_for(address), rights) == B_OK ? 0 : 1;
}


/*!	0 when the program cannot make a buffer writable that was given to read. */
static int32
take_rights(void* address, size_t size)
{
	if (mprotect(address, size, PROT_READ | PROT_WRITE) == 0)
		return 1;
	if (set_area_protection(area_for(address), B_READ_AREA | B_WRITE_AREA)
			== B_OK) {
		return 2;
	}
	void* clone;
	if (clone_area("rights", &clone, B_ANY_ADDRESS, B_READ_AREA | B_WRITE_AREA,
			area_for(address)) >= 0) {
		return 3;
	}

	// a second view with the same rights is fine
	area_id area = clone_area("view", &clone, B_ANY_ADDRESS, B_READ_AREA,
		area_for(address));
	if (area < 0)
		return 4;
	const bool good = can_use(static_cast<uint32*>(clone), false)
		&& !can_use(static_cast<uint32*>(clone), true);
	return delete_area(area) == B_OK && good ? 0 : 5;
}


struct Counter {
	pthread_mutex_t	lock;
	int32			value;
};


static status_t
count_up(void* _counter)
{
	Counter* counter = static_cast<Counter*>(_counter);
	for (int i = 0; i < 20000; i++) {
		pthread_mutex_lock(&counter->lock);
		counter->value = counter->value + 1;
		pthread_mutex_unlock(&counter->lock);
	}
	return B_OK;
}


/*!	The buffer goes to a file and back. That much at once goes past the file
	cache when it can, and it cannot here.
*/
static bool
use_file(uint32* words, size_t size)
{
	char path[] = "/tmp/linux_layer_test_XXXXXX";
	int file = mkstemp(path);
	if (file < 0)
		return false;
	unlink(path);

	uint32* copy = static_cast<uint32*>(malloc(size));
	fill(words, size, 300);
	bool good = copy != NULL
		&& pwrite(file, words, size, 0) == static_cast<ssize_t>(size)
		&& pread(file, copy, size, 0) == static_cast<ssize_t>(size)
		&& count_wrong(copy, size, 300, false) == 0;
	if (good) {
		memset(words, 0, size);
		good = pread(file, words, size, 0) == static_cast<ssize_t>(size)
			&& count_wrong(words, size, 300, false) == 0;
	}
	free(copy);
	close(file);
	return good;
}


/*!	What programs do with memory. The answer is the step that went wrong. */
static int32
use_habits(void* address, size_t size)
{
	uint32* words = static_cast<uint32*>(address);
	if (!use_file(words, size))
		return 1;

	// a lock of this program
	Counter* counter = static_cast<Counter*>(address);
	pthread_mutex_init(&counter->lock, NULL);
	counter->value = 0;
	thread_id threads[kCrowd];
	for (int i = 0; i < kCrowd; i++) {
		threads[i] = spawn_thread(&count_up, "lock in a buffer",
			B_NORMAL_PRIORITY, counter);
		resume_thread(threads[i]);
	}
	for (int i = 0; i < kCrowd; i++) {
		status_t result;
		wait_for_thread(threads[i], &result);
	}
	if (counter->value != kCrowd * 20000)
		return 2;
	pthread_mutex_destroy(&counter->lock);

	// One between programs needs a page that stays, so it is refused. It may
	// not wait forever, or stop the kernel.
	int32* mutex = static_cast<int32*>(address);
	*mutex = kMutexLocked;
	if (_kern_mutex_lock(mutex, "test", kSharedMutex, 0) != B_BAD_ADDRESS)
		return 3;

	// rights for all of it, but not for a part
	if (mprotect(static_cast<char*>(address) + B_PAGE_SIZE, B_PAGE_SIZE,
			PROT_READ) == 0) {
		return 4;
	}
	area_id area = area_for(address);
	if (set_area_protection(area, B_READ_AREA) != B_OK)
		return 5;
	if (!can_use(words, false) || can_use(words, true))
		return 6;
	if (set_area_protection(area, B_READ_AREA | B_WRITE_AREA) != B_OK)
		return 7;
	return can_use(words, true) ? 0 : 8;
}


/*!	Each thread has words of its own, and finds what it wrote the round before.
*/
static status_t
crowd_thread(void* _index)
{
	const size_t index = reinterpret_cast<addr_t>(_index);
	volatile uint32* words = static_cast<uint32*>(sOrder->address);
	const size_t count = sOrder->size / 4;
	for (uint32 round = 0; atomic_get(&sCrowdStop) == 0; round++) {
		for (size_t i = index; i < count; i += 127) {
			if (words[i] != round)
				atomic_add(&sCrowdWrong, 1);
			words[i] = round + 1;
		}
	}
	return B_OK;
}


static int32
start_crowd()
{
	atomic_set(&sCrowdStop, 0);
	atomic_set(&sCrowdWrong, 0);
	for (int i = 0; i < kCrowd; i++) {
		sCrowdThreads[i] = spawn_thread(&crowd_thread, "crowd",
			B_NORMAL_PRIORITY, reinterpret_cast<void*>(static_cast<addr_t>(i)));
		if (sCrowdThreads[i] < 0)
			return -1;
		resume_thread(sCrowdThreads[i]);
	}
	return 0;
}


static int32
end_crowd()
{
	atomic_set(&sCrowdStop, 1);
	for (int i = 0; i < kCrowd; i++) {
		status_t result;
		wait_for_thread(sCrowdThreads[i], &result);
	}
	return atomic_get(&sCrowdWrong);
}


static int32
carry_out(const LayerTestOrder& order)
{
	uint32* words = static_cast<uint32*>(order.address);
	switch (order.what) {
		case PROGRAM_FILL:
			fill(words, order.size, order.seed);
			return 0;
		case PROGRAM_CHECK:
		case PROGRAM_CHECK_ZERO:
			return count_wrong(words, order.size, order.seed,
				order.what == PROGRAM_CHECK_ZERO);
		case PROGRAM_READ:
		case PROGRAM_WRITE:
			return can_use(words, order.what == PROGRAM_WRITE) ? 0 : 1;
		case PROGRAM_FORK:
			return fork_and_use(words, order.size, order.seed);
		case PROGRAM_CUT:
			return munmap(order.address, order.size) == 0 ? 0 : 1;
		case PROGRAM_DELETE:
			return delete_area(area_for(order.address)) == B_OK ? 0 : 1;
		case PROGRAM_TAKE_RIGHTS:
			return take_rights(order.address, order.size);
		case PROGRAM_READ_ONLY:
			return set_rights(order.address, B_READ_AREA);
		case PROGRAM_READ_WRITE:
			return set_rights(order.address, B_READ_AREA | B_WRITE_AREA);
		case PROGRAM_HABITS:
			return use_habits(order.address, order.size);
		case PROGRAM_CROWD:
			return start_crowd();
		case PROGRAM_CROWD_END:
			return end_crowd();
		default:
			return -1;
	}
}


/*!	Ends when the semaphore is deleted. */
static status_t
order_thread(void* /*unused*/)
{
	while (acquire_sem(sOrder->request) == B_OK) {
		sOrder->result = carry_out(*sOrder);
		release_sem(sOrder->done);
	}
	return B_OK;
}


static bool
start_order_thread()
{
	void* address = reinterpret_cast<void*>(LINUX_LAYER_TEST_ORDERS);
	if (create_area("linux layer orders", &address, B_EXACT_ADDRESS,
			B_PAGE_SIZE, B_NO_LOCK, B_READ_AREA | B_WRITE_AREA) < 0) {
		return false;
	}
	sOrder = static_cast<LayerTestOrder*>(address);
	sOrder->request = create_sem(0, "layer test request");
	sOrder->done = create_sem(0, "layer test done");
	thread_id thread = spawn_thread(&order_thread, "orders of the test",
		B_NORMAL_PRIORITY, NULL);
	return sOrder->request >= 0 && sOrder->done >= 0
		&& resume_thread(thread) == B_OK;
}


/*!	Before the tests and after the program that ran them, so without its memory
	and page tables.
*/
static int
note_memory(int32 round, bool empty, const char* after = "no test runs")
{
	LayerTestNote note = { round, empty };
	strlcpy(note.after, after, sizeof(note.after));
	int device = open("/dev/" LINUX_LAYER_TEST_DEVICE, O_RDWR);
	if (device < 0 || ioctl(device, LINUX_LAYER_TEST_NOTE_MEMORY, &note,
			sizeof(note)) != 0) {
		fprintf(stderr, "FAIL the use of memory: %s\n", strerror(errno));
		return 1;
	}
	close(device);
	return 0;
}


/*!	Writes to the log which program has how many threads and semaphores. */
static int
list_programs()
{
	FILE* log = fopen("/dev/dprintf", "w");
	if (log == NULL)
		return 1;
	// a line at a time, as other programs write there, too
	setvbuf(log, NULL, _IOLBF, 512);

	team_info team;
	int32 teamCookie = 0;
	while (get_next_team_info(&teamCookie, &team) == B_OK) {
		int32 semaphores = 0;
		int32 cookie = 0;
		sem_info semaphore;
		while (get_next_sem_info(team.team, &cookie, &semaphore) == B_OK)
			semaphores++;
		fprintf(log, "stab: layer program %" B_PRId32 ": %" B_PRId32
			" threads, %" B_PRId32 " semaphores, %.60s\n", team.team,
			team.thread_count, semaphores, team.args);
	}
	fclose(log);
	return 0;
}


/*!	Waits until no program started or ended for so many seconds, and the number
	of semaphores stayed about the same. Three minutes at most.
*/
static int
wait_until_quiet(int seconds)
{
	uint32 teams = 0;
	int64 semaphores = 0;
	int quiet = 0;
	for (int i = 0; i < 180; i++) {
		if (i % 5 == 0 && note_memory(0, false) != 0)
			return 1;
		system_info info;
		get_system_info(&info);
		if (info.used_teams != teams
			|| llabs(info.used_sems - semaphores) > 4) {
			teams = info.used_teams;
			semaphores = info.used_sems;
			quiet = 0;
		}
		if (quiet++ >= seconds)
			return 0;
		sleep(1);
	}
	fprintf(stderr, "programs still start\n");
	return 1;
}


/*!	One page, and it is touched, so it needs a page table. */
static bool
area_comes_and_goes(void* address, uint32 where)
{
	area_id area = create_area("one page", &address, where, B_PAGE_SIZE,
		B_NO_LOCK, B_READ_AREA | B_WRITE_AREA);
	if (area < 0)
		return false;
	*static_cast<volatile uint32*>(address) = 1;
	return delete_area(area) == B_OK;
}


/*!	What the kernel keeps for a program that has nothing any more. The layer has
	no part in it. A page table is for 2 MB of addresses.
*/
static int
measure_tables(int count)
{
	const addr_t kStart = 0x300000000000;
	const addr_t kStep = 2 * 1024 * 1024;
	bool good = note_memory(0, true, "mark: areas, the start") == 0;
	for (int i = 0; i < count; i++) {
		good &= area_comes_and_goes(reinterpret_cast<void*>(kStart),
			B_EXACT_ADDRESS);
	}
	good &= note_memory(1, true, "mark: areas at one address") == 0;
	for (int i = 0; i < count; i++)
		good &= area_comes_and_goes(NULL, B_RANDOMIZED_ANY_ADDRESS);
	good &= note_memory(2, true, "mark: areas at random addresses") == 0;
	for (int i = 1; i <= count; i++) {
		good &= area_comes_and_goes(reinterpret_cast<void*>(kStart + i * kStep),
			B_EXACT_ADDRESS);
	}
	good &= note_memory(3, true, "mark: areas, each 2 MB further") == 0;
	printf(good ? "passed\n" : "FAIL an area\n");
	return good ? 0 : 1;
}


/*!	Two pages to read and write, one to read only, and none after that. */
static bool
make_memory()
{
	void* address = reinterpret_cast<void*>(TEST_USER_BASE);
	area_id area = create_area("linux layer test", &address, B_EXACT_ADDRESS,
		(TEST_USER_PAGES - 1) * B_PAGE_SIZE, B_NO_LOCK, B_READ_AREA | B_WRITE_AREA);
	if (area < 0) {
		fprintf(stderr, "FAIL no memory at the place: %s\n", strerror(area));
		return false;
	}
	if (mprotect(static_cast<char*>(address) + 2 * B_PAGE_SIZE, B_PAGE_SIZE,
			PROT_READ) != 0) {
		fprintf(stderr, "FAIL mprotect: %s\n", strerror(errno));
		return false;
	}
	return true;
}


/*!	The program that shares buffers with the first one. The driver does the work
	in this thread, and calculates in it too: this program has settings of its own
	for that, finds them back, and finds nothing of what the kernel calculated.
*/
static int
be_second_program()
{
	if (!make_memory())
		return 1;
	int device = open("/dev/" LINUX_LAYER_TEST_DEVICE, O_RDWR);

	uint32 mxcsr = TEST_PROGRAM_MXCSR;
	uint16 control = TEST_PROGRAM_CONTROL;
	uint64 registers[32] __attribute__((aligned(16)));
	asm volatile("ldmxcsr %0" : : "m" (mxcsr));
	asm volatile("fldcw %0" : : "m" (control));
	const int result = ioctl(device, LINUX_LAYER_TEST_SECOND, NULL, 0);
	asm volatile(
		"movaps %%xmm0, 0(%0); movaps %%xmm1, 16(%0);"
		"movaps %%xmm2, 32(%0); movaps %%xmm3, 48(%0);"
		"movaps %%xmm4, 64(%0); movaps %%xmm5, 80(%0);"
		"movaps %%xmm6, 96(%0); movaps %%xmm7, 112(%0);"
		"movaps %%xmm8, 128(%0); movaps %%xmm9, 144(%0);"
		"movaps %%xmm10, 160(%0); movaps %%xmm11, 176(%0);"
		"movaps %%xmm12, 192(%0); movaps %%xmm13, 208(%0);"
		"movaps %%xmm14, 224(%0); movaps %%xmm15, 240(%0);"
		: : "r" (registers) : "memory");
	asm volatile("stmxcsr %0" : "=m" (mxcsr));
	asm volatile("fnstcw %0" : "=m" (control));
	const uint32 start = 0x1f80;
	asm volatile("ldmxcsr %0" : : "m" (start));
	asm volatile("fninit");

	if (device < 0 || result != 0) {
		fprintf(stderr, "FAIL the second program: %s\n", strerror(errno));
		return 1;
	}
	if (mxcsr != TEST_PROGRAM_MXCSR || control != TEST_PROGRAM_CONTROL) {
		fprintf(stderr, "FAIL settings of the second program: %#" B_PRIx32
			" %#x\n", mxcsr, control);
		return 1;
	}
	for (int i = 0; i < 32; i++) {
		if (registers[i] != 0) {
			fprintf(stderr, "FAIL xmm%d of the kernel: %#" B_PRIx64 "\n", i / 2,
				registers[i]);
			return 1;
		}
	}
	close(device);
	return 0;
}


static int
run_tests(int argc, char** argv, bool buffers)
{
	if (!make_memory())
		return 1;

	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_handler = &count_signal;
	sigaction(LINUX_LAYER_TEST_SIGNAL, &action, NULL);

	action.sa_handler = &memory_fault;
	sigaction(SIGSEGV, &action, NULL);
	sigaction(SIGBUS, &action, NULL);
	if (!start_order_thread()) {
		fprintf(stderr, "FAIL no thread for the orders\n");
		return 1;
	}

	int device = open("/dev/" LINUX_LAYER_TEST_DEVICE, O_RDWR);
	if (device < 0) {
		fprintf(stderr, "FAIL the driver: %s\n", strerror(errno));
		return 1;
	}
	int result;
	if (buffers) {
		LayerTestBuffers run = {
			strcmp(argv[2], "all") == 0,
			atoi(argv[3]),
			argc > 4 && strcmp(argv[4], "last") == 0
		};
		result = ioctl(device, LINUX_LAYER_TEST_BUFFERS, &run, sizeof(run));
	} else {
		LayerTestRun run = {
			argc > 1 ? atoi(argv[1]) : 20,
			argc > 2 ? atoi(argv[2]) : 0,
			0
		};
#ifdef R5_WITH_LINUX
		void* memory = malloc(amd_clocks_size());
		if (memory == NULL) {
			fprintf(stderr, "FAIL no memory\n");
			return 1;
		}
		run.clocks = amd_clocks(memory);
		free(memory);
#endif
		result = ioctl(device, LINUX_LAYER_TEST_RUN, &run, sizeof(run));
	}
	int error = errno;
	close(device);
	if (result != 0) {
		fprintf(stderr, "FAIL the tests: %s\n", strerror(error));
		return 1;
	}
	if (!buffers && sSignals != 1) {
		fprintf(stderr, "FAIL %d signals\n", static_cast<int>(sSignals));
		return 1;
	}
	delete_sem(sOrder->request);
	return 0;
}


int
main(int argc, char** argv)
{
	if (argc > 2 && strcmp(argv[1], "memory") == 0) {
		return note_memory(atoi(argv[2]), true,
			argc > 3 ? argv[3] : "no test runs");
	}
	if (argc > 2 && strcmp(argv[1], "tables") == 0)
		return measure_tables(atoi(argv[2]));
	const bool buffers = argc > 3 && strcmp(argv[1], "buffers") == 0;
	if (argc > 1 && strcmp(argv[1], "programs") == 0)
		return list_programs();
	if (argc > 2 && strcmp(argv[1], "quiet") == 0)
		return wait_until_quiet(atoi(argv[2]));

	pid_t second = -1;
	if (!buffers) {
		second = fork();
		if (second == 0)
			_exit(be_second_program());
	}
	const int result = run_tests(argc, argv, buffers);
	if (second >= 0) {
		if (result != 0)
			kill(second, SIGKILL);
		int status = 0;
		if (waitpid(second, &status, 0) != second
			|| (result == 0 && (!WIFEXITED(status) || WEXITSTATUS(status) != 0))) {
			fprintf(stderr, "FAIL the end of the second program\n");
			return 1;
		}
	}
	if (result == 0)
		printf("passed\n");
	return result;
}
