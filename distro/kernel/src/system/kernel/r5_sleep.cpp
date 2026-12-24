/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Sleep and wake (docs/POWER.md, section 6): the order, and the way back
	when a step fails. The processor's part is arch/x86/r5_suspend.cpp, the
	device tree's part is in device_manager.cpp.

	A sleep runs in the kernel thread "r5 sleep". The thread that asked waits
	for it and is the only user thread that is not stopped. No step holds a
	lock of the kernel while it waits, interrupts are on until the processors
	are parked, and each wait has a limit:

	step			waits for						limit	when it is over
	"disks"			sync()							60 s	stay awake
	"programs"		every user thread to stop		20 s	let all go, stay
															awake
	"mark"			sync(), the mark on the disk	60 s	remove it, stay
															awake
	"devices"		each driver's hook				20 s	wake those that
															sleep, stay awake
	"processor"		see r5_suspend.cpp				1 s		run on

	A call that ran out of its time goes on in its own thread. When it is a
	driver that did fall asleep after all, that thread wakes it again; until
	it is done, no new sleep starts.
*/


#include <r5_sleep.h>
#include <r5_sleep_order.h>

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <new>

#include <KernelExport.h>
#include <driver_settings.h>

#include <condition_variable.h>
#include <cpu.h>
#include <kdevice_manager.h>
#include <kernel.h>
#include <ksignal.h>
#include <ksyscalls.h>
#include <lock.h>
#include <smp.h>
#include <syscalls.h>
#include <team.h>
#include <thread.h>
#include <util/AutoLock.h>
#include <util/DoublyLinkedList.h>

#include <r5_sleep_request.h>


#define INFO(x...) dprintf("sleep: " x)


// Written just before the devices stop and removed after the wake. When it is
// still there at the next start, the computer did not come back.
static const char* const kMarkPath = "/boot/system/var/log/r5-sleep-mark";
static const char* const kSettingsName = "sleep";
	// the driver settings file; "s3 true" turns sleep on

static const bigtime_t kSyncLimit = 60000000;
static const bigtime_t kFreezeLimit = 20000000;
static const bigtime_t kFreezeInterval = 10000;


struct sleep_hook : DoublyLinkedListLinkImpl<sleep_hook> {
	char				name[B_OS_NAME_LENGTH];
	r5_sleep_pci_device	device;
	bool				has_device;
	bool				asleep;
	r5_sleep_hook		hook;
	void*				cookie;
};

struct sleep_check : DoublyLinkedListLinkImpl<sleep_check> {
	r5_sleep_check		check;
	void*				cookie;
};

typedef DoublyLinkedList<sleep_hook> HookList;
typedef DoublyLinkedList<sleep_check> CheckList;

struct sleep_request {
	uint32				wake_after;
	thread_id			caller;
	char				reason[R5_SLEEP_REASON_LENGTH];

	r5_sleep_driver*	drivers;
	int32				driver_count;
	bool				slept;
	bigtime_t			start;
};

// What a watched call does. It frees itself when the last of the two threads
// lets go of it.
struct watched_call {
	status_t			(*function)(watched_call* call);
	const char*			name;
	void*				first;
	void*				second;
	bool				resume;
	bool				keep_awake;
		// a sleep hook: wake the device again when nobody waits any more
	status_t			status;
	int32				state;
	int32				references;
	sem_id				done;
};

enum { CALL_RUNS = 0, CALL_DONE = 1, CALL_ABANDONED = 2 };


static HookList sHooks;
static CheckList sChecks;
static mutex sHookLock = MUTEX_INITIALIZER("r5 sleep hooks");
	// Held while the lists are read or changed, never while a hook runs.
static rw_lock sSleepLock = RW_LOCK_INITIALIZER("r5 sleep");
	// Write-locked by a sleep, so no hook goes away under it.
static int32 sBusy;
static int32 sAbandonedCalls;
static bool sWakeFailed;

static ConditionVariable sThawCondition;
static int32 sFrozen;


//	#pragma mark - watched calls


static void
release_call(watched_call* call)
{
	if (atomic_add(&call->references, -1) == 1) {
		delete_sem(call->done);
		free(call);
	}
}


static status_t
watched_call_thread(void* data)
{
	watched_call* call = (watched_call*)data;
	call->status = call->function(call);

	if (atomic_test_and_set(&call->state, CALL_DONE, CALL_RUNS) == CALL_RUNS) {
		release_sem(call->done);
	} else {
		INFO("%s was late: %s\n", call->name, strerror(call->status));
		if (call->keep_awake && !call->resume && call->status == B_OK) {
			call->resume = true;
			status_t status = call->function(call);
			INFO("woke %s again: %s\n", call->name, strerror(status));
		}
		atomic_add(&sAbandonedCalls, -1);
	}
	release_call(call);
	return B_OK;
}


/*!	Calls \a function in a kernel thread of its own and waits for it, at most
	\a limit. \a name has to stay valid.
*/
static status_t
call_watched(status_t (*function)(watched_call*), const char* name,
	void* first, void* second, bool resume, bool keepAwake, bigtime_t limit)
{
	watched_call* call = (watched_call*)calloc(1, sizeof(watched_call));
	if (call == NULL)
		return B_NO_MEMORY;
	call->function = function;
	call->name = name;
	call->first = first;
	call->second = second;
	call->resume = resume;
	call->keep_awake = keepAwake;
	call->references = 2;
	call->done = create_sem(0, "r5 sleep step");
	if (call->done < 0) {
		status_t status = call->done;
		free(call);
		return status;
	}

	thread_id thread = spawn_kernel_thread(&watched_call_thread,
		"r5 sleep step", B_NORMAL_PRIORITY, call);
	if (thread < 0) {
		delete_sem(call->done);
		free(call);
		return thread;
	}
	resume_thread(thread);

	status_t status = acquire_sem_etc(call->done, 1, B_RELATIVE_TIMEOUT,
		limit);
	if (status != B_OK) {
		atomic_add(&sAbandonedCalls, 1);
		if (atomic_test_and_set(&call->state, CALL_ABANDONED, CALL_RUNS)
				== CALL_RUNS) {
			INFO("%s did not finish in %" B_PRId64 " s\n", name,
				limit / 1000000);
			release_call(call);
			return B_TIMED_OUT;
		}
		atomic_add(&sAbandonedCalls, -1);
			// it finished just now after all
	}

	status = call->status;
	release_call(call);
	return status;
}


static status_t
do_sync(watched_call* /*call*/)
{
	sync();
	return B_OK;
}


static status_t
do_hook(watched_call* call)
{
	return ((r5_sleep_hook)call->first)(call->second, call->resume);
}


static status_t
do_driver(watched_call* call)
{
	driver_module_info* module = (driver_module_info*)call->first;
	return call->resume ? module->resume(call->second)
		: module->suspend(call->second, 3);
			// ACPI S3
}


//	#pragma mark - the mark on the disk


static status_t
write_mark(const char* text)
{
	int fd = _kern_open(-1, kMarkPath, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return fd;
	ssize_t length = strlen(text);
	ssize_t written = _kern_write(fd, -1, text, length);
	status_t status = written < 0 ? written
		: written < length ? B_IO_ERROR : _kern_fsync(fd, false);
	_kern_close(fd);
	return status;
}


static status_t
remove_mark()
{
	return _kern_unlink(-1, kMarkPath);
}


static bool
sleep_is_on()
{
	void* settings = load_driver_settings(kSettingsName);
	if (settings == NULL)
		return false;
	bool on = get_driver_boolean_parameter(settings, "s3", false, true);
	unload_driver_settings(settings);
	return on;
}


//	#pragma mark - checks


static status_t
check_sleep(char* reason, size_t size)
{
	if (!sleep_is_on()) {
		strlcpy(reason, "sleep is off in the settings", size);
		return B_NOT_ALLOWED;
	}
	if (sWakeFailed) {
		strlcpy(reason, "the computer did not wake up the last time; an "
			"administrator has to turn sleep on again", size);
		return B_NOT_ALLOWED;
	}
	if (gKernelShutdown) {
		strlcpy(reason, "the computer is shutting down", size);
		return B_SHUTTING_DOWN;
	}
	int32 late = atomic_get(&sAbandonedCalls);
	if (late > 0) {
		snprintf(reason, size, "%" B_PRId32 " step(s) of an earlier sleep "
			"still run", late);
		return B_BUSY;
	}

#ifdef __x86_64__
	status_t status = arch_sleep_check(reason, size);
	if (status != B_OK)
		return status;
#else
	strlcpy(reason, "this processor cannot sleep yet", size);
	return B_NOT_SUPPORTED;
#endif

	// The checks may ask r5_sleep_has_hook(), so they run on a copy.
	const int32 kMaxChecks = 8;
	r5_sleep_check checks[kMaxChecks];
	void* cookies[kMaxChecks];
	int32 count = 0;
	{
		MutexLocker locker(sHookLock);
		CheckList::Iterator iterator = sChecks.GetIterator();
		while (sleep_check* check = iterator.Next()) {
			if (count == kMaxChecks) {
				strlcpy(reason, "too many sleep checks", size);
				return B_NO_MEMORY;
			}
			checks[count] = check->check;
			cookies[count++] = check->cookie;
		}
	}
	for (int32 i = 0; i < count; i++) {
		status_t status = checks[i](cookies[i], reason, size);
		if (status != B_OK)
			return status;
	}

	return r5_sleep_check_drivers(reason, size);
}


//	#pragma mark - user threads


static void
note_nothing(void* /*cookie*/, int /*cpu*/)
{
	// The interrupt alone does it: on its way back to a program the
	// processor looks at the thread's flags.
}


/*!	Whether \a thread stands still, or will before it reaches a program again.
*/
static bool
is_frozen(Thread* thread)
{
	InterruptsSpinLocker locker(thread->scheduler_lock);
	switch (thread->state) {
		case B_THREAD_SUSPENDED:
		case THREAD_STATE_FREE_ON_RESCHED:
			return true;
		case B_THREAD_WAITING:
			break;
		default:
			return false;
	}
	// A thread that waits for an event (input, a message, a signal, time)
	// may stay in the kernel. When the event comes, it stops on its way out.
	// A thread that waits for a disk or a lock has to finish first.
	return thread->wait.object == &sThawCondition
		|| (thread->wait.flags & (B_CAN_INTERRUPT | B_KILL_CAN_INTERRUPT)) != 0;
}


/*!	One pass over all user threads. Returns how many still run, and one of
	them in \a name.
*/
static int32
freeze_pass(thread_id except, char* name, size_t size)
{
	int32 running = 0;
	Team* kernelTeam = team_get_kernel_team();
	ThreadListIterator iterator;
	while (Thread* thread = iterator.Next()) {
		if (thread->team != kernelTeam && thread->id != except) {
			atomic_or(&thread->flags, THREAD_FLAGS_TRAP_FOR_SLEEP);
			if (!is_frozen(thread) && running++ == 0)
				snprintf(name, size, "%s (%" B_PRId32 ")", thread->name,
					thread->id);
		}
		thread->ReleaseReference();
	}
	return running;
}


static void
thaw_threads()
{
	atomic_set(&sFrozen, 0);
	sThawCondition.NotifyAll();

	ThreadListIterator iterator;
	while (Thread* thread = iterator.Next()) {
		atomic_and(&thread->flags, ~THREAD_FLAGS_TRAP_FOR_SLEEP);
		thread->ReleaseReference();
	}
}


/*!	A user thread on its way out of the kernel (handle_signals()). It holds no
	lock of the kernel, and interrupts are on.
*/
void
r5_sleep_trap_thread(void)
{
	Thread* thread = thread_get_current_thread();
	while (true) {
		ConditionVariableEntry entry;
		sThawCondition.Add(&entry);
		if (atomic_get(&sFrozen) == 0)
			break;
		entry.Wait();
	}
	atomic_and(&thread->flags, ~THREAD_FLAGS_TRAP_FOR_SLEEP);
}


//	#pragma mark - the steps


static status_t
sync_disks(void* _request)
{
	sleep_request* request = (sleep_request*)_request;
	status_t status = call_watched(&do_sync, "writing the disks", NULL, NULL,
		false, false, kSyncLimit);
	if (status != B_OK)
		strlcpy(request->reason, "the disks did not finish writing",
			sizeof(request->reason));
	return status;
}


static status_t
freeze_programs(void* _request)
{
	sleep_request* request = (sleep_request*)_request;

	atomic_set(&sFrozen, 1);
	bigtime_t end = system_time() + kFreezeLimit;
	char name[B_OS_NAME_LENGTH + 16] = "";
	int32 passes = 0;
	int32 running;
	while (true) {
		running = freeze_pass(request->caller, name, sizeof(name));
		passes++;
		// Twice in a row: a thread that was ready to run between two states
		// can start another one before it stops.
		if (running == 0) {
			snooze(kFreezeInterval);
			running = freeze_pass(request->caller, name, sizeof(name));
			if (running == 0)
				break;
		}
		if (system_time() > end) {
			thaw_threads();
			snprintf(request->reason, sizeof(request->reason),
				"the thread %s did not stop", name);
			INFO("%" B_PRId32 " user threads still run\n", running);
			return B_TIMED_OUT;
		}
		call_all_cpus(&note_nothing, NULL);
		snooze(kFreezeInterval);
	}
	INFO("programs stopped after %" B_PRId32 " passes\n", passes);
	return B_OK;
}


static void
thaw_programs(void* /*request*/)
{
	thaw_threads();
}


static status_t
mark_sleep(void* _request)
{
	sleep_request* request = (sleep_request*)_request;

	status_t status = write_mark("sleeping\n");
	if (status == B_OK) {
		// what the programs wrote until they stopped, and the mark itself
		status = call_watched(&do_sync, "writing the disks", NULL, NULL,
			false, false, kSyncLimit);
	}
	if (status != B_OK) {
		remove_mark();
		snprintf(request->reason, sizeof(request->reason),
			"the mark for the next start was not written: %s",
			strerror(status));
	}
	return status;
}


static void
unmark_sleep(void* /*request*/)
{
	status_t status = remove_mark();
	if (status != B_OK)
		INFO("could not remove the mark: %s\n", strerror(status));
}


static void
resume_drivers(sleep_request* request)
{
	// parents first
	for (int32 i = request->driver_count - 1; i >= 0; i--) {
		r5_sleep_driver& driver = request->drivers[i];
		if (!driver.asleep)
			continue;
		status_t status = call_watched(&do_driver, driver.name, driver.module,
			driver.data, true, false, R5_SLEEP_HOOK_LIMIT);
		driver.asleep = false;
		INFO("woke %s: %s\n", driver.name, strerror(status));
		if (status == B_TIMED_OUT)
			driver.stuck = true;
	}
	r5_sleep_release_drivers(request->drivers, request->driver_count);
	request->drivers = NULL;
	request->driver_count = 0;
}


static void
resume_hooks()
{
	// sSleepLock is write-locked: the list does not change
	HookList::Iterator iterator = sHooks.GetIterator();
	while (sleep_hook* hook = iterator.Next()) {
		if (!hook->asleep)
			continue;
		status_t status = call_watched(&do_hook, hook->name,
			(void*)hook->hook, hook->cookie, true, false, R5_SLEEP_HOOK_LIMIT);
		hook->asleep = false;
		INFO("woke %s: %s\n", hook->name, strerror(status));
	}
}


static status_t
suspend_devices(void* _request)
{
	sleep_request* request = (sleep_request*)_request;

	// The registered hooks first, newest first: old-style drivers stand on
	// top of what is in the tree.
	HookList::ReverseIterator iterator = sHooks.GetReverseIterator();
	while (sleep_hook* hook = iterator.Next()) {
		status_t status = call_watched(&do_hook, hook->name,
			(void*)hook->hook, hook->cookie, false, true, R5_SLEEP_HOOK_LIMIT);
		INFO("put %s to sleep: %s\n", hook->name, strerror(status));
		if (status != B_OK) {
			snprintf(request->reason, sizeof(request->reason),
				"%s did not go to sleep: %s", hook->name, strerror(status));
			resume_hooks();
			return status;
		}
		hook->asleep = true;
	}

	// The tree, children first. It is checked again: since the first check a
	// device can have been plugged in.
	uint32 generation = 0;
	status_t status = r5_sleep_collect_drivers(&request->drivers,
		&request->driver_count, &generation, request->reason,
		sizeof(request->reason));
	for (int32 i = 0; status == B_OK && i < request->driver_count; i++) {
		r5_sleep_driver& driver = request->drivers[i];
		status = call_watched(&do_driver, driver.name, driver.module,
			driver.data, false, true, R5_SLEEP_HOOK_LIMIT);
		INFO("put %s to sleep: %s\n", driver.name, strerror(status));
		if (status == B_OK)
			driver.asleep = true;
		else {
			driver.stuck = status == B_TIMED_OUT;
			snprintf(request->reason, sizeof(request->reason),
				"%s did not go to sleep: %s", driver.name, strerror(status));
		}
	}
	if (status == B_OK && generation != r5_sleep_driver_generation()) {
		strlcpy(request->reason, "a device was added meanwhile",
			sizeof(request->reason));
		status = B_BUSY;
	}

	if (status != B_OK) {
		resume_drivers(request);
		resume_hooks();
	}
	return status;
}


static void
resume_devices(void* _request)
{
	resume_drivers((sleep_request*)_request);
	resume_hooks();
}


static status_t
sleep_processor(void* _request)
{
	sleep_request* request = (sleep_request*)_request;
#ifdef __x86_64__
	status_t status = arch_sleep_enter(request->wake_after);
#else
	status_t status = B_NOT_SUPPORTED;
#endif
	if (status == B_OK) {
		request->slept = true;
		cpu_resume_power_profile();
	} else {
		snprintf(request->reason, sizeof(request->reason),
			"the processor did not go to sleep: %s", strerror(status));
	}
	return status;
}


static const r5_sleep_step kSteps[] = {
	{ "disks",		&sync_disks,		NULL },
	{ "programs",	&freeze_programs,	&thaw_programs },
	{ "mark",		&mark_sleep,		&unmark_sleep },
	{ "devices",	&suspend_devices,	&resume_devices },
	{ "processor",	&sleep_processor,	NULL }
};


static void
note_step(void* _request, const char* step, bool enter)
{
	sleep_request* request = (sleep_request*)_request;
	INFO("%s %s, +%" B_PRId64 " ms\n", enter ? "stop" : "start", step,
		(system_time() - request->start) / 1000);
}


static status_t
sleep_thread(void* _request)
{
	sleep_request* request = (sleep_request*)_request;
	int32 failed;
	request->start = system_time();
	status_t status = r5_sleep_run_steps(kSteps, B_COUNT_OF(kSteps), request,
		&note_step, &failed);
	if (status != B_OK) {
		INFO("stayed awake at \"%s\": %s (%s)\n", kSteps[failed].name,
			request->reason, strerror(status));
	} else {
		INFO("everything runs again, +%" B_PRId64 " ms\n",
			(system_time() - request->start) / 1000);
	}
	return status;
}


static status_t
enter_sleep(uint32 wakeAfter, char* reason, size_t size)
{
	if (atomic_test_and_set(&sBusy, 1, 0) != 0) {
		strlcpy(reason, "the computer is already going to sleep", size);
		return B_BUSY;
	}

	status_t status = check_sleep(reason, size);
	sleep_request* request = NULL;
	if (status == B_OK) {
		request = (sleep_request*)calloc(1, sizeof(sleep_request));
		if (request == NULL)
			status = B_NO_MEMORY;
	}
	if (status == B_OK) {
		request->wake_after = wakeAfter;
		request->caller = thread_get_current_thread_id();

		rw_lock_write_lock(&sSleepLock);
		thread_id thread = spawn_kernel_thread(&sleep_thread, "r5 sleep",
			B_URGENT_DISPLAY_PRIORITY, request);
		if (thread >= 0) {
			// No signal ends this wait: the request has to outlive the thread.
			status_t result = B_ERROR;
			status = wait_for_thread(thread, &result);
			if (status == B_OK)
				status = result;
		} else
			status = thread;
		rw_lock_write_unlock(&sSleepLock);

		strlcpy(reason, request->reason, size);
		free(request);
	} else
		INFO("staying awake: %s\n", reason);

	atomic_set(&sBusy, 0);
	return status;
}


//	#pragma mark - kernel private


status_t
r5_sleep_init(struct kernel_args* args)
{
	sThawCondition.Init(&sFrozen, "r5 sleep");

	int fd = _kern_open(-1, kMarkPath, O_RDONLY, 0);
	if (fd >= 0) {
		_kern_close(fd);
		sWakeFailed = true;
		INFO("the computer did not wake up the last time; sleep is off until "
			"an administrator turns it on again\n");
	}

#ifdef __x86_64__
	return arch_sleep_init(args);
#else
	return B_OK;
#endif
}


//	#pragma mark - for drivers


status_t
r5_register_sleep_hook(const char* name, const r5_sleep_pci_device* device,
	r5_sleep_hook hook, void* cookie)
{
	if (name == NULL || hook == NULL)
		return B_BAD_VALUE;

	sleep_hook* entry = new(std::nothrow) sleep_hook;
	if (entry == NULL)
		return B_NO_MEMORY;
	strlcpy(entry->name, name, sizeof(entry->name));
	entry->has_device = device != NULL;
	if (device != NULL)
		entry->device = *device;
	entry->asleep = false;
	entry->hook = hook;
	entry->cookie = cookie;

	WriteLocker sleepLocker(sSleepLock);
	MutexLocker locker(sHookLock);
	sHooks.Add(entry);
	return B_OK;
}


status_t
r5_unregister_sleep_hook(r5_sleep_hook hook, void* cookie)
{
	WriteLocker sleepLocker(sSleepLock);
	MutexLocker locker(sHookLock);
	HookList::Iterator iterator = sHooks.GetIterator();
	while (sleep_hook* entry = iterator.Next()) {
		if (entry->hook == hook && entry->cookie == cookie) {
			iterator.Remove();
			delete entry;
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
}


bool
r5_sleep_has_hook(uint8 bus, uint8 device, uint8 function)
{
	MutexLocker locker(sHookLock);
	HookList::Iterator iterator = sHooks.GetIterator();
	while (sleep_hook* entry = iterator.Next()) {
		if (entry->has_device && entry->device.bus == bus
			&& entry->device.device == device
			&& entry->device.function == function) {
			return true;
		}
	}
	return false;
}


status_t
r5_register_sleep_check(r5_sleep_check check, void* cookie)
{
	if (check == NULL)
		return B_BAD_VALUE;
	sleep_check* entry = new(std::nothrow) sleep_check;
	if (entry == NULL)
		return B_NO_MEMORY;
	entry->check = check;
	entry->cookie = cookie;

	WriteLocker sleepLocker(sSleepLock);
	MutexLocker locker(sHookLock);
	sChecks.Add(entry);
	return B_OK;
}


status_t
r5_unregister_sleep_check(r5_sleep_check check, void* cookie)
{
	WriteLocker sleepLocker(sSleepLock);
	MutexLocker locker(sHookLock);
	CheckList::Iterator iterator = sChecks.GetIterator();
	while (sleep_check* entry = iterator.Next()) {
		if (entry->check == check && entry->cookie == cookie) {
			iterator.Remove();
			delete entry;
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
}


//	#pragma mark - syscalls


status_t
_user_r5_sleep(uint32 operation, uint32 wakeAfter, char* userReason,
	size_t size)
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;
	if (userReason != NULL && !IS_USER_ADDRESS(userReason))
		return B_BAD_ADDRESS;

	char reason[R5_SLEEP_REASON_LENGTH] = "";
	status_t status;
	switch (operation) {
		case R5_SLEEP_CHECK:
		{
			ReadLocker locker(sSleepLock);
			status = check_sleep(reason, sizeof(reason));
			break;
		}
		case R5_SLEEP_ENTER:
			status = enter_sleep(wakeAfter, reason, sizeof(reason));
			break;
		case R5_SLEEP_ALLOW:
			status = B_OK;
			if (sWakeFailed) {
				status = remove_mark();
				if (status == B_OK) {
					sWakeFailed = false;
					INFO("an administrator turned sleep on again\n");
				}
			}
			break;
		default:
			return B_BAD_VALUE;
	}

	if (userReason != NULL && size > 0
		&& user_strlcpy(userReason, reason, size) < B_OK) {
		return B_BAD_ADDRESS;
	}
	return status;
}
