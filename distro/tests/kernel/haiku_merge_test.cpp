/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Faults in Haiku's kernel changes of December 2026 that R5 does not take over
	(pull request #6329): threads that were never resumed, event queues that are
	closed, and timers that are over. A fault in an event queue shows as a kernel
	panic.
	With the argument "swap" it cuts pieces out of memory while that is written to
	the swap space and read back. It needs more memory than is free, so run it in
	a virtual machine only.
	Run by scripts/haiku-merge-guest.sh.
*/


#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>

#include <event_queue_defs.h>
#include <syscalls.h>


static int sFailures = 0;


static void
check(bool condition, const char* what)
{
	printf("%s: %s\n", condition ? "PASS" : "FAIL", what);
	fflush(stdout);
	if (!condition)
		sFailures++;
}


static status_t
nothing(void*)
{
	return B_OK;
}


static bool
is_gone(thread_id thread)
{
	for (int i = 0; i < 50; i++) {
		thread_info info;
		if (get_thread_info(thread, &info) != B_OK)
			return true;
		snooze(100000);
	}
	return false;
}


static void
test_threads()
{
	thread_id thread = spawn_thread(nothing, "never resumed",
		B_NORMAL_PRIORITY, NULL);
	thread_info info;
	check(thread >= 0 && get_thread_info(thread, &info) == B_OK
		&& info.state == B_THREAD_SUSPENDED,
		"a new thread is reported as suspended");
	check(kill_thread(thread) == B_OK && is_gone(thread),
		"a thread that was never resumed can be killed");

	thread = spawn_thread(nothing, "resumed", B_NORMAL_PRIORITY, NULL);
	status_t result = B_ERROR;
	check(resume_thread(thread) == B_OK
		&& wait_for_thread(thread, &result) == B_OK && result == B_OK,
		"a thread that is resumed runs");

	pid_t child = fork();
	if (child == 0) {
		spawn_thread(nothing, "never resumed", B_NORMAL_PRIORITY, NULL);
		exit(0);
	}
	pid_t ended = 0;
	for (int i = 0; i < 100 && ended == 0; i++) {
		int status;
		ended = waitpid(child, &status, WNOHANG);
		if (ended == 0)
			snooze(100000);
	}
	check(child > 0 && ended == child,
		"a program with a thread that was never resumed can exit");
	if (child > 0 && ended != child)
		kill(child, SIGKILL);
}


static status_t
select_object(int queue, int32 object, uint16 type, int32 events)
{
	event_wait_info info = {};
	info.object = object;
	info.type = type;
	info.events = events;
	return _kern_event_queue_select(queue, &info, 1);
}


static void
test_event_queues()
{
	bool selected = true;
	bool seen = true;
	for (int i = 0; i < 200; i++) {
		int queue = _kern_event_queue_create(0);
		port_id port = create_port(4, "event queue test");
		sem_id sem = create_sem(1, "event queue test");
		selected &= queue >= 0
			&& select_object(queue, port, B_OBJECT_TYPE_PORT, B_EVENT_READ)
				== B_OK
			&& select_object(queue, sem, B_OBJECT_TYPE_SEMAPHORE,
				B_EVENT_ACQUIRE_SEMAPHORE | B_EVENT_LEVEL_TRIGGERED) == B_OK;

		if (i % 4 == 1) {
			// A level-triggered event is there every time.
			for (int j = 0; j < 2; j++) {
				event_wait_info info = {};
				seen &= _kern_event_queue_wait(queue, &info, 1,
						B_RELATIVE_TIMEOUT, 1000000) == 1
					&& info.object == sem;
			}
		}
		if (i % 4 == 2)
			delete_port(port);
		if (i % 4 == 3) {
			delete_port(port);
			delete_sem(sem);
		}
		// with events that are valid, queued and invalid
		close(queue);
		delete_port(port);
		delete_sem(sem);
	}
	check(selected, "a port and a semaphore can be selected");
	check(seen, "a level-triggered event is seen every time");
	check(true, "event queues with selected objects can be closed");
}


static status_t
semaphore_deleter(void* data)
{
	snooze(200);
	delete_sem(*(sem_id*)data);
	return B_OK;
}


static void
test_vanishing_objects()
{
	// The semaphore goes away while its level-triggered event is taken.
	for (int i = 0; i < 2000; i++) {
		int queue = _kern_event_queue_create(0);
		sem_id sem = create_sem(1, "event queue test");
		select_object(queue, sem, B_OBJECT_TYPE_SEMAPHORE,
			B_EVENT_ACQUIRE_SEMAPHORE | B_EVENT_LEVEL_TRIGGERED);
		thread_id thread = spawn_thread(semaphore_deleter, "deleter",
			B_NORMAL_PRIORITY, &sem);
		resume_thread(thread);
		for (int j = 0; j < 200; j++) {
			event_wait_info info = {};
			ssize_t count = _kern_event_queue_wait(queue, &info, 1,
				B_RELATIVE_TIMEOUT, 0);
			if (count == 1 && (info.events & B_EVENT_INVALID) != 0)
				break;
		}
		status_t result;
		wait_for_thread(thread, &result);
		close(queue);
	}
	check(true, "an object can go away while its event is taken");
}


static status_t
queue_waiter(void* data)
{
	const int queue = *(int*)data;
	for (int i = 0; i < 100; i++) {
		event_wait_info info = {};
		if (_kern_event_queue_wait(queue, &info, 1, B_RELATIVE_TIMEOUT, 10000)
				== 1)
			return B_OK;
	}
	return B_TIMED_OUT;
}


static void
test_one_shot_events()
{
	// The semaphore goes away while another thread takes its one-shot event.
	bool seen = true;
	for (int i = 0; i < 2000; i++) {
		int queue = _kern_event_queue_create(0);
		sem_id sem = create_sem(0, "event queue test");
		select_object(queue, sem, B_OBJECT_TYPE_SEMAPHORE,
			B_EVENT_ACQUIRE_SEMAPHORE | B_EVENT_ONE_SHOT);
		thread_id thread = spawn_thread(queue_waiter, "waiter",
			B_NORMAL_PRIORITY, &queue);
		resume_thread(thread);
		if (i % 2 == 0)
			snooze(100);
		release_sem(sem);
		if (i % 3 == 0)
			snooze(i % 20);
		delete_sem(sem);
		status_t result = B_ERROR;
		wait_for_thread(thread, &result);
		seen &= result == B_OK;
		close(queue);
	}
	check(seen, "a one-shot event is seen when its object goes away");
}


static volatile sig_atomic_t sAlarms = 0;


static void
alarm_handler(int)
{
	sAlarms = sAlarms + 1;
}


static void
test_timers()
{
	signal(SIGALRM, alarm_handler);
	alarm(1);
	for (int i = 0; i < 30 && sAlarms == 0; i++)
		snooze(100000);
	check(sAlarms == 1, "alarm(1) sends its signal");
	check(alarm(0) == 0, "alarm(0) after that says that nothing was left");

	itimerval timer = {};
	timer.it_value.tv_usec = 100000;
	setitimer(ITIMER_REAL, &timer, NULL);
	snooze(300000);
	itimerval left = {};
	getitimer(ITIMER_REAL, &left);
	check(sAlarms == 2 && left.it_value.tv_sec == 0
		&& left.it_value.tv_usec == 0, "a timer that is over has no time left");

	alarm(100);
	unsigned int seconds = alarm(0);
	check(seconds >= 99 && seconds <= 100,
		"alarm(0) before the end says what was left");
}


static const size_t kChunkPages = 32;
static const size_t kChunkSize = kChunkPages * B_PAGE_SIZE;
static const size_t kCutPage = 8;
static const uint64 kSwappedPages = 64 * 1024 * 1024 / B_PAGE_SIZE;
static const bigtime_t kSwapTime = 90000000;
	// this one is given back, and the pages behind it move to a new cache

static uint8** sChunks;
static size_t sChunkCount;
static int32 sNextChunk;
static int32 sWrongPages = 0;
static int32 sFailedCuts = 0;
static volatile bool sStop = false;


static uint64
page_value(size_t chunk, size_t page)
{
	return (chunk * kChunkPages + page) * 0x9e3779b97f4a7c15ULL + 1;
}


static void
check_chunk(size_t chunk, bool isCut)
{
	for (size_t page = 0; page < kChunkPages; page++) {
		if (isCut && page == kCutPage)
			continue;
		if (*(volatile uint64*)(sChunks[chunk] + page * B_PAGE_SIZE)
				!= page_value(chunk, page))
			atomic_add(&sWrongPages, 1);
	}
}


/*!	Reads pages behind the piece, so that they come back from the swap space
	while the other thread cuts.
*/
static status_t
swap_reader(void* data)
{
	unsigned int seed = (unsigned int)(addr_t)data;
	while (!sStop) {
		// mostly where it cuts next
		size_t chunk = atomic_get(&sNextChunk) + rand_r(&seed) % 8;
		if (chunk >= sChunkCount)
			chunk = rand_r(&seed) % sChunkCount;
		const size_t page = kCutPage + 1
			+ rand_r(&seed) % (kChunkPages - kCutPage - 1);
		if (*(volatile uint64*)(sChunks[chunk] + page * B_PAGE_SIZE)
				!= page_value(chunk, page))
			atomic_add(&sWrongPages, 1);
	}
	return B_OK;
}


/*!	Lets the kernel read the page that is cut out next. When it is gone already,
	that is an error and not a crash. Other memory can be there by then, so
	what it reads does not matter.
*/
static status_t
swap_cut_page_reader(void* data)
{
	unsigned int seed = (unsigned int)(addr_t)data;
	int fds[2];
	if (pipe(fds) != 0)
		return errno;
	while (!sStop) {
		const size_t chunk = atomic_get(&sNextChunk) + rand_r(&seed) % 4;
		if (chunk >= sChunkCount)
			continue;
		uint64 value;
		ssize_t written = write(fds[1], sChunks[chunk] + kCutPage * B_PAGE_SIZE,
			sizeof(value));
		if (written > 0)
			read(fds[0], &value, written);
	}
	close(fds[0]);
	close(fds[1]);
	return B_OK;
}


static void
test_swap()
{
	system_info info;
	get_system_info(&info);
	if (info.free_swap_pages < 65536) {
		printf("SKIP: less than 256 MB of swap space is free\n");
		return;
	}

	// What is free, and 64 MB more. The rest of the swap space is for the
	// desktop: with memory and swap space both full nothing goes on (#4948).
	// used_pages is without the cached ones.
	uint64 pages = info.max_pages - info.used_pages + kSwappedPages;
	sChunkCount = pages / kChunkPages;
	printf("info: %" B_PRIu64 " pages, %" B_PRIu64 " used, %" B_PRIu64
		" cached, %" B_PRIu64 " of %" B_PRIu64 " swap pages free; asks for %"
		B_PRIu64 "\n", info.max_pages, info.used_pages, info.cached_pages,
		info.free_swap_pages, info.max_swap_pages, pages);
	fflush(stdout);
	sChunks = (uint8**)calloc(sChunkCount, sizeof(uint8*));
	for (size_t i = 0; i < sChunkCount; i++) {
		sChunks[i] = (uint8*)mmap(NULL, kChunkSize, PROT_READ | PROT_WRITE,
			MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		if (sChunks[i] == MAP_FAILED) {
			sChunkCount = i;
			break;
		}
		for (size_t page = 0; page < kChunkPages; page++)
			*(uint64*)(sChunks[i] + page * B_PAGE_SIZE) = page_value(i, page);
		if (i % (sChunkCount / 10) == 0) {
			printf("info: filled %zu of %zu\n", i, sChunkCount);
			fflush(stdout);
		}
	}
	get_system_info(&info);
	printf("info: %zu MB used, %llu MB of it swapped or more\n",
		sChunkCount * kChunkSize / (1024 * 1024),
		(unsigned long long)(info.max_swap_pages - info.free_swap_pages)
			* B_PAGE_SIZE / (1024 * 1024));
	fflush(stdout);

	const int kReaderCount = 6;
	thread_id readers[kReaderCount];
	for (int i = 0; i < kReaderCount; i++) {
		readers[i] = spawn_thread(i < 4 ? swap_reader : swap_cut_page_reader,
			"swap reader", B_NORMAL_PRIORITY, (void*)(addr_t)(i + 1));
		resume_thread(readers[i]);
	}
	// Everything is swapped in and out all the time here. On a slow disk the
	// whole of it would take hours.
	const bigtime_t end = system_time() + kSwapTime;
	size_t cut = 0;
	for (size_t i = 0; i < sChunkCount && system_time() < end; i++) {
		atomic_set(&sNextChunk, i);
		if (munmap(sChunks[i] + kCutPage * B_PAGE_SIZE, B_PAGE_SIZE) != 0)
			sFailedCuts++;
		cut++;
		if (i % 4 == 0)
			check_chunk(i, true);
	}
	sStop = true;
	for (int i = 0; i < kReaderCount; i++) {
		status_t result;
		wait_for_thread(readers[i], &result);
	}
	printf("info: %zu of %zu pieces cut out\n", cut, sChunkCount);
	fflush(stdout);
	for (size_t i = 0; i < sChunkCount; i++)
		check_chunk(i, i < cut);
	for (size_t i = 0; i < sChunkCount; i++)
		munmap(sChunks[i], kChunkSize);
	free(sChunks);

	check(sFailedCuts == 0, "pieces can be cut out of swapped memory");
	check(sWrongPages == 0, "the memory around them keeps its contents");
}


int
main(int argc, char** argv)
{
	if (argc > 1 && strcmp(argv[1], "swap") == 0) {
		test_swap();
		printf("%d failure%s\n", sFailures, sFailures == 1 ? "" : "s");
		return sFailures == 0 ? 0 : 1;
	}

	test_threads();
	test_event_queues();
	test_vanishing_objects();
	test_one_shot_events();
	test_timers();
	printf("%d failure%s\n", sFailures, sFailures == 1 ? "" : "s");
	return sFailures == 0 ? 0 : 1;
}
