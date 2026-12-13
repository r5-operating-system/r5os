/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * calendar_invoke_test: one BCalendarView in a window, for
 * scripts/calendar-invoke-guest.sh (GitHub #3726, Haiku #19861).
 *
 *   calendar_invoke_test SECONDS
 *
 * Shows a window with a calendar on 1 December 2026 and prints, on stdout:
 *   "cell X Y"                   the screen point in the middle of the day
 *                                in row 3, column 4 (a day of December)
 *   "selected day D"             every selection message
 *   "invoked day D buttons B"    every invocation message, with the mouse
 *                                buttons the app_server has down at that
 *                                moment (0: the button was released)
 * and after SECONDS "final" before it quits.
 */


#include <stdio.h>
#include <stdlib.h>

#include <Application.h>
#include <LayoutBuilder.h>
#include <Window.h>

#include <CalendarView.h>


using BPrivate::BCalendarView;


static const uint32 kMsgSelected = 'csel';
static const uint32 kMsgInvoked = 'cinv';


class CalendarWindow : public BWindow {
public:
	CalendarWindow()
		:
		BWindow(BRect(150, 150, 630, 490), "Calendar invoke test",
			B_TITLED_WINDOW, B_NOT_ZOOMABLE | B_NOT_RESIZABLE
				| B_WILL_ACCEPT_FIRST_CLICK | B_QUIT_ON_WINDOW_CLOSE)
	{
		fCalendar = new BCalendarView(Bounds(), "calendar");
		fCalendar->SetSelectionMessage(new BMessage(kMsgSelected));
		fCalendar->SetInvocationMessage(new BMessage(kMsgInvoked));
		fCalendar->SetTarget(this);
		fCalendar->SetDayNameHeaderVisible(true);
		fCalendar->SetWeekNumberHeaderVisible(true);
		fCalendar->SetDate(2026, 12, 1);
		AddChild(fCalendar);
	}

	void ReportCell()
	{
		// The same grid as BCalendarView::_FirstCalendarItemFrame(): a
		// header row and a week number column, then 6 rows of 7 days.
		BRect bounds = fCalendar->Bounds();
		float width = bounds.Width() / 8;
		float height = bounds.Height() / 7;
		BPoint where(width * (1 + 3 + 0.5), height * (1 + 2 + 0.5));
		fCalendar->ConvertToScreen(&where);
		printf("cell %.0f %.0f\n", where.x, where.y);
		fflush(stdout);
	}

	virtual void MessageReceived(BMessage* message)
	{
		int32 day = 0;
		switch (message->what) {
			case kMsgSelected:
				message->FindInt32("day", &day);
				printf("selected day %" B_PRId32 "\n", day);
				fflush(stdout);
				return;
			case kMsgInvoked:
			{
				message->FindInt32("day", &day);
				BPoint where;
				uint32 buttons = 0;
				fCalendar->GetMouse(&where, &buttons, false);
				printf("invoked day %" B_PRId32 " buttons %" B_PRIu32 "\n",
					day, buttons);
				fflush(stdout);
				return;
			}
		}
		BWindow::MessageReceived(message);
	}

private:
	BCalendarView* fCalendar;
};


int
main(int argc, char** argv)
{
	bigtime_t seconds = argc > 1 ? atoi(argv[1]) : 60;
	BApplication app("application/x-vnd.R5-calendar-invoke-test");
	CalendarWindow* window = new CalendarWindow();
	window->Show();
	snooze(1000000);
	if (window->Lock()) {
		window->ReportCell();
		window->Unlock();
	}
	snooze(seconds * 1000000);
	if (window->Lock()) {
		printf("final\n");
		fflush(stdout);
		window->Quit();
	}
	return 0;
}
