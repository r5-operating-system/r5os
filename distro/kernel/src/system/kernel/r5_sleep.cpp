/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Sleep and wake (docs/POWER.md, section 6): the order, and the way back
	when a step fails. The processor's part is arch/x86/r5_suspend.cpp for
	S3 and arch/x86/r5_s2idle.cpp for S0ix, the device tree's part is in
	device_manager.cpp.

	A sleep runs in the kernel thread "r5 sleep". The thread that asked waits
	for it and is the only user thread that is not stopped. No step holds a
	lock of the kernel while it waits, interrupts are on until the processors
	are parked. Each wait for a program, a disk, a driver or a processor has a
	limit; the firmware's own methods (_PTS, _WAK, _DSM) have none:

	step			waits for						limit	when it is over
	"disks"			sync()							60 s	stay awake
	"mark"			the mark on the disk			60 s	remove it, stay
															awake
	"programs"		every user thread to stop,		20 s	let all go, stay
					those of file systems last				awake
	"devices"		the device manager's lock		5 s		stay awake
					memory for the way back			10 s	stay awake
					each driver's hook				20 s	wake those that
															sleep, stay awake
	"processor"		S3: see r5_suspend.cpp			1 s,	run on
													twice
					S0ix: see r5_s2idle.cpp, the	none
					firmware's calls (_DSM)

	and on the way back:

	"devices"		each driver's hook				20 s	go on without it
	"mark"			removing it from the disk		5 s		go on, the thread
															removes it later

	The mark is written before the programs stop and removed after they run
	again: a program that stands still can have something that the file system
	or the disk needs, and a slow disk does not keep the desktop waiting.

	A call that ran out of its time goes on in its own thread
	(r5_sleep_worker.h). When it is a driver that did fall asleep after all,
	that thread wakes it again; until it is done, no new sleep starts. The
	threads for all calls exist before the first device stops.
*/


#include <r5_sleep.h>
#include <r5_sleep_idle.h>
#include <r5_sleep_mark.h>
#include <r5_sleep_order.h>
#include <r5_sleep_worker.h>

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <new>

#include <ACPI.h>
#include <KernelExport.h>
#include <driver_settings.h>
#include <fs_info.h>

#include <boot_device.h>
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
#include <util/atomic.h>
#include <util/AutoLock.h>
#include <util/DoublyLinkedList.h>
#include <util/ThreadAutoLock.h>
#include <vfs.h>
#include <vm/vm_page.h>
#include <vm/vm_priv.h>

#include <r5_power_profile.h>
#include <r5_sleep_request.h>


#define INFO(x...) dprintf("sleep: " x)


// Written just before the programs stop and removed when they run again. When
// it is still there at the next start, the computer did not come back.
static const char* const kMarkPath = "/boot/system/var/log/r5-sleep-mark";
static const char* const kBusyReason
	= "the computer is already going to sleep";
static const char* const kSettingsName = "sleep";
	// The driver settings file. "s3 true" turns S3 on, "s0ix true" turns S0ix
	// on where the firmware offers it. "s0ix test" uses it everywhere.
	// "s0ix_devices false" leaves the devices in D0 during S0ix, "true" also
	// powers them down with "s0ix test".

static const bigtime_t kSyncLimit = 60000000;
static const bigtime_t kUnmarkLimit = 5000000;
	// Whoever asked for the sleep hears of the wake after it.
static const bigtime_t kCheckLimit = 1000000;
static const bigtime_t kMemoryLimit = 10000000;
static const uint32 kWakeMemory = 4 * 1024 * 1024;
	// Kept free for the drivers while they wake: the USB stack allocates
	// something for every transfer. Without it they could wait for a disk that
	// still sleeps, the one that memory is swapped to.
static const bigtime_t kFreezeLimit = 20000000;
static const bigtime_t kFreezeInterval = 10000;
static const int32 kMessagingPasses = 5;
	// So long a thread may still run before the registrar is let go for it.


struct sleep_hook : DoublyLinkedListLinkImpl<sleep_hook> {
	char				name[B_OS_NAME_LENGTH];
	r5_sleep_pci_device	device;
	bool				has_device;
	bool				asleep;
	int32				uses;
		// calls that run, also those that ran out of their time
	r5_sleep_hook		hook;
	void*				cookie;
};

struct sleep_check : DoublyLinkedListLinkImpl<sleep_check> {
	r5_sleep_check		check;
	void*				cookie;
};

typedef DoublyLinkedList<sleep_hook> HookList;
typedef DoublyLinkedList<sleep_check> CheckList;

// A program that is a file system, such as that of a network share
struct sleep_file_server : DoublyLinkedListLinkImpl<sleep_file_server> {
	team_id					team;
	r5_sleep_server_busy	busy;
	void*					cookie;
	bool					stop;
		// It stops with the others now.
};

typedef DoublyLinkedList<sleep_file_server> FileServerList;

struct sleep_request {
	uint32				wake_after;
	r5_sleep_state		state;
	thread_id			caller;
	char				reason[R5_SLEEP_REASON_LENGTH];

	r5_sleep_driver*	drivers;
	int32				driver_count;
	bool				memory_kept;
	bool				slept;
	status_t			status;
		// Not the thread's own: wait_for_thread() gives 0 for a kernel thread.
	int32				failed_wakes;
	char				first_failed[R5_SLEEP_REASON_LENGTH];
	bigtime_t			start;
};


static HookList sHooks;
static CheckList sChecks;
static FileServerList sFileServers;
	// the newest first
static r5_early_sleep_hook sEarlyHook;
static void* sEarlyHookCookie;
static mutex sHookLock = MUTEX_INITIALIZER("r5 sleep hooks");
	// Held while the lists are read or changed, never while a hook runs.
static mutex sRunLock = MUTEX_INITIALIZER("r5 sleep run");
	// The whole sleep, and whatever else uses sWorkers. Before sSleepLock.
static rw_lock sSleepLock = RW_LOCK_INITIALIZER("r5 sleep");
	// Write-locked by the thread "r5 sleep" from just before the first device
	// sleeps until the last one is awake, so no hook goes away under it. Not
	// earlier: a program can be loading a driver, which registers its hook,
	// and that program has to get out of the kernel before it can stop.
static int32 sBusy;
static int32 sRestarting;
static char sRestartReason[R5_SLEEP_REASON_LENGTH];
	// for the mark; written before the restart thread runs
static char sWakeFailedReason[R5_SLEEP_REASON_LENGTH];
	// with sWakeFailed: why the computer restarted, or empty
static r5_sleep_screens sScreens;
static mutex sScreensLock = MUTEX_INITIALIZER("r5 sleep screens");
static int32 sWakeSources;
	// R5_WAKE_* that a driver of this computer reports
static int32 sAllowedSources;
	// R5_WAKE_* that may wake the computer in this sleep
static R5SleepWorkers sWorkers;
	// only for the thread "r5 sleep"

// What the drivers said about the power of their devices in this sleep
struct device_power {
	r5_sleep_pci_device	device;
	bool				keep;
	uint32				source;
};

static mutex sPowerLock = MUTEX_INITIALIZER("r5 sleep device power");
static device_power sDevicePower[32];
static int32 sDevicePowerCount;
static bool sPowersDown;
static void (*sDeviceCheck)(void);
	// of the PCI bus manager, which is never unloaded
static bool sWakeFailed;
static int32 sDeviceWake;
	// R5_WAKE_* of the PCI devices that signalled in this sleep, until the
	// computer rests

// A controller whose devices can only wake the computer with its PME
struct wake_controller {
	r5_sleep_pci_device	device;
	uint32				sources;
	bool				asked;
		// the firmware
	bool				can_wake;
};

static wake_controller sWakeControllers[16];
static int32 sWakeControllerCount;
	// Both with sPowerLock. An entry stays where it is.
static acpi_module_info* sACPI;
	// once it is there, it stays

static ConditionVariable sThawCondition;
static int32 sFrozen;
static team_id sLetGoTeam = -1;
	// may run for a moment, see free_messaging() and wait_for_file_server()

static char sSyncVolume[B_FILE_NAME_LENGTH];
	// The volume that do_sync() is writing, then the one it could not write.
	// Not in the request: a call that is late can outlive that.


//	#pragma mark - calls with a limit


/*!	A call did not come back in time: writes to the syslog which kernel threads
	wait for a lock, or for a semaphore of a program.
*/
static void
report_waits()
{
	int32 lines = 0;
	Team* kernelTeam = team_get_kernel_team();
	ThreadListIterator iterator;
	while (Thread* thread = iterator.Next()) {
		int32 type = -1;
		char name[B_OS_NAME_LENGTH] = "";
		sem_id sem = -1;
		if (thread->team == kernelTeam) {
			InterruptsSpinLocker locker(thread->scheduler_lock);
			// (the lock is there for as long as the thread waits for it)
			const char* lockName = NULL;
			if (thread->state == B_THREAD_WAITING) {
				type = thread->wait.type;
				if (type == THREAD_BLOCK_TYPE_MUTEX)
					lockName = ((mutex*)thread->wait.object)->name;
				else if (type == THREAD_BLOCK_TYPE_RW_LOCK)
					lockName = ((rw_lock*)thread->wait.object)->name;
				else if (type == THREAD_BLOCK_TYPE_SEMAPHORE)
					sem = (sem_id)(addr_t)thread->wait.object;
			}
			if (lockName != NULL)
				strlcpy(name, lockName, sizeof(name));
		}

		sem_info info;
		if (type == THREAD_BLOCK_TYPE_MUTEX
			|| type == THREAD_BLOCK_TYPE_RW_LOCK) {
			INFO("%s (%" B_PRId32 ") waits for the lock \"%s\"\n", thread->name,
				thread->id, name);
			lines++;
		} else if (sem >= 0 && get_sem_info(sem, &info) == B_OK
			&& info.team != kernelTeam->id) {
			INFO("%s (%" B_PRId32 ") waits for the semaphore \"%s\" of team %"
				B_PRId32 "\n", thread->name, thread->id, info.name, info.team);
			lines++;
		}
		thread->ReleaseReference();
		if (lines == 16)
			break;
	}
}


static status_t
limited_call(r5_sleep_function function, const char* name, void* first,
	void* second, bool resume, bool undoWhenLate, bigtime_t limit,
	int32* _uses = NULL)
{
	int32 late = sWorkers.CountLate();
	status_t status = sWorkers.Call(function, name, first, second, resume,
		undoWhenLate, limit, _uses);
	if (status == B_TIMED_OUT && sWorkers.CountLate() > late)
		report_waits();
	return status;
}


/*!	Writes every volume that can be written, and says which one failed. sync()
	keeps that to itself. The others are still written after a failure.
*/
static status_t
do_sync(r5_sleep_call* /*call*/)
{
	char failed[sizeof(sSyncVolume)] = "";
	status_t result = B_OK;
	int32 cookie = 0;
	dev_t device;
	while ((device = next_dev(&cookie)) >= 0) {
		fs_info info;
		status_t status = fs_stat_dev(device, &info);
		if (status == B_OK && (info.flags & B_FS_IS_READONLY) != 0
			&& (info.flags & R5_FS_STILL_WRITES_BACK) == 0) {
			continue;
		}
		if (status != B_OK)
			snprintf(sSyncVolume, sizeof(sSyncVolume), "%" B_PRIdDEV, device);
		else {
			strlcpy(sSyncVolume, info.volume_name[0] != '\0'
				? info.volume_name : info.fsh_name, sizeof(sSyncVolume));
		}

		status = vfs_sync_volume(device);
		if (status == B_OK || (status == B_BAD_VALUE
				&& fs_stat_dev(device, &info) == B_BAD_VALUE)) {
			// (it can have been unmounted meanwhile)
			continue;
		}
		INFO("the volume %s (%" B_PRIdDEV ") is not written: %s\n",
			sSyncVolume, device, strerror(status));
		if (result == B_OK) {
			result = status;
			strlcpy(failed, sSyncVolume, sizeof(failed));
		}
	}
	strlcpy(sSyncVolume, failed, sizeof(sSyncVolume));
	return result;
}


static status_t
sync_volumes(char* reason, size_t size)
{
	status_t status = limited_call(&do_sync, "writing the disks", NULL, NULL,
		false, false, kSyncLimit);
	if (status == B_TIMED_OUT) {
		snprintf(reason, size, "the disk \"%s\" did not finish writing",
			sSyncVolume);
	} else if (status != B_OK) {
		snprintf(reason, size, "the disk \"%s\" could not be written: %s",
			sSyncVolume, strerror(status));
	}
	return status;
}


static status_t
do_hook(r5_sleep_call* call)
{
	return ((r5_sleep_hook)call->first)(call->second, call->resume);
}


static status_t
do_memory(r5_sleep_call* call)
{
	// The pages have no owner in between, only their number counts.
	vm_page_reservation reservation;
	if (call->resume)
		reservation.count = kWakeMemory / B_PAGE_SIZE;
	else {
		vm_page_reserve_pages(&reservation, kWakeMemory / B_PAGE_SIZE,
			VM_PRIORITY_USER);
		reservation.count = 0;
	}
	vm_page_unreserve_pages(&reservation);
	return B_OK;
}


/*!	Before the first device wakes. It waits for nothing. */
static void
release_memory(sleep_request* request)
{
	if (!request->memory_kept)
		return;
	r5_sleep_call call = { NULL, NULL, true };
	do_memory(&call);
	request->memory_kept = false;
}


static status_t
do_driver(r5_sleep_call* call)
{
	driver_module_info* module = (driver_module_info*)call->first;
	return call->resume ? module->resume(call->second)
		: module->suspend(call->second, 3);
			// ACPI S3, for S0ix too: the device can lose its power there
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
	if (status == B_OK) {
		// Its entry in the directory, too, and what the programs wrote since
		// all volumes were written
		status = vfs_sync_volume(gBootDevice);
	}
	if (status != B_OK)
		_kern_unlink(-1, kMarkPath);
	return status;
}


/*!	Removes the mark, on the disk, too: when the power fails just after a wake,
	the next start must not take that for a failed one.
*/
static status_t
remove_mark()
{
	status_t status = _kern_unlink(-1, kMarkPath);
	if (status == B_ENTRY_NOT_FOUND)
		return B_OK;
	if (status != B_OK)
		return status;
	return vfs_sync_volume(gBootDevice);
}


static status_t
do_mark(r5_sleep_call* call)
{
	return call->resume ? remove_mark() : write_mark(R5_SLEEP_MARK_SLEEPING "\n");
}


/*!	The mark of a computer that restarts by itself: with the reason in it. */
static status_t
do_restart_mark(r5_sleep_call* /*call*/)
{
	char text[R5_SLEEP_REASON_LENGTH + 1];
	snprintf(text, sizeof(text), "%s\n", sRestartReason);
	return write_mark(text);
}


/*!	At the start: whether a mark is there, and what it says. */
static bool
read_mark()
{
	int fd = _kern_open(-1, kMarkPath, O_RDONLY, 0);
	if (fd < 0)
		return false;
	char text[R5_SLEEP_REASON_LENGTH];
	ssize_t length = _kern_read(fd, 0, text, sizeof(text));
	_kern_close(fd);
	if (length < 0
		|| !r5_sleep_mark_reason(text, length, sWakeFailedReason,
			sizeof(sWakeFailedReason))) {
		sWakeFailedReason[0] = '\0';
	}
	return true;
}


/*!	Which sleep state this computer uses. NONE: sleep is off. \a _test: S0ix
	even when the firmware or the processor is not made for it.
*/
static r5_sleep_state
sleep_state(bool* _test)
{
	*_test = false;
	void* settings = load_driver_settings(kSettingsName);
	if (settings == NULL)
		return R5_SLEEP_STATE_NONE;
	bool s3 = get_driver_boolean_parameter(settings, "s3", false, true);
	const char* value = get_driver_parameter(settings, "s0ix", NULL, NULL);
	bool test = value != NULL && strcmp(value, "test") == 0;
	bool s0ix = !test
		&& get_driver_boolean_parameter(settings, "s0ix", false, true);
	unload_driver_settings(settings);
	*_test = test;
	return r5_choose_sleep_state(s3, s0ix, test,
		(cpu_sleep_flags() & R5_POWER_F_S0IX) != 0);
}


static bool
devices_power_down(r5_sleep_state state)
{
	void* settings = state == R5_SLEEP_STATE_S0IX
		? load_driver_settings(kSettingsName) : NULL;
	if (settings == NULL)
		return false;
	const char* value = get_driver_parameter(settings, "s0ix", NULL, NULL);
	const bool test = value != NULL && strcmp(value, "test") == 0;
	const bool down = get_driver_boolean_parameter(settings, "s0ix_devices",
		!test, true);
	unload_driver_settings(settings);
	return down;
}


/*!	A setting of its own while sleep is new: with it the time without use, the
	lid and the power button can put the computer to sleep, and Settings offers
	Sleep. Without it only an administrator's program does.
*/
bool
r5_sleep_is_automatic(void)
{
	bool test;
	if (sleep_state(&test) == R5_SLEEP_STATE_NONE)
		return false;
	void* settings = load_driver_settings(kSettingsName);
	if (settings == NULL)
		return false;
	bool automatic = get_driver_boolean_parameter(settings, "automatic", false,
		true);
	unload_driver_settings(settings);
	return automatic;
}


bool
r5_sleep_uses_s0ix(void)
{
	bool test;
	return sleep_state(&test) == R5_SLEEP_STATE_S0IX;
}


bool
r5_sleep_wake_failed(void)
{
	return sWakeFailed;
}


/*!	Not while a device sleeps, unless it was called before that. */
static acpi_module_info*
keep_acpi()
{
	acpi_module_info* acpi = atomic_pointer_get(&sACPI);
	if (acpi != NULL)
		return acpi;
	if (get_module(B_ACPI_MODULE_NAME, (module_info**)&acpi) != B_OK)
		return NULL;
	if (atomic_pointer_test_and_set(&sACPI, acpi, (acpi_module_info*)NULL)
			!= NULL) {
		put_module(B_ACPI_MODULE_NAME);
			// Another thread was first.
	}
	return acpi;
}


/*!	Whether the firmware lets the controller wake the computer. Two threads that
	ask at the same time get the same answer.
*/
static bool
can_wake(int32 index)
{
	mutex_lock(&sPowerLock);
	const wake_controller controller = sWakeControllers[index];
	mutex_unlock(&sPowerLock);
	if (controller.asked)
		return controller.can_wake;

	acpi_module_info* acpi = keep_acpi();
	if (acpi == NULL)
		return false;
	const r5_sleep_pci_device& device = controller.device;
	const bool canWake = (acpi->get_pci_power_flags(device.bus, device.device,
		device.function, R5_ACPI_PCI_CAN_WAKE) & R5_ACPI_PCI_CAN_WAKE) != 0;
	INFO("the firmware lets PCI %u:%u.%u wake the computer: %s\n", device.bus,
		device.device, device.function, canWake ? "yes" : "no");

	MutexLocker _(sPowerLock);
	sWakeControllers[index].asked = true;
	sWakeControllers[index].can_wake = canWake;
	return canWake;
}


#ifdef __x86_64__
/*!	What the devices of these controllers can be, R5_WAKE_*. */
static uint32
controller_wake_sources()
{
	mutex_lock(&sPowerLock);
	const int32 count = sWakeControllerCount;
	mutex_unlock(&sPowerLock);
	uint32 sources = 0;
	for (int32 i = 0; i < count; i++) {
		if (can_wake(i)) {
			MutexLocker _(sPowerLock);
			sources |= sWakeControllers[i].sources;
		}
	}
	return sources;
}


#endif


/*!	In S0ix the drivers run and say what happened; from S3 the firmware wakes
	the computer. While sleep is off: for the state that the firmware offers,
	S0ix first, as in BPowerRoster::CanSleep(). The firmware is not asked then,
	so a USB keyboard only counts once S0ix is on.
*/
uint32
r5_sleep_wake_sources(void)
{
#ifdef __x86_64__
	bool test;
	r5_sleep_state state = sleep_state(&test);
	const bool powersDown = devices_power_down(state);
	uint32 offered = cpu_sleep_flags();
	if (state == R5_SLEEP_STATE_NONE) {
		if ((offered & R5_POWER_F_S0IX) != 0)
			state = R5_SLEEP_STATE_S0IX;
		else if ((offered & R5_POWER_F_S3) != 0)
			state = R5_SLEEP_STATE_S3;
	}
	if (state == R5_SLEEP_STATE_S0IX) {
		return (atomic_get(&sWakeSources)
			| (powersDown ? controller_wake_sources() : 0)) & R5_WAKE_CHOICES;
	}
	if (state == R5_SLEEP_STATE_S3)
		return arch_sleep_wake_sources();
#endif
	return 0;
}


//	#pragma mark - checks


/*!	Whether R5 or its swap file is on a disk that can be gone after the sleep,
	or in a file system that stops before it. Then nothing is left to say so or
	to write to, or programs lose their memory.
*/
static bool
needs_usb_disk(char* reason, size_t size)
{
	static const char* const kUSBDisks = "/dev/disk/usb/";
	bool found = false;
	fs_info info;
	if (fs_stat_dev(gBootDevice, &info) == B_OK
		&& strncmp(info.device_name, kUSBDisks, strlen(kUSBDisks)) == 0) {
		r5_sleep_refuse(reason, size, "R5 was started from a USB disk");
		found = true;
	}

	dev_t device;
	for (int32 i = 0; (device = r5_swap_volume(i)) >= 0; i++) {
		if (fs_stat_dev(device, &info) != B_OK)
			continue;
		if (strncmp(info.device_name, kUSBDisks, strlen(kUSBDisks)) == 0
			|| strcmp(info.fsh_name, "userlandfs") == 0) {
			r5_sleep_refuse(reason, size, "the virtual memory is on the disk "
				"\"%s\"", info.volume_name);
			found = true;
		}
	}
	return found;
}


/*!	Asks whoever registered a sleep check, all of them, and returns the first
	error. The caller has sSleepLock, for reading or writing, so nobody takes a
	check away meanwhile.
*/
static status_t
run_checks(char* reason, size_t size)
{
	// The checks may ask r5_sleep_has_hook(), so they run on a copy.
	const int32 kMaxChecks = 16;
	r5_sleep_check checks[kMaxChecks];
	void* cookies[kMaxChecks];
	int32 count = 0;
	{
		MutexLocker locker(sHookLock);
		CheckList::Iterator iterator = sChecks.GetIterator();
		while (sleep_check* check = iterator.Next()) {
			if (count == kMaxChecks) {
				r5_sleep_refuse(reason, size, "too many sleep checks");
				return B_NO_MEMORY;
			}
			checks[count] = check->check;
			cookies[count++] = check->cookie;
		}
	}

	// They look at the device tree. Whoever has its lock may itself wait for
	// sSleepLock, to register a hook, so there is a limit.
	status_t status = r5_sleep_lock_drivers(reason, size);
	if (status != B_OK)
		return status;
	for (int32 i = 0; i < count; i++) {
		status_t error = checks[i](cookies[i], reason, size);
		if (status == B_OK)
			status = error;
	}
	r5_sleep_unlock_drivers();
	return status;
}


/*!	Goes on after the first thing that keeps the computer awake, so that the
	syslog has all of them after one try. \a reason is the first.
*/
static status_t
check_sleep(r5_sleep_state* _state, char* reason, size_t size)
{
	reason[0] = '\0';
	bool test;
	*_state = sleep_state(&test);
	if (*_state == R5_SLEEP_STATE_NONE) {
		strlcpy(reason, "sleep is off in the settings", size);
		return B_NOT_ALLOWED;
	}
	if (sWakeFailed) {
		if (sWakeFailedReason[0] != '\0') {
			snprintf(reason, size, R5_SLEEP_RESTARTED_REASON,
				sWakeFailedReason);
		} else {
			strlcpy(reason, "the computer did not wake up the last time; an "
				"administrator has to turn sleep on again", size);
		}
		return B_NOT_ALLOWED;
	}
	if (gKernelShutdown) {
		strlcpy(reason, "the computer is shutting down", size);
		return B_SHUTTING_DOWN;
	}
	int32 late = sWorkers.CountLate();
	if (late > 0) {
		snprintf(reason, size, "%" B_PRId32 " step(s) of an earlier sleep "
			"still run", late);
		return B_BUSY;
	}

#ifdef __x86_64__
	char text[R5_SLEEP_REASON_LENGTH] = "";
	status_t result = *_state == R5_SLEEP_STATE_S0IX
		? arch_sleep_idle_check(test, text, sizeof(text))
		: arch_sleep_check(text, sizeof(text));
	if (result != B_OK)
		r5_sleep_refuse(reason, size, "%s", text);
#else
	status_t result;
	strlcpy(reason, "this processor cannot sleep yet", size);
	return B_NOT_SUPPORTED;
#endif

	if (needs_usb_disk(reason, size))
		result = B_NOT_SUPPORTED;

	// Read-locked, so that nobody takes a check away while it runs. A sleep
	// holds it for writing while the devices sleep: then there is nothing to
	// check.
	if (rw_lock_read_lock_with_timeout(&sSleepLock, B_RELATIVE_TIMEOUT,
			kCheckLimit) != B_OK) {
		r5_sleep_refuse(reason, size, "%s", kBusyReason);
		return B_BUSY;
	}
	ReadLocker sleepLocker(sSleepLock, true);
	status_t status = run_checks(reason, size);
	if (result == B_OK)
		result = status;
	sleepLocker.Unlock();

	status = r5_sleep_check_drivers(reason, size);
	return result != B_OK ? result : status;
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
		case THREAD_STATE_BIRTH:
			// (made, but never started)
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


/*!	Whether \a team is a file server whose turn to stop has not come. The
	caller has sHookLock.
*/
static bool
is_serving_files(team_id team)
{
	FileServerList::Iterator iterator = sFileServers.GetIterator();
	while (sleep_file_server* server = iterator.Next()) {
		if (server->team == team && !server->stop)
			return true;
	}
	return false;
}


/*!	One pass over all user threads. Returns how many still run, and one of
	them in \a name. The file servers whose turn has not come do not count.
*/
static int32
freeze_pass(thread_id except, char* name, size_t size)
{
	MutexLocker locker(sHookLock);
	int32 running = 0;
	Team* kernelTeam = team_get_kernel_team();
	ThreadListIterator iterator;
	while (Thread* thread = iterator.Next()) {
		if (thread->team != kernelTeam && thread->id != except
			&& !is_serving_files(thread->team->id)) {
			atomic_or(&thread->flags, THREAD_FLAGS_TRAP_FOR_SLEEP);
			if (!is_frozen(thread) && running++ == 0)
				snprintf(name, size, "%s (%" B_PRId32 ")", thread->name,
					thread->id);
		}
		thread->ReleaseReference();
	}
	return running;
}


/*!	Writes to the syslog what \a thread does. \a command is the command line of
	its program. Returns the semaphore it waits for, otherwise -1.
*/
static sem_id
report_thread(Thread* thread, const char* command)
{
	InterruptsSpinLocker locker(thread->scheduler_lock);
	const int32 state = thread->state;
	const uint32 type = thread->wait.type;
	const void* object = thread->wait.object;
	char what[64] = "";
	sem_id sem = -1;
	// (what it waits for is there for as long as it waits)
	const char* name = NULL;
	if (state == B_THREAD_WAITING && object != NULL) {
		if (type == THREAD_BLOCK_TYPE_MUTEX)
			name = ((mutex*)object)->name;
		else if (type == THREAD_BLOCK_TYPE_RW_LOCK)
			name = ((rw_lock*)object)->name;
		else if (type == THREAD_BLOCK_TYPE_CONDITION_VARIABLE)
			name = ((ConditionVariable*)object)->ObjectType();
		else if (type == THREAD_BLOCK_TYPE_SEMAPHORE)
			sem = (sem_id)(addr_t)object;
		else if (type == THREAD_BLOCK_TYPE_OTHER)
			name = (const char*)object;
	}
	if (name != NULL)
		strlcpy(what, name, sizeof(what));
	locker.Unlock();

	sem_info info;
	if (sem >= 0 && get_sem_info(sem, &info) == B_OK) {
		INFO("still runs: %s (%" B_PRId32 ") of \"%s\", state %" B_PRId32
			", waits for semaphore %" B_PRId32 " \"%s\" of team %" B_PRId32
			", last taken by %" B_PRId32 "\n", thread->name, thread->id,
			command, state, sem, info.name, info.team, info.latest_holder);
	} else {
		INFO("still runs: %s (%" B_PRId32 ") of \"%s\", state %" B_PRId32
			", waits for %" B_PRIu32 " %p \"%s\"\n", thread->name, thread->id,
			command, state, type, object, what);
	}
	return sem;
}


/*!	The programs did not stop in time: writes to the syslog which threads still
	run, with the command line of their program and what they wait for. When one
	waits for the end of another thread, that one gets a line too: it belongs to
	the kernel by then.
*/
static void
report_running(thread_id except)
{
	const int32 kMaxSems = 8;
	sem_id sems[kMaxSems];
	int32 semCount = 0;
	Team* kernelTeam = team_get_kernel_team();
	{
		ThreadListIterator iterator;
		while (Thread* thread = iterator.Next()) {
			char command[64] = "";
			if (thread->id != except && !is_frozen(thread)) {
				// (its team is there as long as the thread does not leave it)
				ThreadLocker threadLocker(thread);
				if (thread->team != kernelTeam)
					strlcpy(command, thread->team->Args(), sizeof(command));
			}
			if (command[0] != '\0') {
				sem_id sem = report_thread(thread, command);
				if (sem >= 0 && semCount < kMaxSems)
					sems[semCount++] = sem;
			}
			thread->ReleaseReference();
		}
	}

	ThreadListIterator iterator;
	while (Thread* thread = iterator.Next()) {
		bool awaited = false;
		if (thread->team == kernelTeam) {
			for (int32 i = 0; i < semCount; i++)
				awaited |= thread->exit.sem == sems[i];
		}
		if (awaited)
			report_thread(thread, "a program that ends");
		thread->ReleaseReference();
	}

	team_id team = r5_messaging_held_by();
	if (team >= 0) {
		INFO("the lock of the messages is taken, team %" B_PRId32 " shares "
			"it\n", team);
	}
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
	Team* team = thread->team;
	while (true) {
		ConditionVariableEntry entry;
		sThawCondition.Add(&entry);
		if (atomic_get(&sFrozen) == 0 || atomic_get(&sLetGoTeam) == team->id)
			break;
		// Another thread may wait for these two, and nothing ends its wait:
		// - a program that is still being loaded, for the one that starts it
		// - a thread that is killed, for the end of its team
		if (atomic_pointer_get(&team->loading_info) != NULL
			|| (thread->AllPendingSignals() & KILL_SIGNALS) != 0) {
			break;
		}
		entry.Wait(B_KILL_CAN_INTERRUPT);
	}
	atomic_and(&thread->flags, ~THREAD_FLAGS_TRAP_FOR_SLEEP);
}


//	#pragma mark - the steps


static status_t
sync_disks(void* _request)
{
	sleep_request* request = (sleep_request*)_request;
	return sync_volumes(request->reason, sizeof(request->reason));
}


/*!	The kernel shares a lock with one program, the registrar: when it stopped
	with that lock, every thread that has a message for a program (a file
	changed, a device came or went, a program started or ended) would wait for it
	until the programs run again. So it gets a moment to go on, until it stops
	without the lock. Returns whether that was needed.
*/
static bool
free_messaging()
{
	team_id team = r5_messaging_held_by();
	if (team < 0)
		return false;
	atomic_set(&sLetGoTeam, team);
	sThawCondition.NotifyAll();
		// the others see that it is not for them
	snooze(kFreezeInterval);
	atomic_set(&sLetGoTeam, -1);
	return true;
}


/*!	Stops the programs, but not the file servers whose turn has not come.
	Returns when all of them stand still, or after \a end an error, and then
	the reason is in the request.
*/
static status_t
stop_programs(sleep_request* request, bigtime_t end)
{
	char name[B_OS_NAME_LENGTH + 16] = "";
	int32 passes = 0;
	int32 letGo = 0;
	int32 running;
	while (true) {
		running = freeze_pass(request->caller, name, sizeof(name));
		passes++;
		// Twice in a row: a thread that was ready to run between two states
		// can start another one before it stops.
		if (running == 0) {
			snooze(kFreezeInterval);
			running = freeze_pass(request->caller, name, sizeof(name));
			if (running == 0) {
				if (!free_messaging())
					break;
				letGo++;
				strlcpy(name, "of the messaging service", sizeof(name));
			}
		} else if (passes >= kMessagingPasses && free_messaging()) {
			// The one that still runs may itself wait for that lock: a program
			// that starts or ends has a message for the registrar.
			letGo++;
		}
		if (system_time() > end) {
			snprintf(request->reason, sizeof(request->reason),
				"the thread %s did not stop", name);
			INFO("%" B_PRId32 " user threads still run\n", running);
			report_running(request->caller);
			report_waits();
			return B_TIMED_OUT;
		}
		call_all_cpus(&note_nothing, NULL);
		snooze(kFreezeInterval);
	}
	INFO("programs stopped after %" B_PRId32 " passes\n", passes);
	if (letGo > 0) {
		INFO("the registrar had the lock of the messages, let go %" B_PRId32
			" times\n", letGo);
	}
	return B_OK;
}


/*!	Whether the file server with \a cookie is there and somebody waits for it.
	Its cookie, because it can go away at any time.
*/
static bool
is_file_server_busy(void* cookie)
{
	MutexLocker locker(sHookLock);
	FileServerList::Iterator iterator = sFileServers.GetIterator();
	while (sleep_file_server* server = iterator.Next()) {
		if (server->cookie == cookie)
			return server->busy(cookie);
	}
	return false;
}


/*!	Lets the file server run until nobody waits for it: what it stops with
	stays open until the programs run again, and a thread of the kernel that
	waits for it may hold what a driver needs to fall asleep.
*/
static status_t
wait_for_file_server(sleep_request* request, team_id team, void* cookie,
	bigtime_t end)
{
	status_t status = B_OK;
	atomic_set(&sLetGoTeam, team);
	sThawCondition.NotifyAll();
		// the others see that it is not for them
	while (is_file_server_busy(cookie)) {
		if (system_time() > end) {
			snprintf(request->reason, sizeof(request->reason),
				"the program of a network share or an archive (%" B_PRId32
				") is still busy", team);
			status = B_TIMED_OUT;
			break;
		}
		snooze(kFreezeInterval);
	}
	atomic_set(&sLetGoTeam, -1);
	return status;
}


/*!	All other programs stand still. The file servers follow one by one, the
	newest first: an archive can be on a network share.
*/
static status_t
stop_file_servers(sleep_request* request, bigtime_t end)
{
	while (true) {
		team_id team = -1;
		void* cookie = NULL;
		{
			MutexLocker locker(sHookLock);
			FileServerList::Iterator iterator = sFileServers.GetIterator();
			while (sleep_file_server* server = iterator.Next()) {
				if (!server->stop) {
					team = server->team;
					cookie = server->cookie;
					server->stop = true;
					break;
				}
			}
		}
		if (cookie == NULL)
			return B_OK;

		INFO("stopping the file server %" B_PRId32 "\n", team);
		// A thread of the kernel can still ask it for something, until it
		// stands still, so it is asked again after that.
		do {
			status_t status = wait_for_file_server(request, team, cookie, end);
			if (status == B_OK)
				status = stop_programs(request, end);
			if (status != B_OK)
				return status;
		} while (is_file_server_busy(cookie));
	}
}


static status_t
freeze_programs(void* _request)
{
	sleep_request* request = (sleep_request*)_request;

	{
		MutexLocker locker(sHookLock);
		FileServerList::Iterator iterator = sFileServers.GetIterator();
		while (sleep_file_server* server = iterator.Next())
			server->stop = false;
	}

	atomic_set(&sFrozen, 1);
	bigtime_t end = system_time() + kFreezeLimit;
	status_t status = stop_programs(request, end);
	if (status == B_OK)
		status = stop_file_servers(request, end);
	if (status != B_OK)
		thaw_threads();
	return status;
}


static void
thaw_programs(void* /*request*/)
{
	thaw_threads();
}


/*!	The programs run already. When the disk does not answer, the mark goes away
	when it does.
*/
static void
unmark_sleep(void* /*request*/)
{
	status_t status = limited_call(&do_mark, "removing the mark", NULL, NULL,
		true, false, kUnmarkLimit);
	if (status != B_OK)
		INFO("the mark is not removed: %s\n", strerror(status));
}


static status_t
mark_sleep(void* _request)
{
	sleep_request* request = (sleep_request*)_request;

	// for the mark and its removal
	status_t status = sWorkers.Prepare(2);
	if (status == B_OK) {
		status = limited_call(&do_mark, "writing the mark", NULL, NULL, false,
			true, kSyncLimit);
	}
	if (status != B_OK) {
		snprintf(request->reason, sizeof(request->reason),
			"the mark for the next start was not written: %s",
			strerror(status));
	}
	return status;
}


/*!	A device that did not come back: the others and the programs go on, and
	the caller hears it.
*/
static void
note_wake(sleep_request* request, const char* name, status_t status)
{
	INFO("woke %s: %s\n", name, strerror(status));
	if (status == B_OK)
		return;
	if (request->failed_wakes++ == 0) {
		snprintf(request->first_failed, sizeof(request->first_failed),
			"%s did not come back: %s", name, strerror(status));
	}
}


static void
resume_drivers(sleep_request* request)
{
	// parents first
	for (int32 i = request->driver_count - 1; i >= 0; i--) {
		r5_sleep_driver& driver = request->drivers[i];
		if (!driver.asleep)
			continue;
		status_t status = limited_call(&do_driver, driver.name, driver.module,
			driver.data, true, false, R5_SLEEP_HOOK_LIMIT);
			// It has a worker for sure (suspend_devices()), so the hook ran.
		driver.asleep = false;
		note_wake(request, driver.name, status);
		if (status == B_TIMED_OUT)
			driver.stuck = true;
	}
}


static void
resume_hooks(sleep_request* request)
{
	// sSleepLock is write-locked: the list does not change
	HookList::Iterator iterator = sHooks.GetIterator();
	while (sleep_hook* hook = iterator.Next()) {
		if (!hook->asleep)
			continue;
		status_t status = limited_call(&do_hook, hook->name,
			(void*)hook->hook, hook->cookie, true, false, R5_SLEEP_HOOK_LIMIT,
			&hook->uses);
		hook->asleep = false;
		note_wake(request, hook->name, status);
	}
}


/*!	The caller has sSleepLock for writing. */
static status_t
suspend_locked_devices(sleep_request* request)
{
	// Everything is checked again: since the first check a device can have
	// been plugged in, or a driver loaded.
	status_t status = run_checks(request->reason, sizeof(request->reason));
	if (status != B_OK)
		return status;
	uint32 generation = 0;
	status = r5_sleep_collect_drivers(&request->drivers,
		&request->driver_count, &generation, request->reason,
		sizeof(request->reason));
	if (status != B_OK)
		return status;

	// From here on nothing is allocated any more. A worker for each device to
	// wake, even when every one before it hangs; one for the hook that stops
	// this, one for the memory and one to remove the mark.
	status = sWorkers.Prepare(sHooks.Count() + request->driver_count + 3);
	if (status != B_OK) {
		snprintf(request->reason, sizeof(request->reason),
			"no threads for the devices: %s", strerror(status));
		return status;
	}

	status = limited_call(&do_memory, "keeping memory free", NULL, NULL, false,
		true, kMemoryLimit);
	if (status != B_OK) {
		strlcpy(request->reason, "there is not enough free memory",
			sizeof(request->reason));
		return status;
	}
	request->memory_kept = true;

	// The registered hooks first, newest first: old-style drivers stand on
	// top of what is in the tree.
	HookList::ReverseIterator iterator = sHooks.GetReverseIterator();
	while (sleep_hook* hook = iterator.Next()) {
		status = limited_call(&do_hook, hook->name, (void*)hook->hook,
			hook->cookie, false, true, R5_SLEEP_HOOK_LIMIT, &hook->uses);
		INFO("put %s to sleep: %s\n", hook->name, strerror(status));
		if (status != B_OK) {
			snprintf(request->reason, sizeof(request->reason),
				"%s did not go to sleep: %s", hook->name, strerror(status));
			release_memory(request);
			resume_hooks(request);
			return status;
		}
		hook->asleep = true;
	}

	// the tree, children first
	for (int32 i = 0; status == B_OK && i < request->driver_count; i++) {
		r5_sleep_driver& driver = request->drivers[i];
		status = limited_call(&do_driver, driver.name, driver.module,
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
		release_memory(request);
		resume_drivers(request);
		resume_hooks(request);
	}
	return status;
}


static status_t
suspend_devices(void* _request)
{
	rw_lock_write_lock(&sSleepLock);
		// The programs stand still: none of them has it or waits for it.
	status_t status = suspend_locked_devices((sleep_request*)_request);
	if (status != B_OK)
		rw_lock_write_unlock(&sSleepLock);
	return status;
}


static void
resume_devices(void* _request)
{
	release_memory((sleep_request*)_request);
	resume_drivers((sleep_request*)_request);
	resume_hooks((sleep_request*)_request);
	rw_lock_write_unlock(&sSleepLock);
}


static status_t
sleep_processor(void* _request)
{
	sleep_request* request = (sleep_request*)_request;
#ifdef __x86_64__
	status_t status = request->state == R5_SLEEP_STATE_S0IX
		? arch_sleep_idle_enter(request->wake_after)
		: arch_sleep_enter(request->wake_after);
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
	{ "mark",		&mark_sleep,		&unmark_sleep },
	{ "programs",	&freeze_programs,	&thaw_programs },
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
	if (request->failed_wakes > 0) {
		INFO("%" B_PRId32 " of the devices did not come back, the first: %s\n",
			request->failed_wakes, request->first_failed);
		if (status == B_OK) {
			strlcpy(request->reason, request->first_failed,
				sizeof(request->reason));
		}
	}
	sWorkers.Retire();
	request->status = status;
	return status;
}


/*!	Whether the team that turned the screens off is gone. With sScreensLock. */
static bool
screens_team_gone()
{
	BReference<Team> team(Team::Get(sScreens.team), true);
	return !team.IsSet();
}


static status_t
enter_sleep(uint32 wakeAfter, uint32 wakeSources, char* reason, size_t size)
{
	if (atomic_test_and_set(&sBusy, 1, 0) != 0) {
		strlcpy(reason, kBusyReason, size);
		return B_BUSY;
	}

	r5_sleep_state state;
	status_t status = check_sleep(&state, reason, size);
	sleep_request* request = NULL;
	if (status == B_OK && keep_acpi() == NULL) {
		// From here on nobody may wait for the lock of the modules.
		strlcpy(reason, "there is no ACPI", size);
		status = B_NOT_SUPPORTED;
	}
	if (status == B_OK) {
		request = (sleep_request*)calloc(1, sizeof(sleep_request));
		if (request == NULL)
			status = B_NO_MEMORY;
	}
	if (status == B_OK) {
		request->wake_after = wakeAfter;
		atomic_set(&sAllowedSources, r5_allowed_wake_sources(wakeSources));
		INFO("may wake the computer: the buttons, the clock%s%s%s\n",
			(wakeSources & R5_WAKE_LID) != 0 ? ", the lid" : "",
			(wakeSources & R5_WAKE_KEYBOARD) != 0 ? ", the keyboard" : "",
			(wakeSources & R5_WAKE_POINTER) != 0
				? ", the mouse or touchpad" : "");
		request->state = state;
		request->caller = thread_get_current_thread_id();
		const bool powersDown = devices_power_down(state);
		mutex_lock(&sPowerLock);
		sPowersDown = powersDown;
		sDevicePowerCount = 0;
		atomic_set(&sDeviceWake, 0);
		mutex_unlock(&sPowerLock);

		MutexLocker runLocker(sRunLock);
		thread_id thread = spawn_kernel_thread(&sleep_thread, "r5 sleep",
			B_URGENT_DISPLAY_PRIORITY, request);
		if (thread >= 0) {
			// No signal ends this wait: the request has to outlive the thread.
			status = wait_for_thread(thread, NULL);
			if (status == B_OK)
				status = request->status;
		} else
			status = thread;
		mutex_lock(&sPowerLock);
		sPowersDown = false;
		mutex_unlock(&sPowerLock);
		runLocker.Unlock();

		// Only now: this waits for the device manager's lock, and whoever has
		// that may have waited for sSleepLock to register a hook.
		if (request->drivers != NULL) {
			r5_sleep_release_drivers(request->drivers,
				request->driver_count);
		}

		strlcpy(reason, request->reason, size);
		free(request);
	} else
		INFO("staying awake: %s\n", reason);

	{
		MutexLocker locker(sScreensLock);
		r5_sleep_note_over(&sScreens, team_get_current_team_id(),
			system_time());
	}
	atomic_set(&sBusy, 0);
	return status;
}


//	#pragma mark - kernel private


status_t
r5_sleep_init(struct kernel_args* args)
{
	sThawCondition.Init(&sFrozen, "r5 sleep");

	if (read_mark()) {
		sWakeFailed = true;
		INFO("the computer %s%s; sleep is off until an administrator turns it "
			"on again\n", sWakeFailedReason[0] != '\0' ? "restarted by itself: "
				: "did not wake up the last time", sWakeFailedReason);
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
	entry->uses = 0;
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
	sleep_hook* found = NULL;
	{
		WriteLocker sleepLocker(sSleepLock);
		MutexLocker locker(sHookLock);
		HookList::Iterator iterator = sHooks.GetIterator();
		while (sleep_hook* entry = iterator.Next()) {
			if (entry->hook == hook && entry->cookie == cookie) {
				iterator.Remove();
				found = entry;
				break;
			}
		}
	}
	if (found == NULL)
		return B_ENTRY_NOT_FOUND;

	// The driver frees the cookie after this. A call that ran out of its time
	// may still use it, and one that put the device to sleep wakes it again.
	if (atomic_get(&found->uses) != 0) {
		INFO("%s goes away: waiting for its hook, which is still busy\n",
			found->name);
		while (atomic_get(&found->uses) != 0)
			snooze(10000);
	}
	delete found;
	return B_OK;
}


/*!	Does not wait for a sleep that is under way: this can be a program that
	mounts a volume, and that has to stop.
*/
status_t
r5_register_sleep_file_server(team_id team, r5_sleep_server_busy busy,
	void* cookie)
{
	if (busy == NULL || cookie == NULL)
		return B_BAD_VALUE;
	sleep_file_server* server = new(std::nothrow) sleep_file_server;
	if (server == NULL)
		return B_NO_MEMORY;
	server->team = team;
	server->busy = busy;
	server->cookie = cookie;
	server->stop = false;

	MutexLocker locker(sHookLock);
	sFileServers.Add(server, false);
	return B_OK;
}


void
r5_unregister_sleep_file_server(void* cookie)
{
	MutexLocker locker(sHookLock);
	FileServerList::Iterator iterator = sFileServers.GetIterator();
	while (sleep_file_server* server = iterator.Next()) {
		if (server->cookie == cookie) {
			iterator.Remove();
			delete server;
			return;
		}
	}
}


/*!	Waits until the sleep is over: the disks have to be awake for the mark and
	for the shutdown. After the start the mark says that the wake failed, and why.
*/
static status_t
restart_thread(void* /*data*/)
{
	MutexLocker runLocker(sRunLock);
		// The workers belong to whoever has this lock.
	status_t status = sWorkers.Prepare(1);
	if (status == B_OK) {
		status = limited_call(&do_restart_mark, "writing the mark", NULL, NULL,
			false, false, kSyncLimit);
	}
	sWorkers.Retire();
	runLocker.Unlock();
	if (status != B_OK)
		INFO("the mark for the next start: %s\n", strerror(status));
	return system_shutdown(true);
}


void
r5_sleep_restart(const char* why)
{
	INFO("restarting the computer: %s\n", why);
	if (atomic_test_and_set(&sRestarting, 1, 0) != 0)
		return;
	strlcpy(sRestartReason, why, sizeof(sRestartReason));
	thread_id thread = spawn_kernel_thread(&restart_thread, "r5 sleep restart",
		B_URGENT_DISPLAY_PRIORITY, NULL);
	if (thread >= 0)
		resume_thread(thread);
	else
		INFO("cannot restart: %s\n", strerror(thread));
}


void
r5_set_early_sleep_hook(r5_early_sleep_hook hook, void* cookie)
{
	WriteLocker sleepLocker(sSleepLock);
	sEarlyHook = hook;
	sEarlyHookCookie = cookie;
}


/*!	The thread "r5 sleep" has sSleepLock. */
status_t
r5_call_early_sleep_hook(bool resume, const char** message)
{
	return sEarlyHook != NULL
		? sEarlyHook(sEarlyHookCookie, resume, message) : B_OK;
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


void
r5_sleep_note_wake(uint32 source)
{
#ifdef __x86_64__
	source &= r5_sleep_allowed_sources();
	if (source != 0)
		arch_sleep_note_wake(source);
#endif
}


bool
r5_sleep_ignores(uint32 source)
{
#ifdef __x86_64__
	return arch_sleep_is_idle()
		&& (source & r5_sleep_allowed_sources()) == 0;
#else
	return false;
#endif
}


uint32
r5_sleep_allowed_sources(void)
{
	return atomic_get(&sAllowedSources);
}


void
r5_sleep_add_wake_source(uint32 source)
{
	atomic_or(&sWakeSources, source);
}


static bool
is_device(const r5_sleep_pci_device& a, const r5_sleep_pci_device& b)
{
	return a.bus == b.bus && a.device == b.device && a.function == b.function;
}


/*!	No firmware and no allocation here: this runs whenever a USB keyboard is
	plugged in, also with sleep off.
*/
void
r5_sleep_add_wake_controller(const r5_sleep_pci_device* controller,
	uint32 source)
{
	MutexLocker _(sPowerLock);
	int32 i = 0;
	while (i < sWakeControllerCount
		&& !is_device(sWakeControllers[i].device, *controller)) {
		i++;
	}
	if (i == (int32)B_COUNT_OF(sWakeControllers)) {
		INFO("too many controllers, PCI %u:%u.%u does not wake the computer\n",
			controller->bus, controller->device, controller->function);
		return;
	}
	if (i == sWakeControllerCount) {
		sWakeControllers[i] = { *controller, 0, false, false };
		sWakeControllerCount++;
	}
	sWakeControllers[i].sources |= source;
}


bool
r5_sleep_can_wake_by(const r5_sleep_pci_device* controller)
{
	mutex_lock(&sPowerLock);
	const int32 count = sWakeControllerCount;
	int32 i = 0;
	while (i < count && !is_device(sWakeControllers[i].device, *controller))
		i++;
	mutex_unlock(&sPowerLock);
	return i < count && can_wake(i);
}


acpi_module_info*
r5_sleep_acpi(void)
{
	return atomic_pointer_get(&sACPI);
}


bool
r5_sleep_powers_down(void)
{
	MutexLocker _(sPowerLock);
	return sPowersDown;
}


static void
note_device_power(const r5_sleep_pci_device* device, bool keep, uint32 source)
{
	MutexLocker _(sPowerLock);
	if (!sPowersDown)
		return;
	int32 i = 0;
	while (i < sDevicePowerCount
		&& !is_device(sDevicePower[i].device, *device)) {
		i++;
	}
	if (i == (int32)B_COUNT_OF(sDevicePower)) {
		// Then none of them: one that has to stay on could not say so.
		INFO("too many devices have a wish, all of them stay on\n");
		sPowersDown = false;
		return;
	}
	if (i == sDevicePowerCount) {
		sDevicePower[i] = { *device, false, 0 };
		sDevicePowerCount++;
	}
	sDevicePower[i].keep |= keep;
	sDevicePower[i].source |= source;
}


void
r5_sleep_keep_power(const r5_sleep_pci_device* device)
{
	note_device_power(device, true, 0);
}


void
r5_sleep_wakes_by(const r5_sleep_pci_device* device, uint32 source)
{
	note_device_power(device, false, source);
}


uint32
r5_sleep_device_power(const r5_sleep_pci_device* device, bool* _keep)
{
	MutexLocker _(sPowerLock);
	*_keep = false;
	for (int32 i = 0; i < sDevicePowerCount; i++) {
		if (is_device(sDevicePower[i].device, *device)) {
			*_keep = sDevicePower[i].keep;
			return sDevicePower[i].source;
		}
	}
	return 0;
}


static void
deliver_device_wake()
{
#ifdef __x86_64__
	if (arch_sleep_is_idle())
		r5_sleep_note_wake(atomic_get_and_set(&sDeviceWake, 0));
#endif
}


void
r5_sleep_note_device_wake(uint32 source)
{
	// Noted first: when the computer starts to rest right after the look at
	// it, r5_sleep_check_devices() finds it.
	atomic_or(&sDeviceWake, source);
	deliver_device_wake();
}


void
r5_sleep_set_device_check(void (*check)(void))
{
	MutexLocker _(sPowerLock);
	sDeviceCheck = check;
}


void
r5_sleep_check_devices(void)
{
	mutex_lock(&sPowerLock);
	void (*check)(void) = sPowersDown ? sDeviceCheck : NULL;
	mutex_unlock(&sPowerLock);
	if (check == NULL)
		return;
	check();
	deliver_device_wake();
}


void
r5_sleep_refuse(char* reason, size_t size, const char* format, ...)
{
	char text[R5_SLEEP_REASON_LENGTH];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);

	INFO("cannot sleep: %s\n", text);
	if (reason[0] == '\0')
		strlcpy(reason, text, size);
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
_user_r5_sleep(uint32 operation, uint32 wakeAfter, uint32 wakeSources,
	char* userReason, size_t size)
{
	if (geteuid() != 0)
		return B_PERMISSION_DENIED;
	if (userReason != NULL && !IS_USER_ADDRESS(userReason))
		return B_BAD_ADDRESS;

	char reason[R5_SLEEP_REASON_LENGTH] = "";
	status_t status;
	switch (operation) {
		case R5_SLEEP_CHECK:
			if (atomic_get(&sBusy) != 0) {
				strlcpy(reason, kBusyReason, sizeof(reason));
				status = B_BUSY;
			} else {
				r5_sleep_state state;
				status = check_sleep(&state, reason, sizeof(reason));
			}
			break;
		case R5_SLEEP_ENTER:
			status = enter_sleep(wakeAfter, wakeSources, reason,
				sizeof(reason));
			break;
		case R5_SLEEP_IS_S0IX:
			status = r5_sleep_uses_s0ix() ? 1 : 0;
			break;
		case R5_SLEEP_RESTART:
		{
			MutexLocker locker(sScreensLock);
			status = r5_sleep_take_restart(&sScreens,
				team_get_current_team_id(), screens_team_gone(), system_time())
				? B_OK : B_NOT_ALLOWED;
			locker.Unlock();
			if (status == B_OK)
				r5_sleep_restart("the screens did not come back");
			break;
		}
		case R5_SLEEP_SCREENS_OFF:
		{
			if (!r5_sleep_uses_s0ix()) {
				status = B_NOT_ALLOWED;
				break;
			}
			MutexLocker locker(sScreensLock);
			r5_sleep_note_off(&sScreens, team_get_current_team_id(),
				system_time());
			status = B_OK;
			break;
		}
		case R5_SLEEP_SCREENS_ON:
		{
			MutexLocker locker(sScreensLock);
			if (r5_sleep_owns_screens(&sScreens, team_get_current_team_id(),
					screens_team_gone())) {
				sScreens.off = false;
			}
			status = B_OK;
			break;
		}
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
