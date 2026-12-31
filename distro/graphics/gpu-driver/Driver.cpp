/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Starts a maker's core under R5's shell and gives programs its node. The settings
	of the screen's driver decide: "gpu_maker_core true". Without that line it is on for
	the cards of r5_gpu_maker.h that say so; today that is none. "gpu false" turns it off
	everywhere. The engines for video stay off until they also say "gpu_maker_video true",
	and after a start with them that did not end well (VideoStart.h).

	Where the core has the screens too (Screen.cpp), the picture of the computer's
	firmware is gone once it starts. So a start that never got as far as a picture is
	not tried again, and the next one has the firmware's. "gpu_maker_screen false"
	leaves the screens alone.

	It has the paths that the screen's driver would give it, so no program sees a
	difference.
	On AMD, R5's own driver and this one are never there together: take() fails when
	R5's own has the card, and on a card where this one is on without a setting R5's own
	never starts. When this one does not start, the processor draws, and Settings says
	why (keep_result()).
*/


#include <errno.h>
#include <fcntl.h>
#include <new>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <Drivers.h>
#include <driver_settings.h>
#include <KernelExport.h>
#include <ksystem_info.h>
#include <safemode.h>

#include <r5_gpu_maker.h>
#include <r5_shutdown.h>
#include <r5_sleep.h>

#include "Driver.h"
#ifdef R5_SCREEN_TEST
#	include "ScreenTest.h"
#endif
#include "Shell.h"
#include "StartTrail.h"
#include "VideoStart.h"

#include <r5_firmware_list.h>
#include <r5_layer_haiku.h>


using R5Shell::Card;
using R5Shell::File;


int32 api_version = B_CUR_DRIVER_API_VERSION;

static gpu_driver_card sFound;
static r5_core_card* sCore;
static Card* sCard;
static bool sSensors;
static bool sVideo;
static bool sScreen;
// the screens for this start only, on a test stick
static bool sScreenOnce;
static bool sDraws;
static bool sCanSleep;
// after the core's steps around sleep
static unsigned long sSleepStackLeft;
static bool sPointer;
static const char* sScreenNode;
// while a start with the screens has not shown a picture
static VideoStart* sScreenStart;
static bool sTrail;
static const char* sDevices[5];
#ifdef R5_SCREEN_TEST
static bool sScreenTest;
#endif
// the least that a program's call left of its stack, with "gpu_debug"
static int32 sStackLeft = INT32_MAX;
// less than this, and the next card may have too little
static const int32 kStackLow = 4096;

// of the 20 seconds that a shutdown has for all of it, so that the card has 10
static const bigtime_t kRestPatience = 5000000;

// what the first start with the screens leaves behind (keep_log())
static const char* const kLog = "/boot/system/var/log/syslog";
static const int32 kLogTurns = 60;
static const bigtime_t kLogPause = 1000000;
static thread_id sLogKeeper = -1;
static sem_id sLogKept = -1;

static const char* const kFolders[] = R5_FIRMWARE_FOLDERS;
static char sVideoMark[B_PATH_NAME_LENGTH];
static char sScreenMark[B_PATH_NAME_LENGTH];


// #pragma mark - settings


/*!	The person asked for the simplest picture there is.
*/
static bool
is_safe_mode()
{
	return get_safemode_boolean(B_SAFEMODE_SAFE_MODE, false)
		|| get_safemode_boolean(B_SAFEMODE_FAIL_SAFE_VIDEO_MODE, false);
}


/*!	What the settings say about the core.
*/
enum Choice {
	kOff,
	kOn,
	kByCard		// nothing: r5_gpu_maker.h knows
};


static Choice
read_choice()
{
	if (is_safe_mode())
		return kOff;
	void* settings = load_driver_settings(kMaker.name);
	if (settings == NULL)
		return kByCard;
	Choice choice = kByCard;
	if (!get_driver_boolean_parameter(settings, "gpu", true, true))
		choice = kOff;
	else if (get_driver_boolean_parameter(settings, "gpu_maker_core", false, false))
		choice = kOn;
	unload_driver_settings(settings);
	return choice;
}


static bool
is_wanted()
{
	Choice choice = read_choice();
	return choice == kOn
		|| (choice == kByCard && gpu_driver_has_default_card());
}


static void
read_settings(R5Shell::Settings& settings)
{
	void* handle = load_driver_settings(kMaker.name);
	settings.driver = kMaker.name;
	settings.render = true;
	settings.available = true;
	settings.release = r5_gpu_maker_is_default(sFound.vendor, sFound.device);
	settings.sensors = get_driver_boolean_parameter(handle, "gpu_sensors", true,
		true);
	settings.debug = get_driver_boolean_parameter(handle, "gpu_debug", false,
		true);
	bool video = r5_gpu_maker_has_video(sFound.vendor, sFound.device);
	sVideo = get_driver_boolean_parameter(handle, "gpu_maker_video", video, true);
	sScreenOnce = get_driver_boolean_parameter(handle, "gpu_maker_screen_once",
		false, false);
	sScreen = kMaker.screen != NULL && get_driver_boolean_parameter(handle,
		"gpu_maker_screen", true, false);
	sPointer = get_driver_boolean_parameter(handle, "hardware_cursor", true,
		true);
#ifdef R5_SCREEN_TEST
	sScreenTest = get_driver_boolean_parameter(handle, "gpu_screen_test", false,
		false);
#endif
	if (handle != NULL)
		unload_driver_settings(handle);
}


// #pragma mark - how the start ended


/*!	In a thread of the kernel: the program that loads this driver may not be allowed
	to write there.
*/
static status_t
keep_result_thread(void* _status)
{
	status_t status = *(status_t*)_status;
	char path[B_PATH_NAME_LENGTH];
	snprintf(path, sizeof(path), R5_GPU_MAKER_FAILED_FILE, kMaker.name);
	if (status == B_OK) {
		unlink(path);
		return B_OK;
	}

	int file = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (file < 0)
		return errno;
	char line[64];
	int length = snprintf(line, sizeof(line), R5_GPU_MAKER_FAILED_WRITE,
		kMaker.vendor, kMaker.ops->name, status);
	bool whole = write(file, line, length) == length;
	close(file);
	return whole ? B_OK : B_IO_ERROR;
}


/*!	Settings, Display says from this why the processor draws.
*/
static void
keep_result(status_t status)
{
	gpu_driver_run(keep_result_thread, &status, "gpu start result");
}


// #pragma mark - the log of a start without a picture


/*!	With the screen black somebody turns the power off, and the lines that say why
	are then still in memory. So the log goes to the disk once a second, until there
	is a picture, a minute at most.
*/
static status_t
keep_log(void* /*data*/)
{
	status_t status = B_TIMED_OUT;
	for (int32 i = 0; i < kLogTurns && status == B_TIMED_OUT; i++) {
		status = acquire_sem_etc(sLogKept, 1, B_RELATIVE_TIMEOUT, kLogPause);
		// The file is a new one when the log was full.
		int file = open(kLog, O_RDONLY | O_CLOEXEC);
		if (file >= 0) {
			fsync(file);
			close(file);
		}
	}
	return B_OK;
}


static void
start_keeping_log()
{
	sLogKept = create_sem(0, "gpu log kept");
	if (sLogKept < 0)
		return;
	sLogKeeper = spawn_kernel_thread(keep_log, "gpu log keeper",
		B_NORMAL_PRIORITY, NULL);
	if (sLogKeeper >= 0)
		resume_thread(sLogKeeper);
}


static void
stop_keeping_log()
{
	if (sLogKept < 0)
		return;
	delete_sem(sLogKept);
	status_t status;
	while (sLogKeeper >= 0
		&& wait_for_thread(sLogKeeper, &status) == B_INTERRUPTED)
		;
	sLogKeeper = -1;
	sLogKept = -1;
}


// #pragma mark - starting and stopping


struct Run {
	status_t			(*function)(void* data);
	void*				data;
	status_t			result;
};


static status_t
run_thread(void* _run)
{
	Run* run = (Run*)_run;
	run->result = run->function(run->data);
	return B_OK;
}


/*!	The core starts and stops in a thread of the kernel. The program whose call
	loads this driver may have used much of its stack, and a signal for it must
	not end a wait in the middle.
*/
status_t
gpu_driver_run(status_t (*function)(void* data), void* data, const char* name)
{
	Run run = { function, data, B_ERROR };
	thread_id thread = spawn_kernel_thread(run_thread, name, B_NORMAL_PRIORITY,
		&run);
	if (thread < 0)
		return thread;
	resume_thread(thread);
	// Its own answer does not come from here: for a thread of another team that
	// has ended already this only says that there is none.
	status_t status;
	while (wait_for_thread(thread, &status) == B_INTERRUPTED)
		;
	return run.result;
}


/*!	False when this start must leave the card alone: the last one with the screens
	showed nothing.
*/
static bool
begin_with_screen()
{
	if (kMaker.screen == NULL)
		return true;
	snprintf(sScreenMark, sizeof(sScreenMark),
		"/boot/system/settings/kernel/drivers/%s_screen_start", kMaker.name);
	sScreenStart = new(std::nothrow) VideoStart(kMaker.name, sScreenMark, kFolders,
		B_COUNT_OF(kFolders), kMaker.firmware, get_haiku_revision(),
		"the maker's screen code");
	if (sScreenStart == NULL)
		return false;
	if (sScreen && !kMaker.screen->can_be_used())
		sScreen = false;
	return sScreenStart->Begin(sScreen) || !sScreen;
}


static status_t
start_thread(void* /*data*/)
{
	if (!begin_with_screen())
		return B_NOT_ALLOWED;
	// Only now: a start that does not happen leaves the steps of the last one alone.
	if (sTrail)
		start_trail_begin(kMaker.name);
	if (lx_layer_start() != 0) {
		gpu_driver_start_is_good();
		return B_NO_MEMORY;
	}

	snprintf(sVideoMark, sizeof(sVideoMark),
		"/boot/system/settings/kernel/drivers/%s_video_start", kMaker.name);
	VideoStart videoStart(kMaker.name, sVideoMark, kFolders,
		B_COUNT_OF(kFolders), kMaker.firmware, get_haiku_revision());

	lx_haiku_stack_fill();
	int answer = kMaker.start(videoStart.Begin(sVideo), sScreen, &sCore);
	dprintf("%s: %lu bytes of the stack left after the start of the core\n",
		kMaker.name, lx_haiku_stack_untouched());
	start_trail_add(answer == R5_CORE_OK ? "R5: the core has started\n"
		: "R5: the core did not start\n");
	// A core that starts has waited for a job on each engine. One that refuses a
	// card has not touched it.
	sDraws = answer == R5_CORE_OK
		&& (kMaker.draws == NULL || kMaker.draws(sCore));
	if (sDraws || answer == R5_CORE_NOT_SUPPORTED)
		videoStart.Done();
	if (answer == R5_CORE_NOT_SUPPORTED)
		gpu_driver_start_is_good();
	if (answer != R5_CORE_OK) {
		sCore = NULL;
		lx_layer_stop();
	}
	return R5Shell::to_status(answer);
}


void
gpu_driver_start_is_good()
{
	// The card counts frames, but the panel can still be dark. So the mark stays, the
	// next start is without the screens, and the log is kept for its whole minute.
	if (sScreenOnce)
		return;
	if (sScreenStart != NULL)
		sScreenStart->Done();
	if (sLogKept >= 0)
		release_sem(sLogKept);
}


static status_t
stop_thread(void* /*data*/)
{
	kMaker.stop(sCore);
	sCore = NULL;
	lx_layer_stop();
	return B_OK;
}


static void
stop_core()
{
	// Nothing else can end the threads of the core, and their code is about to
	// go.
	while (gpu_driver_run(stop_thread, NULL, "gpu core stops") != B_OK)
		snooze(100000);
}


//! The words are those of the PCI bus manager, which Deskbar knows.
static status_t
sleep_check(void* /*cookie*/, char* reason, size_t size)
{
	const char* why = NULL;
	if (!sCanSleep)
		why = "";
	else if (sCard->IsLost())
		why = ": it is off until the next start";
	else if (kMaker.stays_awake != NULL)
		why = kMaker.stays_awake(sCore);
	if (why == NULL)
		return B_OK;
	r5_sleep_refuse(reason, size, "the graphics card %04x:%04x has no driver "
		"that can sleep%s", sFound.vendor, sFound.device, why);
	return B_NOT_SUPPORTED;
}


/*!	Without a picture nobody can use the computer. That goes for a sleep that
	stopped halfway too: the kernel then restarts when it is over.
*/
static void
wake_screen()
{
	if (sScreenNode != NULL && !kMaker.screen->wake())
		r5_sleep_restart("the screens did not come back");
}


/*!	First nothing asks the core for anything any more, neither for the engines nor
	for the screens. Then it does its own steps.
*/
static status_t
sleep_thread(void* _idle)
{
	status_t status = sCard->Sleep();
	if (status != B_OK)
		return status;
	if (sScreenNode != NULL)
		kMaker.screen->sleep();
	lx_haiku_stack_fill();
	int answer = kMaker.sleep(sCore, *(bool*)_idle);
	sSleepStackLeft = lx_haiku_stack_untouched();
	if (answer != R5_CORE_OK) {
		wake_screen();
		sCard->WakeUp();
	}
	return R5Shell::to_status(answer);
}


/*!	Without its engines the card still shows pictures, and programs render in
	software: the shell finds that the card is lost.
*/
static status_t
wake_thread(void* _runs)
{
	*(bool*)_runs = true;
	lx_haiku_stack_fill();
	int answer = kMaker.wake(sCore);
	sSleepStackLeft = lx_haiku_stack_untouched();
	wake_screen();
	sCard->WakeUp();
	return R5Shell::to_status(answer);
}


//! The core needs much of the stack.
static status_t
sleep_or_wake(bool resume, bool idle)
{
	bigtime_t start = system_time();
	status_t status;
	sSleepStackLeft = 0;
	if (resume) {
		// there is no way back, so not without a thread either
		bool runs = false;
		while (true) {
			status = gpu_driver_run(wake_thread, &runs, "gpu wakes");
			if (runs)
				break;
			snooze(100000);
		}
	} else
		status = gpu_driver_run(sleep_thread, &idle, "gpu sleeps");
	dprintf("%s: %s after %" B_PRId64 " ms: %s, %lu bytes of the stack left\n",
		kMaker.name, resume ? "awake" : "to sleep",
		(system_time() - start) / 1000, strerror(status), sSleepStackLeft);
	return status;
}


static status_t
sleep_hook(void* /*cookie*/, bool resume)
{
	return sleep_or_wake(resume, r5_sleep_uses_s0ix());
}


#ifdef R5_SCREEN_TEST
status_t
gpu_driver_test_sleep(bool idle, bigtime_t time, bigtime_t* _down, bigtime_t* _up)
{
	if (!sCanSleep || sCard->IsLost())
		return B_NOT_SUPPORTED;
	bigtime_t start = system_time();
	status_t status = sleep_or_wake(false, idle);
	*_down = system_time() - start;
	*_up = 0;
	if (status != B_OK)
		return status;
	snooze(time);
	start = system_time();
	status = sleep_or_wake(true, idle);
	*_up = system_time() - start;
	return status == B_OK && sCard->IsLost() ? B_ERROR : status;
}


#endif	// R5_SCREEN_TEST


static void
note_rest(const char* what, status_t status)
{
	if (status == B_OK)
		return;
	dprintf("%s: %s: %s\n", kMaker.name, what, strerror(status));
	r5_shutdown_trail(what, false);
}


/*!	In a thread of the kernel that is there for this, which waits 20 seconds at
	most. app_server and other programs still run, so first nobody can get at the
	core any more. A call that does not end gets no more time than its part: the
	card then goes to rest anyway, as without this.
*/
static void
shutdown_hook(bool /*reboot*/, void* /*cookie*/)
{
	bigtime_t start = system_time();
	if (sScreenNode != NULL) {
		note_rest("gpu: a call for the screens does not end",
			kMaker.screen->rest(start + kRestPatience));
	}
	note_rest("gpu: a call of a program does not end",
		sCard->Rest(system_time() + kRestPatience));
	kMaker.rest(sCore);
	char step[64];
	snprintf(step, sizeof(step), "gpu at rest in %" B_PRId64 " ms",
		(system_time() - start) / 1000);
	r5_shutdown_trail(step, false);
}


static status_t
start_card()
{
	R5Shell::Settings settings;
	read_settings(settings);
	lx_layer_log(settings.debug);
	sTrail = settings.debug;
	if (sScreen && settings.debug)
		start_keeping_log();

	status_t status = gpu_driver_run(start_thread, NULL, "gpu core starts");
	if (status != B_OK)
		return status;

	status = r5_register_sleep_check(sleep_check, NULL);
	if (status == B_OK) {
		sCard = new(std::nothrow) Card(sCore, kMaker.ops, settings);
		status = sCard != NULL ? sCard->Init() : B_NO_MEMORY;
		if (status == B_OK) {
			sSensors = settings.sensors;
			start_trail_add("R5: programs can use the card\n");
			if (sScreen)
				sScreenNode = kMaker.screen->start(sFound, sCore,
					sPointer);
			return B_OK;
		}
		delete sCard;
		sCard = NULL;
		r5_unregister_sleep_check(sleep_check, NULL);
	}
	stop_core();
	return status;
}


status_t
init_hardware()
{
	if (is_wanted())
		return B_OK;
	// what an earlier start left says nothing any more
	keep_result(B_OK);
	return B_NOT_ALLOWED;
}


status_t
init_driver()
{
	status_t status = kMaker.take(&sFound);
	if (status == GPU_DRIVER_NOT_ITS_TURN)
		return B_NOT_ALLOWED;
	if (status == B_OK && read_choice() != kOn
		&& !r5_gpu_maker_is_default(sFound.vendor, sFound.device)) {
		// another card of this computer is the one that is on
		kMaker.give_back();
		dprintf("%s: the maker's core is not on for %04x:%04x\n", kMaker.name,
			sFound.vendor, sFound.device);
		return B_NOT_ALLOWED;
	}
	if (status == B_OK) {
		status = lx_haiku_init(kMaker.name) == 0 ? B_OK : B_NO_MEMORY;
		if (status == B_OK) {
			status = start_card();
			if (status != B_OK)
				lx_haiku_exit();
		}
		if (status != B_OK) {
			start_trail_end();
			stop_keeping_log();
			delete sScreenStart;
			sScreenStart = NULL;
			kMaker.give_back();
		}
	}
	if (status != B_OK) {
		dprintf("%s: the maker's core does not run: %s\n", kMaker.name,
			strerror(status));
		keep_result(status);
		return status;
	}
	keep_result(B_OK);

	if (kMaker.rest != NULL
		&& r5_register_shutdown_hook(shutdown_hook, NULL) != B_OK) {
		dprintf("%s: nothing will stop the card at shutdown\n", kMaker.name);
	}

	if (kMaker.sleep != NULL) {
		r5_sleep_pci_device device = { sFound.bus, sFound.slot,
			sFound.function };
		status = r5_register_sleep_hook(kMaker.name, &device, sleep_hook, NULL);
		sCanSleep = status == B_OK;
		if (!sCanSleep) {
			dprintf("%s: the card cannot sleep: %s\n", kMaker.name,
				strerror(status));
		}
	}

	int32 count = 0;
	if (sDraws)
		sDevices[count++] = kMaker.gpu_node;
	if (sSensors)
		sDevices[count++] = kMaker.sensor_node;
	if (sScreenNode != NULL)
		sDevices[count++] = sScreenNode;
#ifdef R5_SCREEN_TEST
	if (sScreenNode != NULL && sScreenTest)
		sDevices[count++] = kScreenTestNode;
#endif
	sDevices[count] = NULL;
	if (sDraws) {
		dprintf("%s: the maker's core draws on %04x:%04x, /dev/%s\n",
			kMaker.name, sFound.vendor, sFound.device, kMaker.gpu_node);
	} else {
		dprintf("%s: the engines of %04x:%04x do not run, programs render in "
			"software\n", kMaker.name, sFound.vendor, sFound.device);
	}
	if (sScreenNode != NULL) {
		dprintf("%s: the maker's core has the screens, /dev/%s\n", kMaker.name,
			sScreenNode);
	} else if (kMaker.screen != NULL)
		dprintf("%s: the picture stays the firmware's\n", kMaker.name);
	return B_OK;
}


//! No file is open any more.
void
uninit_driver()
{
	r5_unregister_shutdown_hook(shutdown_hook, NULL);
	if (sCanSleep)
		r5_unregister_sleep_hook(sleep_hook, NULL);
	sCanSleep = false;
	r5_unregister_sleep_check(sleep_check, NULL);
	delete sCard;
	sCard = NULL;
	sScreenNode = NULL;
	stop_core();
	start_trail_end();
	stop_keeping_log();
	delete sScreenStart;
	sScreenStart = NULL;
	lx_haiku_exit();
	kMaker.give_back();
}


const char**
publish_devices()
{
	return sDevices;
}


// #pragma mark - the node for programs


static status_t
gpu_open(const char* /*name*/, uint32 /*flags*/, void** _cookie)
{
	File* file;
	status_t status = sCard->Open(&file);
	if (status == B_OK)
		*_cookie = file;
	return status;
}


static status_t
gpu_close(void* /*cookie*/)
{
	return B_OK;
}


static status_t
gpu_free(void* cookie)
{
	sCard->Free((File*)cookie);
	return B_OK;
}


/*!	A program's call runs on the stack of its thread in the kernel, which is not
	larger than that of the threads here (Screen.cpp measures those).
*/
static void
note_stack(uint32 op)
{
	const int32 left = lx_haiku_stack_untouched();
	int32 before = atomic_get(&sStackLeft);
	while (left < before) {
		const int32 found = atomic_test_and_set(&sStackLeft, left, before);
		if (found == before) {
			dprintf("%s: a program's call %" B_PRIu32 " left %" B_PRId32
				" bytes of the stack%s\n", kMaker.name, op - R5_GPU_GET_INFO, left,
				left < kStackLow ? ", TOO LITTLE" : "");
			return;
		}
		before = found;
	}
}


static status_t
gpu_control(void* cookie, uint32 op, void* buffer, size_t length)
{
	if (sTrail)
		lx_haiku_stack_fill();
	status_t status = sCard->Control((File*)cookie, op, buffer, length);
	if (sTrail)
		note_stack(op);
	return status;
}


static status_t
no_read(void* /*cookie*/, off_t /*position*/, void* /*buffer*/, size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}


static status_t
no_write(void* /*cookie*/, off_t /*position*/, const void* /*buffer*/,
	size_t* _length)
{
	*_length = 0;
	return B_NOT_ALLOWED;
}


static device_hooks sGpuHooks = {
	gpu_open,
	gpu_close,
	gpu_free,
	gpu_control,
	no_read,
	no_write
};


// #pragma mark - the node for sensors


static status_t
sensor_open(const char* /*name*/, uint32 flags, void** _cookie)
{
	if ((flags & O_ACCMODE) != O_RDONLY)
		return B_NOT_ALLOWED;
	*_cookie = NULL;
	return B_OK;
}


static status_t
sensor_free(void* /*cookie*/)
{
	return B_OK;
}


static status_t
sensor_control(void* /*cookie*/, uint32 op, void* buffer, size_t length)
{
	return sCard->SensorControl(op, buffer, length);
}


static device_hooks sSensorHooks = {
	sensor_open,
	gpu_close,
	sensor_free,
	sensor_control,
	no_read,
	no_write
};


device_hooks*
find_device(const char* name)
{
	device_hooks* hooks = NULL;
	if (strcmp(name, kMaker.gpu_node) == 0)
		hooks = &sGpuHooks;
	else if (sSensors && strcmp(name, kMaker.sensor_node) == 0)
		hooks = &sSensorHooks;
	else if (sScreenNode != NULL && strcmp(name, sScreenNode) == 0)
		hooks = kMaker.screen->hooks;
#ifdef R5_SCREEN_TEST
	else if (sScreenTest && strcmp(name, kScreenTestNode) == 0)
		hooks = &gScreenTestHooks;
#endif
	return hooks;
}
