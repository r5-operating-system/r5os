/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stands in for Haiku's kernel under the Linux layer, on a PC: the part of
 * lx/haiku.h that the tested files call, on pthreads. Strict where Haiku is:
 * a wrong unlock or a second lock by the same thread stops the test.
 */


#define _GNU_SOURCE
#include <cpuid.h>
#include <errno.h>
#include <execinfo.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "test.h"

#define MAX_THREADS	4096
/* so many processors it says it has */
#define HOST_CPUS	4

struct event {
	pthread_mutex_t lock;
	pthread_cond_t changed;
	bool signalled;
};

struct thread {
	pthread_t handle;
	sem_t start;
	int (*entry)(void*);
	void* argument;
	char name[32];
	void* task;
	bool owned;
	bool signal;
	struct event* waits;
	uintptr_t stack;			/* where the look at its stack begins */
	size_t stackUsed;			/* once it has ended */
};

static struct thread sThreads[MAX_THREADS];
static int sThreadCount = 1;
static int sThreadsAlive;
static int sLeaves;
static __thread int tThread;
static __thread bool tKilled;
__thread int gHostInterrupt;
static __thread int tTeam = LX_HAIKU_KERNEL_TEAM;	/* or a program */
static pthread_mutex_t sThreadLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t sWaitsLock = PTHREAD_MUTEX_INITIALIZER;
static void (*sExitHook)(void*);
static long sAllocations;
static int sWarnings, sMoreWarnings;
static int sRefusals;
static int sNotRoot;
static __thread int tRefusals;
static bool sFramesCome;


static void
check(int error, const char* what)
{
	if (error == 0)
		return;
	fprintf(stderr, "FAIL %s: %s\n", what, strerror(error));
	abort();
}


long
host_allocations(void)
{
	return __atomic_load_n(&sAllocations, __ATOMIC_SEQ_CST);
}


void
lx_haiku_log(const char* text)
{
	fputs(text, stderr);
}


void
lx_haiku_panic(const char* text)
{
	fprintf(stderr, "FAIL panic: %s\n", text);
	abort();
}


/* the next warnings are part of the test; 0: they must have come by now */
void
host_expect_warnings(int count)
{
	if (count == 0 && sWarnings != 0)
		host_fail("a warning did not come");
	sWarnings = count;
	sMoreWarnings = 0;
}


/* and so many more may come, which depends on who is first */
void
host_allow_warnings(int count)
{
	sMoreWarnings = count;
}


void
lx_haiku_dump_stack(void)
{
	if (sWarnings > 0)
		sWarnings--;
	else if (sMoreWarnings > 0)
		sMoreWarnings--;
	else
		host_fail("a warning of the layer");
}


void
lx_haiku_log_stack(const char* what)
{
	fprintf(stderr, "%s: %s\n", sThreads[tThread].name, what);
}


/* #pragma mark - time */


static long long
now(clockid_t clock)
{
	struct timespec time;
	clock_gettime(clock, &time);
	return time.tv_sec * 1000000ll + time.tv_nsec / 1000;
}


long long
lx_haiku_system_time(void)
{
	return now(CLOCK_MONOTONIC);
}


long long
lx_haiku_real_time(void)
{
	return now(CLOCK_REALTIME);
}


void
lx_haiku_snooze(long long us)
{
	usleep(us);
}


void
lx_haiku_spin(long long us)
{
	/* to the nanosecond, as in Haiku.cpp */
	struct timespec start, time;
	clock_gettime(CLOCK_MONOTONIC, &start);
	do {
		clock_gettime(CLOCK_MONOTONIC, &time);
	} while ((time.tv_sec - start.tv_sec) * 1000000000ll
		+ time.tv_nsec - start.tv_nsec < us * 1000);
}


static struct timespec
deadline(clockid_t clock, long long us)
{
	long long end = now(clock) + us;
	struct timespec time = { end / 1000000, end % 1000000 * 1000 };
	return time;
}


/* #pragma mark - locks */


_Static_assert(sizeof(pthread_mutex_t) <= LX_HAIKU_MUTEX_SIZE, "mutex");


void
lx_haiku_mutex_init(void* mutex, const char* name)
{
	pthread_mutexattr_t attributes;
	pthread_mutexattr_init(&attributes);
	pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_ERRORCHECK);
	pthread_mutex_init(mutex, &attributes);
	pthread_mutexattr_destroy(&attributes);
}


void
lx_haiku_mutex_destroy(void* mutex)
{
	check(pthread_mutex_destroy(mutex), "mutex_destroy");
}


void
lx_haiku_mutex_lock(void* mutex)
{
	if (gHostInterrupt)
		host_fail("a lock in an interrupt");
	check(pthread_mutex_lock(mutex), "mutex_lock");
}


int
lx_haiku_mutex_lock_timeout(void* mutex, long long timeout)
{
	struct timespec end = deadline(CLOCK_REALTIME, timeout);
	int error = pthread_mutex_timedlock(mutex, &end);
	if (error == ETIMEDOUT)
		return -ETIMEDOUT;
	check(error, "mutex_lock_timeout");
	return 0;
}


int
lx_haiku_mutex_trylock(void* mutex)
{
	return pthread_mutex_trylock(mutex) == 0;
}


void
lx_haiku_mutex_unlock(void* mutex)
{
	check(pthread_mutex_unlock(mutex), "mutex_unlock");
}


/*	Not on pthread_rwlock_t: a writer of Haiku can go on as a reader. As in Haiku
	new readers wait behind a writer that waits. */
struct rwlock {
	int readers;
	int waiting_writers;
	/* the thread and one more, 0 when nobody writes */
	int writer;
};

static pthread_mutex_t sRwLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t sRwChanged = PTHREAD_COND_INITIALIZER;


void
lx_haiku_rwlock_init(void* _lock, const char* name)
{
	memset(_lock, 0, sizeof(struct rwlock));
}


void
lx_haiku_rwlock_read_lock(void* _lock)
{
	struct rwlock* lock = _lock;

	pthread_mutex_lock(&sRwLock);
	if (lock->writer == tThread + 1)
		check(EDEADLK, "read_lock");
	while (lock->writer != 0 || lock->waiting_writers != 0)
		pthread_cond_wait(&sRwChanged, &sRwLock);
	lock->readers++;
	pthread_mutex_unlock(&sRwLock);
}


/* a writer gets it, as in Haiku */
int
lx_haiku_rwlock_read_trylock(void* _lock)
{
	struct rwlock* lock = _lock;
	int locked;

	pthread_mutex_lock(&sRwLock);
	locked = lock->writer == tThread + 1
		|| (lock->writer == 0 && lock->waiting_writers == 0);
	if (locked)
		lock->readers++;
	pthread_mutex_unlock(&sRwLock);
	return locked;
}


void
lx_haiku_rwlock_read_unlock(void* _lock)
{
	struct rwlock* lock = _lock;

	pthread_mutex_lock(&sRwLock);
	if (lock->readers == 0)
		check(EPERM, "read_unlock");
	lock->readers--;
	pthread_cond_broadcast(&sRwChanged);
	pthread_mutex_unlock(&sRwLock);
}


void
lx_haiku_rwlock_write_lock(void* _lock)
{
	struct rwlock* lock = _lock;

	pthread_mutex_lock(&sRwLock);
	if (lock->writer == tThread + 1)
		check(EDEADLK, "write_lock");
	lock->waiting_writers++;
	while (lock->writer != 0 || lock->readers != 0)
		pthread_cond_wait(&sRwChanged, &sRwLock);
	lock->waiting_writers--;
	lock->writer = tThread + 1;
	pthread_mutex_unlock(&sRwLock);
}


int
lx_haiku_rwlock_write_trylock(void* _lock)
{
	struct rwlock* lock = _lock;
	int locked;

	pthread_mutex_lock(&sRwLock);
	locked = lock->writer == 0 && lock->readers == 0
		&& lock->waiting_writers == 0;
	if (locked)
		lock->writer = tThread + 1;
	pthread_mutex_unlock(&sRwLock);
	return locked;
}


void
lx_haiku_rwlock_write_unlock(void* _lock)
{
	struct rwlock* lock = _lock;

	pthread_mutex_lock(&sRwLock);
	if (lock->writer != tThread + 1)
		check(EPERM, "write_unlock");
	lock->writer = 0;
	pthread_cond_broadcast(&sRwChanged);
	pthread_mutex_unlock(&sRwLock);
}


void
lx_haiku_rwlock_downgrade(void* _lock)
{
	struct rwlock* lock = _lock;

	pthread_mutex_lock(&sRwLock);
	if (lock->writer != tThread + 1)
		check(EPERM, "downgrade");
	lock->writer = 0;
	lock->readers++;
	pthread_cond_broadcast(&sRwChanged);
	pthread_mutex_unlock(&sRwLock);
}


/* #pragma mark - events and signals */


void*
lx_haiku_event_create(void)
{
	struct event* event = calloc(1, sizeof(*event));
	pthread_condattr_t attributes;
	pthread_condattr_init(&attributes);
	pthread_condattr_setclock(&attributes, CLOCK_MONOTONIC);
	pthread_mutex_init(&event->lock, NULL);
	pthread_cond_init(&event->changed, &attributes);
	pthread_condattr_destroy(&attributes);
	return event;
}


static __thread int tSlowSignals;


void
lx_haiku_event_delete(void* _event)
{
	struct event* event = _event;
	if (event == NULL)
		return;
	pthread_cond_destroy(&event->changed);
	pthread_mutex_destroy(&event->lock);
	free(event);
}


void
host_slow_signals(int ms)
{
	tSlowSignals = ms;
}


void
lx_haiku_event_signal(void* _event)
{
	struct event* event = _event;
	if (tSlowSignals > 0)
		usleep(tSlowSignals * 1000);
	pthread_mutex_lock(&event->lock);
	event->signalled = true;
	pthread_cond_broadcast(&event->changed);
	pthread_mutex_unlock(&event->lock);
}


int
lx_haiku_event_wait_etc(void* _event, long long timeout, int interrupt)
{
	struct event* event = _event;
	struct thread* self = &sThreads[tThread];
	struct timespec end = deadline(CLOCK_MONOTONIC, timeout < 0 ? 0 : timeout);
	int result = 0;

	pthread_mutex_lock(&event->lock);
	__atomic_store_n(&self->waits, event, __ATOMIC_SEQ_CST);
	while (!event->signalled && result == 0) {
		if (interrupt == LX_HAIKU_WAIT_INTERRUPTIBLE
			&& __atomic_load_n(&self->signal, __ATOMIC_SEQ_CST)) {
			result = -EINTR;
		} else if (timeout < 0)
			pthread_cond_wait(&event->changed, &event->lock);
		else if (pthread_cond_timedwait(&event->changed, &event->lock, &end) != 0)
			result = -ETIMEDOUT;
	}
	if (event->signalled) {
		event->signalled = false;
		result = 0;
	}
	pthread_mutex_unlock(&event->lock);
	// not with the event's lock: host_signal() takes the two the other way round
	pthread_mutex_lock(&sWaitsLock);
	__atomic_store_n(&self->waits, NULL, __ATOMIC_SEQ_CST);
	pthread_mutex_unlock(&sWaitsLock);
	return result;
}


int
lx_haiku_event_wait(void* event, long long timeout)
{
	return lx_haiku_event_wait_etc(event, timeout,
		LX_HAIKU_WAIT_UNINTERRUPTIBLE);
}


bool
host_has_low_memory(void)
{
	return false;
}


bool
host_signal(int thread)
{
	struct event* event;
	__atomic_store_n(&sThreads[thread].signal, true, __ATOMIC_SEQ_CST);
	// as long as this lock is held that thread stays in its wait, with the event
	pthread_mutex_lock(&sWaitsLock);
	event = __atomic_load_n(&sThreads[thread].waits, __ATOMIC_SEQ_CST);
	if (event != NULL) {
		pthread_mutex_lock(&event->lock);
		pthread_cond_broadcast(&event->changed);
		pthread_mutex_unlock(&event->lock);
	}
	pthread_mutex_unlock(&sWaitsLock);
	return true;
}


int
lx_haiku_signal_pending(int fatal)
{
	return tKilled
		|| (!fatal && __atomic_load_n(&sThreads[tThread].signal, __ATOMIC_SEQ_CST));
}


int
lx_haiku_is_root(void)
{
	return !sNotRoot;
}


/* the speed is measured; Haiku's kernel does that when it starts */
static unsigned int
measure_ticks(void)
{
	struct timespec start, end;
	unsigned long long ticks;

	clock_gettime(CLOCK_MONOTONIC, &start);
	ticks = __builtin_ia32_rdtsc();
	usleep(50000);
	clock_gettime(CLOCK_MONOTONIC, &end);
	ticks = __builtin_ia32_rdtsc() - ticks;
	return ticks * 1000000 / ((end.tv_sec - start.tv_sec) * 1000000000
		+ end.tv_nsec - start.tv_nsec);
}


/* a card that is not lent to a virtual machine */
bool gHostIsNoGuest;


void
lx_haiku_cpu_info(struct lx_haiku_cpu_info* info)
{
	unsigned int a, b, c, d;

	memset(info, 0, sizeof(*info));
	__cpuid(0, a, b, c, d);
	info->intel = b == signature_INTEL_ebx;
	info->amd = b == signature_AMD_ebx;
	__cpuid(1, a, b, c, d);
	info->family = a >> 8 & 0xf;
	info->model = (a >> 4 & 0xf) | (a >> 12 & 0xf0);
	if (info->family == 15)
		info->family += a >> 20 & 0xff;
	info->flush_line = (b >> 8 & 0xff) * 8;
	if ((d & 1 << 19) != 0)
		info->features |= LX_HAIKU_CPU_CLFLUSH;
	if ((c & bit_SSE4_1) != 0)
		info->features |= LX_HAIKU_CPU_SSE4_1;
	if (c >> 31 != 0 && !gHostIsNoGuest)
		info->features |= LX_HAIKU_CPU_HYPERVISOR;
	if (__get_cpuid_count(7, 0, &a, &b, &c, &d) && (b & bit_CLFLUSHOPT) != 0)
		info->features |= LX_HAIKU_CPU_CLFLUSHOPT;
	info->tsc_khz = measure_ticks();
	info->cores = sysconf(_SC_NPROCESSORS_ONLN);
}


/* a test with a table of its own */
const void* (*gHostAcpiTable)(const char* name, unsigned int number);


/* a made-up table, the second one with the name "R5TT" */
const void*
lx_haiku_acpi_table(const char* name, unsigned int number)
{
	static const char kTable[36] = { 'R', '5', 'T', 'T', 36 };

	if (gHostAcpiTable != NULL)
		return gHostAcpiTable(name, number);
	return strcmp(name, "R5TT") == 0 && number == 1 ? kTable : NULL;
}


unsigned long long
lx_haiku_random(void)
{
	unsigned long long value = 0;

	if (getrandom(&value, sizeof(value), 0) != sizeof(value))
		host_fail("no random number");
	return value;
}


int
lx_haiku_cpu(void)
{
	return sched_getcpu();
}


/* a thread for each of four processors */
struct call {
	void (*function)(void*);
	void* data;
};


static void*
call_function(void* _call)
{
	struct call* call = _call;
	call->function(call->data);
	return NULL;
}


void
lx_haiku_on_each_cpu(void (*function)(void*), void* data)
{
	struct call call = { function, data };
	pthread_t threads[HOST_CPUS];
	int i;

	for (i = 0; i < HOST_CPUS; i++)
		pthread_create(&threads[i], NULL, &call_function, &call);
	for (i = 0; i < HOST_CPUS; i++)
		pthread_join(threads[i], NULL);
}


int
host_cpus(void)
{
	return HOST_CPUS;
}


/* a program may not do that; what it is for has no test on a PC */
void
lx_haiku_flush_caches(void)
{
}


void
lx_haiku_stack_fill(void)
{
}


/* only R5's kernel has a stack that is worth measuring */
unsigned long
lx_haiku_stack_untouched(void)
{
	return 0;
}


void
host_not_root(int notRoot)
{
	sNotRoot = notRoot;
}


void
host_kill(bool killed)
{
	tKilled = killed;
}


/* #pragma mark - threads */


/*	How deep each thread goes: R5's kernel gives a thread 16 KiB, and an interrupt
	comes on top. Only in a build without the checks, which make every step larger. */
#ifndef __SANITIZE_ADDRESS__
#define STACK_LOOK	(64 * 1024)
#define STACK_FILL	0xcccccccccccccccc


__attribute__((noinline)) static void
stack_fill(struct thread* thread)
{
	volatile uint64_t area[STACK_LOOK / 8];
	size_t i;

	for (i = 0; i < STACK_LOOK / 8; i++)
		area[i] = STACK_FILL;
	thread->stack = (uintptr_t)area;
}


/* A thread that ends does this itself: its stack goes with it. */
static void
stack_look(struct thread* thread)
{
	const volatile uint64_t* word = (uint64_t*)thread->stack;
	size_t left = 0;

	if (word == NULL)
		return;
	thread->stack = 0;
	while (left < STACK_LOOK / 8 && word[left] == STACK_FILL)
		left++;
	thread->stackUsed = STACK_LOOK - left * 8;
}


static void
stack_show(void)
{
	int i;

	for (i = 0; i < MAX_THREADS; i++) {
		stack_look(&sThreads[i]);
		if (sThreads[i].stackUsed != 0) {
			fprintf(stderr, "stack: %zu bytes, thread %s\n",
				sThreads[i].stackUsed, sThreads[i].name);
		}
	}
}
#else
#define stack_look(thread)	((void)(thread))
#define stack_fill(thread)	((void)(thread))
#define stack_show()		((void)0)
#endif


static void*
thread_main(void* _thread)
{
	struct thread* thread = _thread;
	tThread = thread - sThreads;
	stack_fill(thread);
	sem_wait(&thread->start);
	thread->entry(thread->argument);
	if (thread->task != NULL && !thread->owned && sExitHook != NULL)
		sExitHook(thread->task);
	stack_look(thread);
	return NULL;
}


lx_thread_id
lx_haiku_spawn(int (*entry)(void*), const char* name, int priority,
	void* argument)
{
	struct thread* thread;
	int id;

	pthread_mutex_lock(&sThreadLock);
	id = sThreadCount++;
	pthread_mutex_unlock(&sThreadLock);
	if (id >= MAX_THREADS)
		return -ENOMEM;
	thread = &sThreads[id];
	thread->entry = entry;
	thread->argument = argument;
	snprintf(thread->name, sizeof(thread->name), "%s", name);
	sem_init(&thread->start, 0, 0);
	check(pthread_create(&thread->handle, NULL, thread_main, thread), "spawn");
	__atomic_add_fetch(&sThreadsAlive, 1, __ATOMIC_SEQ_CST);
	return id;
}


void
lx_haiku_resume(lx_thread_id thread)
{
	sem_post(&sThreads[thread].start);
}


void
lx_haiku_wait_for_thread(lx_thread_id thread)
{
	check(pthread_join(sThreads[thread].handle, NULL), "wait_for_thread");
	__atomic_sub_fetch(&sThreadsAlive, 1, __ATOMIC_SEQ_CST);
}


int
host_threads_left(void)
{
	return __atomic_load_n(&sThreadsAlive, __ATOMIC_SEQ_CST);
}


lx_thread_id
lx_haiku_current_thread(void)
{
	return tThread;
}


lx_thread_id
lx_haiku_current_team(void)
{
	return tTeam;
}


int
host_looks(void)
{
	return getenv("LOOK") != NULL;
}


void
host_be_team(int team)
{
	tTeam = team;
}


struct team_call {
	int team;
	void (*entry)(void);
};


static int
team_main(void* _call)
{
	struct team_call* call = _call;
	tTeam = call->team;
	call->entry();
	return 0;
}


/* calls entry() on a new thread of that team, and waits for it */
void
host_in_team(int team, void (*entry)(void))
{
	struct team_call call = { team, entry };
	lx_thread_id thread = lx_haiku_spawn(team_main, "program", 10, &call);

	lx_haiku_resume(thread);
	lx_haiku_wait_for_thread(thread);
}


int
host_in_program(void (*entry)(void))
{
	host_in_team(HOST_SECOND_PROGRAM, entry);
	return HOST_SECOND_PROGRAM;
}


void
lx_haiku_team_name(lx_thread_id team, char* buffer, unsigned long size)
{
	snprintf(buffer, size, team == LX_HAIKU_KERNEL_TEAM ? "kernel" : "team");
}


void
lx_haiku_thread_name(lx_thread_id thread, char* buffer, unsigned long size)
{
	snprintf(buffer, size, "%s", sThreads[thread].name);
}


void
lx_haiku_set_priority(lx_thread_id thread, int priority)
{
}


void
lx_haiku_yield(void)
{
	sched_yield();
}


void*
lx_haiku_task_lookup(lx_thread_id thread)
{
	return sThreads[thread].task;
}


int
lx_haiku_task_register(lx_thread_id thread, void* task)
{
	sThreads[thread].task = task;
	return 0;
}


int
lx_haiku_task_register_owned(lx_thread_id thread, void* task)
{
	sThreads[thread].owned = true;
	return lx_haiku_task_register(thread, task);
}


void
lx_haiku_task_unregister(lx_thread_id thread)
{
	sThreads[thread].task = NULL;
}


int
lx_haiku_set_task_exit_hook(void (*hook)(void*))
{
	sExitHook = hook;
	return 0;
}


/* #pragma mark - memory */


/* so many times there is no memory for who does not wait */
void
host_refuse_memory(int count)
{
	__atomic_store_n(&sRefusals, count, __ATOMIC_SEQ_CST);
}


void
host_refuse_me(int count)
{
	tRefusals = count;
}


static bool
refused(int wait)
{
	int left = __atomic_load_n(&sRefusals, __ATOMIC_SEQ_CST);

	if (tRefusals > 0) {
		tRefusals--;
		return true;
	}
	while (!wait && left > 0) {
		if (__atomic_compare_exchange_n(&sRefusals, &left, left - 1, false,
				__ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) {
			return true;
		}
	}
	return false;
}


void*
lx_haiku_malloc(unsigned long size, int wait)
{
	void* memory = refused(wait) ? NULL : malloc(size);
	if (gHostInterrupt)
		host_fail("memory asked in an interrupt");
	if (memory != NULL) {
		/* what nobody set must not look like zero */
		memset(memory, 0xcc, size);
		__atomic_add_fetch(&sAllocations, 1, __ATOMIC_SEQ_CST);
	}
	return memory;
}


void
lx_haiku_free(void* memory)
{
	if (memory != NULL)
		__atomic_sub_fetch(&sAllocations, 1, __ATOMIC_SEQ_CST);
	free(memory);
}


/* #pragma mark - pages */

/*	RAM is a file in memory: mapped once as a whole, and again in pieces for
	lx_haiku_vmap(). Its frame numbers start high, as a PC's can. A free
	frame is full of kFree, and must still be when it is given out again. */

#define PAGE		4096ul
#define FIRST_FRAME	RAM_FIRST_FRAME
#define FRAMES		RAM_FRAMES

static const unsigned char kFree = 0xdd;
static int sRam;
static char* sRamBase;
static unsigned char sUsed[FRAMES];
static unsigned long sFramesUsed;
static unsigned long sFramesAllowed = FRAMES;
static pthread_mutex_t sRamLock = PTHREAD_MUTEX_INITIALIZER;
static void (*sLowMemory)(int);

struct region {
	void* address;
	unsigned long size;
	int kind;
};

#define REGIONS		16384

static struct region sRegions[REGIONS];


static void
ram_init(void)
{
	sRam = memfd_create("ram", 0);
	if (sRam < 0 || ftruncate(sRam, FRAMES * PAGE) != 0)
		check(errno, "memfd");
	sRamBase = mmap(NULL, FRAMES * PAGE, PROT_READ | PROT_WRITE, MAP_SHARED,
		sRam, 0);
	if (sRamBase == MAP_FAILED)
		check(errno, "mmap");
	memset(sRamBase, kFree, FRAMES * PAGE);
}


unsigned long
host_frames_used(void)
{
	return __atomic_load_n(&sFramesUsed, __ATOMIC_SEQ_CST);
}


/* a card may use only what the driver has */
int
host_frame_is_used(unsigned long frame)
{
	return frame >= FIRST_FRAME && frame < FIRST_FRAME + FRAMES
		&& __atomic_load_n(&sUsed[frame - FIRST_FRAME], __ATOMIC_SEQ_CST);
}


/* no more than this many frames can be in use */
void
host_allow_frames(unsigned long count)
{
	__atomic_store_n(&sFramesAllowed, count, __ATOMIC_SEQ_CST);
}


void
host_low_memory(int level)
{
	if (sLowMemory != NULL)
		sLowMemory(level);
}


int
lx_haiku_low_memory_hook(void (*hook)(int))
{
	sLowMemory = hook;
	return 0;
}


unsigned long long
lx_haiku_ram_frames(void)
{
	return FIRST_FRAME + FRAMES;
}


unsigned long long
lx_haiku_total_pages(void)
{
	return FRAMES;
}


void*
lx_haiku_physical_map(void)
{
	return sRamBase - FIRST_FRAME * PAGE;
}


void
host_frames_come(void)
{
	__atomic_store_n(&sFramesCome, true, __ATOMIC_SEQ_CST);
}


int
lx_haiku_pages_wait(unsigned long count)
{
	bool free;

	if (__atomic_exchange_n(&sFramesCome, false, __ATOMIC_SEQ_CST))
		host_allow_frames(~0ul);
	pthread_mutex_lock(&sRamLock);
	free = sFramesUsed + count
		<= __atomic_load_n(&sFramesAllowed, __ATOMIC_SEQ_CST);
	pthread_mutex_unlock(&sRamLock);
	return free;
}


void*
lx_haiku_pages_alloc(unsigned long count, unsigned long long max_address,
	int clear, unsigned long long* physical)
{
	unsigned long first, i;

	/* all of it is above 4 GiB */
	if (max_address != 0)
		return NULL;
	pthread_mutex_lock(&sRamLock);
	if (sFramesUsed + count > __atomic_load_n(&sFramesAllowed, __ATOMIC_SEQ_CST))
		goto none;
	for (first = 0; first + count <= FRAMES; first += i + 1) {
		for (i = 0; i < count && !sUsed[first + i]; i++)
			;
		if (i == count)
			goto found;
	}
none:
	pthread_mutex_unlock(&sRamLock);
	return NULL;

found:
	memset(sUsed + first, 1, count);
	__atomic_add_fetch(&sFramesUsed, count, __ATOMIC_SEQ_CST);
	pthread_mutex_unlock(&sRamLock);
	for (i = 0; i < count * PAGE; i++) {
		if ((unsigned char)sRamBase[first * PAGE + i] != kFree) {
			host_fail("a free page was written to");
			break;
		}
	}
	memset(sRamBase + first * PAGE, clear ? 0 : 0xcc, count * PAGE);
	*physical = (FIRST_FRAME + first) * PAGE;
	return sUsed + first;
}


void
lx_haiku_frames_free(unsigned long frame, unsigned long count)
{
	unsigned long i;

	frame -= FIRST_FRAME;
	memset(sRamBase + frame * PAGE, kFree, count * PAGE);
	pthread_mutex_lock(&sRamLock);
	for (i = 0; i < count; i++) {
		if (!sUsed[frame + i])
			host_fail("a page is freed twice");
		if (host_frame_has_type(FIRST_FRAME + frame + i))
			host_fail("a page is freed with a type of its own");
		sUsed[frame + i] = 0;
	}
	__atomic_sub_fetch(&sFramesUsed, count, __ATOMIC_SEQ_CST);
	pthread_mutex_unlock(&sRamLock);
}


/* #pragma mark - address space */


static void*
region_add(void* address, unsigned long size, int kind)
{
	int i;

	if (address == MAP_FAILED)
		return NULL;
	pthread_mutex_lock(&sRamLock);
	for (i = 0; i < REGIONS && sRegions[i].address != NULL; i++)
		;
	if (i == REGIONS) {
		fprintf(stderr, "host.c: more than %d regions at a time\n", REGIONS);
		abort();
	}
	sRegions[i] = (struct region){ address, size, kind };
	pthread_mutex_unlock(&sRamLock);
	return address;
}


static int
region_find(const void* address, int kind, int remove)
{
	int found = 0;
	int i;

	pthread_mutex_lock(&sRamLock);
	for (i = 0; i < REGIONS && !found; i++) {
		if (sRegions[i].address != address || address == NULL
				|| sRegions[i].kind != kind) {
			continue;
		}
		found = 1;
		if (remove) {
			munmap(sRegions[i].address, sRegions[i].size);
			sRegions[i].address = NULL;
		}
	}
	pthread_mutex_unlock(&sRamLock);
	return found;
}


int
host_regions(void)
{
	int count = 0;
	int i;

	for (i = 0; i < REGIONS; i++)
		count += sRegions[i].address != NULL;
	return count;
}


void*
lx_haiku_reserve(unsigned long size)
{
	return region_add(mmap(NULL, size, PROT_NONE,
		MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0), size, 'r');
}


static int sBackingRefusals;


int
host_refuse_backing(int count)
{
	return __atomic_exchange_n(&sBackingRefusals, count, __ATOMIC_SEQ_CST);
}


int
lx_haiku_reserve_back(void* base, unsigned long offset, unsigned long size)
{
	/* one thread at a time tests this */
	if (__atomic_load_n(&sBackingRefusals, __ATOMIC_SEQ_CST) > 0) {
		__atomic_sub_fetch(&sBackingRefusals, 1, __ATOMIC_SEQ_CST);
		return -ENOMEM;
	}
	return mprotect((char*)base + offset, size, PROT_READ | PROT_WRITE) == 0
		? 0 : -ENOMEM;
}


void
lx_haiku_reserve_free(void* base)
{
	if (!region_find(base, 'r', 1))
		host_fail("reserve_free of something else");
}


void*
lx_haiku_area_alloc(unsigned long size, int wait)
{
	size = (size + PAGE - 1) & ~(PAGE - 1);
	if (refused(wait))
		return NULL;
	return region_add(mmap(NULL, size, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS, -1, 0), size, 'a');
}


int
lx_haiku_area_free(void* address)
{
	return region_find(address, 'a', 1) ? 0 : -EINVAL;
}


int
lx_haiku_is_area_alloc(const void* address)
{
	const char* at = address;
	int found = 0;
	int i;

	pthread_mutex_lock(&sRamLock);
	for (i = 0; i < REGIONS && !found; i++) {
		const char* start = sRegions[i].address;

		found = start != NULL && at >= start && at < start + sRegions[i].size
			&& (sRegions[i].kind == 'a' || sRegions[i].kind == 'v');
	}
	pthread_mutex_unlock(&sRamLock);
	return found;
}


void*
lx_haiku_vmap(const unsigned long long* physical, unsigned long count, int type)
{
	char* base = mmap(NULL, count * PAGE, PROT_NONE,
		MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	unsigned long i;

	for (i = 0; i < count; i++) {
		if (mmap(base + i * PAGE, PAGE, PROT_READ | PROT_WRITE,
				MAP_SHARED | MAP_FIXED, sRam, physical[i] - FIRST_FRAME * PAGE)
				== MAP_FAILED) {
			check(errno, "vmap");
		}
	}
	return region_add(base, count * PAGE, 'v');
}


void
lx_haiku_vunmap(void* address)
{
	if (!region_find(address, 'v', 1))
		host_fail("vunmap of something else");
}


/* #pragma mark - the test */


static int sFailed;


void
host_fail(const char* what)
{
	fprintf(stderr, "FAIL %s\n", what);
	__atomic_add_fetch(&sFailed, 1, __ATOMIC_SEQ_CST);
}


void
host_note_memory(int round, const char* part)
{
	static long sBlocks[2];
	static unsigned long sFrames[2];

	/* the layer keeps nothing more after the second round than after the first */
	if (strcmp(part, "all at once") != 0 || round > 2)
		return;
	sBlocks[round - 1] = host_allocations();
	sFrames[round - 1] = host_frames_used();
	if (round == 2 && (sBlocks[1] > sBlocks[0] || sFrames[1] > sFrames[0])) {
		fprintf(stderr, "%ld blocks and %lu pages, and then %ld and %lu\n",
			sBlocks[0], sFrames[0], sBlocks[1], sFrames[1]);
		host_fail("a round leaves memory behind");
	}
}


void
host_empty_heap(void)
{
}


/* what comes last of all: nothing is cleaned up after it, as in a computer that goes
 * off */
void (*gHostPowerOff)(void);


/* so many blocks of somebody else's code may stay */
void
host_leaves(int blocks)
{
	sLeaves = blocks;
}


/* the computer goes off: what is not given back does not matter */
void
host_goes_off(void)
{
	stack_show();
	printf("linux layer: %s\n", sFailed == 0 ? "passed" : "FAILED");
	fflush(stdout);
	_exit(sFailed != 0);
}


int
main(int argc, char** argv)
{
	/* 0 is "nobody" in a lock, so the first thread is the last number */
	tThread = MAX_THREADS - 1;
	strcpy(sThreads[tThread].name, "main");
	tTeam = HOST_FIRST_PROGRAM;
	ram_init();
	stack_fill(&sThreads[tThread]);
	layer_test(argc > 1 ? atoi(argv[1]) : 5, 2, argc > 2 ? atoi(argv[2]) : 0);
	if (sExitHook != NULL && sThreads[MAX_THREADS - 1].task != NULL)
		sExitHook(sThreads[MAX_THREADS - 1].task);
	sThreads[MAX_THREADS - 1].task = NULL;
	if (host_allocations() > sLeaves) {
		fprintf(stderr, "%ld blocks not freed\n", host_allocations());
		host_fail("memory left");
	}
	if (host_frames_used() != 0 || host_regions() != 0)
		host_fail("pages or mappings left");
	if (gHostPowerOff != NULL)
		gHostPowerOff();
	printf("linux layer: %s\n", sFailed == 0 ? "passed" : "FAILED");
	fflush(NULL);
	/* threads of a driver that only rests still run */
	if (gHostPowerOff != NULL)
		_exit(sFailed != 0);
	return sFailed != 0;
}
