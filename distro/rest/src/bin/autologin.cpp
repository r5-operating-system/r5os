/*
 * Copyright 2015, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */


#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>

#include <LaunchRoster.h>


int
main()
{
	if (getuid() != 0)
		return EXIT_FAILURE;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Issue #68: autologin starts the system boot/Login session ("root"),
	// not "whoever has uid 0". Fall back to getpwuid(0) only on an
	// unmigrated disk where "root" does not exist yet so Login still starts
	// and migrates the old uid 0 administrator account.
	struct passwd* passwd = getpwnam("root");
	if (passwd == NULL || passwd->pw_uid != 0)
		passwd = getpwuid(0);
// SPDX-SnippetEnd
	if (passwd == NULL)
		return EXIT_FAILURE;

	status_t status = BLaunchRoster().StartSession(passwd->pw_name);
	if (status != B_OK)
		return EXIT_FAILURE;

	return EXIT_SUCCESS;
}
