/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * powerhold: keeps the screen on, or the computer awake, while it runs
 * (docs/design/KEEP-SCREEN-ON.md), like caffeinate on macOS or
 * systemd-inhibit on Linux. Also lists the holds of the account.
 *
 *	powerhold [display|awake|both] <seconds> [reason]
 *		0 seconds: until the command is stopped (Ctrl-C, kill)
 *	powerhold --list
 */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <Message.h>
#include <OS.h>
#include <PowerRoster.h>


static int
usage()
{
	fprintf(stderr,
		"Usage: powerhold [display|awake|both] <seconds> [reason]\n"
		"       powerhold --list\n"
		"Keeps the screen on (display) or the computer awake (awake) for\n"
		"<seconds>, or until stopped when <seconds> is 0.\n");
	return 1;
}


static int
list_holds()
{
	BPowerRoster roster;
	BMessage holds;
	status_t status = roster.GetHolds(&holds);
	if (status != B_OK) {
		fprintf(stderr, "powerhold: no list: %s\n", strerror(status));
		return 1;
	}
	BMessage hold;
	int32 i = 0;
	for (; holds.FindMessage("hold", i, &hold) == B_OK; i++) {
		uint32 flags = (uint32)hold.GetInt32("flags", 0);
		printf("%s\tteam %" B_PRId32 "\tuid %" B_PRId32 "\t%s%s\t%s\n",
			hold.GetString("name", "?"), hold.GetInt32("team", -1),
			hold.GetInt32("uid", -1),
			(flags & B_HOLD_DISPLAY_ON) != 0 ? "display " : "",
			(flags & B_HOLD_SYSTEM_AWAKE) != 0 ? "awake" : "",
			hold.GetString("reason", ""));
	}
	if (i == 0)
		printf("no holds\n");
	return 0;
}


int
main(int argc, char** argv)
{
	if (argc == 2 && strcmp(argv[1], "--list") == 0)
		return list_holds();
	if (argc < 3 || argc > 4)
		return usage();

	uint32 flags;
	if (strcmp(argv[1], "display") == 0)
		flags = B_HOLD_DISPLAY_ON;
	else if (strcmp(argv[1], "awake") == 0)
		flags = B_HOLD_SYSTEM_AWAKE;
	else if (strcmp(argv[1], "both") == 0)
		flags = B_HOLD_DISPLAY_ON | B_HOLD_SYSTEM_AWAKE;
	else
		return usage();

	char* end;
	long seconds = strtol(argv[2], &end, 10);
	if (*end != '\0' || seconds < 0)
		return usage();
	const char* reason = argc == 4 ? argv[3] : "powerhold";

	BPowerKit::BPowerHold hold(flags, reason);
	if (hold.InitCheck() != B_OK) {
		fprintf(stderr, "powerhold: no hold: %s\n",
			strerror(hold.InitCheck()));
		return 1;
	}
	printf("powerhold: holding %s\n", argv[1]);
	fflush(stdout);

	if (seconds == 0) {
		// Until Ctrl-C or kill: the power service drops the hold of a team
		// that is gone.
		while (true)
			snooze(B_INFINITE_TIMEOUT);
	}
	snooze((bigtime_t)seconds * 1000000);
	printf("powerhold: released\n");
	return 0;
}
