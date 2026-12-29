/*
 * Copyright 2006-2007, Axel Dörfler, axeld@pinc-software.de.
 * All rights reserved. Distributed under the terms of the MIT License.
 */
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The helpers of Haiku's FileTypes.cpp (src/preferences/filetypes) that the
// FileTypes windows built into the File types page of Settings call (issue
// #5677): is_application() and error_alert() as Haiku has them, and R5's
// place_sub_window(), as in R5's FileTypes.cpp. FileTypes.cpp itself is the
// program, so the page cannot link it.


#include "FileTypes.h"
// SPDX-SnippetEnd

#include <AppFileInfo.h>
#include <Alert.h>
#include <Catalog.h>
#include <File.h>
#include <Locale.h>
#include <Window.h>

#include <stdio.h>
#include <string.h>
#include <strings.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FileTypes"


bool
is_application(BFile& file)
{
	BAppFileInfo appInfo(&file);
	if (appInfo.InitCheck() != B_OK)
		return false;

	char type[B_MIME_TYPE_LENGTH];
	if (appInfo.GetType(type) != B_OK
		|| strcasecmp(type, B_APP_MIME_TYPE))
		return false;

	return true;
}


void
error_alert(const char* message, status_t status, alert_type type)
{
	char warning[512];
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// R5: the messages are whole sentences now, so the reason goes on a
	// line of its own; the title is the page's name (owner, 18 Dec 2026).
	if (status != B_OK) {
		snprintf(warning, sizeof(warning), "%s\n\n%s", message,
			strerror(status));
	}

	BAlert* alert = new BAlert(B_TRANSLATE("File types"),
		status == B_OK ? message : warning,
		B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, type);
// SPDX-SnippetEnd
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
place_sub_window(BWindow* window, BWindow* over)
{
	BRect frame = over->Frame();
	window->MoveTo(frame.left + (frame.Width() - window->Frame().Width()) / 2.0f,
		frame.top + (frame.Height() - window->Frame().Height()) / 2.0f);
}
// SPDX-SnippetEnd
