/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * r5-machine-file: writes or removes one allowlisted file under
 * /boot/system/settings through Login (kMsgAdminWriteMachineFile), for an
 * administrator in Terminal. Since the home layout of 9 Dec 2026 the driver
 * settings are the computer's, and the stick tools (boot-next, iommu-next,
 * wifi-next) write them with this. A program that is not uid 0 asks the
 * administrator prompt first (BAdminKit::BAdminRequest).
 *
 *   r5-machine-file <target> <file>     write <file> ("-": standard input)
 *   r5-machine-file --remove <target>   remove the file
 *   r5-machine-file --block <driver>... turn system drivers off
 *   r5-machine-file --unblock <driver>... turn them on again
 *
 * <target> is relative to /boot/system/settings, for example
 * kernel/drivers/radeon_hd. Login decides which targets it takes.
 * <driver> is the driver's full path under /boot/system/add-ons/kernel;
 * Login writes it as a blocked entry in /boot/system/settings/packages,
 * as Device Manager does (DriverAdmin.cpp), from the next start on.
 */


#include "AccountAdmin.h"

#include <Application.h>
#include <Messenger.h>
#include <R5Admin.h>
#include <String.h>

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>


static const char* kLoginSignature = "application/x-vnd.Haiku-Login";
static const size_t kMaxSize = 56 * 1024;
	// the limit Login takes


static int
usage()
{
	fprintf(stderr, "Usage: r5-machine-file <target> <file|->\n"
		"       r5-machine-file --remove <target>\n"
		"       r5-machine-file --block|--unblock <driver>...\n"
		"<target> is under /boot/system/settings, for example "
		"kernel/drivers/radeon_hd.\n");
	return 2;
}


static bool
read_input(const char* name, BString& data)
{
	FILE* file = strcmp(name, "-") == 0 ? stdin : fopen(name, "rb");
	if (file == NULL) {
		fprintf(stderr, "r5-machine-file: %s: %s\n", name, strerror(errno));
		return false;
	}
	char buffer[4096];
	size_t got;
	bool ok = true;
	while ((got = fread(buffer, 1, sizeof(buffer), file)) > 0) {
		if ((size_t)data.Length() + got > kMaxSize) {
			fprintf(stderr, "r5-machine-file: %s is larger than %zu bytes\n",
				name, kMaxSize);
			ok = false;
			break;
		}
		data.Append(buffer, (int32)got);
	}
	if (file != stdin)
		fclose(file);
	return ok;
}


int
main(int argc, char** argv)
{
	bool remove = argc == 3 && strcmp(argv[1], "--remove") == 0;
	// #5614 round 6: the X1 stick turns drivers off per start
	// (one administrator Yes for every driver given)
	bool block = argc >= 3 && strcmp(argv[1], "--block") == 0;
	bool unblock = argc >= 3 && strcmp(argv[1], "--unblock") == 0;
	bool driver = block || unblock;
	if (argc != 3 && !driver)
		return usage();
	const char* target = remove || driver ? argv[2] : argv[1];

	BString data;
	if (!remove && !driver && !read_input(argv[2], data))
		return 1;

	BApplication app("application/x-vnd.R5-machine-file");

	if (geteuid() != 0) {
		BAdminKit::BAdminRequest request("Change a setting of this computer");
		status_t status = request.Go();
		if (status != B_OK) {
			fprintf(stderr, "r5-machine-file: no administrator Yes: %s\n",
				strerror(status));
			return 1;
		}
	}

	BMessenger login(kLoginSignature);
	if (!login.IsValid()) {
		fprintf(stderr, "r5-machine-file: Sign in (Login) is not running\n");
		return 1;
	}

	int result = 0;
	for (int i = 2; i < argc; i++) {
		if (!driver && i > 2)
			break;
		if (driver)
			target = argv[i];
		BMessage request(driver ? kMsgAdminSetDriverBlocked
			: kMsgAdminWriteMachineFile);
		if (driver) {
			request.AddString("driver", target);
			request.AddBool("blocked", block);
		} else {
			request.AddString("target", target);
			if (remove)
				request.AddBool("remove", true);
			else {
				request.AddData("data", B_RAW_TYPE, data.String(),
					data.Length());
			}
		}

		BMessage reply;
		status_t status = r5_admin_send(login, &request, &reply);
		if (status == B_OK)
			status = reply.GetInt32("error", B_PERMISSION_DENIED);
		if (status != B_OK) {
			fprintf(stderr, "r5-machine-file: %s: %s\n", target,
				strerror(status));
			result = 1;
		}
	}
	return result;
}
