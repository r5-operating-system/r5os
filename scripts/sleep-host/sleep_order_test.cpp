// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The parts of a sleep that need no hardware (docs/POWER.md, section 6): the
// order of the steps and the way back, the calls with a limit, the answer of a
// processor that comes too late, the clock, the gate in front of a disk, and
// what the programs hear. Start: scripts/test-sleep-order.sh
//
// Of the kernel this is r5_sleep_order.h, r5_sleep_worker.h, r5_sleep_gate.h,
// r5_sleep_drivers.h, r5_pci_window.h, r5_rtc.h, r5_usb.h, usb_disk_wake.h,
// r5_acpi_nvs.h, r5_wake_power.h, r5_sleep_mark.h and r5_sleep_idle.h,
// with stand-ins for the kernel's
// locks, threads and condition variables. It does not run r5_sleep.cpp (which steps there are, writing the
// volumes, stopping the programs, the checks, the mark for the next start),
// r5_suspend.cpp and its assembly, r5_s2idle.cpp, the device manager, or any driver but one
// file of NVMe (nvme/nvme_wake_test.c): not their suspend and resume hooks, not
// how the USB stack adds a device again, and not the lock with which usb_disk keeps
// its requests waiting. Those need QEMU or a computer.

#include <algorithm>
#include <atomic>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

#include <r5_acpi_nvs.h>
#include <r5_hda_settings.h>
#include <r5_pci_window.h>
#include <r5_rtc.h>
#include <r5_sleep_drivers.h>
#include <r5_sleep_gate.h>
#include <r5_sleep_idle.h>
#include <r5_sleep_mark.h>
#include <r5_sleep_order.h>
#include <r5_sleep_request.h>
#include <r5_sleep_worker.h>
#include <r5_usb.h>
#include <r5_wake_power.h>
#include <usb_disk_wake.h>

#include "power_sleep.h"
#include "PowerTell.h"
#include "SleepReason.h"


std::mutex gThreadLock;
std::map<thread_id, host_thread> gThreads;
thread_id gNextThread = 0;
int32 gSpawnFails = 0;
std::mutex gSemLock;
std::map<sem_id, std::shared_ptr<host_sem>> gSems;
sem_id gNextSem = 0;

static int sFailures = 0;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		sFailures++;
}


//	#pragma mark - the order


struct run {
	std::string	log;
	int			fails;
};


template<int kIndex>
static status_t
enter(void* cookie)
{
	run* self = (run*)cookie;
	if (self->fails == kIndex) {
		self->log += '!';
		return B_BUSY;
	}
	self->log += (char)('A' + kIndex);
	return B_OK;
}


template<int kIndex>
static void
leave(void* cookie)
{
	((run*)cookie)->log += (char)('a' + kIndex);
}


static void
test_order()
{
	const r5_sleep_step steps[] = {
		{ "a", &enter<0>, NULL },
		{ "b", &enter<1>, &leave<1> },
		{ "c", &enter<2>, &leave<2> },
		{ "d", &enter<3>, &leave<3> },
		{ "e", &enter<4>, NULL }
	};
	const struct {
		int			fails;
		const char*	log;
	} cases[] = {
		{ -1, "ABCDEdcb" }, { 0, "!" }, { 1, "A!" }, { 2, "AB!b" },
		{ 3, "ABC!cb" }, { 4, "ABCD!dcb" }
	};
	for (const auto& test : cases) {
		run cookie = { "", test.fails };
		int32 failed = 99;
		status_t status = r5_sleep_run_steps(steps, 5, &cookie, NULL,
			&failed);
		char name[64];
		snprintf(name, sizeof(name), "order, failing step %d: %s",
			test.fails, cookie.log.c_str());
		check(cookie.log == test.log && failed == test.fails
			&& status == (test.fails < 0 ? B_OK : B_BUSY), name);
	}
}


static void
test_park()
{
	int32 state = R5_PARK_ASKED;
	check(r5_park_answer(&state) && state == R5_PARK_PARKED,
		"a processor answers in time");
	check(!r5_park_cancel(&state) && state == R5_PARK_PARKED,
		"it parked just before the time was up");

	state = R5_PARK_ASKED;
	check(r5_park_cancel(&state) && state == R5_PARK_CANCELLED,
		"a processor does not answer");
	check(!r5_park_answer(&state) && state == R5_PARK_CANCELLED,
		"it comes late and goes on with its work");

	// Both at once: exactly one of them wins, every time.
	bool ok = true;
	for (int i = 0; i < 2000; i++) {
		int32 race = R5_PARK_ASKED;
		bool parked = false;
		std::thread other([&] { parked = r5_park_answer(&race); });
		bool cancelled = r5_park_cancel(&race);
		other.join();
		ok &= parked != cancelled;
	}
	check(ok, "late answer and time-out at the same time");
}


static void
test_start()
{
	int32 state = R5_PARK_STARTING;
	check(r5_park_start_answer(&state) && state == R5_PARK_RESTORING
		&& !r5_park_start_cancel(&state) && state == R5_PARK_RESTORING,
		"a processor that answered just in time is not reset any more");

	state = R5_PARK_STARTING;
	check(r5_park_start_cancel(&state) && !r5_park_start_answer(&state)
		&& state == R5_PARK_PARKED,
		"a processor starts too late and halts for the second try");
	state = R5_PARK_STARTING;
	check(r5_park_start_answer(&state), "the second try works");

	bool ok = true;
	for (int i = 0; i < 2000; i++) {
		int32 race = R5_PARK_STARTING;
		bool runs = false;
		std::thread other([&] { runs = r5_park_start_answer(&race); });
		bool cancelled = r5_park_start_cancel(&race);
		other.join();
		ok &= runs != cancelled;
	}
	check(ok, "start and time-out at the same time");
}


//	#pragma mark - the clock


static void
test_clock()
{
	const struct {
		const char*	name;
		bool		isGMT;
		int32		zone;
	} cases[] = {
		{ "GMT, east", true, 7200 }, { "GMT, west", true, -18000 },
		{ "local time, east", false, 7200 },
		{ "local time, west", false, -18000 },
		{ "local time, half an hour", false, 19800 }
	};
	for (const auto& test : cases) {
		const uint64 start = 1798000000;
		bigtime_t offset = (bigtime_t)test.zone * 1000000;
		// as rtc_system_to_hw() sets it; the sleep does not write it
		uint64 hardware = start + (test.isGMT ? 0 : test.zone);
		bool ok = true;
		for (int i = 1; i <= 2; i++) {
			hardware += 3600;
			ok &= r5_rtc_hardware_to_utc(hardware, test.isGMT, offset)
				== (bigtime_t)(start + i * 3600) * 1000000;
		}
		char name[64];
		snprintf(name, sizeof(name), "the clock after two sleeps: %s",
			test.name);
		check(ok, name);
	}

	const bigtime_t start = 1798000000LL * 1000000;
	check(r5_rtc_is_after_sleep(r5_rtc_hardware_to_utc(1798003600, true, 0),
		start), "the hardware clock went on during the sleep");
	check(!r5_rtc_is_after_sleep(r5_rtc_hardware_to_utc(0, true, 0), start)
		&& !r5_rtc_is_after_sleep(
			r5_rtc_hardware_to_utc(946684800, false, -18000000000LL), start),
		"a hardware clock that was reset, to 1970 or to 2000, is not believed");
	check(!r5_rtc_is_after_sleep(r5_rtc_hardware_to_utc(1798000000, true, 0),
		start + 400000), "nor one that would set the time back");
}


//	#pragma mark - calls with a limit


static std::atomic<int> sCallsDone;
static std::atomic<int> sUndone;


static status_t
quick_call(r5_sleep_call* call)
{
	sCallsDone++;
	return call->first == NULL ? B_OK : B_BUSY;
}


// does not answer for 300 ms
static status_t
hanging_call(r5_sleep_call* call)
{
	if (call->resume && call->second == NULL) {
		sUndone++;
		return B_OK;
	}
	snooze(300000);
	return B_OK;
}


struct mark_run {
	R5SleepWorkers*	workers;
	bool			thawed;
	int32			late;
};


static status_t
enter_nothing(void*)
{
	return B_OK;
}


static void
thaw(void* cookie)
{
	mark_run* self = (mark_run*)cookie;
	self->thawed = true;
	self->late = self->workers->CountLate();
}


static void
unmark(void* cookie)
{
	static int second;
	((mark_run*)cookie)->workers->Call(&hanging_call, "removing the mark", NULL,
		&second, true, false, 50000);
}


static void
test_calls()
{
	static R5SleepWorkers workers;
	int32 threads = gNextThread;
	check(workers.Prepare(2) == B_OK && gNextThread == threads + 2,
		"two workers");
	int something;
	bool ok = true;
	sCallsDone = 0;
	gSpawnFails = 1000;
		// no thread can be made from here on
	for (int i = 0; i < 100; i++) {
		ok &= workers.Call(&quick_call, "a call", NULL, NULL, false, false,
			5000000) == B_OK;
		ok &= workers.Call(&quick_call, "a call", &something, NULL, false,
			false, 5000000) == B_BUSY;
	}
	check(ok && sCallsDone == 200, "200 calls with the same two workers");

	// A device that does not go to sleep in time, and then does after all
	sUndone = 0;
	bigtime_t start = system_time();
	status_t status = workers.Call(&hanging_call, "a device", NULL, NULL, false,
		true, 50000);
	check(status == B_TIMED_OUT && system_time() - start < 250000
		&& workers.CountLate() == 1, "a call that hangs is left alone");
	sCallsDone = 0;
	check(workers.Call(&quick_call, "a call", NULL, NULL, true, false, 5000000)
			== B_OK && sCallsDone == 1,
		"the next one runs, without a new thread");
	snooze(600000);
	check(sUndone == 1 && workers.CountLate() == 0,
		"the device that slept too late is woken again");
	gSpawnFails = 0;

	// The driver of a device that is late goes away: it waits for this number.
	check(workers.Prepare(2) == B_OK, "two workers again");
	int32 uses = 0;
	status = workers.Call(&quick_call, "a call", NULL, NULL, false, true,
		5000000, &uses);
	check(status == B_OK && atomic_get(&uses) == 0,
		"a call that is back uses nothing");
	sUndone = 0;
	status = workers.Call(&hanging_call, "a device", NULL, NULL, false, true,
		50000, &uses);
	ok = status == B_TIMED_OUT && atomic_get(&uses) == 1 && sUndone == 0;
	while (atomic_get(&uses) != 0)
		snooze(1000);
	check(ok && sUndone == 1,
		"a late call uses its device until it has woken it again");
	while (workers.CountLate() != 0)
		snooze(1000);

	// Every device hangs on the way back: each still gets its call.
	check(workers.Prepare(4) == B_OK, "four workers");
	gSpawnFails = 1000;
	ok = true;
	for (int i = 0; i < 3; i++) {
		ok &= workers.Call(&hanging_call, "waking a device", NULL, &something,
			true, false, 20000) == B_TIMED_OUT;
	}
	ok &= workers.CountLate() == 3;
	ok &= workers.Call(&quick_call, "the last", NULL, NULL, true, false, 5000000)
		== B_OK;
	check(ok, "three devices hang, the fourth is woken");
	check(workers.Prepare(2) != B_OK, "no thread: told before a device stops");
	gSpawnFails = 0;
	snooze(600000);
	check(workers.CountLate() == 0, "and all of them end");

	// The disk does not answer when the mark is removed.
	check(workers.Prepare(1) == B_OK, "a worker for the mark");
	gSpawnFails = 1000;
	const r5_sleep_step steps[] = {
		{ "mark", &enter_nothing, &unmark },
		{ "programs", &enter_nothing, &thaw },
		{ "processor", &enter_nothing, NULL }
	};
	mark_run run = { &workers, false, 0 };
	int32 failed;
	start = system_time();
	status = r5_sleep_run_steps(steps, 3, &run, NULL, &failed);
	check(status == B_OK && run.thawed && run.late == 0
		&& workers.CountLate() == 1
		&& system_time() - start < 250000,
		"the mark cannot be removed: the programs already run");
	gSpawnFails = 0;
	workers.Retire();
	snooze(600000);
	{
		std::lock_guard<std::mutex> lock(gSemLock);
		ok = gSems.empty();
	}
	check(ok && workers.CountLate() == 0, "every worker cleaned up");
}


//	#pragma mark - the programs


static std::atomic<int> sHeard;


static void
quick(BMessage* message)
{
	sHeard++;
	delete message;
}


static void
slow(BMessage* message)
{
	sHeard++;
	snooze(100000);
	delete message;
}


static void
silent(BMessage* message)
{
	sHeard++;
	snooze(700000);
		// longer than anyone waits
	delete message;
}


static void
test_tell()
{
	std::vector<BMessenger> targets;
	BMessage message(kMsgPowerChanged);
	check(power_tell_and_wait(targets, message, 300000) == 0, "no programs");

	sHeard = 0;
	for (int i = 0; i < 4; i++)
		targets.push_back(BMessenger(10 + i, &slow));
	targets.push_back(BMessenger());
	bigtime_t start = system_time();
	int32 late = power_tell_and_wait(targets, message, 300000);
	bigtime_t time = system_time() - start;
	check(late == 0 && sHeard == 4, "four slow programs, one that is gone");
	check(time >= 90000 && time < 250000, "they get ready at the same time");

	sHeard = 0;
	targets.push_back(BMessenger(20, &silent));
	targets.push_back(BMessenger(21, &silent));
	std::vector<BMessenger> lateOnes;
	start = system_time();
	late = power_tell_and_wait(targets, message, 300000, &lateOnes);
	time = system_time() - start;
	check(late == 2 && lateOnes.size() == 2 && lateOnes[0].Team() == 20
		&& sHeard == 6, "two programs do not answer and are named");
	check(time >= 290000 && time < 600000,
		"together they cost the time once");

	sHeard = 0;
	gSpawnFails = 1;
	targets.assign(1, BMessenger(30, &quick));
	check(power_tell_and_wait(targets, message, 300000) == 0 && sHeard == 1,
		"no thread to be had: it hears it all the same");
	snooze(900000);
		// the silent ones are done
}


//	#pragma mark - the power service


static std::string sCalls;
static status_t sCheckStatus;
static const char* sCheckReason = "no driver";
static status_t sEnterStatus;
static bool sIsS0ix;
static uint32 sWakeAfter;
static uint32 sWakeSources;
static std::mutex sCallLock;


static void
note(const char* call)
{
	std::lock_guard<std::mutex> lock(sCallLock);
	sCalls += call;
}


extern "C" status_t
_kern_r5_sleep(uint32 operation, uint32 wakeAfter, uint32 wakeSources,
	char* reason, size_t size)
{
	switch (operation) {
		case R5_SLEEP_CHECK:
			note("check ");
			if (sCheckStatus != B_OK)
				strlcpy(reason, sCheckReason, size);
			return sCheckStatus;
		case R5_SLEEP_ENTER:
			note("enter ");
			sWakeAfter = wakeAfter;
			sWakeSources = wakeSources;
			if (sEnterStatus != B_OK)
				strlcpy(reason, "a disk is busy", size);
			return sEnterStatus;
		case R5_SLEEP_ALLOW:
			note("allow ");
			return B_OK;
		case R5_SLEEP_IS_S0IX:
			return sIsS0ix ? 1 : 0;
		case R5_SLEEP_RESTART:
			note("restart ");
			return B_OK;
		case R5_SLEEP_SCREENS_OFF:
			note("off ");
			return B_OK;
		case R5_SLEEP_SCREENS_ON:
			note("on ");
			return B_OK;
	}
	return B_ERROR;
}


class Listener : public PowerSleepListener {
public:
	virtual void GetSleepWatchers(std::vector<BMessenger>& watchers)
	{
		watchers = programs;
	}

	virtual bool SleepStillWanted(sleep_cause cause)
	{
		return cause != kSleepUnused || !touched;
	}

	virtual void AboutToSleep()
	{
		note("lock ");
	}

	virtual status_t SleepScreens(bool sleep)
	{
		note(sleep ? "dark " : "light ");
		if (sleep)
			return dark;
		if (!once)
			return light;
		once = false;
		return B_TIMED_OUT;
	}

	virtual uint32 WakeSources()
	{
		return R5_WAKE_LID | R5_WAKE_POINTER;
	}

	virtual void DidWake(const BMessage& message, sleep_cause cause)
	{
		lastCause = cause;
		note("wake ");
		std::lock_guard<std::mutex> lock(fLock);
		last = message;
		wakes++;
		fChanged.notify_all();
	}

	bool WaitForWake(int count)
	{
		std::unique_lock<std::mutex> lock(fLock);
		return fChanged.wait_for(lock, std::chrono::seconds(5),
			[&] { return wakes >= count; });
	}

	std::vector<BMessenger> programs;
	BMessage last;
	int wakes = 0;
	status_t dark = B_OK;
	status_t light = B_OK;
	bool once = false;
		// the next "light" gets no answer in time
	bool touched = false;
	sleep_cause lastCause = kSleepAsked;

private:
	std::mutex fLock;
	std::condition_variable fChanged;
};


static void
program(BMessage* message)
{
	if (message->what == kMsgPowerChanged
		&& message->GetInt32("change", 0) == B_POWER_WILL_SLEEP) {
		note("told ");
	}
	delete message;
}


static void
test_service()
{
	Listener listener;
	listener.programs.push_back(BMessenger(40, &program));
	{
		PowerSleep sleep(&listener);
		BString reason;

		sCheckStatus = B_NOT_ALLOWED;
		check(sleep.Start(kSleepAsked, 0, reason) == B_NOT_ALLOWED
			&& strcmp(reason.String(), "no driver") == 0
			&& sCalls == "check " && listener.wakes == 0,
			"cannot sleep: no program hears of it, and the reason");

		sCalls = "";
		sCheckStatus = B_OK;
		check(sleep.Start(kSleepAsked, 7, reason) == B_OK && listener.WaitForWake(1)
			&& sCalls == "check told lock enter wake " && sWakeAfter == 7
			&& sWakeSources == (R5_WAKE_LID | R5_WAKE_POINTER)
			&& listener.last.GetInt32("status", 1) == B_OK,
			"a sleep: check, programs, sleep, wake");

		sCalls = "";
		sEnterStatus = B_BUSY;
		check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(2)
			&& sCalls == "check told lock enter wake "
			&& listener.last.GetInt32("status", 1) == B_BUSY
			&& listener.last.strings["reason"] == "a disk is busy",
			"a sleep that fails: the programs hear that it is over");

		sCalls = "";
		sEnterStatus = B_OK;
		listener.touched = true;
		check(sleep.Start(kSleepUnused, 0, reason) == B_OK
			&& listener.WaitForWake(3) && sCalls == "check told wake "
			&& listener.last.GetInt32("status", 1) == B_CANCELED
			&& listener.lastCause == kSleepUnused,
			"somebody touches the computer while the programs get ready: it "
			"stays awake, and the programs hear so");

		listener.programs.push_back(BMessenger(41, &silent));
		bigtime_t start = system_time();
		status_t first = sleep.Start(kSleepAsked, 0, reason);
		status_t second = sleep.Start(kSleepAsked, 0, reason);
		check(first == B_OK && second == B_BUSY,
			"a second request while the first is under way");
		check(listener.WaitForWake(4)
			&& system_time() - start < 600000,
			"a program that does not answer does not stop it");
		check(sleep.Allow() == B_OK, "allowed again");
	}
	snooze(900000);
}


//!	The screens in S0ix. With S3 test_service() sees no call for them at all.
static void
test_screens()
{
	Listener listener;
	PowerSleep sleep(&listener);
	BString reason;
	sIsS0ix = true;
	sCheckStatus = B_OK;

	sCalls = "";
	sEnterStatus = B_OK;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(1)
		&& sCalls == "check lock off dark enter light on wake "
		&& listener.last.GetInt32("status", 1) == B_OK
		&& listener.last.strings.count("reason") == 0,
		"S0ix: the screens go off after the lock screen, and on after the wake");

	sCalls = "";
	sEnterStatus = B_BUSY;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(2)
		&& sCalls == "check lock off dark enter light on wake "
		&& listener.last.GetInt32("status", 1) == B_BUSY
		&& listener.last.strings["reason"] == "a disk is busy",
		"S0ix, a driver refuses: the screens go on again, and its reason");

	sCalls = "";
	sEnterStatus = B_OK;
	listener.dark = B_ERROR;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(3)
		&& sCalls == "check lock off dark light on wake "
		&& listener.last.GetInt32("status", 1) == B_ERROR
		&& listener.last.strings["reason"] == "the screens do not turn off",
		"S0ix, the screens stay on: no sleep, and it says why");

	sCalls = "";
	listener.dark = B_NOT_SUPPORTED;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(4)
		&& sCalls == "check lock off dark on enter wake "
		&& listener.last.GetInt32("status", 1) == B_OK,
		"S0ix, a graphics driver without this: the kernel decides");

	sCalls = "";
	listener.dark = B_OK;
	listener.light = B_ERROR;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(5)
		&& sCalls == "check lock off dark enter light wake "
		&& listener.last.GetInt32("status", 1) == B_OK
		&& listener.last.strings["reason"] == "the screens did not come back",
		"S0ix, an error after the wake: it slept, and it says so");

	// Only two failed tries of the driver are a reason to restart.
	sCalls = "";
	listener.light = B_DEV_NOT_READY;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(6)
		&& sCalls == "check lock off dark enter light restart wake ",
		"S0ix, the driver has no picture: a restart, once");

	sCalls = "";
	listener.once = true;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(7)
		&& sCalls == "check lock off dark enter light light restart wake ",
		"no answer in time, and then no picture: a restart");

	sCalls = "";
	listener.once = true;
	listener.light = B_OK;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(8)
		&& sCalls == "check lock off dark enter light light on wake "
		&& listener.last.strings.count("reason") == 0,
		"no answer in time, and then a picture: no restart");

	sCalls = "";
	listener.light = B_TIMED_OUT;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(9)
		&& sCalls == "check lock off dark enter light light wake "
		&& listener.last.strings["reason"] == "the screens did not come back",
		"twice no answer in time: the screens may be on, so no restart");

	sCalls = "";
	listener.dark = B_DEV_NOT_READY;
	listener.light = B_DEV_NOT_READY;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK
		&& listener.WaitForWake(10)
		&& sCalls == "check lock off dark light restart wake "
		&& listener.last.strings["reason"] == "the screens do not turn off",
		"no picture after a failure on the way to sleep: a restart, too");

	sCalls = "";
	listener.dark = B_OK;
	sEnterStatus = B_BUSY;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK
		&& listener.WaitForWake(11)
		&& sCalls == "check lock off dark enter light restart wake "
		&& listener.last.GetInt32("status", 1) == B_BUSY
		&& listener.last.strings["reason"] == "a disk is busy",
		"a driver refuses and there is no picture: a restart, too");

	sCalls = "";
	listener.light = B_ERROR;
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK
		&& listener.WaitForWake(12)
		&& sCalls == "check lock off dark enter light wake ",
		"a driver refuses, and another error of the screens: no restart");
	sEnterStatus = B_OK;
	sIsS0ix = false;
}


static void
test_recover()
{
	BString reason;
	sCheckStatus = B_OK;
	sEnterStatus = B_OK;
	for (int i = 0; i < 3; i++) {
		sIsS0ix = i != 0;
		sCalls = "";
		Listener listener;
		listener.light = i == 2 ? B_DEV_NOT_READY : B_OK;
		{
			PowerSleep sleep(&listener);
			sleep.Recover();
		}
		check(sCalls == (i == 0 ? "" : i == 1 ? "light on " : "light restart "),
			i == 0
			? "the service starts without S0ix: the screens are left alone"
			: i == 1 ? "the service starts with S0ix: screens on, once"
			: "no picture then: it asks, and the kernel knows whether the "
				"service before it turned the screens off");
	}

	sIsS0ix = true;
	sCalls = "";
	Listener listener;
	PowerSleep sleep(&listener);
	sleep.Recover();
	check(sleep.Start(kSleepAsked, 0, reason) == B_OK && listener.WaitForWake(1)
		&& (sCalls == "light on check lock off dark enter light on wake "
			|| sCalls == "check light on lock off dark enter light on wake "),
		"a sleep right after the start waits until the screens are on");
	sIsS0ix = false;
}


//	#pragma mark - the mark, and a restart without a picture


static void
test_mark()
{
	static const struct {
		const char*	mark;
		const char*	reason;
	} kCases[] = {
		{ "sleeping\n", NULL },
		{ "sleeping", NULL },
		{ "", NULL },
		{ "\n", NULL },
		{ "the screens did not come back\n", "the screens did not come back" },
		{ "cut off", "cut off" },
		{ "one\ntwo\n", "one" },
		{ "bad\x01text\n", NULL },
		{ "bad\xfftext\n", NULL }
	};
	char reason[R5_SLEEP_REASON_LENGTH];
	for (size_t i = 0; i < B_COUNT_OF(kCases); i++) {
		bool found = r5_sleep_mark_reason(kCases[i].mark,
			strlen(kCases[i].mark), reason, sizeof(reason));
		check(found == (kCases[i].reason != NULL)
			&& (!found || strcmp(reason, kCases[i].reason) == 0),
			"the reason in the mark");
	}
	char exact[8];
	check(r5_sleep_mark_reason("1234567\n", 8, exact, sizeof(exact))
		&& !r5_sleep_mark_reason("12345678\n", 9, exact, sizeof(exact))
		&& exact[0] == '\0', "a reason that is too long is none");
	check(r5_sleep_mark_reason("abcdef", 3, reason, sizeof(reason))
		&& strcmp(reason, "abc") == 0, "it stops at the end of what was read");

	r5_sleep_screens screens = {};
	check(!r5_sleep_take_restart(&screens, 0, true, 0),
		"the screens were not turned off: no restart, for nobody");
	r5_sleep_note_over(&screens, 12, 1000000);
	check(!screens.off, "a sleep with the screens on changes nothing");
	r5_sleep_note_off(&screens, 12, 1000000);
	check(!r5_sleep_take_restart(&screens, 13, false, 2000000)
		&& screens.off, "another program asks: no restart");
	check(r5_sleep_take_restart(&screens, 12, false, 2000000),
		"the one that turned them off: a restart, also without a sleep");
	check(!r5_sleep_take_restart(&screens, 12, false, 2000000),
		"but only once");
	r5_sleep_note_off(&screens, 12, 1000000);
	check(r5_sleep_take_restart(&screens, 13, true, 2000000),
		"its successor, when it is gone: a restart");
	r5_sleep_note_off(&screens, 12, 1000000);
	r5_sleep_note_over(&screens, 13, 500000000);
	check(screens.time == 1000000, "the sleep of another program");
	r5_sleep_note_over(&screens, 12, 500000000);
	check(r5_sleep_take_restart(&screens, 12, false,
		500000000 + kSleepRestartLimit),
		"the time counts from the end of the sleep, however long that was");
	r5_sleep_note_off(&screens, 12, 1000000);
	check(!r5_sleep_take_restart(&screens, 12, false,
			1000001 + kSleepRestartLimit)
		&& !r5_sleep_take_restart(&screens, 12, false, 1000001),
		"later than that: no restart, and no second chance");
	r5_sleep_note_off(&screens, 12, 1000000);
	check(r5_sleep_owns_screens(&screens, 12, false)
		&& r5_sleep_owns_screens(&screens, 13, true)
		&& !r5_sleep_owns_screens(&screens, 13, false),
		"who may say that they are on again");

	// what the person reads after it
	static const char* const kPicture = "The picture did not come back, so the "
		"computer restarted. An administrator can turn sleep on again on the "
		"Power page in Settings.";
	char refusal[R5_SLEEP_REASON_LENGTH];
	snprintf(refusal, sizeof(refusal), R5_SLEEP_RESTARTED_REASON,
		"the screens did not come back");
	char name[128];
	const char* text = sleep_reason_text(refusal, name, sizeof(name));
	check(text != NULL && strcmp(text, kPicture) == 0,
		"sleep is refused after a restart: the sentence says why");
	sCheckStatus = B_NOT_ALLOWED;
	sCheckReason = refusal;
	BString off;
	PowerSleep::GetOffReason(off);
	check(strcmp(sleep_off_text(off.String()), kPicture) == 0,
		"\"Sleep is off\" says it, too");
	check(strncmp(sleep_off_text("sleep is off in the settings"),
			"The computer did not wake up", 28) == 0
		&& strncmp(sleep_off_text("the computer did not wake up the last time; "
			"an administrator has to turn sleep on again"),
			"The computer did not wake up", 28) == 0,
		"and otherwise that the computer did not wake up");
	sCheckStatus = B_OK;
	sCheckReason = "no driver";
}


//	#pragma mark - when it sleeps by itself


/*!	A computer that asks SleepDecision every 5 seconds, as the service does. */
struct Day {
	SleepDecision	decision;
	sleep_facts		facts = {};
	bigtime_t		input = 0;
	int				sleeps = 0;
	int				off = 0;
	int				on = 0;
	sleep_cause		cause = kSleepAsked;

	Day()
	{
		facts.sleepWorks = true;
		facts.minutes = 15;
		facts.lid = kLidSleep;
	}

	void Take(sleep_step step)
	{
		if (step == kStepSleep)
			sleeps++;
		else if (step == kStepDisplayOff) {
			off++;
			decision.LidTurnedOff();
		} else if (step == kStepDisplayOn)
			on++;
	}

	// Stops at the first sleep.
	void Run(int seconds)
	{
		int before = sleeps;
		for (int i = 0; i < seconds && sleeps == before; i += 5) {
			facts.now += 5000000;
			facts.idle = facts.now - input;
			Take(decision.Tick(facts, &cause));
		}
	}

	void Touch() { input = facts.now; }

	void CloseLid() { Take(decision.CloseLid(facts)); }

	void SleepAndWake(int seconds, bool slept = true)
	{
		decision.Started(facts.now);
		facts.now += (bigtime_t)seconds * 1000000;
		decision.Ended(facts.now, slept, facts.lid);
	}
};


static void
test_decision()
{
	{
		Day day;
		day.Run(895);
		check(day.sleeps == 0, "not used for 14:55: awake");
		day.Run(5);
		check(day.sleeps == 1 && day.cause == kSleepUnused,
			"not used for 15 minutes: sleep");
		day.SleepAndWake(8 * 3600);
		day.Run(895);
		check(day.sleeps == 1, "after a wake the time starts again");
		day.Run(5);
		check(day.sleeps == 2, "woken and nobody there: sleep again");
		day.SleepAndWake(1, false);
		day.Run(895);
		check(day.sleeps == 2, "a driver refused: not asked every 5 seconds");
		day.Run(5);
		check(day.sleeps == 3, "but after 15 minutes again");
	}
	{
		Day day;
		day.facts.minutes = 0;
		day.Run(86400);
		check(day.sleeps == 0, "Never");
		day.facts.minutes = 15;
		day.facts.sleepWorks = false;
		day.Run(86400);
		day.CloseLid();
		check(day.sleeps == 0 && day.off == 1,
			"sleep does not work: awake, and the lid turns the display off");
	}
	{
		Day day;
		day.facts.held = true;
		day.Run(7200);
		check(day.sleeps == 0 && day.decision.HeldBack(day.facts)
			&& !day.decision.HeldBack(day.facts),
			"a copy of two hours: awake, said once");
		day.facts.held = false;
		day.Run(895);
		check(day.sleeps == 0, "the time starts at the end of the copy");
		day.Run(5);
		check(day.sleeps == 1, "and then it sleeps");
	}
	{
		Day day;
		day.facts.minutes = 30;
		day.Run(1200);
		day.decision.Used(day.facts.now);
		day.facts.minutes = 15;
		day.Run(895);
		check(day.sleeps == 0, "unplugged after 20 minutes: 15 more");
		day.Run(5);
		check(day.sleeps == 1, "and then it sleeps");
	}
	{
		Day day;
		day.Run(900);
		bigtime_t start = day.facts.now;
		day.decision.Started(start);
		check(day.decision.StillWanted(kSleepUnused, start + 3000000,
				903000000)
			&& !day.decision.StillWanted(kSleepUnused, start + 3000000,
				1000000),
			"a key while the programs get ready stops it");
		check(day.decision.StillWanted(kSleepAsked, start + 3000000, 0),
			"but not when somebody asked for it");
		sleep_cause cause;
		check(day.decision.Tick(day.facts, &cause) == kStepNone
			&& !day.decision.IsPress(start + 3000000),
			"nothing new while it is under way");
	}
	{
		Day day;
		day.Touch();
		day.facts.held = true;
		day.CloseLid();
		check(day.sleeps == 1, "the lid sleeps, also while something plays");
		day.decision.Started(day.facts.now);
		check(day.decision.StillWanted(kSleepLid, day.facts.now, 0),
			"the lid is still closed");
		day.decision.OpenLid();
		check(!day.decision.StillWanted(kSleepLid, day.facts.now, 0),
			"the lid opened again at once: awake");
	}
	{
		Day day;
		day.CloseLid();
		day.SleepAndWake(3600);
		check(!day.decision.IsPress(day.facts.now + 500000)
			&& day.decision.IsPress(day.facts.now + 2500000),
			"the press that woke it is no press");
		day.Run(25);
		check(day.sleeps == 1, "woken with the lid closed: awake at first");
		day.Run(5);
		check(day.sleeps == 2 && day.cause == kSleepLid,
			"after 30 seconds it sleeps again");
		day.SleepAndWake(3600);
		day.Run(10);
		day.Touch();
		day.Run(600);
		check(day.sleeps == 2, "but not when somebody types");
	}
	{
		Day day;
		day.CloseLid();
		day.SleepAndWake(3600);
		day.decision.OpenLid();
		day.Run(600);
		check(day.sleeps == 1, "woken by the lid: awake");
	}
	{
		Day day;
		day.facts.externalDisplay = true;
		day.CloseLid();
		for (int i = 0; i < 100; i++) {
			day.Run(60);
			day.Touch();
		}
		check(day.sleeps == 0 && day.decision.NeedsDisplays(),
			"the lid closed with an external display: awake");
		day.facts.externalDisplay = false;
		day.Run(5);
		check(day.sleeps == 1 && day.cause == kSleepLid,
			"the display pulled out: sleep");
	}
	{
		Day day;
		day.facts.externalDisplay = true;
		day.facts.lid = kLidDisplayOff;
		day.CloseLid();
		day.Run(600);
		check(day.off == 0, "the lid only turns the display off: not with an "
			"external display");
		day.facts.externalDisplay = false;
		day.Run(5);
		check(day.sleeps == 0 && day.off == 1,
			"the display pulled out: the display goes off");
		day.Run(60);
		check(day.off == 1 && day.on == 0, "once");
		day.facts.externalDisplay = true;
		day.Run(60);
		check(day.on == 1 && day.off == 1,
			"connected again: the display goes on, once");
		day.facts.externalDisplay = false;
		day.Run(5);
		check(day.off == 2, "and off again without it");
		day.facts.sleepWorks = false;
		day.facts.externalDisplay = true;
		day.Run(5);
		day.facts.externalDisplay = false;
		day.Run(5);
		check(day.on == 2 && day.off == 3, "the same when sleep does not work");
		day.off = 0;
		day.facts.sleepWorks = true;
		day.facts.lid = kLidNothing;
		day.Touch();
		day.decision.OpenLid();
		day.CloseLid();
		day.Run(600);
		check(day.sleeps == 0 && day.off == 0, "Do nothing");
	}
	{
		Day day;
		day.decision.SetLid(true);
		day.Run(600);
		check(day.sleeps == 0 && day.off == 0,
			"started with the lid closed: awake");
	}
	for (int slept = 0; slept < 2; slept++) {
		Day day;
		day.facts.lid = kLidDisplayOff;
		day.decision.Started(day.facts.now);
		day.CloseLid();
		day.Run(5);
		check(day.off == 0, "the lid closed while a sleep is prepared: waits");
		day.facts.now += 1000000;
		day.decision.Ended(day.facts.now, slept != 0, day.facts.lid);
		day.Run(5);
		check(day.off == 1 && day.sleeps == 0, slept != 0
			? "after the wake the display goes off"
			: "that sleep was refused: the display goes off");
	}
	{
		Day day;
		day.decision.Started(day.facts.now);
		day.CloseLid();
		day.decision.Ended(day.facts.now, false, day.facts.lid);
		day.Run(5);
		check(day.sleeps == 1 && day.cause == kSleepLid,
			"the same with a lid that sleeps: asked again for the lid");
	}
	{
		Day day;
		day.facts.externalDisplay = true;
		day.CloseLid();
		day.Run(900);
		day.SleepAndWake(3600);
		day.Touch();
		day.Run(60);
		check(day.sleeps == 1, "woken with an external display: awake");
		day.facts.externalDisplay = false;
		day.Run(5);
		check(day.sleeps == 2 && day.cause == kSleepLid,
			"pulled out after that wake: sleep");
	}
}


/*!	Whether a refusal is told on a tick, \a seconds after it, when the last input
	was \a idle seconds ago.
*/
static bool
is_told(const SleepNotice& notice, int seconds, int idle, bool lidClosed)
{
	return notice.IsDue(1000000000 + (bigtime_t)seconds * 1000000,
		(bigtime_t)idle * 1000000, lidClosed);
}


static void
test_notice()
{
	const bigtime_t start = 1000000000;
	SleepNotice notice;
	check(!is_told(notice, 0, 0, false), "nothing refused: nothing to tell");

	notice.Refused(kSleepAsked, start);
	check(is_told(notice, 0, 600, true),
		"asked for and refused: told at once");
	notice.Clear();
	check(!notice.IsPending() && !is_told(notice, 5, 1, false), "and once");

	notice.Refused(kSleepUnused, start);
	check(!is_told(notice, 0, 900, false) && !is_told(notice, 600, 1500, false),
		"nobody uses the computer: it waits");
	// refused again every 15 minutes, for a night
	int told = 0;
	for (int minute = 15; minute <= 480; minute += 15) {
		notice.Refused(kSleepUnused, start + (bigtime_t)minute * 60000000);
		if (is_told(notice, minute * 60, (minute + 15) * 60, false))
			told++;
	}
	check(told == 0 && notice.IsPending(),
		"refused again and again for a night: still nothing on screen");
	check(is_told(notice, 480 * 60 + 100, 2, false),
		"the first input in the morning: told");
	notice.Clear();
	check(!is_told(notice, 480 * 60 + 105, 1, false), "one for that night");

	notice.Refused(kSleepLid, start);
	check(!is_told(notice, 60, 70, true) && is_told(notice, 60, 70, false),
		"refused for the lid: told when it is open");
	check(is_told(notice, 60, 5, true),
		"or when somebody works with it closed");
}


static void
test_reasons()
{
	static const struct {
		const char*	reason;
		const char*	text;
		const char*	name;
	} kCases[] = {
		{ "the USB device \"USB disk\" cannot sleep (driver ugen)",
			"\"%name%\" cannot sleep.", "USB disk" },
		{ "the USB device \"A \"B\" C\" cannot sleep (driver a b)",
			"\"%name%\" cannot sleep.", "A \"B\" C" },
		{ "the USB device \"Stick\" is a disk and something else, which cannot "
			"sleep (driver usb_hid)", "\"%name%\" cannot sleep.", "Stick" },
		{ "the graphics card 1002:15e7 (3:0.0) has no driver that can sleep: "
			"radeon_hd", "The graphics card cannot sleep.", "" },
		{ "the graphics card 8086:9b41 (0:2.0) has no driver that can sleep",
			"The graphics card cannot sleep.", "" },
		{ "the device 8086:02e8 (0:21.0) has no driver that can sleep: pch_i2c",
			"The driver %name% cannot sleep.", "pch_i2c" },
		{ "the device 8086:02e8 (0:21.0) has no driver that can sleep",
			"A device in this computer has no driver that can sleep.", "" },
		{ "the driver drivers/disk/mmc_disk/driver_v1 cannot sleep",
			"The driver %name% cannot sleep.",
			"drivers/disk/mmc_disk/driver_v1" },
		{ "the disk \"Data\" could not be written: I/O error",
			"The disk \"%name%\" could not be written.", "Data" },
		{ "the disk \"Data\" did not finish writing",
			"The disk \"%name%\" did not finish writing.", "Data" },
		{ "the virtual memory is on the disk \"Data\"",
			"The virtual memory is on the disk \"%name%\".", "Data" },
		{ "the thread sh (812) did not stop", "A program did not stop in time.",
			"" },
		{ "the program of a network share or an archive (77) is still busy",
			"A network share or an archive is still busy.", "" },
		{ "the processor did not go to sleep: Operation timed out",
			"The processor did not go to sleep.", "" },
		{ "the screens do not turn off", "The screens do not turn off.", "" },
		{ "nvme_disk did not go to sleep: Device timeout",
			"The driver %name% did not go to sleep.", "nvme_disk" },
		{ "no threads for the devices: No memory", NULL, "" },
		{ "", NULL, "" }
	};
	for (size_t i = 0; i < sizeof(kCases) / sizeof(kCases[0]); i++) {
		char name[128];
		const char* text = sleep_reason_text(kCases[i].reason, name,
			sizeof(name));
		bool ok = text == NULL ? kCases[i].text == NULL
			: kCases[i].text != NULL && strcmp(text, kCases[i].text) == 0
				&& strcmp(name, kCases[i].name) == 0;
		check(ok, kCases[i].reason);
	}
	char tiny[8];
	const char* text = sleep_reason_text("the disk \"A long name\" did not "
		"finish writing", tiny, sizeof(tiny));
	check(text != NULL && strcmp(tiny, "A long ") == 0, "a long name is cut");
}


//	#pragma mark - the gate


struct gate_test {
	R5SleepGate			gate;
	std::atomic<bool>	stop{false};
	std::atomic<bool>	asleep{false};
	std::atomic<int>	inside{0};
	std::atomic<int>	passed{0};
	std::atomic<int>	wrong{0};
};


static void
gate_user(gate_test* test)
{
	while (!test->stop) {
		{
			R5SleepGateLocker locker(test->gate);
			test->inside++;
			if (test->asleep)
				test->wrong++;
			std::this_thread::yield();
			if (test->asleep)
				test->wrong++;
			test->inside--;
			test->passed++;
		}
		std::this_thread::yield();
	}
}


static void
test_gate()
{
	gate_test test;
	test.gate.Init("gate");

	// Close() waits for who is inside.
	std::atomic<bool> closed{false};
	test.gate.Enter();
	std::thread closer([&] { test.gate.Close(); closed = true; });
	snooze(50000);
	check(!closed, "the gate waits for a request that is inside");
	test.gate.Leave();
	closer.join();
	check(closed, "the gate closes after it");

	// Another thread opens it than the one that closed it.
	std::atomic<bool> entered{false};
	std::thread user([&] {
		test.gate.Enter();
		entered = true;
		test.gate.Leave();
	});
	snooze(50000);
	check(!entered, "a request waits at a closed gate");
	test.gate.Open();
	user.join();
	check(entered, "and goes on when it opens");

	std::vector<std::thread> users;
	for (int i = 0; i < 4; i++)
		users.emplace_back(gate_user, &test);
	for (int i = 0; i < 200; i++) {
		std::thread([&] {
			test.gate.Close();
			if (test.inside != 0)
				test.wrong++;
			test.asleep = true;
		}).join();
		snooze(200);
		std::thread([&] {
			test.asleep = false;
			test.gate.Open();
		}).join();
		const int before = test.passed;
		bigtime_t end = system_time() + 5000000;
		while (test.passed == before && system_time() < end)
			std::this_thread::yield();
		if (test.passed == before)
			test.wrong++;
	}
	test.stop = true;
	for (std::thread& thread : users)
		thread.join();
	check(test.wrong == 0, "200 sleeps with four users: nobody inside, "
		"nobody left waiting");
	test.gate.Uninit();
}


//	#pragma mark - a USB disk after the wake


struct unit {
	std::vector<status_t>	answers;
		// the last one goes on
	bigtime_t				each = 1000;
		// how long an answer takes
	size_t					asked = 0;
};


/*!	Runs usb_disk_wait_ready() with a clock of its own, for 15 seconds as
	usb_disk does. \a took is the time on that clock.
*/
static status_t
wait_ready(unit& self, bigtime_t& took)
{
	bigtime_t now = 5000;
	status_t status = usb_disk_wait_ready(
		[&]() {
			now += self.each;
			size_t index = self.asked++;
			return self.answers[std::min(index, self.answers.size() - 1)];
		},
		[&]() { now += 100000; }, [&]() { return now; }, 15000000 + now);
	took = now - 5000;
	return status;
}


static void
test_usb_disk()
{
	bigtime_t took;
	unit ready = { { B_OK } };
	check(wait_ready(ready, took) == B_OK && ready.asked == 1,
		"usb: a disk that is ready is asked once");
	unit slow = { { B_BUSY, B_BUSY, B_BUSY, B_OK } };
	check(wait_ready(slow, took) == B_OK && slow.asked == 4,
		"usb: a disk that starts up is waited for");
	unit empty = { { B_DEV_NO_MEDIA } };
	check(wait_ready(empty, took) == B_DEV_NO_MEDIA && took < 1200000,
		"usb: a reader without its card is not waited for");
	unit late = { { B_DEV_NO_MEDIA, B_DEV_NO_MEDIA, B_OK } };
	check(wait_ready(late, took) == B_OK,
		"usb: a reader that first has to look for its card gets a moment");
	unit gone = { { B_BUSY, B_CANCELED } };
	check(wait_ready(gone, took) == B_CANCELED && gone.asked == 2,
		"usb: a disk that is pulled out ends the wait");
	unit never = { { B_BUSY } };
	check(wait_ready(never, took) == B_BUSY && took > 14800000
		&& took < 15200000, "usb: a disk that is never ready has 15 seconds");
		// (and the pause before the last try)
	unit mute = { { B_TIMED_OUT }, 10000000 };
	check(wait_ready(mute, took) == B_TIMED_OUT && mute.asked == 1,
		"usb: no new try when it can take longer than what is left");

	int reads = 0;
	auto start = [&](status_t status, uint64 number) {
		return [&reads, status, number](uint64& hash) {
			reads++;
			hash = number;
			return status;
		};
	};
	check(usb_disk_compare(true, true, 7, start(B_OK, 7)) == B_OK,
		"usb: the same disk");
	check(usb_disk_compare(true, true, 7, start(B_OK, 8))
		== B_DEV_MEDIA_CHANGED, "usb: another start is another disk");
	check(usb_disk_compare(true, true, 7, start(B_IO_ERROR, 7)) == B_IO_ERROR,
		"usb: a start that cannot be read is not called another disk");
	reads = 0;
	check(usb_disk_compare(false, true, 7, start(B_OK, 7))
		== B_DEV_MEDIA_CHANGED && reads == 0, "usb: another size");
	check(usb_disk_compare(true, false, 0, start(B_OK, 8)) == B_OK
		&& reads == 0, "usb: a start that was not known is not compared");

	std::string log;
	std::vector<status_t> units = { B_OK, B_DEV_NO_MEDIA, B_OK };
	auto wakeUnits = [&]() {
		log.clear();
		return usb_disk_wake_units((int32)units.size(),
			[&](int32 i) { log += (char)('0' + i); return units[i]; },
			[&]() { log += 'r'; }, [&]() { log += 'a'; });
	};
	check(wakeUnits() == B_DEV_NO_MEDIA && log == "01ra",
		"usb: a reader whose card is gone is removed, then added again");
	units = { B_OK, B_OK };
	check(wakeUnits() == B_OK && log == "01", "usb: a reader that is the same "
		"stays");

	// A buffer with something old behind the string, as over xHCI
	uint8 answer[255];
	memset(answer, 0xa5, sizeof(answer));
	answer[0] = 6;
	answer[1] = 3;
	check(r5_usb_string_length(answer, sizeof(answer)) == 6,
		"usb: a string is as long as it says itself");
	check(r5_usb_string_length(answer, 4) == 4,
		"usb: and not longer than the buffer");
	check(r5_usb_string_length(answer, 1) == 0,
		"usb: half a header is no string");
	answer[1] = 2;
	check(r5_usb_string_length(answer, sizeof(answer)) == 0,
		"usb: another descriptor is no string");
	answer[0] = 0;
	answer[1] = 3;
	check(r5_usb_string_length(answer, sizeof(answer)) == 0,
		"usb: a string without a length is none");

	const uint8 name[] = { 20, 3, ' ', 0, 'A', 0, '"', 0, '\n', 0, ' ', 0,
		0xe9, 0, 0xac, 0x20, ' ', 0, 'x' };
	char text[64];
	check(r5_usb_string_to_text(name, sizeof(name), text, sizeof(text)) == 7
		&& strcmp(text, "A \xc3\xa9\xe2\x82\xac") == 0,
		"usb: a name without quotes, line breaks and outer spaces");
	check(r5_usb_string_to_text(name, sizeof(name), text, 5) == 4
		&& strcmp(text, "A \xc3\xa9") == 0,
		"usb: a name that is too long ends between two letters");
	check(r5_usb_string_to_text(name, 2, text, sizeof(text)) == 0
		&& text[0] == '\0', "usb: no name");
}


//	#pragma mark - the device tree


struct tree_node {
	const char*				name;
	bool					suspend;
	bool					resume;
	bool					initialized;
	std::vector<tree_node>	children;
};


struct test_tree {
	typedef const tree_node Node;

	Node* FirstChild(Node* node) const
	{
		return node->children.empty() ? NULL : &node->children[0];
	}

	Node* NextChild(Node* node, Node* child) const
	{
		return child == &node->children.back() ? NULL : child + 1;
	}

	const char* Name(Node* node) const { return node->name; }
	bool IsInitialized(Node* node) const { return node->initialized; }
	bool HasSuspend(Node* node) const { return node->suspend; }
	bool HasResume(Node* node) const { return node->resume; }

	void Refuse(Node* node)
	{
		refusals += node->name;
		refusals += '\n';
	}

	std::string	refusals;
};


// a node without hooks, one with both, and one whose driver is not loaded
static tree_node
layer(const char* name, std::vector<tree_node> children = {})
{
	return { name, false, false, true, children };
}


static tree_node
sleeps(const char* name, std::vector<tree_node> children = {})
{
	return { name, true, true, true, children };
}


static tree_node
unused(const char* name, std::vector<tree_node> children = {})
{
	return { name, false, false, false, children };
}


static const char* const kACPI = "bus_managers/acpi/driver_v1";
static const char* const kPCI = "bus_managers/pci/driver_v1";
static const char* const kLegacy = "bus_managers/pci/legacy_v1";
static const char* const kUSB = "bus_managers/usb/device/driver_v1";
static const char* const kVirtio = "bus_managers/virtio/device/v1";


static tree_node
scsi_disk()
{
	return layer("bus_managers/scsi/bus/driver_v1", {
		layer("bus_managers/scsi/device/driver_v1", {
			layer("drivers/disk/scsi/scsi_disk/driver_v1") }) });
}


static tree_node
virtio(tree_node driver)
{
	return layer(kPCI, { sleeps("busses/virtio/virtio_pci/driver_v1", {
		sleeps("busses/virtio/virtio_pci/device/v1", {
			sleeps(kVirtio, { driver }) }) }) });
}


//!	What is below an I2C controller, with \a driver on the one device there.
static tree_node
i2c_bus(tree_node driver)
{
	return sleeps("busses/i2c/pch_i2c/device/v1", {
		layer("bus_managers/i2c/bus/driver_v1", {
			layer("bus_managers/i2c/device/driver_v1", { driver }) }) });
}


/*!	The tree as the drivers register it, read from their register_node()
	calls: \a acpi and \a pci are the devices of the computer.
*/
static tree_node
computer(std::vector<tree_node> acpi, std::vector<tree_node> pci)
{
	return layer("system/devices_root/driver_v1", {
		layer("system/devices_generic/driver_v1"),
		layer("bus_managers/isa/root/driver_v1"),
		layer("generic/smbios/driver_v1"),
		layer("bus_managers/acpi/root/driver_v1", {
			layer(kACPI, { sleeps("drivers/power/acpi_button/driver_v1") }),
				// the button of the FADT
			layer(kACPI, { layer(kACPI, acpi) }) }),
				// _SB_, with the PCI root bridge below it
		layer("busses/pci/x86/driver_v1", {
			layer("bus_managers/pci/root/driver_v1", pci) }) });
}


static tree_node
qemu()
{
	return computer({
		layer(kACPI, { layer(kACPI) }),
			// the ISA bridge and the keyboard controller
		unused(kACPI),
		layer(kACPI, { sleeps("drivers/power/acpi_button/driver_v1") })
	}, {
		layer(kPCI),
			// host bridge; the graphics card and the network card have an
			// old-style driver
		layer(kPCI),
		layer(kPCI, { layer(kLegacy, { layer(kLegacy) }) }),
		layer(kPCI, { sleeps("drivers/disk/nvme_disk/driver_v1") }),
		virtio(sleeps("drivers/disk/virtual/virtio_block/driver_v1")),
		virtio(sleeps("drivers/network/virtio_net/driver_v1")),
		layer(kPCI, { sleeps("busses/usb/xhci/pci/driver_v1", {
			sleeps("busses/usb/xhci/device_v1", {
				layer(kUSB, {
					layer(kUSB),
					layer(kUSB, {
						sleeps("drivers/disk/usb_disk/driver_v1") }),
					layer(kUSB, {
						layer("drivers/network/usb_ecm/driver_v1") }) })
			}) }) }),
		layer(kPCI, { sleeps("busses/scsi/ahci/driver_v1", {
			sleeps("busses/scsi/ahci/sim/driver_v1", { scsi_disk() }) }) }),
		unused(kPCI)
	});
}


static void
test_tree_walk()
{
	test_tree tree;
	tree_node machine = qemu();
	int32 hooks = r5_sleep_walk_drivers(tree, &machine);
	check(tree.refusals.empty(), "tree: every driver of the QEMU test machine "
		"can sleep");
	check(hooks == 16, "tree: and its hooks are all counted");

	// a laptop: what may stay without hooks, and what may not
	machine = computer({
		layer(kACPI, {
			layer("drivers/power/acpi_embedded_controller/driver_v1") }),
		layer(kACPI, { layer("drivers/power/acpi_battery/driver_v1") }),
		layer(kACPI, { layer("drivers/power/acpi_ac/driver_v1") }),
		layer(kACPI, { sleeps("drivers/power/acpi_lid/driver_v1") }),
		layer(kACPI, { layer("drivers/power/acpi_thermal/driver_v1") }),
		layer(kACPI, { layer("drivers/sensor/acpi_als/driver_v1") }),
		layer(kACPI, { layer(kACPI, {
			layer("drivers/display/acpi_video/driver_v1") }) }),
		layer(kACPI, { layer("drivers/wmi/acpi/driver_v1", {
			layer("drivers/wmi/device/driver_v1", {
				layer("drivers/wmi/hp/driver_v1") }) }) }),
		layer(kACPI, { sleeps("busses/i2c/pch_i2c/acpi/driver_v1", {
			i2c_bus(layer("drivers/input/example_i2c/driver_v1")) }) }),
	}, {
		layer(kPCI, { layer("drivers/power/amd_thermal/driver_v1") }),
		layer(kPCI, { layer("busses/mmc/sdhci/driver_v1") }),
		layer(kPCI, { layer("busses/usb/ehci/pci/driver_v1", {
			layer("busses/usb/ehci/device_v1") }) }),
		layer(kPCI, { unused("busses/random/ccp_rng/pci/driver_v1") }),
		layer(kPCI, { sleeps("drivers/disk/nvme_disk/driver_v1") })
	});
	tree.refusals.clear();
	hooks = r5_sleep_walk_drivers(tree, &machine);
	check(tree.refusals == "drivers/wmi/acpi/driver_v1\n"
			"drivers/input/example_i2c/driver_v1\n"
			"busses/mmc/sdhci/driver_v1\n"
			"busses/usb/ehci/pci/driver_v1\n",
		"tree: a laptop names each driver that cannot sleep, once");
	check(hooks == 5, "tree: and goes on counting after the first");

	// an Intel laptop with its touchpad on I2C, and keys of its own
	machine = computer({
		layer(kACPI, {
			layer("drivers/power/acpi_embedded_controller/driver_v1") }),
		layer(kACPI, { sleeps("drivers/power/acpi_lid/driver_v1") }),
		layer(kACPI, { sleeps("drivers/power/acpi_thinkpad/driver_v1") }),
	}, {
		layer(kPCI, { sleeps("drivers/power/pch_thermal/driver_v1") }),
		layer(kPCI, { sleeps("busses/i2c/pch_i2c/pci/driver_v1", {
			i2c_bus(sleeps("drivers/input/i2c_hid/driver_v1")) }) }),
		layer(kPCI, { sleeps("busses/i2c/pch_i2c/pci/driver_v1", {
			i2c_bus(sleeps("drivers/input/i2c_elan/driver_v1")) }) }),
		layer(kPCI, { sleeps("drivers/disk/nvme_disk/driver_v1") })
	});
	tree.refusals.clear();
	hooks = r5_sleep_walk_drivers(tree, &machine);
	check(tree.refusals.empty(), "tree: a laptop with a touchpad on I2C can "
		"sleep");
	check(hooks == 11, "tree: with the hooks of each layer of the touchpad");

	tree_node half = computer({}, {
		layer(kPCI, { { "one", true, false, true, {} } }),
		layer(kPCI, { layer("two", { { "three", false, true, true, {} } }) })
	});
	tree.refusals.clear();
	r5_sleep_walk_drivers(tree, &half);
	check(tree.refusals == "one\nthree\ntwo\n",
		"tree: a driver with one hook is refused, also below another one");

	tree_node device = computer({}, { virtio(layer("busses/random/virtio_rng/"
		"driver_v1")), layer(kPCI, { sleeps("usb", { layer(kUSB, {
			layer("drivers/example/usb_new/driver_v1") }) }) }) });
	tree.refusals.clear();
	r5_sleep_walk_drivers(tree, &device);
	check(tree.refusals == "busses/random/virtio_rng/driver_v1\n"
			"drivers/example/usb_new/driver_v1\n",
		"tree: one without hooks on a virtio or a USB device is refused");
}


// The host bridge, LPC bridge and SMBus of a q35, 256 bytes each. The window
// works while PCIEXBAR (0x60 of the bridge) is what it was at the start.
struct chipset {
	uint8	config[3][256] = {};
	bool	portsWork = true;
	bool	windowBroken = false;
	uint32	nothing = 0;
		// what a read gives where nothing answers
	int		writes = 0;

	chipset(uint32 bridge = 0x29c08086)
	{
		put(config[0], 0, bridge, 4);
		put(config[1], 0, 0x29188086, 4);
		put(config[2], 0, 0x29308086, 4);
		put(config[0], 0x60, 0xb0000001, 4);
		put(config[0], 0x64, 0, 4);
		put(config[1], 0x40, 0x601, 4);
		put(config[1], 0x44, 0x80, 1);
		put(config[1], 0x60, 0x0b0a0b0a, 4);
		put(config[1], 0x68, 0x0a0b0a0b, 4);
		put(config[1], 0xf0, 0xfed1c001, 4);
		put(config[2], 0x40, 1, 1);
	}

	// as ich9_lpc_reset() and mch_reset() of QEMU do
	void Reset()
	{
		put(config[0], 0x60, 0, 4);
		put(config[1], 0x40, 1, 4);
		put(config[1], 0x44, 0, 1);
		put(config[1], 0x60, 0x80808080, 4);
		put(config[1], 0x68, 0x80808080, 4);
		put(config[1], 0xf0, 0, 4);
		put(config[2], 0x40, 0, 1);
	}

	uint32 ReadWindow(uint8 device, uint8 function, uint16 offset, uint8 size)
	{
		return !windowBroken && get(config[0], 0x60, 4) == 0xb0000001
			? Read(device, function, offset, size) : nothing;
	}

	uint32 ReadPorts(uint8 device, uint8 function, uint16 offset, uint8 size)
	{
		return portsWork ? Read(device, function, offset, size) : 0xffffffff;
	}

	void WritePorts(uint8 device, uint8 function, uint16 offset, uint8 size,
		uint32 value)
	{
		writes++;
		uint8* space = Find(device, function);
		if (portsWork && space != NULL)
			put(space, offset, value, size);
	}

	uint32 Read(uint8 device, uint8 function, uint16 offset, uint8 size)
	{
		uint8* space = Find(device, function);
		return space != NULL ? get(space, offset, size) : 0xffffffff;
	}

	uint8* Find(uint8 device, uint8 function)
	{
		if (device == 0 && function == 0)
			return config[0];
		if (device == 31 && (function == 0 || function == 3))
			return config[function == 0 ? 1 : 2];
		return NULL;
	}

	static void put(uint8* space, uint16 offset, uint32 value, uint8 size)
	{
		for (uint8 i = 0; i < size; i++)
			space[offset + i] = value >> (i * 8);
	}

	static uint32 get(const uint8* space, uint16 offset, uint8 size)
	{
		uint32 value = 0;
		for (uint8 i = 0; i < size; i++)
			value |= (uint32)space[offset + i] << (i * 8);
		return value;
	}
};


static void
test_pci_window()
{
	{
		chipset q35;
		const chipset before = q35;
		R5PCIWindow<chipset> window(q35);
		window.Save();
		check(q35.writes == 0, "pci: nothing is written before the sleep");
		check(window.Restore() == R5_PCI_WINDOW_KEPT && q35.writes == 0,
			"pci: firmware that did its work: nothing is written");
		for (uint32 nothing : { 0u, 0xffffffffu }) {
			q35.Reset();
			q35.nothing = nothing;
			check(window.Restore() == R5_PCI_WINDOW_RESTORED,
				"pci: a window that is gone comes back through the ports");
			check(memcmp(q35.config, before.config, sizeof(q35.config)) == 0,
				"pci: and every register the reset cleared with it");
		}
	}
	{
		chipset q35;
		R5PCIWindow<chipset> window(q35);
		window.Save();
		q35.Reset();
		q35.windowBroken = true;
		check(window.Restore() == R5_PCI_WINDOW_PORTS,
			"pci: a window that stays away leaves the ports");
		q35.portsWork = false;
		check(window.Restore() == R5_PCI_WINDOW_LOST,
			"pci: without the ports the configuration is lost");
	}
	{
		chipset other(0x14b51022);
		R5PCIWindow<chipset> window(other);
		window.Save();
		other.config[0][0x60] = 0;
		const uint8 kept = other.config[0][0x61];
		check(window.Restore() == R5_PCI_WINDOW_PORTS
				&& other.config[0][0x60] == 0 && other.config[0][0x61] == kept,
			"pci: a host bridge that is not known is not written to");
	}
	{
		chipset q35;
		q35.portsWork = false;
		R5PCIWindow<chipset> window(q35);
		window.Save();
		q35.Reset();
		check(window.Restore() == R5_PCI_WINDOW_LOST && q35.writes == 0,
			"pci: ports that never worked are not used");
	}
	{
		chipset q35;
		q35.windowBroken = true;
		R5PCIWindow<chipset> window(q35);
		window.Save();
		check(window.Restore() == R5_PCI_WINDOW_KEPT && q35.writes == 0,
			"pci: no host bridge to compare with: nothing is written");
	}
}


static void
test_hda_settings()
{
	hda_settings settings = {};
	std::vector<uint32> sent;
	const auto send = [&sent](uint32 verb) {
		sent.push_back(verb);
		return (status_t)B_OK;
	};
	const uint32 node = 0x02100000;
		// codec 0, widget 0x21

	settings.Note(node | VID_GET_PARAMETER | 9);
	settings.Note(node | VID_GET_AMPLIFIER_GAIN_MUTE | 0x8000);
	settings.Note(node | VID_GET_PINSENSE);
	settings.Note(node | VID_SET_PINSENSE);
	settings.Note(node | VID_FUNCTION_RESET);
	check(settings.count == 0, "hda: what sets nothing is not kept");

	settings.Note(node | VID_SET_PIN_WIDGET_CONTROL | 0x40);
	settings.Note(node | VID_SET_POWER_STATE | 0);
	settings.Note(node | VID_SET_CONVERTER_FORMAT | 0x4011);
	settings.Note(node | VID_SET_PIN_WIDGET_CONTROL | 0xc0);
	settings.Note((node + 0x100000) | VID_SET_PIN_WIDGET_CONTROL | 0x20);
	settings.Replay(true, send);
	check(sent == std::vector<uint32>{ node | VID_SET_POWER_STATE },
		"hda: the power comes first, by itself");
	sent.clear();
	settings.Replay(false, send);
	check(sent == std::vector<uint32>{ node | VID_SET_PIN_WIDGET_CONTROL | 0xc0,
			node | VID_SET_CONVERTER_FORMAT | 0x4011,
			(node + 0x100000) | VID_SET_PIN_WIDGET_CONTROL | 0x20 },
		"hda: then the last value of each setting of each widget");

	// left and right together, and then only the left one, of input 3
	settings.Free();
	sent.clear();
	const uint32 amp = node | VID_SET_AMPLIFIER_GAIN_MUTE;
	settings.Note(amp | AMP_SET_INPUT | AMP_SET_LEFT_CHANNEL
		| AMP_SET_RIGHT_CHANNEL | 0x300 | 0x12);
	settings.Note(amp | AMP_SET_INPUT | AMP_SET_LEFT_CHANNEL | 0x300 | 0x80);
	settings.Note(amp | AMP_SET_INPUT | AMP_SET_LEFT_CHANNEL | 0x400 | 0x05);
	settings.Note(amp | AMP_SET_OUTPUT | AMP_SET_LEFT_CHANNEL | 0x07);
	settings.Replay(false, send);
	check(sent == std::vector<uint32>{
			amp | AMP_SET_INPUT | AMP_SET_LEFT_CHANNEL | 0x380,
			amp | AMP_SET_INPUT | AMP_SET_RIGHT_CHANNEL | 0x312,
			amp | AMP_SET_INPUT | AMP_SET_LEFT_CHANNEL | 0x405,
			amp | AMP_SET_OUTPUT | AMP_SET_LEFT_CHANNEL | 0x07 },
		"hda: the volume of each channel, input and output is kept");

	settings.Free();
	sent.clear();
	settings.Note(node | VID_SET_COEFFICIENT_INDEX | 7);
	settings.Note(node | VID_SET_PROCESSING_COEFFICIENT | 0x830);
	settings.Note(node | VID_SET_COEFFICIENT_INDEX | 8);
	settings.Note(node | VID_SET_PROCESSING_COEFFICIENT | 0x111);
	settings.Replay(false, send);
	const std::vector<uint32> coefficients{
		node | VID_SET_COEFFICIENT_INDEX | 7,
		node | VID_SET_PROCESSING_COEFFICIENT | 0x830,
		node | VID_SET_COEFFICIENT_INDEX | 8,
		node | VID_SET_PROCESSING_COEFFICIENT | 0x111 };
	check(sent.size() >= 4
			&& std::equal(coefficients.begin(), coefficients.end(),
				sent.end() - 4),
		"hda: a coefficient goes to its own number");

	// more than fit at first, and an error ends it
	settings.Free();
	for (uint32 i = 0; i < 200; i++) {
		settings.Note((i % 100 + 1) << 20 | (i < 100
			? VID_SET_UNSOLRESP : VID_SET_CONNECTION_SELECT) | 1);
	}
	int32 calls = 0;
	status_t status = settings.Replay(false, [&calls](uint32) {
		return ++calls == 150 ? (status_t)B_ERROR : (status_t)B_OK;
	});
	check(settings.count == 200 && calls == 150 && status == B_ERROR
		&& !settings.incomplete, "hda: a codec that stops answering ends it");
	settings.Free();
}


//	#pragma mark - the firmware's memory and power


static void
test_acpi_nvs()
{
	r5_acpi_nvs_args args = {};
	uint64 size;
	const uint64 limit = 0x100000000ULL;
	check(!r5_acpi_nvs_is_complete(NULL, limit, &size)
			&& !r5_acpi_nvs_is_complete(&args, limit, &size),
		"nvs: no list from the boot loader");
	args.magic = R5_ACPI_NVS_MAGIC;
	check(r5_acpi_nvs_is_complete(&args, limit, &size) && size == 0,
		"nvs: a computer without such memory");

	r5_acpi_nvs_add(&args, 0x7f000000, 0x1000);
	r5_acpi_nvs_add(&args, 0x7f001000, 0x2000);
	r5_acpi_nvs_add(&args, 0x7efff000, 0x1000);
	r5_acpi_nvs_add(&args, 0x9fc00, 0x400);
	r5_acpi_nvs_add(&args, 0x1000, 0);
	check(args.count == 2 && args.ranges[0].start == 0x7efff000
			&& args.ranges[0].size == 0x4000
			&& r5_acpi_nvs_is_complete(&args, limit, &size) && size == 0x4400,
		"nvs: ranges that touch become one");

	r5_acpi_nvs_args high = {};
	high.magic = R5_ACPI_NVS_MAGIC;
	r5_acpi_nvs_add(&high, limit - 0x1000, 0x1000);
	check(r5_acpi_nvs_is_complete(&high, limit, &size),
		"nvs: up to the limit");
	high.ranges[0].size += 1;
	check(!r5_acpi_nvs_is_complete(&high, limit, &size),
		"nvs: beyond the limit");
	high.ranges[0].size = ~(uint64)0;
	check(!r5_acpi_nvs_is_complete(&high, limit, &size),
		"nvs: a size that overflows");

	r5_acpi_nvs_args many = {};
	many.magic = R5_ACPI_NVS_MAGIC;
	for (int i = 0; i < R5_ACPI_NVS_MAX_RANGES; i++)
		r5_acpi_nvs_add(&many, i * 0x2000, 0x1000);
	check(r5_acpi_nvs_is_complete(&many, limit, &size), "nvs: a full list");
	r5_acpi_nvs_add(&many, 0x1000000, 0x1000);
	check(!r5_acpi_nvs_is_complete(&many, limit, &size),
		"nvs: one more than fits is not silently left out");

	check(r5_firmware_year("04/01/2014") == 2014
			&& r5_firmware_year("11/23/2011") == 2011
			&& r5_firmware_year("07/15/99") == 1999
			&& r5_firmware_year("07/15/08") == 2008,
		"nvs: the year of the firmware");
	check(r5_firmware_year(NULL) == 0 && r5_firmware_year("") == 0
			&& r5_firmware_year("2014-04-01") == 0
			&& r5_firmware_year("04/01/") == 0
			&& r5_firmware_year("04/01/x") == 0,
		"nvs: no year that can be read");
}


struct played_power {
	std::map<int, bool>	on;
	int					broken = 0;
	int					silent = 0;
	std::string			log;

	bool GetState(void* handle, bool* _on)
	{
		int id = (int)(uintptr_t)handle;
		if (id == silent)
			return false;
		*_on = on[id];
		return true;
	}

	bool SetState(void* handle, bool state)
	{
		int id = (int)(uintptr_t)handle;
		if (id == broken)
			return false;
		on[id] = state;
		log += (state ? "+" : "-") + std::to_string(id);
		return true;
	}
};


static void
test_wake_power()
{
	#define HANDLE(id) ((void*)(uintptr_t)(id))
	played_power power;
	R5WakePower<played_power> wake(power);
	r5_power_resource resources[4];
	wake.SetTo(resources, 4);
	// handle, order, the deepest state it stays on in
	wake.Add(HANDLE(1), 2, 5);
	wake.Add(HANDLE(2), 0, 3);
	wake.Add(HANDLE(3), 1, 3);
	wake.Add(HANDLE(4), 1, 0);
	check(!wake.Add(HANDLE(5), 0, 5), "power: no more than there is room for");

	void* const lid[] = { HANDLE(1), HANDLE(2) };
	void* const button[] = { HANDLE(2), HANDLE(3) };
	void* const shallow[] = { HANDLE(1), HANDLE(4) };
	void* const unknown[] = { HANDLE(9) };
	check(wake.CanWakeFrom(lid, 2, 3) && wake.CanWakeFrom(NULL, 0, 3)
			&& !wake.CanWakeFrom(shallow, 2, 3)
			&& !wake.CanWakeFrom(unknown, 1, 3),
		"power: a resource that is off in S3 cannot wake from it");

	power.on = { { 3, true }, { 4, true } };
	wake.NoteStates();
	check(wake.TurnOn(lid, 2) && wake.TurnOn(button, 2)
			&& power.log == "+2+1",
		"power: in their order, each once, and not what is on");
	wake.TurnOff(lid, 2);
	check(power.log == "+2+1-1", "power: the other device still needs one");
	wake.TurnOff(button, 2);
	check(power.log == "+2+1-1-2" && power.on[3],
		"power: what was on before stays on");

	// the firmware leaves two off in its wake method, one of them on purpose
	power.log = "";
	power.on = { { 3, false }, { 4, true } };
	check(wake.Restore() == 1 && power.log == "+3",
		"power: after the wake it is as before");

	power.log = "";
	power.on.clear();
	power.broken = 1;
	wake.NoteStates();
	check(!wake.TurnOn(lid, 2) && power.log == "+2-2",
		"power: one that does not come on: the others go off again");
	check(wake.TurnOn(button, 2) && power.log == "+2-2+2+3",
		"power: the next device is not in the way of that");
	wake.TurnOff(button, 2);

	power.log = "";
	power.broken = 0;
	power.silent = 2;
	wake.NoteStates();
	wake.TurnOn(lid, 2);
	wake.TurnOff(lid, 2);
	check(power.log == "+2+1-1" && wake.Restore() == 0,
		"power: one that does not tell its state is not switched off");
	#undef HANDLE
}


//	#pragma mark - suspend to idle


struct played_firmware {
	std::string	log;

	// the letters of scripts/sleep-host/lps0.asl
	void Call(const r5_lps0_call& call)
	{
		log += (char)((call.interface == R5_LPS0_INTEL ? 'a' : 'A')
			+ call.function);
	}
};


static void
test_idle_sleep()
{
	check(r5_choose_sleep_state(false, false, false, true)
			== R5_SLEEP_STATE_NONE,
		"idle: no setting, no sleep, whatever the firmware offers");
	check(r5_choose_sleep_state(true, false, false, true)
			== R5_SLEEP_STATE_S3,
		"idle: the setting of S3 does not turn S0ix on");
	check(r5_choose_sleep_state(true, true, false, true)
				== R5_SLEEP_STATE_S0IX
			&& r5_choose_sleep_state(false, true, false, true)
				== R5_SLEEP_STATE_S0IX,
		"idle: S0ix when it is on and the firmware offers it");
	check(r5_choose_sleep_state(true, true, false, false)
				== R5_SLEEP_STATE_S3
			&& r5_choose_sleep_state(false, false, true, false)
				== R5_SLEEP_STATE_S0IX,
		"idle: without the firmware S3, and S0ix only for the test");

	const uint8 intel[] = { 0x7f };
	const uint8 microsoft[] = { 0xf9, 0x01 };
	const uint8 none[] = { 0xf8, 0x01 };
	uint32 masks[R5_LPS0_INTERFACE_COUNT] = {
		r5_lps0_functions(intel, sizeof(intel)), 0,
		r5_lps0_functions(microsoft, sizeof(microsoft)) };
	check(masks[R5_LPS0_INTEL] == 0x7f && masks[R5_LPS0_MICROSOFT] == 0x1f9
			&& r5_lps0_functions(none, sizeof(none)) == 0
			&& r5_lps0_functions(NULL, 0) == 0,
		"idle: the functions the firmware reports");

	played_firmware firmware;
	check(r5_lps0_run(firmware, masks, kR5LPS0Enter) == 5
			&& firmware.log == "dDHFf",
		"idle: the calls on the way in, in the order of Linux");
	firmware.log = "";
	check(r5_lps0_run(firmware, masks, kR5LPS0Leave) == 5
			&& firmware.log == "gGIEe",
		"idle: the calls on the way out");
	firmware.log = "";
	masks[R5_LPS0_MICROSOFT] = 0x19;
	r5_lps0_run(firmware, masks, kR5LPS0Enter);
	masks[R5_LPS0_INTEL] = 0;
	r5_lps0_run(firmware, masks, kR5LPS0Leave);
	check(firmware.log == "dDfE", "idle: only functions that are there");

	check(strcmp(r5_wake_name(R5_WAKE_CLOCK), "the clock") == 0
			&& strcmp(r5_wake_name(R5_WAKE_CLOCK | R5_WAKE_LID), "the lid") == 0
			&& strcmp(r5_wake_name(R5_WAKE_KEYBOARD), "the keyboard") == 0
			&& strcmp(r5_wake_name(R5_WAKE_KEYBOARD | R5_WAKE_POINTER),
				"the keyboard or mouse") == 0
			&& strcmp(r5_wake_name(R5_WAKE_POINTER), "the mouse or touchpad")
				== 0,
		"idle: what woke it");
	const uint32 always = R5_WAKE_POWER_BUTTON | R5_WAKE_SLEEP_BUTTON
		| R5_WAKE_CLOCK;
	check(r5_allowed_wake_sources(0) == always
			&& r5_allowed_wake_sources(R5_WAKE_KEYBOARD)
				== (always | R5_WAKE_KEYBOARD)
			&& r5_allowed_wake_sources(0xffffffff)
				== (always | R5_WAKE_CHOICES),
		"wake: the buttons and the clock cannot be turned off");
	check(r5_wake_source_for_id("PNP0C0D") == R5_WAKE_LID
			&& r5_wake_source_for_id("PNP0C0C") == R5_WAKE_POWER_BUTTON
			&& r5_wake_source_for_id("PNP0C0E") == R5_WAKE_SLEEP_BUTTON
			&& r5_wake_source_for_id("PNP0303") == R5_WAKE_KEYBOARD
			&& r5_wake_source_for_id("PNP0F13") == R5_WAKE_POINTER,
		"wake: the lid, the buttons, the keyboard and the mouse by their ID");
	check(r5_wake_source_for_id("PNP0C50") == 0
			&& r5_wake_source_for_id("PNP0A08") == 0
			&& r5_wake_source_for_id("PNP03") == 0
			&& r5_wake_source_for_id("") == 0
			&& r5_wake_source_for_id(NULL) == 0,
		"wake: no other device");
	char text[512];
	const r5_sleep_depth depth = { NULL, -1, -1, "" };
	r5_format_idle_sleep(text, sizeof(text), 5012345, R5_WAKE_POWER_BUTTON, 2,
		false, depth);
	check(strcmp(text, "S0ix: rested 5012 ms, woken by the power button, back "
			"to sleep after 2 other events, processors free to use their "
			"deepest state; nothing here counts how deep it was") == 0,
		"idle: the line in the syslog");
}


int
main()
{
	test_order();
	test_park();
	test_start();
	test_clock();
	test_gate();
	test_calls();
	test_tell();
	test_service();
	test_screens();
	test_recover();
	test_mark();
	test_decision();
	test_notice();
	test_reasons();
	test_usb_disk();
	test_tree_walk();
	test_pci_window();
	test_hda_settings();
	test_acpi_nvs();
	test_wake_power();
	test_idle_sleep();
	printf("%s\n", sFailures == 0 ? "all passed" : "FAILED");
	return sFailures == 0 ? 0 : 1;
}
