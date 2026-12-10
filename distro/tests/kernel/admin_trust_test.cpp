/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test program for the installer audit's M1 and M2 (#5051,
 * docs/reviews/SECURITY-AUDIT-INSTALLER-2026-12.md). Not in the image;
 * scripts/build-stability-tests.sh builds it, scripts/admin-trust-guest.sh
 * runs it. Run it as the signed-in person, not as uid 0.
 *
 *   admin_trust_test yes-efi [TEAMFILE]
 *       asks the administrator prompt (BAdminKit::BAdminRequest) and,
 *       with a Yes, calls r5_efi_add_boot_entry(),
 *       r5_efi_add_extra_boot_entry() and r5_efi_set_boot_next(). M1:
 *       every call must say "not allowed". With TEAMFILE it first writes
 *       its team there and waits until root writes its grant, as Login
 *       does after a Yes (scripts/admin-trust-root.sh), and asks nothing:
 *       sudo_server decides by that grant file.
 *   admin_trust_test register SIGNATURE SECONDS
 *       registers SIGNATURE as this program's own and answers
 *       R5_ADMIN_PORT_REQUEST with a port of its own; prints every admin
 *       request that reaches that port. M2: a service's signature in the
 *       hands of an account that is not uid 0.
 *   admin_trust_test send SIGNATURE
 *       r5_admin_send() to SIGNATURE. M2: a team that is not uid 0 must
 *       not get the request.
 *
 * Every line starts with "admintest:".
 */


#include <Application.h>
#include <Message.h>
#include <Messenger.h>
#include <R5Admin.h>
#include <String.h>

#include <OS.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>


static const uint32 kTestRequest = 'r5Tq';


static void
print_status(const char* what, status_t status)
{
	printf("admintest: %s: %s (0x%" B_PRIx32 ")\n", what, strerror(status),
		status);
	fflush(stdout);
}


static int
yes_efi(const char* teamFile)
{
	BApplication app("application/x-vnd.R5OS-admin-trust-test");
	printf("admintest: uid %d, team %" B_PRId32 "\n", (int)getuid(),
		app.Team());
	if (teamFile != NULL) {
		// The root part of the test writes this team's grant, as Login
		// does after a Yes, and then creates "<teamFile>.granted".
		FILE* file = fopen(teamFile, "w");
		if (file != NULL) {
			fprintf(file, "%" B_PRId32 "\n", app.Team());
			fclose(file);
		}
		BString granted(teamFile);
		granted << ".granted";
		for (int i = 0; i < 60 && access(granted.String(), F_OK) != 0; i++)
			snooze(1000000);
	}
	status_t status;
	if (teamFile == NULL) {
		BAdminKit::BAdminRequest request("Test the firmware start menu");
		status = request.Go(60 * 1000000LL);
		print_status("administrator prompt", status);
		if (status != B_OK) {
			printf("admintest: SKIP no Yes, so M1 was not tried\n");
			return 1;
		}
	} else {
		// sudo_server reads the grant file (r5_admin_sender_elevated());
		// Login keeps its own list, so Go() would still ask.
		printf("admintest: the grant file names this team\n");
		// Control: an elevated team may write a machine settings file
		// through Login. Write the file back unchanged.
		const char* kTarget = "networktime settings";
		BString path("/boot/system/settings/");
		path << kTarget;
		BString data;
		FILE* file = fopen(path.String(), "r");
		if (file != NULL) {
			char buffer[4096];
			size_t size = fread(buffer, 1, sizeof(buffer), file);
			data.SetTo(buffer, size);
			fclose(file);
		}
		BString error;
		status = r5_admin_write_machine_file(kTarget, data.String(),
			data.Length(), error);
		print_status("control: write a machine file with the grant", status);
		if (error.Length() > 0)
			printf("admintest: Login says: %s\n", error.String());
	}

	int failures = 0;
	uint16 number = 0xffff;
	status = r5_efi_add_boot_entry("/dev/disk/virtual/ram/0/raw",
		"\\EFI\\BOOT\\BOOTX64.EFI", &number);
	print_status("r5_efi_add_boot_entry", status);
	failures += status != B_NOT_ALLOWED;
	status = r5_efi_add_extra_boot_entry("/dev/disk/virtual/ram/0/raw",
		"\\EFI\\BOOT\\BOOTX64.EFI", "R5 test", &number);
	print_status("r5_efi_add_extra_boot_entry", status);
	failures += status != B_NOT_ALLOWED;
	status = r5_efi_set_boot_next(0);
	print_status("r5_efi_set_boot_next", status);
	failures += status != B_NOT_ALLOWED;

	printf("admintest: %s M1, %d of 3 calls not refused\n",
		failures == 0 ? "PASS" : "FAIL", failures);
	return failures == 0 ? 0 : 1;
}


struct port_watch {
	port_id	port;
	int32	received;
};


static status_t
watch_port(void* data)
{
	port_watch* watch = (port_watch*)data;
	while (true) {
		int32 code;
		char buffer[256];
		ssize_t size = read_port(watch->port, &code, buffer, sizeof(buffer));
		if (size < 0)
			return B_OK;
		atomic_add(&watch->received, 1);
		printf("admintest: the port got a message (code 0x%" B_PRIx32
			", %zd bytes)\n", code, size);
		fflush(stdout);
	}
}


class Impostor : public BApplication {
public:
	Impostor(const char* signature, status_t* error)
		:
		BApplication(signature, error),
		fWatch{-1, 0}
	{
		fWatch.port = create_port(8, "admin trust test");
		resume_thread(spawn_thread(watch_port, "watch", B_NORMAL_PRIORITY,
			&fWatch));
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == R5_ADMIN_PORT_REQUEST) {
			printf("admintest: got R5_ADMIN_PORT_REQUEST, answering with "
				"port %" B_PRId32 "\n", fWatch.port);
			fflush(stdout);
			r5_admin_port_reply(message, fWatch.port);
			return;
		}
		BApplication::MessageReceived(message);
	}

	virtual void ReadyToRun()
	{
		printf("admintest: registered, team %" B_PRId32 "\n", Team());
		fflush(stdout);
		// Quit after fSeconds from a thread of its own: Run() keeps the
		// main thread.
		resume_thread(spawn_thread([](void* data) -> status_t {
				Impostor* app = (Impostor*)data;
				snooze(app->fSeconds * 1000000LL);
				BMessenger(app).SendMessage(B_QUIT_REQUESTED);
				return B_OK;
			}, "timer", B_NORMAL_PRIORITY, this));
	}

	int		fSeconds = 0;

	int32 Received() const { return fWatch.received; }

private:
	port_watch	fWatch;
};


static int
register_signature(const char* signature, int seconds)
{
	status_t error = B_OK;
	Impostor* app = new Impostor(signature, &error);
	print_status("BApplication", error);
	if (error != B_OK) {
		printf("admintest: the registrar refused %s\n", signature);
		delete app;
		return 0;
	}
	app->fSeconds = seconds;
	app->Run();
	printf("admintest: %" B_PRId32 " admin messages reached this team\n",
		app->Received());
	fflush(stdout);
	delete app;
	return 0;
}


static int
send_request(const char* signature)
{
	BApplication app("application/x-vnd.R5OS-admin-trust-client");
	BMessenger service(signature);
	printf("admintest: %s is team %" B_PRId32 "\n", signature, service.Team());
	BMessage request(kTestRequest);
	request.AddString("secret", "not for this team");
	BMessage reply;
	status_t status = r5_admin_send(service, &request, &reply, 5000000);
	print_status("r5_admin_send", status);
	team_info info;
	if (service.Team() >= 0 && get_team_info(service.Team(), &info) == B_OK)
		printf("admintest: that team runs as uid %d\n", (int)info.uid);
	printf("admintest: %s M2 send\n", status != B_OK ? "PASS" : "FAIL");
	return status != B_OK ? 0 : 1;
}


int
main(int argc, char** argv)
{
	if (argc >= 2 && strcmp(argv[1], "yes-efi") == 0)
		return yes_efi(argc >= 3 ? argv[2] : NULL);
	if (argc >= 4 && strcmp(argv[1], "register") == 0)
		return register_signature(argv[2], atoi(argv[3]));
	if (argc >= 3 && strcmp(argv[1], "send") == 0)
		return send_request(argv[2]);
	fprintf(stderr, "usage: %s yes-efi | register SIGNATURE SECONDS | "
		"send SIGNATURE\n", argv[0]);
	return 2;
}
