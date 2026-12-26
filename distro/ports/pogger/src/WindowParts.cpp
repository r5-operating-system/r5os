/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Small things for the windows of Pogger.
 */


#include "WindowParts.h"

#include <Alert.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <DateFormat.h>
#include <InterfaceDefs.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>
#include <Roster.h>
#include <TimeFormat.h>
#include <Url.h>

#include <ChromeView.h>
#include <WindowEffects.h>

#include <math.h>
#include <time.h>

#include "FeedParser.h"
#include "Pogger.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "WindowParts"


using namespace BAppearanceKit;


static const bigtime_t kCheckInterval = 2000000;


float
px(float value)
{
	return roundf(value * be_plain_font->Size() / 12);
}


void
warn(const char* text)
{
	BAlert* alert = new BAlert("Pogger", text, B_TRANSLATE("OK"), NULL, NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


// Midnight, this many days ago. By the calendar: a day with a clock change
// has 23 or 25 hours.
static time_t
midnight(int daysAgo)
{
	const time_t now = time(NULL);
	struct tm day;
	localtime_r(&now, &day);
	day.tm_mday -= daysAgo;
	day.tm_hour = 0;
	day.tm_min = 0;
	day.tm_sec = 0;
	day.tm_isdst = -1;
	return mktime(&day);
}


static BString
day_text(time_t when)
{
	if (when >= midnight(0) && when < midnight(-1))
		return B_TRANSLATE("Today");
	if (when >= midnight(1) && when < midnight(0))
		return B_TRANSLATE("Yesterday");
	const time_t now = time(NULL);
	struct tm today;
	struct tm then;
	localtime_r(&now, &today);
	localtime_r(&when, &then);
	BDateFormat format;
	format.SetDateFormat(B_SHORT_DATE_FORMAT,
		then.tm_year == today.tm_year ? "d MMM" : "d MMM yyyy");
	BString text;
	format.Format(text, when, B_SHORT_DATE_FORMAT);
	return text;
}


BString
when_text(time_t when)
{
	if (when < midnight(0) || when >= midnight(-1))
		return day_text(when);
	BString text;
	BTimeFormat().Format(text, when, B_SHORT_TIME_FORMAT);
	return text;
}


BString
long_when_text(time_t when)
{
	BString clock;
	BTimeFormat().Format(clock, when, B_SHORT_TIME_FORMAT);
	BString text(day_text(when));
	text << " " << clock;
	return text;
}


status_t
open_web_page(const char* address)
{
	// Only a web address: this comes from a file, which can say anything.
	if (!is_web_address(address))
		return B_BAD_VALUE;
	return BUrl(address, true).OpenWithPreferredApplication(true);
}


// #pragma mark - UpdaterCall


UpdaterCall::UpdaterCall(BWindow* window)
	:
	fWindow(window),
	fRunner(NULL)
{
}


UpdaterCall::~UpdaterCall()
{
	delete fRunner;
}


status_t
UpdaterCall::Start(BMessage& message)
{
	message.AddMessenger("messenger", BMessenger(fWindow));
	status_t status = be_roster->Launch(kUpdaterSignature, &message);
	if (status == B_ALREADY_RUNNING)
		status = B_OK;
	if (status != B_OK)
		return status;
	const BMessage check(kMsgCheckUpdater);
	delete fRunner;
	fRunner = new BMessageRunner(BMessenger(fWindow), &check, kCheckInterval);
	return B_OK;
}


void
UpdaterCall::Finished()
{
	delete fRunner;
	fRunner = NULL;
}


bool
UpdaterCall::IsGone() const
{
	return IsBusy() && !be_roster->IsRunning(kUpdaterSignature);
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
