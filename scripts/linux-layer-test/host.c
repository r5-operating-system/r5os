/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stands in for Haiku's kernel under the Linux layer, on a PC: the part of
 * lx/haiku.h that the tested files call, on pthreads. Strict where Haiku is:
 * a wrong unlock or a second lock by the same thread stops the test.
 */

#define _GNU_SOURCE
#include <errno.h>
#include <execinfo.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include <lx/haiku.h>

#include "test.h"

#define MAX_THREADS	4096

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
};

static struct thread sThreads[MAX_THREADS];
static int sThreadCount = 1;
static __thread int tThread;
static pthread_mutex_t sThreadLock = PTHREAD_MUTEX_INITIALIZER;
static void (*sExitHook)(void*);
static long sAllocations;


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


void
lx_haiku_dump_stack(void)
{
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
	long long end = lx_haiku_system_time() + us;
	while (lx_haiku_system_time() < end)
		;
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
_Static_assert(sizeof(pthread_rwlock_t) <= LX_HAIKU_RWLOCK_SIZE, "rw_lock");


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


void
lx_haiku_rwlock_init(void* lock, const char* name)
{
	pthread_rwlock_init(lock, NULL);
}


void
lx_haiku_rwlock_read_lock(void* lock)
{
	check(pthread_rwlock_rdlock(lock), "read_lock");
}


int
lx_haiku_rwlock_read_trylock(void* lock)
{
	return pthread_rwlock_tryrdlock(lock) == 0;
}


void
lx_haiku_rwlock_read_unlock(void* lock)
{
	check(pthread_rwlock_unlock(lock), "read_unlock");
}


void
lx_haiku_rwlock_write_lock(void* lock)
{
	check(pthread_rwlock_wrlock(lock), "write_lock");
}


int
lx_haiku_rwlock_write_trylock(void* lock)
{
	return pthread_rwlock_trywrlock(lock) == 0;
}


void
lx_haiku_rwlock_write_unlock(void* lock)
{
	check(pthread_rwlock_unlock(lock), "write_unlock");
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
	return event;
}


void
lx_haiku_event_delete(void* event)
{
	free(event);
}


void
lx_haiku_event_signal(void* _event)
{
	struct event* event = _event;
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
	__atomic_store_n(&self->waits, NULL, __ATOMIC_SEQ_CST);
	pthread_mutex_unlock(&event->lock);
	return result;
}


int
lx_haiku_event_wait(void* event, long long timeout)
{
	return lx_haiku_event_wait_etc(event, timeout,
		LX_HAIKU_WAIT_UNINTERRUPTIBLE);
}


void
host_signal(int thread)
{
	struct event* event;
	__atomic_store_n(&sThreads[thread].signal, true, __ATOMIC_SEQ_CST);
	event = __atomic_load_n(&sThreads[thread].waits, __ATOMIC_SEQ_CST);
	if (event == NULL)
		return;
	pthread_mutex_lock(&event->lock);
	pthread_cond_broadcast(&event->changed);
	pthread_mutex_unlock(&event->lock);
}


int
lx_haiku_signal_pending(int fatal)
{
	return !fatal && __atomic_load_n(&sThreads[tThread].signal, __ATOMIC_SEQ_CST);
}


/* #pragma mark - threads */


static void*
thread_main(void* _thread)
{
	struct thread* thread = _thread;
	tThread = thread - sThreads;
	sem_wait(&thread->start);
	thread->entry(thread->argument);
	if (thread->task != NULL && !thread->owned && sExitHook != NULL)
		sExitHook(thread->task);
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
}


lx_thread_id
lx_haiku_current_thread(void)
{
	/* 0 is "nobody" in a lock, so the first thread is the last number */
	return tThread != 0 ? tThread : MAX_THREADS - 1;
}


lx_thread_id
lx_haiku_current_team(void)
{
	return LX_HAIKU_KERNEL_TEAM;
}


void
lx_haiku_team_name(lx_thread_id team, char* buffer, unsigned long size)
{
	snprintf(buffer, size, "kernel");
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


void
lx_haiku_set_task_exit_hook(void (*hook)(void*))
{
	sExitHook = hook;
}


/* #pragma mark - memory */


void*
lx_haiku_malloc(unsigned long size)
{
	void* memory = malloc(size);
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


/* #pragma mark - the test */


static int sFailed;


void
host_fail(const char* what)
{
	fprintf(stderr, "FAIL %s\n", what);
	__atomic_add_fetch(&sFailed, 1, __ATOMIC_SEQ_CST);
}


int
main(int argc, char** argv)
{
	strcpy(sThreads[MAX_THREADS - 1].name, "main");
	layer_test(argc > 1 ? atoi(argv[1]) : 5);
	if (sExitHook != NULL && sThreads[MAX_THREADS - 1].task != NULL)
		sExitHook(sThreads[MAX_THREADS - 1].task);
	if (host_allocations() != 0) {
		fprintf(stderr, "%ld blocks not freed\n", host_allocations());
		host_fail("memory left");
	}
	printf("linux layer: %s\n", sFailed == 0 ? "passed" : "FAILED");
	return sFailed != 0;
}
