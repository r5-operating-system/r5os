/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of A-Book: a month, and one day of it.
 */


#include "BookWindow.h"

#include <Application.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <SeparatorView.h>
#include <StringView.h>

#include <ChromeView.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <string.h>

#include <algorithm>

#include "DayPanel.h"
#include "DeskbarItem.h"
#include "MonthView.h"
#include "SideWindows.h"
#include "WindowParts.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "BookWindow"


using namespace BAppearanceKit;


enum {
	kMsgMonth = 'bwmo',
		// "by": int32
	kMsgToday = 'bwtd',
	kMsgAll = 'bwal',
	kMsgReminders = 'bwre',
	kMsgMore = 'bwme'
};

static const bigtime_t kPulse = 30000000;


BookWindow::BookWindow()
	:
	BWindow(BRect(0, 0, 10, 10), "A-Book", B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS | B_ASYNCHRONOUS_CONTROLS
			| B_QUIT_ON_WINDOW_CLOSE),
	fDay(day_of_time(time(NULL)))
{
	fSettings.Load();
	_BuildToolBar();
	fMonth = new MonthView;
	fPanel = new DayPanel;
	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fToolBar)
		.AddGroup(B_HORIZONTAL, 0)
			.Add(fMonth, 1)
			.Add(new BSeparatorView(B_VERTICAL, B_PLAIN_BORDER))
			.Add(fPanel, 0);

	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgNew));
	AddShortcut('T', B_COMMAND_KEY, new BMessage(kMsgToday));
	SetPulseRate(kPulse);

	if (fSettings.frame.IsValid() && fSettings.frame.Width() >= px(560)) {
		MoveTo(fSettings.frame.LeftTop());
		ResizeTo(fSettings.frame.Width(), fSettings.frame.Height());
		MoveOnScreen();
	} else {
		ResizeTo(px(780), px(540));
		CenterOnScreen();
	}
	_Load();
	fMonth->SetAppointments(&fAppointments);
	_ShowDay(fDay);
	fMonth->MakeFocus(true);
}


void
BookWindow::_BuildToolBar()
{
	fToolBar = new BChromeView("toolbar", B_HORIZONTAL, px(4),
		B_CHROME_EDGE_BOTTOM);
	fToolBar->GroupLayout()->SetInsets(px(8), px(5), px(8), px(5));
	fNewButton = new BToolButton("new", B_TRANSLATE("New appointment"),
		new BMessage(kMsgNew));
	BMessage* const back = new BMessage(kMsgMonth);
	back->AddInt32("by", -1);
	BToolButton* const previous = new BToolButton("previous", R5_GLYPH_BACK,
		back);
	previous->SetToolTip(B_TRANSLATE("Previous month"));
	BMessage* const forward = new BMessage(kMsgMonth);
	forward->AddInt32("by", 1);
	BToolButton* const next = new BToolButton("next", R5_GLYPH_FORWARD,
		forward);
	next->SetToolTip(B_TRANSLATE("Next month"));
	fMonthName = new BStringView("month name", "");
	BFont bold(be_bold_font);
	bold.SetSize(be_plain_font->Size() * 1.15f);
	fMonthName->SetFont(&bold);
	fMonthName->SetAlignment(B_ALIGN_CENTER);
	// The arrows stay where they are when the name of the month changes.
	fMonthName->SetExplicitSize(BSize(px(150), B_SIZE_UNSET));
	fMoreButton = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	fMoreButton->SetToolTip(B_TRANSLATE("More"));
	BLayoutBuilder::Group<>(fToolBar->GroupLayout())
		.Add(fNewButton)
		.AddGlue()
		.Add(previous)
		.Add(fMonthName)
		.Add(next)
		.Add(new BToolButton("today", B_TRANSLATE("Today"),
			new BMessage(kMsgToday)))
		.AddGlue()
		.Add(fMoreButton);
	_UpdateIcons();
}


// The symbol has the colour of the text beside it.
void
BookWindow::_UpdateIcons()
{
	BBitmap* const plus = r5_glyph_bitmap(R5_GLYPH_PLUS, px(16),
		ui_color(B_PANEL_TEXT_COLOR));
	fNewButton->SetIcon(plus, B_CREATE_DISABLED_ICON_BITMAPS);
	delete plus;
}


void
BookWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		set_window_glass(this, true);
		set_chrome_glass(fToolBar, true);
		Unlock();
	}
}


bool
BookWindow::QuitRequested()
{
	fSettings.frame = Frame();
	fSettings.Save();
	return true;
}


void
BookWindow::DispatchMessage(BMessage* message, BHandler* handler)
{
	BWindow::DispatchMessage(message, handler);
	if (message->what == B_COLORS_UPDATED && handler == this) {
		_UpdateIcons();
		fPanel->ShowDay(fDay, fAppointments);
	}
}


void
BookWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgSelectDay:
			_ShowDay(day_of_number(message->GetInt32("day",
				day_number(fDay))));
			break;
		case kMsgMonth:
			_ShowDay(add_months(fDay, message->GetInt32("by", 1)));
			break;
		case kMsgToday:
			_ShowDay(day_of_time(time(NULL)));
			break;
		case kMsgNew:
			_New();
			break;
		case kMsgEditOne:
		{
			BMessage fields;
			Appointment appointment;
			if (message->FindMessage("appointment", &fields) == B_OK
				&& get_appointment(fields, 0, kNoReminder, &appointment)) {
				_ShowSide(new EditWindow(this, appointment, false));
			}
			break;
		}
		case kMsgSaved:
		case kMsgRemove:
			_Change(*message);
			break;
		case kMsgAll:
			_ShowSide(new AllWindow(this, fAppointments));
			break;
		case kMsgReminders:
			_SetReminders(!fSettings.remind);
			break;
		case kMsgRemindersOff:
			// chosen in the Deskbar
			_SetReminders(false);
			break;
		case kMsgMore:
			_ShowMenu();
			break;
		case kMsgAbout:
			be_app->PostMessage(kMsgAbout);
			break;
		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
BookWindow::_Load()
{
	const status_t status = load_appointments(&fAppointments);
	if (status != B_OK && status != B_ENTRY_NOT_FOUND) {
		keep_damaged_file();
		warn(B_TRANSLATE("The appointments cannot be read. The file is kept "
			"in your settings folder as \"dates.a-book.damaged\"."), status);
	}
	_UpdateDeskbar();
}


void
BookWindow::_ShowDay(const Day& day)
{
	if (!is_valid(day))
		return;
	fDay = day;
	fMonth->SetDay(day);
	// "LLLL" is the month by itself; some languages have another form for it.
	fMonthName->SetText(day_text(day, "LLLL yyyy"));
	fPanel->ShowDay(day, fAppointments);
}


void
BookWindow::_New()
{
	Appointment appointment;
	appointment.day = fDay;
	// The next whole hour of today, and nine o'clock on another day.
	const time_t now = time(NULL);
	struct tm parts;
	localtime_r(&now, &parts);
	appointment.hour = fDay == day_of_time(now)
		? std::min(parts.tm_hour + 1, 23) : 9;
	appointment.remind = fSettings.minutesBefore;
	_ShowSide(new EditWindow(this, appointment, true));
}


void
BookWindow::_Change(const BMessage& message)
{
	const Appointments before(fAppointments);
	BMessage fields;
	Appointment appointment;
	size_t index = fAppointments.size();
	if (message.FindMessage("old", &fields) == B_OK
		&& get_appointment(fields, 0, kNoReminder, &appointment)) {
		index = std::find(fAppointments.begin(), fAppointments.end(),
			appointment) - fAppointments.begin();
	}
	Day shown = fDay;
	if (message.what == kMsgRemove) {
		if (index == fAppointments.size())
			return;
		fAppointments.erase(fAppointments.begin() + index);
	} else {
		if (message.FindMessage("new", &fields) != B_OK
			|| !get_appointment(fields, 0, kNoReminder, &appointment)) {
			return;
		}
		if (index < fAppointments.size())
			fAppointments[index] = appointment;
		else
			fAppointments.push_back(appointment);
		if (!appointment.IsOn(shown))
			shown = appointment.day;
		if (appointment.remind != fSettings.minutesBefore) {
			fSettings.minutesBefore = appointment.remind;
			fSettings.Save();
		}
	}
	// Nobody has to hear now of what they have just filled in, but a reminder
	// of another appointment that is due this minute still has to come.
	const time_t now = time(NULL);
	if (due_reminders(before, last_reminded(), now).empty())
		set_last_reminded(now);
	const status_t status = save_appointments(fAppointments);
	if (status != B_OK) {
		fAppointments = before;
		warn(B_TRANSLATE("The appointment cannot be saved."), status);
	}
	_UpdateDeskbar();
	_ShowDay(shown);
}


void
BookWindow::_SetReminders(bool on)
{
	fSettings.remind = on;
	fSettings.Save();
	if (on)
		set_last_reminded(time(NULL));
	_UpdateDeskbar();
}


// The item in the Deskbar looks at the clock. Without a reminder that is
// still to come there is nothing to look for.
void
BookWindow::_UpdateDeskbar()
{
	const Day today = day_of_time(time(NULL));
	bool needed = false;
	for (size_t i = 0; !needed && i < fAppointments.size(); i++) {
		Day next;
		needed = fAppointments[i].remind != kNoReminder
			&& next_day(fAppointments[i], today, &next);
	}
	show_in_deskbar(fSettings.remind && needed);
}


void
BookWindow::_ShowMenu()
{
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	menu->SetAsyncAutoDestruct(true);
	BMenuItem* item = new BMenuItem(
		B_TRANSLATE("All appointments" B_UTF8_ELLIPSIS),
		new BMessage(kMsgAll));
	item->SetEnabled(!fAppointments.empty());
	menu->AddItem(item);
	item = new BMenuItem(B_TRANSLATE("Show reminders"),
		new BMessage(kMsgReminders));
	item->SetMarked(fSettings.remind);
	menu->AddItem(item);
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(
		B_TRANSLATE("About A-Book" B_UTF8_ELLIPSIS),
		new BMessage(kMsgAbout)));
	menu->SetTargetForItems(this);
	menu->Go(fMoreButton->ConvertToScreen(
		fMoreButton->Bounds().LeftBottom()), true, true, true);
}


// One of each kind: a second one takes the place of the first.
void
BookWindow::_ShowSide(BWindow* window)
{
	for (int32 i = 0; i < be_app->CountWindows(); i++) {
		BWindow* const other = be_app->WindowAt(i);
		if (other != NULL && other != window && other != this
			&& strcmp(other->Title(), window->Title()) == 0) {
			other->PostMessage(B_QUIT_REQUESTED);
		}
	}
	window->Show();
}
