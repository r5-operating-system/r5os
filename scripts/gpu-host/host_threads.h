/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The kernel's threads, locks and time with those of the host. A wait can be
 * interrupted by the test, as by a signal.
 */

#ifndef R5_GPU_HOST_THREADS_H
#define R5_GPU_HOST_THREADS_H

#include <pthread.h>
#include <semaphore.h>
#include <time.h>
#include <unistd.h>


static inline bigtime_t
system_time()
{
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return now.tv_sec * 1000000ll + now.tv_nsec / 1000;
}


static inline void snooze(bigtime_t time) { usleep(time); }

static inline int32
atomic_add(int32* value, int32 add)
{
	return __atomic_fetch_add(value, add, __ATOMIC_SEQ_CST);
}


static inline int32
atomic_get(int32* value)
{
	return __atomic_load_n(value, __ATOMIC_SEQ_CST);
}


static inline void
atomic_set(int32* value, int32 to)
{
	__atomic_store_n(value, to, __ATOMIC_SEQ_CST);
}


static inline int32
atomic_get_and_set(int32* value, int32 to)
{
	return __atomic_exchange_n(value, to, __ATOMIC_SEQ_CST);
}


struct mutex {
	pthread_mutex_t	lock;
};

static inline void
mutex_init(mutex* lock, const char*)
{
	pthread_mutexattr_t attributes;
	pthread_mutexattr_init(&attributes);
	pthread_mutexattr_settype(&attributes, PTHREAD_MUTEX_ERRORCHECK);
	pthread_mutex_init(&lock->lock, &attributes);
}


static inline void
host_check(int result)
{
	if (result != 0) {
		fprintf(stderr, "fail: a lock is taken twice or was not held\n");
		abort();
	}
}


static inline void
mutex_destroy(mutex* lock)
{
	host_check(pthread_mutex_destroy(&lock->lock));
}


static inline void
mutex_lock(mutex* lock)
{
	host_check(pthread_mutex_lock(&lock->lock));
}


/* "flags" is always B_ABSOLUTE_TIMEOUT here. */
static inline status_t
mutex_lock_with_timeout(mutex* lock, uint32, bigtime_t end)
{
	int result;
	while ((result = pthread_mutex_trylock(&lock->lock)) == EBUSY) {
		if (system_time() >= end)
			return B_TIMED_OUT;
		usleep(100);
	}
	host_check(result);
	return B_OK;
}


static inline void
mutex_unlock(mutex* lock)
{
	host_check(pthread_mutex_unlock(&lock->lock));
}


/* One lock and one signal for all waits: simple, and enough for a test. */
static pthread_mutex_t gHostWaitLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t gHostWaitSignal = PTHREAD_COND_INITIALIZER;
static bool gHostKilled[256];


static inline bool
host_wait(bigtime_t deadline)
{
	if (deadline == B_INFINITE_TIMEOUT) {
		pthread_cond_wait(&gHostWaitSignal, &gHostWaitLock);
		return true;
	}
	bigtime_t left = deadline - system_time();
	if (left <= 0)
		return false;
	timespec until;
	clock_gettime(CLOCK_REALTIME, &until);
	bigtime_t nanos = until.tv_nsec + (left % 1000000) * 1000;
	until.tv_sec += left / 1000000 + nanos / 1000000000;
	until.tv_nsec = nanos % 1000000000;
	pthread_cond_timedwait(&gHostWaitSignal, &gHostWaitLock, &until);
	return true;
}


extern team_id host_current_team();


struct ConditionVariableEntry;

struct ConditionVariable {
	ConditionVariableEntry*	first;

	void Init(const void*, const char*) { first = NULL; }
	void Add(ConditionVariableEntry* entry);
	void NotifyOne() { _Notify(false); }
	void NotifyAll() { _Notify(true); }
	void _Notify(bool all);
};


struct ConditionVariableEntry {
	ConditionVariable*		variable;
	ConditionVariableEntry*	next;

	ConditionVariableEntry() : variable(NULL), next(NULL) {}
	~ConditionVariableEntry()
	{
		pthread_mutex_lock(&gHostWaitLock);
		_Remove();
		pthread_mutex_unlock(&gHostWaitLock);
	}

	void
	_Remove()
	{
		if (variable == NULL)
			return;
		ConditionVariableEntry** link = &variable->first;
		while (*link != this)
			link = &(*link)->next;
		*link = next;
		variable = NULL;
	}

	status_t
	Wait(uint32 flags, bigtime_t timeout)
	{
		bigtime_t deadline = timeout == B_INFINITE_TIMEOUT
			? timeout : system_time() + timeout;
		status_t status = B_OK;
		pthread_mutex_lock(&gHostWaitLock);
		while (variable != NULL && status == B_OK) {
			if ((flags & (B_CAN_INTERRUPT | B_KILL_CAN_INTERRUPT)) != 0
				&& gHostKilled[host_current_team()])
				status = B_INTERRUPTED;
			else if (!host_wait(deadline))
				status = B_TIMED_OUT;
		}
		_Remove();
		pthread_mutex_unlock(&gHostWaitLock);
		return status;
	}
};


inline void
ConditionVariable::Add(ConditionVariableEntry* entry)
{
	pthread_mutex_lock(&gHostWaitLock);
	entry->variable = this;
	entry->next = first;
	first = entry;
	pthread_mutex_unlock(&gHostWaitLock);
}


inline void
ConditionVariable::_Notify(bool all)
{
	pthread_mutex_lock(&gHostWaitLock);
	while (first != NULL) {
		first->_Remove();
		if (!all)
			break;
	}
	pthread_cond_broadcast(&gHostWaitSignal);
	pthread_mutex_unlock(&gHostWaitLock);
}


/* The program gets a signal that ends it. */
static inline void
host_interrupt(team_id team, bool on)
{
	pthread_mutex_lock(&gHostWaitLock);
	gHostKilled[team] = on;
	pthread_cond_broadcast(&gHostWaitSignal);
	pthread_mutex_unlock(&gHostWaitLock);
}


struct host_sem {
	bool	live;
	int32	count;
};

static host_sem gHostSems[64];


static inline sem_id
create_sem(int32 count, const char*)
{
	sem_id id = B_ERROR;
	pthread_mutex_lock(&gHostWaitLock);
	for (int i = 1; i < 64 && id < 0; i++) {
		if (!gHostSems[i].live) {
			gHostSems[i].live = true;
			gHostSems[i].count = count;
			id = i;
		}
	}
	pthread_mutex_unlock(&gHostWaitLock);
	return id;
}


static inline status_t
delete_sem(sem_id id)
{
	pthread_mutex_lock(&gHostWaitLock);
	gHostSems[id].live = false;
	pthread_cond_broadcast(&gHostWaitSignal);
	pthread_mutex_unlock(&gHostWaitLock);
	return B_OK;
}


static inline status_t
acquire_sem_etc(sem_id id, int32, uint32, bigtime_t timeout)
{
	bigtime_t deadline = timeout == B_INFINITE_TIMEOUT
		? timeout : system_time() + timeout;
	status_t status = B_OK;
	pthread_mutex_lock(&gHostWaitLock);
	while (status == B_OK && gHostSems[id].live && gHostSems[id].count == 0) {
		if (!host_wait(deadline))
			status = B_TIMED_OUT;
	}
	if (!gHostSems[id].live)
		status = B_BAD_VALUE;
	else if (status == B_OK)
		gHostSems[id].count--;
	pthread_mutex_unlock(&gHostWaitLock);
	return status;
}


static inline status_t
release_sem_etc(sem_id id, int32 count, uint32)
{
	pthread_mutex_lock(&gHostWaitLock);
	gHostSems[id].count += count;
	pthread_cond_broadcast(&gHostWaitSignal);
	pthread_mutex_unlock(&gHostWaitLock);
	return B_OK;
}


/* These are threads of the layer (scripts/linux-layer-test/host.c), so that they
 * may call the core. */
extern "C" int32 lx_haiku_spawn(int (*entry)(void*), const char* name,
	int priority, void* data);
extern "C" void lx_haiku_resume(int32 thread);
extern "C" void lx_haiku_wait_for_thread(int32 thread);


static inline thread_id
spawn_kernel_thread(status_t (*entry)(void*), const char* name, int32 priority,
	void* data)
{
	return lx_haiku_spawn(entry, name, priority, data);
}


static inline status_t
resume_thread(thread_id id)
{
	lx_haiku_resume(id);
	return B_OK;
}


static inline status_t
wait_for_thread(thread_id id, status_t*)
{
	lx_haiku_wait_for_thread(id);
	return B_OK;
}

#endif
