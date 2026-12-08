/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * r5update: asks the R5 update service for its state, or to check now.
 * The Updates page in Settings (System) will show the same.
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
		"       r5update check\n");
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
	int32 build = status.GetInt32("build", 0);
	if (build > 0) {
		printf("build:      %" B_PRId32 " (%s)\n", build,
			status.GetString("build id", ""));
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
	return 0;
}


int
main(int argc, char** argv)
{
	if (argc != 2)
		return usage();

	if (strcmp(argv[1], "status") == 0)
		return print_status();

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
