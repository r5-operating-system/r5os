// SPDX-License-Identifier: MIT
// Copyright 2026 R5 Operating System Contributors
//
// For the out-of-memory test (scripts/oom-measure.py --language): sets the
// preferred language of the signed-in person, the way the Locale preferences
// do, and asks that person's notification server to quit, so the test can
// start it again with the new catalog.
//
// Build: x86_64-unknown-haiku-g++ -O2 -I<haiku>/headers/private/locale
//        -o oom_locale oom_locale.cpp -lbe

#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <Application.h>
#include <List.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <Roster.h>

#include <MutableLocaleRoster.h>


static const char* kNotificationServer
	= "application/x-vnd.Haiku-notification_server";


int
main(int argc, char** argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s <language>\n", argv[0]);
		return 1;
	}

	BApplication app("application/x-vnd.R5-oom-locale");

	BMessage languages;
	languages.AddString("language", argv[1]);
	status_t status = BPrivate::MutableLocaleRoster::Default()
		->SetPreferredLanguages(&languages);
	printf("language %s: %s\n", argv[1], strerror(status));
	if (status != B_OK)
		return 1;

	// quit this person's notification server, not the uid 0 copy
	BList teams;
	be_roster->GetAppList(kNotificationServer, &teams);
	for (int32 i = 0; i < teams.CountItems(); i++) {
		team_id team = (team_id)(addr_t)teams.ItemAt(i);
		team_info info;
		if (get_team_info(team, &info) != B_OK || info.uid != getuid())
			continue;
		BMessenger(NULL, team).SendMessage(B_QUIT_REQUESTED);
		for (int32 wait = 0; wait < 50
				&& get_team_info(team, &info) == B_OK; wait++)
			snooze(100000);
		printf("notification server %" B_PRId32 " quit: %s\n", team,
			get_team_info(team, &info) == B_OK ? "no" : "yes");
	}
	return 0;
}
