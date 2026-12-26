/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Small things for the windows of A-Book.
 */


#include "WindowParts.h"

#include <Alert.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <DateFormat.h>
#include <LayoutBuilder.h>
#include <StringFormat.h>
#include <TimeFormat.h>

#include <ChromeView.h>
#include <WindowEffects.h>

#include <math.h>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "WindowParts"


using namespace BAppearanceKit;


// Dark enough for white letters in both modes.
const rgb_color kColors[kColorCount] = { { 42, 120, 207, 255 },
	{ 47, 143, 84, 255 }, { 200, 100, 10, 255 }, { 192, 57, 43, 255 },
	{ 123, 79, 179, 255 } };


float
px(float value)
{
	return roundf(value * be_plain_font->Size() / 12);
}


void
warn(const char* text, status_t status)
{
	BString whole(text);
	if (status != B_OK)
		whole << "\n\n" << strerror(status);
	BAlert* alert = new BAlert("A-Book", whole, B_TRANSLATE("OK"), NULL,
		NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


rgb_color
quiet(color_which background, color_which text)
{
	return mix_color(ui_color(background), ui_color(text), 150);
}


// Noon is in every day, also in one with a clock change.
static time_t
noon(const Day& day)
{
	Appointment appointment;
	appointment.hour = 12;
	return appointment.StartOn(day);
}


BString
day_text(const Day& day, const char* pattern)
{
	BDateFormat format;
	format.SetDateFormat(B_LONG_DATE_FORMAT, pattern);
	BString text;
	format.Format(text, noon(day), B_LONG_DATE_FORMAT);
	return text;
}


BString
long_day_text(const Day& day)
{
	BString text;
	BDateFormat().Format(text, noon(day), B_FULL_DATE_FORMAT);
	return text;
}


BString
time_text(const Appointment& appointment)
{
	if (appointment.allDay)
		return B_TRANSLATE("All day");
	BString text;
	BTimeFormat().Format(text, appointment.StartOn(appointment.day),
		B_SHORT_TIME_FORMAT);
	return text;
}


BString
repeat_text(repeat_kind repeat)
{
	switch (repeat) {
		case kEveryWeek:
			return B_TRANSLATE("Every week");
		case kEveryMonth:
			return B_TRANSLATE("Every month");
		case kEveryYear:
			return B_TRANSLATE("Every year");
		default:
			return B_TRANSLATE("Never");
	}
}


BString
reminder_text(int32 minutes)
{
	if (minutes == kNoReminder)
		return B_TRANSLATE("No reminder");
	if (minutes == 0)
		return B_TRANSLATE("At the start");
	BString text;
	if (minutes % (24 * 60) == 0) {
		BStringFormat(B_TRANSLATE("{0, plural,"
			"one{1 day before}other{# days before}}"))
			.Format(text, minutes / (24 * 60));
	} else if (minutes % 60 == 0) {
		BStringFormat(B_TRANSLATE("{0, plural,"
			"one{1 hour before}other{# hours before}}"))
			.Format(text, minutes / 60);
	} else {
		BStringFormat(B_TRANSLATE("{0, plural,"
			"one{1 minute before}other{# minutes before}}"))
			.Format(text, minutes);
	}
	return text;
}


// #pragma mark - SideWindow


SideWindow::SideWindow(BWindow* main, const char* title)
	:
	BWindow(BRect(0, 0, 10, 10), title, B_TITLED_WINDOW_LOOK,
		B_FLOATING_SUBSET_WINDOW_FEEL, B_NOT_RESIZABLE | B_NOT_ZOOMABLE
			| B_NOT_MINIMIZABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fMain(main),
	fMainFrame(main->Frame())
{
	AddToSubset(main);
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
	CenterIn(fMainFrame);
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
	fMain.SendMessage(&message);
}
