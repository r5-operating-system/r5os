/*
 * Copyright 2010-2017, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Pier Luigi Fiorini, pierluigi.fiorini@gmail.com
 */


#include "NotificationServer.h"

#include <stdlib.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <string.h>
// SPDX-SnippetEnd

#include <Alert.h>
#include <Beep.h>
#include <Notification.h>
#include <Notifications.h>
#include <PropertyInfo.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
#include <Themes.h>
#include <WindowEffects.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Bitmap.h>
#include <Catalog.h>
#include <LocaleRoster.h>
#include <Path.h>
#include <R5Icons.h>
#include <String.h>
#include <system_info.h>
// SPDX-SnippetEnd
#include <Roster.h>

#include "NotificationWindow.h"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "NotificationServer"


/*!	The kernel closed a team because the computer ran out of memory; the
	registrar passes the B_TEAM_DELETED message on (docs/KERNEL.md, "Out of
	memory"). Tell the person which application was closed, with its
	localized name and icon when the registrar knew its file.
*/
static void
r5_show_out_of_memory(const BMessage* message)
{
	BString name = message->GetString("r5:name", "");
	BBitmap* icon = NULL;
	entry_ref ref;
	if (message->FindRef("be:ref", &ref) == B_OK) {
		BString localized;
		if (BLocaleRoster::Default()->GetLocalizedFileName(localized, ref)
				== B_OK && localized.Length() > 0)
			name = localized;
		else if (ref.name != NULL)
			name = ref.name;
		BPath path(&ref);
		if (path.InitCheck() == B_OK)
			icon = r5_file_icon_bitmap(path.Path(), 32);
	}
	if (name.Length() == 0)
		name = B_TRANSLATE("An application");

	BString content(B_TRANSLATE(
		"%app% was closed because the computer ran out of memory."));
	content.ReplaceFirst("%app%", name);

	BNotification notification(B_IMPORTANT_NOTIFICATION);
	notification.SetGroup(B_TRANSLATE("System"));
	notification.SetTitle(B_TRANSLATE("Out of memory"));
	notification.SetContent(content);
	if (icon != NULL)
		notification.SetIcon(icon);
	delete icon;

	BMessage archive(kNotificationMessage);
	status_t status = notification.Archive(&archive);
	if (status == B_OK)
		status = be_app->PostMessage(&archive);
	debug_printf("R5 out of memory notice: showing \"%s\": %s\n",
		name.String(), strerror(status));
}
// SPDX-SnippetEnd


const char* kSoundNames[] = {
	"Notification information",
	"Notification important",
	"Notification error",
	"Notification progress",
	NULL
};


NotificationServer::NotificationServer(status_t& error)
	:
	BServer(kNotificationServerSignature, true, &error)
{
}


NotificationServer::~NotificationServer()
{
}


void
NotificationServer::ReadyToRun()
{
	fWindow = new NotificationWindow();
}


void
NotificationServer::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kNotificationMessage:
		{
			// Skip this message if we don't have the window
			if (!fWindow)
				return;

			// Emit a sound for this event
			// Progress notifications only emit a sound if the visible percentage changed
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Fast user switching (Q5): do not beep while this session is hidden.
			if (!fWindow->IsSessionHidden()) {
// SPDX-SnippetEnd
				int32 type = 0;
				if (message->FindInt32("_type", &type) == B_OK) {
					if (type < (int32)(sizeof(kSoundNames) / sizeof(const char*))
						&& type != B_PROGRESS_NOTIFICATION)
						system_beep(kSoundNames[type]);
				}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			}
// SPDX-SnippetEnd

			// Let the notification window handle this message
			BMessenger(fWindow).SendMessage(message);
			break;
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case B_SYSTEM_OBJECT_UPDATE:
			if (message->GetBool("r5:out_of_memory", false))
				r5_show_out_of_memory(message);
			break;
		case R5_ADMIN_PORT_REQUEST:
			if (fWindow != NULL && fWindow->AdminPort() >= 0)
				r5_admin_port_reply(message, fWindow->AdminPort());
			break;
		case BAppearanceKit::B_THEME_CHANGED:
		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
			// they reach the application: the window draws its look again
			if (fWindow != NULL)
				BMessenger(fWindow).SendMessage(message);
			break;
// SPDX-SnippetEnd
		default:
			BApplication::MessageReceived(message);
	}
}


status_t
NotificationServer::GetSupportedSuites(BMessage* msg)
{
	msg->AddString("suites", "suite/x-vnd.Haiku-notification_server");

	BPropertyInfo info(main_prop_list);
	msg->AddFlat("messages", &info);

	return BApplication::GetSupportedSuites(msg);
}


BHandler*
NotificationServer::ResolveSpecifier(BMessage* msg, int32 index,
	BMessage* spec, int32 from, const char* prop)
{
	BPropertyInfo info(main_prop_list);

	if (strcmp(prop, "message") == 0) {
		BMessenger messenger(fWindow);
		messenger.SendMessage(msg, fWindow);
		return NULL;
	}

	return BApplication::ResolveSpecifier(msg, index, spec, from, prop);
}


// #pragma mark -


int
main(int argc, char* argv[])
{
	int32 i = 0;

	// Add system sounds
	while (kSoundNames[i] != NULL)
		add_system_beep_event(kSoundNames[i++], 0);

	// Start!
	status_t error;
	NotificationServer server(error);
	if (error == B_OK)
		server.Run();

	return error == B_OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
