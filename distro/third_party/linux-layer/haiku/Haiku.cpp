/*
 * Copyright 2026, air/OS. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*	The Haiku kernel services of lx/haiku.h. Nothing here knows Linux
	structures; errors are returned as Linux error numbers. */

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	R5 left out what its layer does not call, and changed what stands in the
	snippets; distro/graphics/linux-layer/README.md says why. Physical pages,
	mappings of pages and addresses for a card are in R5's own files, in
	distro/graphics/linux-layer/haiku. */

#include <new>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <KernelExport.h>
#include <OS.h>

#include <condition_variable.h>
#include <debug.h>
#include <heap.h>
#include <kernel.h>
#include <lock.h>
#include <low_resource_manager.h>
#include <Notifications.h>
#include <smp.h>
#include <team.h>
#include <thread.h>
#include <util/atomic.h>
#include <util/AutoLock.h>
#include <vm/vm.h>
#include <arch/debug.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>
// SPDX-SnippetEnd


static_assert(sizeof(mutex) <= LX_HAIKU_MUTEX_SIZE, "mutex storage");
static_assert(sizeof(rw_lock) <= LX_HAIKU_RWLOCK_SIZE, "rw_lock storage");

// Linux error numbers used here
static const int kLinuxENOMEM = 12;
static const int kLinuxEFAULT = 14;
static const int kLinuxENOENT = 2;
static const int kLinuxEIO = 5;
static const int kLinuxETIMEDOUT = 110;
static const int kLinuxEINTR = 4;


// #pragma mark - output, time


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
extern "C" void
lx_haiku_log(const char* text)
{
	dprintf("%s", text);
}


extern "C" void
lx_haiku_panic(const char* text)
{
	panic("%s", text);
	// somebody left the kernel debugger; this thread cannot go on
	for (;;)
		snooze(1000000);
}


/*	Return addresses; the kernel debugger's "ls" gives the names. */
extern "C" void
lx_haiku_dump_stack(void)
{
	addr_t addresses[24];
	int32 count = arch_get_stack_trace(addresses, B_COUNT_OF(addresses), 0, 1,
		STACK_TRACE_KERNEL);
	for (int32 i = 0; i < count; i++)
		dprintf("  %#" B_PRIxADDR "\n", addresses[i]);
}


extern "C" void
lx_haiku_log_stack(const char* what)
{
	dprintf("stack of thread %" B_PRId32 " (%s): %s\n",
		thread_get_current_thread_id(), thread_get_current_thread()->name,
		what);
	lx_haiku_dump_stack();
}
// SPDX-SnippetEnd


extern "C" long long
lx_haiku_system_time(void)
{
	return system_time();
}


extern "C" long long
lx_haiku_real_time(void)
{
	return real_time_clock_usecs();
}


extern "C" void
lx_haiku_snooze(long long us)
{
	snooze(us);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	Not spin(): that counts whole microseconds from the one that has begun already,
	so spin(1) may end at once. 100000 turns of "read the card, udelay(1)" then last
	100 ms, where Linux needs that and the time of all the reads. */
extern "C" void
lx_haiku_spin(long long us)
{
	nanotime_t end = system_time_nsecs() + us * 1000;
	while (system_time_nsecs() < end)
		cpu_pause();
}
// SPDX-SnippetEnd


// #pragma mark - locks


extern "C" void
lx_haiku_mutex_init(void* storage, const char* name)
{
	mutex_init((mutex*)storage, name != NULL ? name : "linux mutex");
}


extern "C" void
lx_haiku_mutex_destroy(void* storage)
{
	mutex_destroy((mutex*)storage);
}


extern "C" void
lx_haiku_mutex_lock(void* storage)
{
	mutex_lock((mutex*)storage);
}


/*	0 when locked, -ETIMEDOUT when the timeout passed first. */
extern "C" int
lx_haiku_mutex_lock_timeout(void* storage, long long timeout)
{
	return mutex_lock_with_timeout((mutex*)storage, B_RELATIVE_TIMEOUT,
		timeout) == B_OK ? 0 : -kLinuxETIMEDOUT;
}


extern "C" int
lx_haiku_mutex_trylock(void* storage)
{
	return mutex_trylock((mutex*)storage) == B_OK;
}


extern "C" void
lx_haiku_mutex_unlock(void* storage)
{
	mutex_unlock((mutex*)storage);
}


extern "C" void
lx_haiku_rwlock_init(void* storage, const char* name)
{
	rw_lock_init((rw_lock*)storage, name != NULL ? name : "linux rwsem");
}


extern "C" void
lx_haiku_rwlock_read_lock(void* storage)
{
	rw_lock_read_lock((rw_lock*)storage);
}


extern "C" int
lx_haiku_rwlock_read_trylock(void* storage)
{
	return rw_lock_read_lock_with_timeout((rw_lock*)storage, B_RELATIVE_TIMEOUT,
		0) == B_OK;
}


extern "C" void
lx_haiku_rwlock_read_unlock(void* storage)
{
	rw_lock_read_unlock((rw_lock*)storage);
}


extern "C" void
lx_haiku_rwlock_write_lock(void* storage)
{
	rw_lock_write_lock((rw_lock*)storage);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	Haiku has no call for this. A lock that nobody holds or waits for has a
	count of 0, and readers count without the spinlock, so the count is taken
	in one step. Never waits. */
extern "C" int
lx_haiku_rwlock_write_trylock(void* storage)
{
	rw_lock* lock = (rw_lock*)storage;
	InterruptsSpinLocker locker(lock->lock);
	if (atomic_test_and_set(&lock->count, RW_LOCK_WRITER_COUNT_BASE, 0) != 0)
		return 0;
	lock->holder = thread_get_current_thread_id();
	lock->owner_count = RW_LOCK_WRITER_COUNT_BASE;
	return 1;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	The writer may also take the lock for reading, and keeps that when it is no
	longer the writer. */
extern "C" void
lx_haiku_rwlock_downgrade(void* storage)
{
	rw_lock_read_lock((rw_lock*)storage);
	rw_lock_write_unlock((rw_lock*)storage);
}
// SPDX-SnippetEnd


extern "C" void
lx_haiku_rwlock_write_unlock(void* storage)
{
	rw_lock_write_unlock((rw_lock*)storage);
}


// #pragma mark - events


struct LinuxEvent {
	spinlock			lock;
	bool				signalled;
	ConditionVariable	condition;

	LinuxEvent()
		:
		signalled(false)
	{
		B_INITIALIZE_SPINLOCK(&lock);
		condition.Init(this, "linux event");
	}
};


extern "C" void*
lx_haiku_event_create(void)
{
	return new(std::nothrow) LinuxEvent;
}


extern "C" void
lx_haiku_event_delete(void* event)
{
	delete (LinuxEvent*)event;
}


extern "C" void
lx_haiku_event_signal(void* _event)
{
	LinuxEvent* event = (LinuxEvent*)_event;
	InterruptsSpinLocker locker(event->lock);
	event->signalled = true;
	event->condition.NotifyAll();
}


extern "C" int
lx_haiku_event_wait(void* _event, long long timeout)
{
	return lx_haiku_event_wait_etc(_event, timeout, LX_HAIKU_WAIT_UNINTERRUPTIBLE);
}


/*	Like lx_haiku_event_wait(); a wait that signals may interrupt returns
	-EINTR when one does. */
extern "C" int
lx_haiku_event_wait_etc(void* _event, long long timeout, int interrupt)
{
	LinuxEvent* event = (LinuxEvent*)_event;
	uint32 flags = interrupt == LX_HAIKU_WAIT_INTERRUPTIBLE ? B_CAN_INTERRUPT
		: interrupt == LX_HAIKU_WAIT_KILLABLE ? B_KILL_CAN_INTERRUPT : 0;

	InterruptsSpinLocker locker(event->lock);
	if (event->signalled) {
		event->signalled = false;
		return 0;
	}
	if (timeout == 0)
		return -kLinuxETIMEDOUT;

	ConditionVariableEntry entry;
	event->condition.Add(&entry);
	locker.Unlock();

	status_t status;
	if (timeout < 0)
		status = entry.Wait(flags);
	else
		status = entry.Wait(flags | B_RELATIVE_TIMEOUT, timeout);

	locker.Lock();
	if (event->signalled) {
		event->signalled = false;
		return 0;
	}
	return status == B_INTERRUPTED ? -kLinuxEINTR : -kLinuxETIMEDOUT;
}


/*	Whether a signal is pending for the current thread that interrupts a
	wait (any one, or only a kill when fatalOnly). Kernel threads have none. */
extern "C" int
lx_haiku_signal_pending(int fatalOnly)
{
	Thread* thread = thread_get_current_thread();
	if (thread->team == team_get_kernel_team())
		return 0;
	return thread_is_interrupted(thread,
		fatalOnly ? B_KILL_CAN_INTERRUPT : B_CAN_INTERRUPT) ? 1 : 0;
}


// #pragma mark - threads


extern "C" lx_thread_id
lx_haiku_current_thread(void)
{
	return thread_get_current_thread_id();
}


extern "C" lx_thread_id
lx_haiku_current_team(void)
{
	return team_get_current_team_id();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
extern "C" int
lx_haiku_is_root(void)
{
	return geteuid() == 0 ? 1 : 0;
}
// SPDX-SnippetEnd


extern "C" void
lx_haiku_team_name(lx_thread_id team, char* buffer, unsigned long size)
{
	team_info info;
	if (get_team_info(team, &info) == B_OK) {
		// the first word of the command line, without its directory
		char* args = info.args;
		char* end = strchr(args, ' ');
		if (end != NULL)
			*end = '\0';
		const char* name = strrchr(args, '/');
		strlcpy(buffer, name != NULL ? name + 1 : args, size);
	} else
		strlcpy(buffer, "kernel", size);
}


extern "C" void
lx_haiku_thread_name(lx_thread_id thread, char* buffer, unsigned long size)
{
	thread_info info;
	if (get_thread_info(thread, &info) == B_OK)
		strlcpy(buffer, info.name, size);
	else
		strlcpy(buffer, "?", size);
}


extern "C" lx_thread_id
lx_haiku_spawn(int (*entry)(void*), const char* name, int priority,
	void* argument)
{
	return spawn_kernel_thread((thread_func)entry, name, priority, argument);
}


extern "C" void
lx_haiku_resume(lx_thread_id thread)
{
	resume_thread(thread);
}


extern "C" void
lx_haiku_wait_for_thread(lx_thread_id thread)
{
	status_t result;
	wait_for_thread(thread, &result);
}


extern "C" void
lx_haiku_set_priority(lx_thread_id thread, int priority)
{
	set_thread_priority(thread, priority);
}


extern "C" void
lx_haiku_yield(void)
{
	thread_yield();
}


// #pragma mark - tasks of threads


/*	thread_id -> Linux task: a hash table with chains, under a spinlock.
	Lookups happen on every "current", so the locked part is a short chain
	walk; nodes are allocated and freed outside the lock. (It was an open
	addressing table whose deleted slots never became free again: once 8192
	threads had come and gone, every lookup of a new thread walked the whole
	table with interrupts disabled, and a full table left new threads
	unregistered, getting a new task at every "current".) */

struct TaskNode {
	TaskNode*	next;
	thread_id	thread;
	void*		task;
	bool		owned;
		// someone else frees the task (a kthread's: kthread_stop()); the
		// thread's end leaves it alone
};

static const uint32 kTaskBuckets = 1024;
static TaskNode* sTaskBuckets[kTaskBuckets];
static spinlock sTaskLock = B_SPINLOCK_INITIALIZER;
static void (*sTaskExitHook)(void*) = NULL;


static inline uint32
task_hash(thread_id thread)
{
	return ((uint32)thread * 2654435761u) % kTaskBuckets;
}


extern "C" void*
lx_haiku_task_lookup(lx_thread_id thread)
{
	cpu_status state = disable_interrupts();
	acquire_spinlock(&sTaskLock);
	void* task = NULL;
	for (TaskNode* node = sTaskBuckets[task_hash(thread)]; node != NULL;
			node = node->next) {
		if (node->thread == thread) {
			task = node->task;
			break;
		}
	}
	release_spinlock(&sTaskLock);
	restore_interrupts(state);
	return task;
}


static int
task_register(lx_thread_id thread, void* task, bool owned)
{
	TaskNode* node = (TaskNode*)malloc(sizeof(TaskNode));
	if (node == NULL)
		return -kLinuxENOMEM;
	node->thread = thread;
	node->task = task;
	node->owned = owned;

	TaskNode* replaced = NULL;
	cpu_status state = disable_interrupts();
	acquire_spinlock(&sTaskLock);
	TaskNode** link = &sTaskBuckets[task_hash(thread)];
	for (; *link != NULL; link = &(*link)->next) {
		if ((*link)->thread == thread) {
			replaced = *link;
			*link = replaced->next;
			break;
		}
	}
	node->next = sTaskBuckets[task_hash(thread)];
	sTaskBuckets[task_hash(thread)] = node;
	release_spinlock(&sTaskLock);
	restore_interrupts(state);
	free(replaced);
	return 0;
}


extern "C" int
lx_haiku_task_register(lx_thread_id thread, void* task)
{
	return task_register(thread, task, false);
}


/*!	The task of a thread whose end is someone else's to deal with: when the
	thread ends, the task exit hook is not called for it, and the task stays
	registered until lx_haiku_task_unregister().

	A kthread's task is freed by kthread_stop(), which waits for the thread
	first - but wait_for_thread() returns at once, with an error, for a
	thread of another team that is already out of the thread table and
	still on its way out. Its end was then noticed after kthread_stop() had
	freed the task: the hook looked into freed memory to see whose task it
	was, took it for its own and freed it and its event a second time.
*/
extern "C" int
lx_haiku_task_register_owned(lx_thread_id thread, void* task)
{
	return task_register(thread, task, true);
}


/*!	The thread has ended: its task, taken out of the table - unless the
	task is someone else's to free.
*/
static void*
task_take_ended(thread_id thread)
{
	TaskNode* removed = NULL;
	cpu_status state = disable_interrupts();
	acquire_spinlock(&sTaskLock);
	for (TaskNode** link = &sTaskBuckets[task_hash(thread)]; *link != NULL;
			link = &(*link)->next) {
		if ((*link)->thread == thread) {
			if (!(*link)->owned) {
				removed = *link;
				*link = removed->next;
			}
			break;
		}
	}
	release_spinlock(&sTaskLock);
	restore_interrupts(state);
	if (removed == NULL)
		return NULL;
	void* task = removed->task;
	free(removed);
	return task;
}


extern "C" void
lx_haiku_task_unregister(lx_thread_id thread)
{
	TaskNode* removed = NULL;
	cpu_status state = disable_interrupts();
	acquire_spinlock(&sTaskLock);
	for (TaskNode** link = &sTaskBuckets[task_hash(thread)]; *link != NULL;
			link = &(*link)->next) {
		if ((*link)->thread == thread) {
			removed = *link;
			*link = removed->next;
			break;
		}
	}
	release_spinlock(&sTaskLock);
	restore_interrupts(state);
	free(removed);
}


class TaskExitListener : public NotificationListener {
public:
	virtual void EventOccurred(NotificationService& service,
		const KMessage* event)
	{
		int32 eventCode;
		thread_id thread;
		if (event->FindInt32("event", &eventCode) != B_OK
			|| eventCode != THREAD_REMOVED) {
			return;
		}
		// The thread itself, not the "thread" field: Haiku's
		// ThreadNotificationService::Notify(uint32, Thread*) passes the
		// thread and team IDs the wrong way round (R1/beta6 included), so
		// "thread" is the team's ID - the main thread's, whose task was then
		// freed while it ran, and no other thread's task ever was.
		Thread* threadStruct = NULL;
		if (event->FindPointer("threadStruct", (void**)&threadStruct) == B_OK
			&& threadStruct != NULL) {
			thread = threadStruct->id;
		} else if (event->FindInt32("thread", &thread) != B_OK)
			return;
		void* task = task_take_ended(thread);
		if (task != NULL && sTaskExitHook != NULL)
			sTaskExitHook(task);
	}
};


static TaskExitListener* sTaskExitListener = NULL;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
extern "C" int
lx_haiku_set_task_exit_hook(void (*hook)(void*))
{
	if (hook != NULL && sTaskExitListener == NULL) {
		sTaskExitHook = hook;
		TaskExitListener* listener = new(std::nothrow) TaskExitListener;
		if (listener == NULL || NotificationManager::Manager().AddListener(
				"threads", THREAD_REMOVED, *listener) != B_OK) {
			delete listener;
			sTaskExitHook = NULL;
			dprintf("gpu layer: nobody tells when a thread ends\n");
			return -kLinuxENOMEM;
		}
		sTaskExitListener = listener;
	} else if (hook == NULL && sTaskExitListener != NULL) {
		NotificationManager::Manager().RemoveListener("threads", NULL,
			*sTaskExitListener);
		delete sTaskExitListener;
		sTaskExitListener = NULL;
	}
	return 0;
}


/*	The threads that still live keep no task when the driver goes. Returns how
	many tasks belonged to a thread of the driver that nobody stopped. */
extern "C" int
lx_haiku_tasks_free(void)
{
	void (*hook)(void*) = sTaskExitHook;
	int owned = 0;

	lx_haiku_set_task_exit_hook(NULL);
	for (uint32 i = 0; i < kTaskBuckets; i++) {
		for (;;) {
			InterruptsSpinLocker locker(sTaskLock);
			TaskNode* node = sTaskBuckets[i];
			if (node == NULL)
				break;
			sTaskBuckets[i] = node->next;
			locker.Unlock();
			if (node->owned)
				owned++;
			else if (hook != NULL)
				hook(node->task);
			free(node);
		}
	}
	sTaskExitHook = NULL;
	return owned;
}
// SPDX-SnippetEnd


// #pragma mark - kernel heap and areas


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
extern "C" void*
lx_haiku_malloc(unsigned long size, int wait)
{
	return malloc_etc(size, wait != 0 ? 0 : HEAP_DONT_WAIT_FOR_MEMORY);
}
// SPDX-SnippetEnd


extern "C" void
lx_haiku_free(void* pointer)
{
	free(pointer);
}


static const char* kAreaName = "linux vmalloc";
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const char* kRegistersName = "linux ioremap";
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	Haiku clears the pages of an area. */
extern "C" void*
lx_haiku_area_alloc(unsigned long size, int wait)
{
	void* address = NULL;
	if (size == 0 || size > ~0ul - B_PAGE_SIZE)
		return NULL;
	virtual_address_restrictions virtualRestrictions = {};
	virtualRestrictions.address_specification = B_ANY_KERNEL_ADDRESS;
	physical_address_restrictions physicalRestrictions = {};
	area_id area = create_area_etc(B_SYSTEM_TEAM, kAreaName,
		ROUNDUP(size, B_PAGE_SIZE), B_FULL_LOCK,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA,
		wait != 0 ? 0 : CREATE_AREA_DONT_WAIT, 0, &virtualRestrictions,
		&physicalRestrictions, &address);
	return area < 0 ? NULL : address;
}


/*	The area that starts at the address, when it has that name. */
static area_id
own_area(const void* address, const char* name)
{
	area_id area = area_for((void*)address);
	area_info info;
	if (area < 0 || get_area_info(area, &info) != B_OK
		|| info.address != address || strcmp(info.name, name) != 0) {
		return -1;
	}
	return area;
}


extern "C" int
lx_haiku_is_area_alloc(const void* address)
{
	area_info info;
	return get_area_info(area_for((void*)address), &info) == B_OK
		&& (strcmp(info.name, kAreaName) == 0
			|| strncmp(info.name, LX_HAIKU_VMAP_NAME,
				strlen(LX_HAIKU_VMAP_NAME)) == 0);
}


extern "C" int
lx_haiku_area_free(void* address)
{
	area_id area = own_area(address, kAreaName);
	if (area < 0)
		return -kLinuxENOENT;
	delete_area(area);
	return 0;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
typedef void low_memory_hook(int level);

static low_memory_hook* sLowMemoryHook;


static void
low_memory_handler(void* /*data*/, uint32 /*resources*/, int32 level)
{
	low_memory_hook* hook = atomic_pointer_get(&sLowMemoryHook);
	if (hook != NULL && level != B_NO_LOW_RESOURCE)
		hook(level);
}


/*!	Haiku calls the handlers without a lock, and it does not wait for one that
	runs when it is taken away. Its thread can also be on its way to the handler
	or back, in the code of a driver that is about to be unloaded. All of that is
	over once that thread waits for its semaphore; the handler waits for none.
*/
static void
wait_for_low_memory_handler()
{
	thread_id manager = find_thread("low resource manager");
	thread_info info;
	while (get_thread_info(manager, &info) == B_OK
		&& (info.state != B_THREAD_WAITING || info.sem < 0)) {
		snooze(1000);
	}
}


extern "C" int
lx_haiku_low_memory_hook(void (*hook)(int level))
{
	if (hook != NULL) {
		atomic_pointer_set<low_memory_hook>(&sLowMemoryHook, hook);
		status_t status = register_low_resource_handler(low_memory_handler,
			NULL, B_KERNEL_RESOURCE_PAGES | B_KERNEL_RESOURCE_MEMORY, 0);
		if (status != B_OK) {
			sLowMemoryHook = NULL;
			return -kLinuxENOMEM;
		}
	} else if (sLowMemoryHook != NULL) {
		atomic_pointer_set<low_memory_hook>(&sLowMemoryHook, NULL);
		unregister_low_resource_handler(low_memory_handler, NULL);
		wait_for_low_memory_handler();
	}
	return 0;
}
// SPDX-SnippetEnd


// #pragma mark - registers of a card


static uint32
memory_type(int type)
{
	switch (type) {
		case LX_HAIKU_MAP_WC:
			return B_WRITE_COMBINING_MEMORY;
		case LX_HAIKU_MAP_WB:
			return B_WRITE_BACK_MEMORY;
		default:
			return B_UNCACHED_MEMORY;
	}
}


extern "C" void*
lx_haiku_map_physical(unsigned long long physical, unsigned long size,
	int type)
{
	phys_addr_t base = physical & ~(phys_addr_t)(B_PAGE_SIZE - 1);
	size_t offset = physical - base;
	void* address = NULL;
	area_id area = map_physical_memory(kRegistersName, base,
		ROUNDUP(size + offset, B_PAGE_SIZE),
		B_ANY_KERNEL_ADDRESS | memory_type(type),
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, &address);
	if (area < 0)
		return NULL;
	return (uint8*)address + offset;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
extern "C" void
lx_haiku_unmap_physical(void* address)
{
	// the address that lx_haiku_map_physical() gave, also inside a page
	void* base = (void*)ROUNDDOWN((addr_t)address, B_PAGE_SIZE);
	area_id area = own_area(base, kRegistersName);
	if (area >= 0)
		delete_area(area);
	else
		dprintf("gpu layer: %p is no mapping of registers\n", address);
}
// SPDX-SnippetEnd


// #pragma mark - team memory


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	Exactly one of the two is the program's. A copy between two addresses of
	the kernel is refused: air/OS did it, and then a wrong pointer of a program
	reads or writes the kernel. */
extern "C" int
lx_haiku_user_memcpy(void* to, const void* from, unsigned long size)
{
	if (size == 0)
		return 0;
	if (is_user_address_range(to, size) == is_user_address_range(from, size))
		return -kLinuxEFAULT;
	return user_memcpy(to, from, size) == B_OK ? 0 : -kLinuxEFAULT;
}


extern "C" int
lx_haiku_user_clear(void* address, unsigned long size)
{
	if (size == 0)
		return 0;
	if (!is_user_address_range(address, size))
		return -kLinuxEFAULT;
	return user_memset(address, 0, size) == B_OK ? 0 : -kLinuxEFAULT;
}
// SPDX-SnippetEnd


extern "C" int
lx_haiku_is_user_address(const void* address, unsigned long size)
{
	return is_user_address_range(address, size);
}


// #pragma mark - files


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	Firmware, opened by the kernel. The largest today is about 5 MiB. */
extern "C" int
lx_haiku_read_file(const char* path, void** _data, unsigned long* _size)
{
	static const off_t kLargest = 64 * 1024 * 1024;

	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return -kLinuxENOENT;

	int error = -kLinuxEIO;
	uint8* data = NULL;
	struct stat st;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)
		&& st.st_size <= kLargest) {
		data = (uint8*)malloc(st.st_size + 1);
		error = data != NULL ? 0 : -kLinuxENOMEM;
		for (off_t done = 0; error == 0 && done < st.st_size;) {
			ssize_t bytes = read(fd, data + done, st.st_size - done);
			if (bytes <= 0)
				error = -kLinuxEIO;
			else
				done += bytes;
		}
	}
	close(fd);
	if (error != 0) {
		free(data);
		return error;
	}
	*_data = data;
	*_size = st.st_size;
	return 0;
}
// SPDX-SnippetEnd
