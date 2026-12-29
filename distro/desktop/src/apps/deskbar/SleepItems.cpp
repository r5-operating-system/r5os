/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SleepItems.h"

#include <ctype.h>
#include <string.h>
#include <syslog.h>

#include <Application.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Menu.h>
#include <MenuItem.h>
#include <Message.h>
#include <MessageRunner.h>
#include <Messenger.h>
#include <Notification.h>
#include <PowerRoster.h>
#include <R5Icons.h>
#include <String.h>

#include "BarApp.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SleepItems"

// after the context: its sentences are translated here
#include "SleepReason.h"


static const char* const kSettingsSignature = "application/x-vnd.R5OS-Settings";
static const char* const kPowerSignature = "application/x-vnd.Haiku-PowerStatus";
	// the battery, the icon of the Power page (module_icon() of Settings)
static const float kNoticeIconSize = 32;
static const bigtime_t kRetryTime = 2000000;
static const int32 kMaxTries = 15;
	// right after signing in the notification server may not be there yet


namespace R5Deskbar {


void
AddSleepItem(BMenu* menu, bool enabled)
{
	if (!BPowerRoster().CanSleep())
		return;
	BMenuItem* item = new BMenuItem(B_TRANSLATE("Sleep"),
		new BMessage(kSuspendSystem));
	item->SetEnabled(enabled);
	menu->AddItem(item);
}


void
GoToSleep()
{
	BString reason;
	status_t status = BPowerRoster().Sleep(0, &reason);
	if (status != B_OK) {
		syslog(LOG_INFO, "Deskbar: the computer stays awake: %s\n",
			reason.IsEmpty() ? strerror(status) : reason.String());
	}
}


void
WatchSleep()
{
	status_t status = BPowerRoster::StartWatching(BMessenger(be_app));
	if (status != B_OK) {
		syslog(LOG_WARNING, "Deskbar: no notifications about sleep: %s\n",
			strerror(status));
	}
}


//! The kernel's reason as a sentence in the person's language
static BString
sleep_reason_sentence(const char* reason)
{
	char name[128];
	const char* text = sleep_reason_text(reason, name, sizeof(name));
	if (text != NULL) {
		BString sentence(B_TRANSLATE_NOCOLLECT(text));
		sentence.ReplaceFirst("%name%", name);
		return sentence;
	}
	// One that seldom comes, for example with the text of an error: as it is.
	BString sentence(reason);
	if (sentence.IsEmpty())
		return sentence;
	sentence.SetByteAt(0, toupper((unsigned char)sentence.ByteAt(0)));
	if (!sentence.EndsWith("."))
		sentence << '.';
	return sentence;
}


void
ShowSleepNotice(const BMessage* message)
{
	BString title;
	BString text;
	const char* id;
	bool off = false;
	switch (message->GetInt32("change", 0)) {
		case B_POWER_SLEEP_REFUSED:
			title = B_TRANSLATE("The computer stays awake");
			text = sleep_reason_sentence(message->GetString("reason", ""));
			id = "r5-sleep-refused";
			break;
		case B_POWER_SLEEP_OFF:
			title = B_TRANSLATE("Sleep is off");
			text = B_TRANSLATE_NOCOLLECT(
				sleep_off_text(message->GetString("reason", "")));
			id = "r5-sleep-off";
			off = true;
			break;
		default:
			return;
	}

	BNotification notification(B_INFORMATION_NOTIFICATION);
	notification.SetGroup(B_TRANSLATE("Power"));
	notification.SetTitle(title);
	notification.SetContent(text);
	notification.SetMessageID(id);
	if (off || BPowerRoster().WakeFailed()) {
		// a click opens the page with "Turn on again"
		notification.SetOnClickApp(kSettingsSignature);
		notification.AddOnClickArg("--page");
		notification.AddOnClickArg("power");
	}
	BBitmap* icon = r5_mime_icon_bitmap(kPowerSignature, kNoticeIconSize);
	if (icon != NULL)
		notification.SetIcon(icon);
	delete icon;
	status_t status = notification.Send();
	const int32 tries = message->GetInt32("tries", 0) + 1;
	if (status != B_OK && tries < kMaxTries) {
		BMessage again(*message);
		again.SetInt32("tries", tries);
		if (BMessageRunner::StartSending(BMessenger(be_app), &again, kRetryTime,
				1) == B_OK) {
			return;
		}
	}
	syslog(LOG_INFO, "Deskbar: notification \"%s\" \"%s\": %s\n",
		title.String(), text.String(), strerror(status));
}


}	// namespace R5Deskbar
