// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// Test fixture for QEMU runs: adds a standard account with a password, or
// turns the guest account on, through Login's admin port, the same request
// Users & Accounts sends (kMsgAdminAdd 'r5aa', kMsgAdminSetGuestEnabled
// 'r5gs'). Runs as root; not part of the image.
//
// Build (scripts/build-stability-tests.sh):
//   g++ -o account_fixture account_fixture.cpp -lbe -lr5admin
// Run: account_fixture add NAME PASSWORD
//      account_fixture guest on|off

#include <Message.h>
#include <Messenger.h>

#include <R5Admin.h>

#include <stdio.h>
#include <string.h>


static int
send(BMessage& request)
{
	BMessenger login("application/x-vnd.Haiku-Login");
	if (!login.IsValid()) {
		fprintf(stderr, "Login is not running\n");
		return 1;
	}
	BMessage reply;
	status_t status = r5_admin_send(login, &request, &reply, 30000000LL);
	if (status != B_OK) {
		fprintf(stderr, "r5_admin_send: %s\n", strerror(status));
		return 1;
	}
	status_t error = reply.GetInt32("error", B_ERROR);
	printf("error=%d %s\n", (int)error, reply.GetString("text", ""));
	return error == B_OK ? 0 : 1;
}


int
main(int argc, char** argv)
{
	if (argc == 4 && strcmp(argv[1], "add") == 0) {
		BMessage request('r5aa');
		request.AddString("name", argv[2]);
		request.AddString("real", argv[2]);
		request.AddString("password", argv[3]);
		request.AddBool("admin", false);
		return send(request);
	}
	if (argc == 3 && strcmp(argv[1], "guest") == 0) {
		BMessage request('r5gs');
		request.AddBool("enabled", strcmp(argv[2], "on") == 0);
		return send(request);
	}
	fprintf(stderr, "usage: %s add NAME PASSWORD | guest on|off\n", argv[0]);
	return 2;
}
