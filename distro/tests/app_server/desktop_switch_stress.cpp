// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// Sign in, switch and log out in a loop, with windows on the screen, to look
// for the compose-slot race in app_server's compositor (6 Dec 2026: "reference
// count is negative" in Compositor::_WaitComposeSlot at Sign in).
//
// Runs as root. Sends app_server the same admin requests Login sends
// (LoginApp::_AppServerCreateDesktop / _AppServerActivateDesktop /
// _AppServerDestroyDesktop). One cycle:
//   1. a second account (uid SECOND) signs in: its desktop is created and
//      shown while window_stress and app_quit_stress run on the first one
//   2. window_stress and app_quit_stress run on the second desktop, as that
//      uid; halfway the screen switches to Sign in (uid 0)
//   3. back to the first account (uid FIRST), again with window_stress on
//      it, while the second desktop's programs end
//   4. the second account logs out: its desktop goes
// Each switch hides one compositor (SetHidden(true)) while the other may
// still have a late frame. Prints one "stab:" line per cycle on the serial
// port, with app_server's team, and stops when that team changes.
//
// Build (scripts/build-stability-tests.sh):
//   g++ -o desktop_switch_stress desktop_switch_stress.cpp -lbe -lr5admin
// Run: ./desktop_switch_stress FIRST_UID [cycles] [SECOND_UID] [TESTS_DIR]

#include <Messenger.h>
#include <OS.h>

#include <R5Admin.h>
#include <ServerProtocol.h>

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>


static const char* kAppServer = "application/x-vnd.Haiku-app_server";


static void
say(const char* format, ...)
{
	char text[512];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	printf("%s\n", text);
	fflush(stdout);
	FILE* serial = fopen("/dev/dprintf", "w");
	if (serial != NULL) {
		fprintf(serial, "stab: %s\n", text);
		fclose(serial);
	}
}


static status_t
admin(uint32 what, uid_t uid, bool activate = false)
{
	BMessenger appServer(kAppServer);
	if (!appServer.IsValid())
		return B_ERROR;
	BMessage request(what);
	request.AddInt32("user", (int32)uid);
	if (what == AS_R5_CREATE_DESKTOP)
		request.AddBool("activate", activate);
	BMessage reply;
	status_t status = r5_admin_send(appServer, &request, &reply, 20000000LL);
	if (status != B_OK)
		return status;
	return (status_t)reply.what;
}


static team_id
app_server_team()
{
	return BMessenger(kAppServer).Team();
}


//!	Starts a program as \a uid; it connects to that uid's desktop.
static pid_t
spawn(uid_t uid, const char* path, const char* a1, const char* a2,
	const char* a3 = NULL, const char* a4 = NULL)
{
	pid_t child = fork();
	if (child != 0)
		return child;
	char home[64];
	snprintf(home, sizeof(home), "/tmp/switchhome-%d", (int)uid);
	mkdir(home, 0755);
	chown(home, uid, uid);
	if (setgid(uid) != 0 || setuid(uid) != 0)
		_exit(126);
	setenv("HOME", home, 1);
	// quiet: their lines would fill the serial log
	int null = open("/dev/null", O_WRONLY);
	if (null >= 0) {
		dup2(null, 1);
		dup2(null, 2);
	}
	execl(path, path, a1, a2, a3, a4, (char*)NULL);
	_exit(127);
}


//!	Waits for \a child at most \a seconds, then kills it.
static int
reap(pid_t child, int seconds)
{
	if (child < 0)
		return -1;
	bigtime_t until = system_time() + (bigtime_t)seconds * 1000000;
	int status = 0;
	while (true) {
		pid_t done = waitpid(child, &status, WNOHANG);
		if (done == child)
			return WIFEXITED(status) ? WEXITSTATUS(status) : -2;
		if (done < 0)
			return -1;
		if (system_time() >= until) {
			kill(child, SIGKILL);
			waitpid(child, &status, 0);
			return -3;
		}
		snooze(100000);
	}
}


int
main(int argc, char** argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: %s FIRST_UID [cycles] [SECOND_UID] "
			"[TESTS_DIR]\n", argv[0]);
		return 2;
	}
	uid_t first = (uid_t)atoi(argv[1]);
	int cycles = argc > 2 ? atoi(argv[2]) : 32;
	uid_t second = argc > 3 ? (uid_t)atoi(argv[3]) : 2002;
	const char* tests = argc > 4 ? argv[4] : "/boot/home/stabtests";
	char windowStress[B_PATH_NAME_LENGTH];
	char appQuitStress[B_PATH_NAME_LENGTH];
	snprintf(windowStress, sizeof(windowStress), "%s/window_stress", tests);
	snprintf(appQuitStress, sizeof(appQuitStress), "%s/app_quit_stress",
		tests);

	team_id server = app_server_team();
	say("switch: start first %d second %d cycles %d app_server %" B_PRId32,
		(int)first, (int)second, cycles, server);
	int failures = 0;
	for (int cycle = 1; cycle <= cycles; cycle++) {
		bigtime_t start = system_time();
		// windows on the first desktop while the second account signs in
		pid_t ws1 = spawn(first, windowStress, "6", "4");
		snooze(2000000);
		status_t signIn = admin(AS_R5_CREATE_DESKTOP, second, true);

		// windows and quitting apps on the second desktop; halfway, the
		// screen switches to Sign in
		pid_t ws2 = spawn(second, windowStress, "6", "4");
		pid_t aq2 = spawn(second, appQuitStress, "12", "4", "60",
			"--no-blocker");
		snooze(3000000);
		status_t toLogin = admin(AS_R5_ACTIVATE_DESKTOP, 0);
		snooze(1000000);

		// back to the first account, with windows on it again
		status_t back = admin(AS_R5_ACTIVATE_DESKTOP, first);
		int r1 = reap(ws1, 30);
		pid_t ws3 = spawn(first, windowStress, "4", "4");
		snooze(1500000);
		int r2 = reap(ws2, 30);
		int r3 = reap(aq2, 90);
		int r4 = reap(ws3, 30);

		// the second account logs out (its desktop is hidden)
		status_t logOut = admin(AS_R5_DESTROY_DESKTOP, second);

		team_id now = app_server_team();
		bool ok = signIn == B_OK && toLogin == B_OK && back == B_OK
			&& logOut == B_OK && now == server;
		if (!ok)
			failures++;
		say("switch: cycle %d %s sign-in %s login %s back %s log-out %s "
			"children %d/%d/%d/%d app_server %" B_PRId32 " %" B_PRId64 " ms",
			cycle, ok ? "ok" : "FAIL", strerror(signIn), strerror(toLogin),
			strerror(back), strerror(logOut), r1, r2, r3, r4, now,
			(system_time() - start) / 1000);
		if (now != server) {
			say("switch: FAIL app_server team changed (%" B_PRId32 " -> %"
				B_PRId32 ")", server, now);
			break;
		}
	}
	say("switch: end failures %d", failures);
	return failures == 0 ? 0 : 1;
}
