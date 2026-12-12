/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * r5update: asks the R5 update service for its state, or to check now, and
 * shows the boot counter (docs/BOOT-TRY.md; uid 0 only, sudo r5update
 * counter). The Updates page in Settings (System) will show the same.
 */


#include <stdio.h>
#include <string.h>
#include <time.h>

#include <Message.h>

#include <R5Update.h>


static int
usage()
{
	fprintf(stderr, "usage: r5update status\n"
		"       r5update check\n"
		"       r5update counter\n");
	return 2;
}


static int
print_status()
{
	BMessage status;
	status_t error = r5_update_get_status(&status);
	if (error != B_OK) {
		fprintf(stderr, "r5update: the update service did not answer: %s\n",
			strerror(error));
		return 1;
	}

	printf("state:      %s\n", status.GetString("state", "?"));
	printf("channel:    %s%s\n", status.GetString("channel", "none"),
		status.GetBool("test", false) ? " (test channel)" : "");
	int32 running = status.GetInt32("running build", 0);
	if (running > 0) {
		printf("running:    %" B_PRId32 " (%s)\n", running,
			status.GetString("running build id", ""));
	}
	int32 build = status.GetInt32("build", 0);
	if (build > 0) {
		printf("installed:  %" B_PRId32 " (%s)%s\n", build,
			status.GetString("build id", ""),
			strcmp(status.GetString("build id", ""),
				status.GetString("running build id", "")) != 0
				? ", not running" : "");
	}
	time_t lastCheck = (time_t)status.GetInt64("last check", 0);
	if (lastCheck > 0) {
		char date[64];
		strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S",
			localtime(&lastCheck));
		printf("last check: %s\n", date);
	}
	const char* failure = status.GetString("error", NULL);
	if (failure != NULL)
		printf("error:      %s\n", failure);
	const char* logKey = status.GetString("log key", NULL);
	if (logKey != NULL)
		printf("log key:    %s\n", logKey);
	const char* start = status.GetString("start", NULL);
	if (start != NULL) {
		printf("this start: %s, package state %s, %s\n", start,
			status.GetString("package state", "newest"),
			status.GetBool("confirmed", false) ? "confirmed" : "not confirmed");
	}
	return 0;
}


static int
print_counter()
{
	r5_boot_try_info info;
	status_t error = r5_update_get_boot_try(&info);
	if (error == B_ENTRY_NOT_FOUND) {
		printf("No boot counter: the loader starts the newest state.\n");
		return 0;
	}
	if (error == B_NOT_ALLOWED) {
		fprintf(stderr, "r5update: only uid 0 can read the boot counter "
			"(sudo r5update counter)\n");
		return 1;
	}
	if (error == B_NOT_SUPPORTED) {
		printf("No boot counter on this computer (no UEFI variables).\n");
		return 0;
	}
	if (error != B_OK) {
		fprintf(stderr, "r5update: %s\n", strerror(error));
		return 1;
	}

	if (info.mode == R5_UPDATE_BOOT_TRY) {
		printf("mode:           trying the newest state\n");
		printf("starts left:    %" B_PRId32 "\n", info.tries_left);
	} else
		printf("mode:           fell back\n");
	printf("fall back to:   %s\n", info.fallback_state);
	printf("failed starts:  %" B_PRId32 "\n", info.failed_starts);
	return 0;
}


int
main(int argc, char** argv)
{
	if (argc != 2)
		return usage();

	if (strcmp(argv[1], "status") == 0)
		return print_status();
	if (strcmp(argv[1], "counter") == 0)
		return print_counter();

	if (strcmp(argv[1], "check") == 0) {
		status_t error = r5_update_check_now();
		if (error == B_NOT_ALLOWED) {
			fprintf(stderr, "r5update: only an administrator can start a "
				"check (sudo r5update check)\n");
			return 1;
		}
		if (error != B_OK) {
			fprintf(stderr, "r5update: %s\n", strerror(error));
			return 1;
		}
		printf("Checking the channel now.\n");
		return 0;
	}

	return usage();
}
