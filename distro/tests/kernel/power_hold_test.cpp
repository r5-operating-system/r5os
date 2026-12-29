/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

// Holds of the Power Kit while the power service does not answer (issue
// #5596). Run as root: it suspends the service's threads for a moment.
// Start: scripts/power-hold-root.sh

#include <stdio.h>
#include <string.h>

#include <Application.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <PowerRoster.h>


static const char* kService = "application/x-vnd.Haiku-powermanagement";
static const bigtime_t kMost = 200000;
	// far more than the 50 ms a call waits, far less than the 500 of before
static int sFailures = 0;


static void
check(bool ok, const char* what, bigtime_t took = -1)
{
	printf("%s %s", ok ? "PASS" : "FAIL", what);
	if (took >= 0)
		printf(" (%" B_PRId64 " us)", took);
	printf("\n");
	if (!ok)
		sFailures++;
}


//! The holds of this team in the service's list; -1 without an answer.
static int32
own_holds()
{
	BMessage holds;
	if (BPowerRoster().GetHolds(&holds) != B_OK)
		return -1;
	thread_info self;
	get_thread_info(find_thread(NULL), &self);
	int32 own = 0;
	BMessage hold;
	for (int32 i = 0; holds.FindMessage("hold", i, &hold) == B_OK; i++) {
		if (hold.GetInt32("team", -1) == self.team)
			own++;
	}
	return own;
}


//! Every thread of the service, or only the one that reads the holds.
static void
set_running(team_id team, bool running, const char* only)
{
	thread_info info;
	int32 cookie = 0;
	while (get_next_thread_info(team, &cookie, &info) == B_OK) {
		if (only != NULL && strcmp(info.name, only) != 0)
			continue;
		if (running)
			resume_thread(info.thread);
		else
			suspend_thread(info.thread);
	}
	snooze(20000);
}


int
main()
{
	BApplication app("application/x-vnd.R5-power-hold-test");
	team_id service = BMessenger(kService).Team();
	thread_info looper;
	int32 cookie = 0;
	if (service < 0
		|| get_next_thread_info(service, &cookie, &looper) != B_OK) {
		printf("FAIL the power service does not run\n");
		return 1;
	}

	// 1. The service's looper is busy, as while it switches a display. The
	// first call of this program has to find the port, too.
	int32 token = -1;
	suspend_thread(looper.thread);
	snooze(20000);
	bigtime_t start = system_time();
	status_t status = r5_power_hold(B_HOLD_SYSTEM_AWAKE, "looper", &token);
	bigtime_t took = system_time() - start;
	check(status == B_OK && token >= 0, "a hold while the looper is busy");
	check(took < kMost, "it does not wait for the looper", took);
	resume_thread(looper.thread);
	snooze(100000);
	check(own_holds() == 1, "the hold is there");
	check(r5_power_release(token) == B_OK && own_holds() == 0,
		"and released");

	// 2. The thread that reads the holds does not run: the reply is late.
	set_running(service, false, "r5 admin requests");
	start = system_time();
	status = r5_power_hold(B_HOLD_SYSTEM_AWAKE, "late", &token);
	took = system_time() - start;
	check(status == B_OK && token >= 0, "a late hold has a number");
	check(took < kMost, "it does not wait long", took);
	set_running(service, true, "r5 admin requests");
	snooze(100000);
	check(own_holds() == 1, "the late hold is there");
	check(r5_power_release(token) == B_OK && own_holds() == 0,
		"and can be released");

	// 3. Taken and released before the service looks.
	set_running(service, false, "r5 admin requests");
	start = system_time();
	{
		BPowerKit::BPowerHold hold(B_HOLD_SYSTEM_AWAKE, "short");
		check(hold.InitCheck() == B_OK, "a hold in the queue");
	}
	took = system_time() - start;
	check(took < 2 * kMost, "both calls do not wait long", took);
	set_running(service, true, "r5 admin requests");
	snooze(100000);
	check(own_holds() == 0, "nothing stays held");

	check(r5_power_release(token) == B_BAD_VALUE,
		"a second release is an error");
	int32 tokens[9];
	int32 taken = 0;
	for (int32 i = 0; i < 9; i++) {
		if (r5_power_hold(B_HOLD_SYSTEM_AWAKE, "many", &tokens[i]) == B_OK)
			taken++;
		else
			check(tokens[i] == -1, "the ninth hold has no number");
	}
	check(taken == 8, "at most eight holds");

	printf("%d failures\n", sFailures);
	return sFailures == 0 ? 0 : 1;
}
