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
 *
 * <target> is relative to /boot/system/settings, for example
 * kernel/drivers/radeon_hd. Login decides which targets it takes.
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
	if (argc != 3)
		return usage();
	const char* target = remove ? argv[2] : argv[1];

	BString data;
	if (!remove && !read_input(argv[2], data))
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

	BMessage request(kMsgAdminWriteMachineFile);
	request.AddString("target", target);
	if (remove)
		request.AddBool("remove", true);
	else
		request.AddData("data", B_RAW_TYPE, data.String(), data.Length());

	BMessenger login(kLoginSignature);
	if (!login.IsValid()) {
		fprintf(stderr, "r5-machine-file: Sign in (Login) is not running\n");
		return 1;
	}
	BMessage reply;
	status_t status = r5_admin_send(login, &request, &reply);
	if (status == B_OK)
		status = reply.GetInt32("error", B_PERMISSION_DENIED);
	if (status != B_OK) {
		fprintf(stderr, "r5-machine-file: %s: %s\n", target, strerror(status));
		return 1;
	}
	return 0;
}
