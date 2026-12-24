// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The parts of a sleep that need no hardware (docs/POWER.md, section 6): the
// order of the steps and the way back, the answer of a processor that comes
// too late, and what the programs hear. Start: scripts/test-sleep-order.sh

#include <atomic>
#include <stdio.h>
#include <string>
#include <vector>

#include <r5_sleep_order.h>
#include <r5_sleep_request.h>

#include "power_sleep.h"
#include "PowerTell.h"


std::mutex gThreadLock;
std::map<thread_id, host_thread> gThreads;
thread_id gNextThread = 0;
int32 gSpawnFails = 0;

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
static status_t sEnterStatus;
static uint32 sWakeAfter;
static std::mutex sCallLock;


static void
note(const char* call)
{
	std::lock_guard<std::mutex> lock(sCallLock);
	sCalls += call;
}


extern "C" status_t
_kern_r5_sleep(uint32 operation, uint32 wakeAfter, char* reason, size_t size)
{
	switch (operation) {
		case R5_SLEEP_CHECK:
			note("check ");
			if (sCheckStatus != B_OK)
				strlcpy(reason, "no driver", size);
			return sCheckStatus;
		case R5_SLEEP_ENTER:
			note("enter ");
			sWakeAfter = wakeAfter;
			if (sEnterStatus != B_OK)
				strlcpy(reason, "a disk is busy", size);
			return sEnterStatus;
		case R5_SLEEP_ALLOW:
			note("allow ");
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

	virtual void DidWake(const BMessage& message)
	{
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
		check(sleep.Start(0, reason) == B_NOT_ALLOWED
			&& strcmp(reason.String(), "no driver") == 0
			&& sCalls == "check " && listener.wakes == 0,
			"cannot sleep: no program hears of it, and the reason");

		sCalls = "";
		sCheckStatus = B_OK;
		check(sleep.Start(7, reason) == B_OK && listener.WaitForWake(1)
			&& sCalls == "check told enter wake " && sWakeAfter == 7
			&& listener.last.GetInt32("status", 1) == B_OK,
			"a sleep: check, programs, sleep, wake");

		sCalls = "";
		sEnterStatus = B_BUSY;
		check(sleep.Start(0, reason) == B_OK && listener.WaitForWake(2)
			&& sCalls == "check told enter wake "
			&& listener.last.GetInt32("status", 1) == B_BUSY
			&& listener.last.strings["reason"] == "a disk is busy",
			"a sleep that fails: the programs hear that it is over");

		sEnterStatus = B_OK;
		listener.programs.push_back(BMessenger(41, &silent));
		bigtime_t start = system_time();
		status_t first = sleep.Start(0, reason);
		status_t second = sleep.Start(0, reason);
		check(first == B_OK && second == B_BUSY,
			"a second request while the first is under way");
		check(listener.WaitForWake(3)
			&& system_time() - start < 600000,
			"a program that does not answer does not stop it");
		check(sleep.Allow() == B_OK, "allowed again");
	}
	snooze(900000);
}


int
main()
{
	test_order();
	test_park();
	test_tell();
	test_service();
	printf("%s\n", sFailures == 0 ? "all passed" : "FAILED");
	return sFailures == 0 ? 0 : 1;
}
