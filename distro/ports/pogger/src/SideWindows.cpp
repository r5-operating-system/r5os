/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The windows to add a feed, to change it, and with the settings.
 */


#include "SideWindows.h"

#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ControlLook.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <StringFormat.h>
#include <StringView.h>

#include <AccentButton.h>
#include <ChromeView.h>
#include <TextField.h>

#include <string.h>

#include "FeedParser.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SideWindows"


using namespace BAppearanceKit;


static const uint32 kMsgOK = 'pgok';
static const uint32 kMsgInterval = 'pgiv';
static const uint32 kMsgNotify = 'pgno';
static const uint32 kMsgChoose = 'pgch';
static const uint32 kMsgFolder = 'pgfo';

static const int32 kIntervals[] = { 0, 1, 2, 3, 4, 7, 13, 25 };
	// never, half an hour, and 1, 2, 3, 6, 12 and 24 hours


BString
web_address(const char* typed)
{
	BString address(typed);
	address.Trim();
	if (address.IFindFirst("feed:") == 0) {
		address.Remove(0, 5);
		if (address.FindFirst("//") == 0)
			address.Prepend("https:");
	}
	if (!address.IsEmpty() && address.FindFirst("://") < 0)
		address.Prepend("https://");
	return address;
}


static BButton*
cancel_button()
{
	return new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
}


static BTextField*
wide_field(const char* name, const char* text)
{
	BTextField* field = new BTextField(name);
	field->SetText(text);
	field->SetExplicitMinSize(BSize(px(340), B_SIZE_UNSET));
	return field;
}


// #pragma mark - AddFeedWindow


AddFeedWindow::AddFeedWindow(BWindow* main, const char* address)
	:
	SideWindow(main, B_TRANSLATE("Add feed")),
	fCall(this)
{
	fAddress = wide_field("address", address);
	fAddress->SetPlaceholder("https://");
	fStatus = new BStringView("status", "");
	fStatus->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fStatus->SetExplicitMinSize(BSize(0, B_SIZE_UNSET));
	fStatus->SetTruncation(B_TRUNCATE_END);
	fAdd = new BAccentButton("add", B_TRANSLATE("Add"), new BMessage(kMsgOK));
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.Add(new BStringView("text",
			B_TRANSLATE("Address of a website or a feed:")))
		.Add(fAddress)
		.Add(fStatus)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel_button())
			.Add(fAdd)
			.End();
	SetDefaultButton(fAdd);
	fAddress->MakeFocus(true);
	Place();
}


void
AddFeedWindow::_Add()
{
	if (fCall.IsBusy())
		return;
	const BString address = web_address(fAddress->Text());
	if (!is_web_address(address.String())) {
		_Finish(B_TRANSLATE("Type an address such as haiku-os.org."));
		return;
	}
	fAddress->SetText(address);
	BMessage subscribe(kMsgSubscribe);
	subscribe.AddString("address", address);
	if (fCall.Start(subscribe) != B_OK) {
		_Finish(B_TRANSLATE("Pogger cannot look for feeds."));
		return;
	}
	fAdd->SetEnabled(false);
	fStatus->SetText(B_TRANSLATE("Looking for the feed" B_UTF8_ELLIPSIS));
}


void
AddFeedWindow::_Finish(const char* text)
{
	fCall.Finished();
	fAdd->SetEnabled(true);
	fStatus->SetText(text);
	fAddress->MakeFocus(true);
}


void
AddFeedWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOK:
			_Add();
			break;
		case kMsgAddFeed:
			// another address while this window is open
			if (!fCall.IsBusy())
				fAddress->SetText(message->GetString("address", ""));
			break;
		case kMsgCheckUpdater:
			if (fCall.IsGone())
				_Finish(B_TRANSLATE("Something went wrong. Try again."));
			break;
		case kMsgSubscribed:
			switch (message->GetInt32("result", kNotReachable)) {
				case kSubscribed:
				{
					BMessage added(kMsgFeedAdded);
					added.AddString("name", message->GetString("name", ""));
					Tell(added);
					fCall.Finished();
					PostMessage(B_QUIT_REQUESTED);
					break;
				}
				case kNoFeedThere:
					_Finish(B_TRANSLATE("This website has no feed."));
					break;
				case kAlreadySubscribed:
				{
					BString text(B_TRANSLATE("You already have this feed: "
						"%name%."));
					text.ReplaceFirst("%name%", message->GetString("name", ""));
					_Finish(text);
					break;
				}
				case kCannotSave:
					_Finish(B_TRANSLATE("The articles cannot be saved."));
					break;
				default:
					_Finish(B_TRANSLATE("This address does not answer."));
					break;
			}
			break;
		default:
			SideWindow::MessageReceived(message);
			break;
	}
}


// #pragma mark - EditFeedWindow


EditFeedWindow::EditFeedWindow(BWindow* main, const Subscription& subscription)
	:
	SideWindow(main, B_TRANSLATE("Edit feed")),
	fRef(subscription.ref)
{
	fName = wide_field("name", subscription.name);
	fAddress = wide_field("address", subscription.address);
	BAccentButton* save = new BAccentButton("save", B_TRANSLATE("Save"),
		new BMessage(kMsgOK));
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.Add(new BStringView("name label", B_TRANSLATE("Name:")))
		.Add(fName)
		.Add(new BStringView("address label", B_TRANSLATE("Address:")))
		.Add(fAddress)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel_button())
			.Add(save)
			.End();
	SetDefaultButton(save);
	fName->MakeFocus(true);
	Place();
}


void
EditFeedWindow::MessageReceived(BMessage* message)
{
	if (message->what != kMsgOK) {
		SideWindow::MessageReceived(message);
		return;
	}
	BString name(fName->Text());
	name.Trim();
	const BString address = web_address(fAddress->Text());
	if (name.IsEmpty()) {
		warn(B_TRANSLATE("Type a name."));
		fName->MakeFocus(true);
		return;
	}
	if (!is_web_address(address.String())) {
		warn(B_TRANSLATE("Type an address such as haiku-os.org."));
		fAddress->MakeFocus(true);
		return;
	}
	BMessage changed(kMsgFeedChanged);
	changed.AddRef("ref", &fRef);
	changed.AddString("name", name);
	changed.AddString("address", address);
	Tell(changed);
	PostMessage(B_QUIT_REQUESTED);
}


// #pragma mark - SettingsWindow


static BString
interval_label(int32 interval)
{
	const int32 minutes = interval_minutes(interval);
	if (minutes == 0)
		return B_TRANSLATE("Never");
	if (minutes == 30)
		return B_TRANSLATE("Every half hour");
	if (minutes == 24 * 60)
		return B_TRANSLATE("Every day");
	BString text;
	static BStringFormat format(B_TRANSLATE("{0, plural,"
		"one{Every hour}other{Every # hours}}"));
	format.Format(text, minutes / 60);
	return text;
}


SettingsWindow::SettingsWindow(BWindow* main)
	:
	SideWindow(main, B_TRANSLATE("Settings")),
	fPanel(NULL)
{
	fSettings.Load();
	BPopUpMenu* menu = new BPopUpMenu("intervals");
	bool found = false;
	for (size_t i = 0; i < B_COUNT_OF(kIntervals); i++) {
		found = found || kIntervals[i] == fSettings.interval;
		if (!found && kIntervals[i] > fSettings.interval) {
			// Pogger 0.0.1 had more choices.
			found = true;
			BMessage* message = new BMessage(kMsgInterval);
			message->AddInt32("interval", fSettings.interval);
			menu->AddItem(new BMenuItem(interval_label(fSettings.interval),
				message));
		}
		BMessage* message = new BMessage(kMsgInterval);
		message->AddInt32("interval", kIntervals[i]);
		menu->AddItem(new BMenuItem(interval_label(kIntervals[i]), message));
	}
	fInterval = new BMenuField("interval",
		B_TRANSLATE("Look for new articles:"), menu);
	fNotifyNew = new BCheckBox("new",
		B_TRANSLATE("Tell me about new articles"), new BMessage(kMsgNotify));
	fNotifyFailure = new BCheckBox("failure",
		B_TRANSLATE("Tell me when a feed cannot be updated"),
		new BMessage(kMsgNotify));
	fFolder = new BStringView("folder", "");
	fFolder->SetTruncation(B_TRUNCATE_MIDDLE);
	fFolder->SetExplicitMinSize(BSize(px(180), B_SIZE_UNSET));
	fFolder->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.AddGroup(B_HORIZONTAL)
			.Add(fInterval)
			.AddGlue()
			.End()
		.Add(fNotifyNew)
		.Add(fNotifyFailure)
		.AddGroup(B_HORIZONTAL)
			.Add(new BStringView("folder label",
				B_TRANSLATE("Folder for the articles:")))
			.Add(fFolder)
			.Add(new BButton("choose",
				B_TRANSLATE("Choose" B_UTF8_ELLIPSIS),
				new BMessage(kMsgChoose)))
			.End();
	_Show();
	Place();
}


SettingsWindow::~SettingsWindow()
{
	delete fPanel;
}


void
SettingsWindow::_Show()
{
	BMenu* const menu = fInterval->Menu();
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* const item = menu->ItemAt(i);
		if (item->Message()->GetInt32("interval", -1) == fSettings.interval)
			item->SetMarked(true);
	}
	const bool updates = fSettings.interval != 0;
	fNotifyNew->SetValue(fSettings.notifyNew ? B_CONTROL_ON : B_CONTROL_OFF);
	fNotifyFailure->SetValue(fSettings.notifyFailure
		? B_CONTROL_ON : B_CONTROL_OFF);
	// Pogger only tells what it finds by itself.
	fNotifyNew->SetEnabled(updates);
	fNotifyFailure->SetEnabled(updates);
	fFolder->SetText(fSettings.folder);
	fFolder->SetToolTip(fSettings.folder);
}


void
SettingsWindow::_Save()
{
	const status_t status = fSettings.Save();
	if (status != B_OK) {
		BString text(B_TRANSLATE("The settings cannot be saved."));
		text << "\n\n" << strerror(status);
		warn(text);
	}
	_Show();
	BMessage changed(kMsgSettingsChanged);
	Tell(changed);
}


void
SettingsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgInterval:
			fSettings.interval = message->GetInt32("interval",
				fSettings.interval);
			_Save();
			break;
		case kMsgNotify:
			fSettings.notifyNew = fNotifyNew->Value() == B_CONTROL_ON;
			fSettings.notifyFailure = fNotifyFailure->Value() == B_CONTROL_ON;
			_Save();
			break;
		case kMsgChoose:
			if (fPanel == NULL) {
				BMessenger target(this);
				fPanel = new BFilePanel(B_OPEN_PANEL, &target, NULL,
					B_DIRECTORY_NODE, false, new BMessage(kMsgFolder));
				fPanel->SetPanelDirectory(fSettings.folder);
			}
			fPanel->Show();
			break;
		case kMsgFolder:
		{
			entry_ref ref;
			if (message->FindRef("refs", &ref) != B_OK)
				break;
			const BPath path(&ref);
			if (path.InitCheck() != B_OK)
				break;
			fSettings.folder = path.Path();
			_Save();
			break;
		}
		default:
			SideWindow::MessageReceived(message);
			break;
	}
}
