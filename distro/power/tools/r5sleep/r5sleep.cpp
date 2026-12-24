/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * r5sleep: puts the computer to sleep, for testing while Settings does not
 * offer it (docs/POWER.md, section 6). Only for an administrator.
 *
 *	r5sleep [--wake <seconds>]
 *		returns after the wake; exit 1 and the reason when it stayed awake
 *	r5sleep --allow
 *		turns sleep on again after a wake that failed
 *	r5sleep --watch [<seconds>]
 *		prints what the programs hear, and takes <seconds> to get ready
 */


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <Looper.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <PowerRoster.h>
#include <String.h>

#include <PowerProtocol.h>


class SleepWatcher : public BLooper {
public:
	SleepWatcher(bool print, bigtime_t delay)
		:
		BLooper("sleep watcher"),
		fWoken(create_sem(0, "woken")),
		fStatus(B_ERROR),
		fPrint(print),
		fDelay(delay)
	{
	}

	virtual ~SleepWatcher()
	{
		delete_sem(fWoken);
	}

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what != kMsgPowerChanged) {
			BLooper::MessageReceived(message);
			return;
		}
		switch (message->GetInt32("change", 0)) {
			case B_POWER_WILL_SLEEP:
				if (!fPrint)
					break;
				printf("will sleep\n");
				fflush(stdout);
				snooze(fDelay);
				break;

			case B_POWER_DID_WAKE:
				fStatus = message->GetInt32("status", B_ERROR);
				fReason = message->GetString("reason", "");
				if (fPrint) {
					printf("did wake: %s%s%s\n", fStatus == B_OK
						? "slept" : "", fStatus == B_OK
						&& fReason.Length() > 0 ? ", but " : "",
						fReason.String());
					fflush(stdout);
				}
				release_sem(fWoken);
				break;
		}
	}

	// The power service tells about the wake. When it stops, or another one
	// takes its place, nobody will.
	status_t WaitForWake(const BMessenger& service, BString& reason)
	{
		while (true) {
			status_t status = acquire_sem_etc(fWoken, 1, B_RELATIVE_TIMEOUT,
				2000000);
			if (status == B_OK) {
				reason = fReason;
				return fStatus;
			}
			if (status != B_TIMED_OUT && status != B_INTERRUPTED) {
				reason = "";
				return status;
			}
			if (!service.IsValid()) {
				reason = "the power service stopped";
				return B_ERROR;
			}
		}
	}

private:
	sem_id		fWoken;
	status_t	fStatus;
	BString		fReason;
	bool		fPrint;
	bigtime_t	fDelay;
};


static int
usage()
{
	fprintf(stderr,
		"Usage: r5sleep [--wake <seconds>]\n"
		"       r5sleep --allow\n"
		"       r5sleep --watch [<seconds>]\n"
		"Puts the computer to sleep, and wakes it after <seconds> when you\n"
		"give them. --allow turns sleep on again after a wake that failed.\n"
		"--watch prints what the programs hear about a sleep.\n");
	return 1;
}


static bool
parse_seconds(const char* text, uint32& seconds)
{
	char* end;
	long value = strtol(text, &end, 10);
	if (end == text || *end != '\0' || value < 0 || value > 86400)
		return false;
	seconds = (uint32)value;
	return true;
}


int
main(int argc, char** argv)
{
	BPowerRoster roster;
	uint32 seconds = 0;
	bool watch = false;

	if (argc == 2 && strcmp(argv[1], "--allow") == 0) {
		status_t status = roster.AllowSleep();
		if (status != B_OK)
			fprintf(stderr, "r5sleep: %s\n", strerror(status));
		return status == B_OK ? 0 : 1;
	}
	if (argc >= 2 && argc <= 3 && strcmp(argv[1], "--watch") == 0) {
		watch = true;
		if (argc == 3 && !parse_seconds(argv[2], seconds))
			return usage();
	} else if (argc == 3 && strcmp(argv[1], "--wake") == 0) {
		if (!parse_seconds(argv[2], seconds) || seconds == 0)
			return usage();
	} else if (argc != 1)
		return usage();

	SleepWatcher* watcher = new SleepWatcher(watch,
		watch ? (bigtime_t)seconds * 1000000 : 0);
	watcher->Run();
	BMessenger target(watcher);
	const BMessenger service(R5_POWER_SERVICE_SIGNATURE);
	status_t status = BPowerRoster::StartWatching(target);
	BString reason;
	while (watch) {
		// until Ctrl-C
		if (status == B_OK)
			watcher->WaitForWake(service, reason);
		if (status != B_OK || !service.IsValid()) {
			fprintf(stderr, "r5sleep: %s\n", status != B_OK
				? strerror(status) : "the power service stopped");
			return 1;
		}
	}

	if (status == B_OK)
		status = roster.Sleep(seconds, &reason);
	if (status == B_OK)
		status = watcher->WaitForWake(service, reason);

	BPowerRoster::StopWatching(target);
	if (watcher->Lock())
		watcher->Quit();

	if (status != B_OK) {
		fprintf(stderr, "r5sleep: stayed awake: %s\n",
			reason.Length() > 0 ? reason.String() : strerror(status));
		return 1;
	}
	printf("r5sleep: slept and woke%s%s\n",
		reason.Length() > 0 ? ", but " : "", reason.String());
	return 0;
}
