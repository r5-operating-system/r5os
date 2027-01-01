// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// The power service's list of holds, where the program chooses the number of
// a hold (issue #5596). Start: scripts/test-power-holds.sh

#include <map>
#include <stdio.h>

#include "power_holds.h"

static std::map<team_id, image_id> sPrograms;
static int sFailures = 0;


status_t
get_next_image_info(team_id team, int32* cookie, image_info* info)
{
	if ((*cookie)++ != 0 || sPrograms.count(team) == 0)
		return B_ERROR;
	info->id = sPrograms[team];
	info->type = B_APP_IMAGE;
	strcpy(info->name, "/boot/system/apps/Test");
	return B_OK;
}


bigtime_t
system_time()
{
	return 5000000;
}


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		sFailures++;
}


static status_t
add(PowerHolds& holds, const r5_admin_sender& sender, int32 token)
{
	return holds.Add(sender, B_HOLD_DISPLAY_ON, "test", &token);
}


int
main()
{
	const r5_admin_sender a = { 1000, 100, 10 };
	const r5_admin_sender b = { 1001, 100, 11 };
	sPrograms[a.team] = 1;
	sPrograms[b.team] = 2;
	PowerHolds holds;

	int32 token = 7;
	check(holds.Add(a, B_HOLD_DISPLAY_ON, "test", &token) == B_OK
		&& token == 7, "a hold gets the number the program chose");
	check(add(holds, a, 7) == B_BAD_VALUE, "one number is one hold");
	check(add(holds, b, 7) == B_OK, "two programs may use one number");
	check(holds.Remove(b, 7) == B_OK && holds.Holds(a.uid, B_HOLD_DISPLAY_ON)
			&& !holds.Holds(b.uid, B_HOLD_DISPLAY_ON),
		"a program releases its own hold with that number");
	check(holds.Remove(b, 7) == B_NOT_ALLOWED && holds.Remove(b, 8)
			== B_BAD_VALUE && holds.Holds(a.uid, B_HOLD_DISPLAY_ON),
		"a program does not release another program's hold");

	// A hold whose reply came too late: the release is next in the port.
	check(add(holds, b, 9) == B_OK && holds.Remove(b, 9) == B_OK
		&& !holds.Holds(b.uid, B_HOLD_DISPLAY_ON),
		"a late hold is gone after its release");

	sPrograms[a.team] = 3;
	check(add(holds, a, 7) == B_OK, "after exec() the number is free");
	BMessage list;
	holds.Get(a, &list);
	check(list.count == 1, "the hold from before exec() is gone");
	check(holds.DropGone().empty(), "the new program's hold stays");

	token = -1;
	check(holds.Add(b, B_HOLD_DISPLAY_ON, "test", &token) == B_OK
		&& token > 0, "without a number the service chooses one");
	for (int32 i = 100; i < 107; i++)
		add(holds, a, i);
	check(add(holds, a, 107) == B_BUSY, "at most eight holds per program");

	printf("%d failures\n", sFailures);
	return sFailures == 0 ? 0 : 1;
}
