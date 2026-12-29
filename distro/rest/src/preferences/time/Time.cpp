/*
 * Copyright 2002-2021, Haiku. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Andrew McCall <mccall@digitalparadise.co.uk>
 *		Mike Berg <mike@berg-net.us>
 *		Julun <host.haiku@gmx.de>
 *		Hamish Morrison <hamish@lavabit.com>
 *		Panagiotis "Ivory" Vasilopoulos <git@n0toose.net>
 */


#include "Time.h"

#include <locale.h>
#include <stdio.h>
#include <unistd.h>

#include <AboutWindow.h>
#include <Alert.h>
#include <Catalog.h>
#include <Locale.h>
#include <LocaleRoster.h>

#include "NetworkTimeView.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5UI.h>

#include <time.h>
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Time"


const char* kAppSignature = "application/x-vnd.Haiku-Time";


TimeApplication::TimeApplication()
	:
	BApplication(kAppSignature),
	fWindow(NULL)
{
}


TimeApplication::~TimeApplication()
{
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The Time preferences are the Date and time page of Settings (#5666): open
// it and quit. "Time --update" below stays: the time sync at boot runs it
// (data/launch/r5-time).
void
TimeApplication::ReadyToRun()
{
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("Time");
	r5_settings_open_page("datetime");
	Quit();
}
// SPDX-SnippetEnd


void
TimeApplication::AboutRequested()
{
	BAboutWindow* window = new BAboutWindow(B_TRANSLATE_SYSTEM_NAME(
		"Time & Date"), kAppSignature);

	const char* authors[] = {
		"Mike Berg",
		"Andrew Edward McCall",
		"Hamish Morrison",
		"Philippe Saint-Pierre",
		"Panagiotis \"Ivory\" Vasilopoulos",
		"Julun",
		NULL
	};

	window->AddCopyright(2021, "Haiku, Inc.");
	window->AddAuthors(authors);

	window->Show();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// No window: a message for it (Deskbar's 'SlCk', B_LOCALE_CHANGED) has
// nobody to go to while the launcher opens the page.
void
TimeApplication::MessageReceived(BMessage* message)
{
	BApplication::MessageReceived(message);
}
// SPDX-SnippetEnd


int
main(int argc, char** argv)
{
	if (argc > 1) {
		if (strcmp(argv[1], "--update") != 0) {
			fprintf(stderr, "Usage: %s [--update]\n", argv[0]);
			fprintf(stderr, "    --update    Optionally force an NTP clock sync and exit\n\n");
			return 0;
		}

		Settings settings;
		const char* errorString = NULL;
		int32 errorCode = 0;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// "--retry" (data/launch/r5-time, issue #5668): when the network just
		// came back, the address or the name server can be a moment later.
		status_t status = update_time(settings, &errorString, &errorCode);
		if (argc > 2 && strcmp(argv[2], "--retry") == 0) {
			static const uint32 kRetryDelays[] = {5, 15, 40};
			for (size_t i = 0; status != B_OK && i < B_COUNT_OF(kRetryDelays);
					i++) {
				sleep(kRetryDelays[i]);
				settings.Load();
				if (!settings.GetSynchronizeAtBoot())
					break;
				errorCode = 0;
				status = update_time(settings, &errorString, &errorCode);
			}
		}
		// The Settings destructor writes the whole file, and this can have
		// taken a while: start from what the file has now, so that a change
		// made on the Date and time page meanwhile is not undone.
		settings.Load();
		if (status == B_OK) {
			// The Date and time page shows when (issue #5666); the
			// Settings destructor saves it.
			settings.SetLastSynchronized(time(NULL));
			printf("Synchronization successful\n");
		} else if (errorCode != 0) {
			printf("The following error occurred "
					"while synchronizing:\n%s: %s\n",
				errorString, strerror(errorCode));
		} else {
			printf("The following error occurred while synchronizing:\n%s\n",
				errorString);
		}
		// SPDX-SnippetEnd
	} else {
		setlocale(LC_ALL, "");

		TimeApplication app;
		setuid(0);
		app.Run();
	}

	return 0;
}

