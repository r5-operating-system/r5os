/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The small windows of a note: alarm, tags, link and colour.
 */


#include "SideWindows.h"

#include <Alert.h>
#include <Button.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <LayoutBuilder.h>
#include <StringView.h>

#include <AccentButton.h>
#include <ChromeView.h>
#include <ColorPicker.h>
#include <TextField.h>
#include <WindowEffects.h>

#include <time.h>

#include "DateTimeView.h"
#include "NoteFile.h"
#include "NoteRules.h"
#include "TakeNotes.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SideWindows"


using namespace BAppearanceKit;


static const uint32 kMsgOK = 'tnok';
static const uint32 kMsgRemove = 'tnrv';
static const uint32 kMsgColor = 'tncc';

static const size_t kLongestTag = 255;
	// more would not fit in the index that finds them


static void
warn(const char* text)
{
	BAlert* alert = new BAlert("TakeNotes", text, B_TRANSLATE("OK"), NULL,
		NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


static BButton*
cancel_button()
{
	return new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
}


// #pragma mark - SideWindow


SideWindow::SideWindow(BWindow* note, const char* title)
	:
	BWindow(BRect(0, 0, 10, 10), title, B_TITLED_WINDOW_LOOK,
		B_FLOATING_SUBSET_WINDOW_FEEL, B_NOT_RESIZABLE | B_NOT_ZOOMABLE
			| B_NOT_MINIMIZABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fNote(note),
	fNoteFrame(note->Frame())
{
	AddToSubset(note);
	set_window_glass(this, true);
	fContent = new BChromeView("content", B_VERTICAL);
	fContent->GroupLayout()->SetSpacing(be_control_look->DefaultItemSpacing());
	fContent->GroupLayout()->SetInsets(B_USE_WINDOW_INSETS);
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0).Add(fContent);
}


void
SideWindow::Place()
{
	ResizeToPreferred();
	CenterIn(fNoteFrame);
	MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
}


void
SideWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		set_chrome_glass(fContent, true);
		Unlock();
	}
}


void
SideWindow::Tell(BMessage& message)
{
	fNote.SendMessage(&message);
}


// #pragma mark - AlarmWindow


AlarmWindow::AlarmWindow(BWindow* note, int64 alarm)
	:
	SideWindow(note, B_TRANSLATE("Alarm"))
{
	time_t start = (time_t)alarm;
	if (start <= time(NULL)) {
		// the next whole hour, at least half an hour from now
		start = time(NULL) + 30 * 60;
		struct tm then;
		localtime_r(&start, &then);
		then.tm_hour++;
		then.tm_min = 0;
		then.tm_sec = 0;
		then.tm_isdst = -1;
		start = mktime(&then);
	}
	fWhen = new DateTimeView("when", start);
	BStringView* question = new BStringView("question",
		B_TRANSLATE("When do you want to be reminded?"));
	question->SetFont(be_bold_font);
	BAccentButton* set = new BAccentButton("set", B_TRANSLATE("Set alarm"),
		new BMessage(kMsgOK));
	BButton* remove = new BButton("remove", B_TRANSLATE("Remove alarm"),
		new BMessage(kMsgRemove));
	remove->SetEnabled(alarm != 0);
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.Add(question)
		.Add(fWhen)
		.AddGroup(B_HORIZONTAL)
			.Add(remove)
			.AddGlue()
			.Add(cancel_button())
			.Add(set)
			.End();
	SetDefaultButton(set);
	Place();
}


void
AlarmWindow::MessageReceived(BMessage* message)
{
	BMessage alarm(kMsgSetAlarm);
	switch (message->what) {
		case kMsgOK:
		{
			time_t when;
			if (!fWhen->GetTime(&when)) {
				warn(B_TRANSLATE("Type a time such as 08:30."));
				fWhen->MakeFocus(true);
				break;
			}
			if (when <= time(NULL)) {
				warn(B_TRANSLATE("That time has passed. Choose a time that "
					"is still to come."));
				break;
			}
			alarm.AddInt64("alarm", when);
			Tell(alarm);
			PostMessage(B_QUIT_REQUESTED);
			break;
		}
		case kMsgRemove:
			alarm.AddInt64("alarm", 0);
			Tell(alarm);
			PostMessage(B_QUIT_REQUESTED);
			break;
		default:
			SideWindow::MessageReceived(message);
			break;
	}
}


// #pragma mark - TagsWindow


TagsWindow::TagsWindow(BWindow* note, const BString* tags)
	:
	SideWindow(note, B_TRANSLATE("Tags"))
{
	BStringView* text = new BStringView("text",
		B_TRANSLATE("Tracker can search for the words you type here."));
	BAccentButton* save = new BAccentButton("save", B_TRANSLATE("Save"),
		new BMessage(kMsgOK));
	BLayoutBuilder::Group<> layout(Content()->GroupLayout());
	layout.Add(text);
	for (int32 i = 0; i < kTagCount; i++) {
		fTags[i] = new BTextField("tag");
		fTags[i]->SetText(tags[i]);
		fShown[i] = tags[i];
		fShown[i].Trim();
		BString number;
		number << i + 1;
		BString placeholder(B_TRANSLATE("Tag %number%"));
		placeholder.ReplaceFirst("%number%", number);
		fTags[i]->SetPlaceholder(placeholder);
		layout.Add(fTags[i]);
	}
	layout.AddGroup(B_HORIZONTAL)
		.AddGlue()
		.Add(cancel_button())
		.Add(save)
		.End();
	SetDefaultButton(save);
	fTags[0]->MakeFocus(true);
	Place();
}


void
TagsWindow::MessageReceived(BMessage* message)
{
	if (message->what != kMsgOK) {
		SideWindow::MessageReceived(message);
		return;
	}
	BMessage tags(kMsgSetTags);
	for (int32 i = 0; i < kTagCount; i++) {
		BString tag(fTags[i]->Text());
		tag.Trim();
		// Only what was changed here. Tracker can have changed the others.
		if (tag == fShown[i])
			continue;
		if ((size_t)tag.Length() > kLongestTag) {
			warn(B_TRANSLATE("This tag is too long."));
			fTags[i]->MakeFocus(true);
			return;
		}
		tags.AddInt32("index", i);
		tags.AddString("tag", tag);
	}
	Tell(tags);
	PostMessage(B_QUIT_REQUESTED);
}


// #pragma mark - LinkWindow


LinkWindow::LinkWindow(BWindow* note, const char* address)
	:
	SideWindow(note, B_TRANSLATE("Link"))
{
	fAddress = new BTextField("address");
	fAddress->SetPlaceholder("https://");
	fAddress->SetText(address);
	fAddress->SetExplicitMinSize(BSize(px(300), B_SIZE_UNSET));
	BAccentButton* set = new BAccentButton("set", B_TRANSLATE("Set link"),
		new BMessage(kMsgOK));
	BButton* remove = new BButton("remove", B_TRANSLATE("Remove link"),
		new BMessage(kMsgRemove));
	remove->SetEnabled(address[0] != '\0');
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.Add(new BStringView("text", B_TRANSLATE("Address:")))
		.Add(fAddress)
		.AddGroup(B_HORIZONTAL)
			.Add(remove)
			.AddGlue()
			.Add(cancel_button())
			.Add(set)
			.End();
	SetDefaultButton(set);
	fAddress->MakeFocus(true);
	Place();
}


void
LinkWindow::MessageReceived(BMessage* message)
{
	BMessage link(kMsgSetLink);
	switch (message->what) {
		case kMsgOK:
		{
			const std::string typed(fAddress->Text());
			const std::string address = find_address(typed, 0, typed.size());
			if (address.empty()) {
				warn(B_TRANSLATE("Type a web address or an e-mail address."));
				fAddress->MakeFocus(true);
				break;
			}
			link.AddString("address", address.c_str());
			Tell(link);
			PostMessage(B_QUIT_REQUESTED);
			break;
		}
		case kMsgRemove:
			link.AddString("address", "");
			Tell(link);
			PostMessage(B_QUIT_REQUESTED);
			break;
		default:
			SideWindow::MessageReceived(message);
			break;
	}
}


// #pragma mark - ColorWindow


ColorWindow::ColorWindow(BWindow* note, rgb_color color)
	:
	SideWindow(note, B_TRANSLATE("Note color"))
{
	fPicker = new BColorPicker("picker", new BMessage(kMsgColor));
	fPicker->SetValue(color);
	BLayoutBuilder::Group<>(Content()->GroupLayout())
		.Add(fPicker);
	fPicker->SetTarget(this);
	Place();
}


void
ColorWindow::MessageReceived(BMessage* message)
{
	if (message->what != kMsgColor) {
		SideWindow::MessageReceived(message);
		return;
	}
	// The note changes along with the colour; there is no OK button.
	BMessage paper(kMsgSetPaper);
	paper.AddColor("color", fPicker->ValueAsColor());
	Tell(paper);
}
