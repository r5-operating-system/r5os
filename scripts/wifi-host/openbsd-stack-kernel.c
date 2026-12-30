/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 */

/*!	The kernel under the OpenBSD Wi-Fi stack for openbsd-stack-test.c:
	memory from the PC's own allocator, so AddressSanitizer sees it, timers
	that only run when the test says so, and locks that do nothing.
*/


#include <KernelExport.h>
#include <lock.h>
#include <module.h>

#include <sys/param.h>
#include <sys/systm.h>
#include <sys/bus.h>
#include <sys/callout.h>
#include <sys/malloc.h>
#include <sys/mbuf.h>
#include <sys/mutex.h>
#include <sys/socket.h>
#include <sys/taskqueue.h>

#include <net/if.h>

#undef malloc
#undef free
#undef printf

extern void* host_malloc(size_t size) __asm__("malloc");
extern void* host_calloc(size_t count, size_t size) __asm__("calloc");
extern void host_free(void* data) __asm__("free");
extern int host_printf(const char* format, ...) __asm__("printf");
extern int host_vprintf(const char* format, __builtin_va_list args)
	__asm__("vprintf");
extern void host_abort(void) __asm__("abort");

extern uint32_t random_number(void);
extern int gReceived;
extern int gLastValue;
extern bool gInOrder;

struct mtx Giant;
void* gBufferModule;
struct taskqueue* taskqueue_fast;

static struct callout* sTimers[4096];
// due and out of the list, and waiting for the lock
static struct callout* sTakenTimer;


void
m_freem(struct mbuf* m)
{
	while (m != NULL)
		m = m_free(m);
}


void
if_input(struct ifnet* ifp, struct mbuf* m)
{
	while (m != NULL) {
		struct mbuf* next = m->m_nextpkt;
		if (m->m_len > 14) {
			int value = mtod(m, uint8_t*)[14];
			if (value <= gLastValue)
				gInOrder = false;
			gLastValue = value;
		}
		gReceived++;
		m->m_nextpkt = NULL;
		m_freem(m);
		m = next;
	}
}


// The first half of what Haiku's callout thread does with a timer that is due.
// The code under test may run before the second half, as it has the lock.
void
take_timer(struct callout* timer)
{
	int i;
	for (i = 0; i < 4096; i++) {
		if (sTimers[i] != NULL && sTimers[i] == timer) {
			sTimers[i] = NULL;
			timer->c_due = 0;
			sTakenTimer = timer;
		}
	}
}


void
take_any_timer(void)
{
	int i, at = random_number() % 4096;
	for (i = 0; i < 4096; i++) {
		struct callout* timer = sTimers[(at + i) % 4096];
		if (timer != NULL) {
			take_timer(timer);
			return;
		}
	}
}


// The second half: it has the lock now. Returns whether the timer ran.
bool
run_taken_timer(void)
{
	struct callout* timer = sTakenTimer;
	bool run = timer != NULL && timer->c_due == 0;
	if (run) {
		timer->c_due = -1;
		timer->c_func(timer->c_arg);
	}
	sTakenTimer = NULL;
	return run;
}


void
run_timers(int chance)
{
	int i;
	run_taken_timer();
	for (i = 0; i < 4096; i++) {
		if (sTimers[i] != NULL && random_number() % chance == 0) {
			take_timer(sTimers[i]);
			run_taken_timer();
		}
	}
}


void
callout_init_mtx(struct callout* timer, struct mtx* mutex, int flags)
{
	timer->c_due = 0;
	timer->c_func = NULL;
	timer->c_arg = NULL;
	timer->c_mtx = mutex;
}


int
_callout_stop_safe(struct callout* timer, int safe)
{
	int i;
	for (i = 0; i < 4096; i++) {
		if (sTimers[i] == timer)
			sTimers[i] = NULL;
	}
	if (timer->c_due > 0 || (timer == sTakenTimer && timer->c_mtx != NULL))
		timer->c_due = -1;
	return 0;
}


int
callout_schedule(struct callout* timer, int ticks)
{
	int i;
	_callout_stop_safe(timer, 0);
	for (i = 0; i < 4096; i++) {
		if (sTimers[i] == NULL) {
			sTimers[i] = timer;
			timer->c_due = 1;
			return 0;
		}
	}
	host_abort();
	return 0;
}


int
callout_reset(struct callout* timer, int ticks, void (*function)(void*),
	void* argument)
{
	timer->c_func = function;
	timer->c_arg = argument;
	// as in Haiku's callout.cpp: a negative time prepares the timer only
	if (ticks < 0)
		return timer->c_due > 0 ? _callout_stop_safe(timer, 0) : 0;
	return callout_schedule(timer, ticks);
}


int
callout_pending(struct callout* timer)
{
	return timer->c_due > 0;
}


void*
_kernel_malloc(size_t size, int flags)
{
	return (flags & M_ZERO) != 0 ? host_calloc(1, size) : host_malloc(size);
}


void
_kernel_free(void* data)
{
	host_free(data);
}


struct object_cache {
	size_t	size;
};


struct object_cache*
create_object_cache(const char* name, size_t size, uint32 flags)
{
	struct object_cache* cache = host_malloc(sizeof(*cache));
	cache->size = size;
	return cache;
}


void
delete_object_cache(struct object_cache* cache)
{
}


void*
object_cache_alloc(struct object_cache* cache, uint32 flags)
{
	return host_malloc(cache->size);
}


void
object_cache_free(struct object_cache* cache, void* object, uint32 flags)
{
	host_free(object);
}


void
panic(const char* format, ...)
{
	__builtin_va_list args;
	__builtin_va_start(args, format);
	host_vprintf(format, args);
	__builtin_va_end(args);
	host_printf("\nFAIL: panic\n");
	host_abort();
}


int
freebsd_printf(const char* format, ...)
{
	return 0;
}


void
dprintf(const char* format, ...)
{
}


void
arc4random_buf(void* buffer, size_t length)
{
	uint8_t* bytes = buffer;
	while (length-- > 0)
		*bytes++ = random_number();
}


uint32_t
arc4random(void)
{
	return random_number();
}


bigtime_t
system_time(void)
{
	static bigtime_t time = 1000000;
	return time += 100;
}


void
getmicrouptime(struct timeval* time)
{
	bigtime_t now = system_time();
	time->tv_sec = now / 1000000;
	time->tv_usec = now % 1000000;
}


int
ratecheck(struct timeval* last, const struct timeval* interval)
{
	return 1;
}


char*
ether_sprintf(const u_char* address)
{
	return "address";
}


int
timingsafe_bcmp(const void* a, const void* b, size_t length)
{
	return memcmp(a, b, length);
}


int
taskqueue_enqueue(struct taskqueue* queue, struct task* task)
{
	return 0;
}


thread_id
find_thread(const char* name)
{
	return 1;
}


status_t
user_memcpy(void* to, const void* from, size_t size)
{
	memcpy(to, from, size);
	return B_OK;
}


int
abs(int value)
{
	return value < 0 ? -value : value;
}


void ieee80211_notify_scan_done(struct ifnet* ifp) {}
void ieee80211_rtm_80211info_task(void* data) {}
void if_start(struct ifnet* ifp) {}
void if_link_state_change(struct ifnet* ifp, int state) {}
void ether_ifattach(struct ifnet* ifp, const uint8_t* address) {}
void ether_ifdetach(struct ifnet* ifp) {}
int ether_ioctl(struct ifnet* ifp, int command, void* data) { return 0; }
int priv_check(void* thread, int privilege) { return 0; }
void _task_init(struct task* task, int priority, task_fn_t handler,
	void* context) {}
int taskqueue_cancel(struct taskqueue* queue, struct task* task,
	uint32_t* pending) { return 0; }
int m_tag_copy_chain(struct mbuf* to, const struct mbuf* from, int how)
{
	return 1;
}
void m_tag_delete_chain(struct mbuf* m, struct m_tag* tag) {}
status_t mutex_lock(mutex* lock) { return B_OK; }
void mutex_unlock(mutex* lock) {}
status_t get_module(const char* path, module_info** _module) { return B_OK; }
status_t put_module(const char* path) { return B_OK; }
status_t recursive_lock_lock(recursive_lock* lock) { return B_OK; }
void recursive_lock_unlock(recursive_lock* lock) {}
void mtx_lock_spin(struct mtx* mutex) {}
void mtx_unlock_spin(struct mtx* mutex) {}


int
ether_output(struct ifnet* ifp, struct mbuf* m, const struct sockaddr* to,
	struct route* route)
{
	m_freem(m);
	return 0;
}
