/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */


#include "DateTimeView.h"

#include <Catalog.h>
#include <DateFormat.h>
#include <DateTime.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TimeFormat.h>

#include <CalendarView.h>

#include <TextField.h>
#include <ToolButton.h>
#include <R5Icons.h>

#include <algorithm>
#include <ctype.h>
#include <stdio.h>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DateTimeView"


using BPrivate::BCalendarView;


static const uint32 kMsgDay = 'dtdy';
static const uint32 kMsgEarlier = 'dtpm';
static const uint32 kMsgLater = 'dtnm';


/*!	A time of today as Locale shows it, 12- or 24-hour, like the Deskbar
	clock (issue #5221).
*/
static BString
locale_time_text(int32 hour, int32 minute)
{
	BDateTime dateTime(BDate::CurrentDate(B_LOCAL_TIME),
		BTime(hour, minute, 0));
	BString text;
	BTimeFormat format;
	if (format.Format(text, dateTime.Time_t(), B_SHORT_TIME_FORMAT) != B_OK
		|| text.Length() == 0) {
		text.SetToFormat("%02" B_PRId32 ":%02" B_PRId32, hour, minute);
	}
	return text;
}


/*!	The words Locale uses for before and after noon ("AM", "PM", "vorm.",
	...): BTimeFormat with only the day period ("a") in the pattern.
	BTimeFormat::Parse() cannot read a typed time: it returns B_OK and
	00:00 for text that is not a time.
*/
static void
locale_day_periods(BString& am, BString& pm)
{
	BTimeFormat format;
	format.SetTimeFormat(B_SHORT_TIME_FORMAT, "a");
	BDate today = BDate::CurrentDate(B_LOCAL_TIME);
	if (format.Format(am, BDateTime(today, BTime(9, 0, 0)).Time_t(),
			B_SHORT_TIME_FORMAT) != B_OK) {
		am.Truncate(0);
	}
	if (format.Format(pm, BDateTime(today, BTime(21, 0, 0)).Time_t(),
			B_SHORT_TIME_FORMAT) != B_OK) {
		pm.Truncate(0);
	}
}


//!	Spaces, and the no-break spaces ICU puts before "AM" and "PM".
static void
skip_blanks(const char*& text)
{
	for (;;) {
		if (*text == ' ' || *text == '\t')
			text++;
		else if (strncmp(text, "\xc2\xa0", 2) == 0)
			text += 2;
		else if (strncmp(text, "\xe2\x80\xaf", 3) == 0)
			text += 3;
		else
			return;
	}
}


static bool
skip_word(const char*& text, const char* word)
{
	size_t length = strlen(word);
	if (length == 0 || strncasecmp(text, word, length) != 0)
		return false;
	text += length;
	return true;
}


//!	0 for none, 1 for before noon, 2 for after noon.
static int
skip_day_period(const char*& text, const BString& am, const BString& pm)
{
	if (skip_word(text, pm.String()))
		return 2;
	if (skip_word(text, am.String()))
		return 1;
	if (skip_word(text, "p.m.") || skip_word(text, "pm"))
		return 2;
	if (skip_word(text, "a.m.") || skip_word(text, "am"))
		return 1;
	return 0;
}


DateTimeView::DateTimeView(const char* name, time_t start)
	:
	BGroupView(name, B_HORIZONTAL)
{
	struct tm then;
	localtime_r(&start, &then);

	fCalendar = new BCalendarView("calendar");
	fCalendar->SetSelectionMessage(new BMessage(kMsgDay));
	fCalendar->SetDayNameHeaderVisible(true);
	fCalendar->SetDate(then.tm_year + 1900, then.tm_mon + 1, then.tm_mday);

	fMonth = new BStringView("month", "");
	fEarlier = new BAppearanceKit::BToolButton("earlier", R5_GLYPH_BACK,
		new BMessage(kMsgEarlier));
	fEarlier->SetToolTip(B_TRANSLATE("Previous month"));
	fLater = new BAppearanceKit::BToolButton("later", R5_GLYPH_FORWARD,
		new BMessage(kMsgLater));
	fLater->SetToolTip(B_TRANSLATE("Next month"));

	fTime = new BAppearanceKit::BTextField("time");
	fTime->SetText(locale_time_text(then.tm_hour, then.tm_min).String());
	fTime->SetPlaceholder(locale_time_text(8, 0).String());

	BLayoutBuilder::Group<>(GroupLayout())
		.AddGroup(B_VERTICAL, B_USE_HALF_ITEM_SPACING)
			.AddGroup(B_HORIZONTAL, B_USE_HALF_ITEM_SPACING)
				.Add(fEarlier)
				.AddGlue()
				.Add(fMonth)
				.AddGlue()
				.Add(fLater)
			.End()
			.Add(fCalendar)
		.End()
		.AddGroup(B_VERTICAL, B_USE_HALF_ITEM_SPACING)
			.Add(new BStringView("time label", B_TRANSLATE("Time:")))
			.Add(fTime)
			.AddGlue()
		.End();
	_UpdateMonth();
}


void
DateTimeView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	fCalendar->SetTarget(this);
	fEarlier->SetTarget(this);
	fLater->SetTarget(this);
}


void
DateTimeView::MakeFocus(bool focus)
{
	fTime->MakeFocus(focus);
}


void
DateTimeView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgDay:
			_UpdateMonth();
			break;
		case kMsgEarlier:
		case kMsgLater:
		{
			int32 year = fCalendar->Year();
			int32 month = fCalendar->Month()
				+ (message->what == kMsgLater ? 1 : -1);
			if (month < 1) {
				month = 12;
				year--;
			} else if (month > 12) {
				month = 1;
				year++;
			}
			int32 day = std::min(fCalendar->Day(),
				BDate(year, month, 1).DaysInMonth());
			fCalendar->SetDate(year, month, day);
			_UpdateMonth();
			break;
		}
		default:
			BGroupView::MessageReceived(message);
			break;
	}
}


bool
DateTimeView::GetTime(time_t* when) const
{
	// "8", "8:30", "08:30" and "8.30" are all a time, on the 24-hour
	// clock. With Locale's word for before or after noon, in front or
	// behind ("8:30 PM", "8pm", or that language's own words), the hour is
	// on the 12-hour clock, 1 to 12 (issue #5221). Anything else after it,
	// or a separator without minutes ("08:"), is not a time: it would be
	// another time than meant (code review W8).
	BString am;
	BString pm;
	locale_day_periods(am, pm);
	int hour = -1;
	int minute = 0;
	int count = 1;
	int used = 0;
	const char* rest = fTime->Text();
	skip_blanks(rest);
	int period = skip_day_period(rest, am, pm);
	skip_blanks(rest);
	if (!isdigit((unsigned char)rest[0])
		|| sscanf(rest, "%2d%n", &hour, &used) != 1)
		return false;
	rest += used;
	if (*rest == ':' || *rest == '.') {
		rest++;
		used = 0;
		if (!isdigit((unsigned char)rest[0]) || !isdigit((unsigned char)rest[1])
			|| sscanf(rest, "%2d%n", &minute, &used) != 1 || used != 2)
			return false;
		rest += used;
		count = 3;
	}
	skip_blanks(rest);
	if (period == 0) {
		period = skip_day_period(rest, am, pm);
		skip_blanks(rest);
	}
	if (*rest != '\0' || minute < 0 || minute > 59)
		return false;
	if (period != 0) {
		if (hour < 1 || hour > 12)
			return false;
		hour = hour % 12 + (period == 2 ? 12 : 0);
	} else if (hour < 0 || hour > 23)
		return false;
	struct tm then = {};
	then.tm_year = fCalendar->Year() - 1900;
	then.tm_mon = fCalendar->Month() - 1;
	then.tm_mday = fCalendar->Day();
	then.tm_hour = hour;
	then.tm_min = count >= 3 ? minute : 0;
	then.tm_isdst = -1;
	const time_t result = mktime(&then);
	*when = result;
	return result != (time_t)-1;
}


void
DateTimeView::_UpdateMonth()
{
	BDate date(fCalendar->Year(), fCalendar->Month(), 1);
	BString text;
	BDateFormat format;
	format.SetDateFormat(B_LONG_DATE_FORMAT, "MMMM yyyy");
	BDateTime dateTime(date, BTime(12, 0, 0));
	format.Format(text, dateTime.Time_t(), B_LONG_DATE_FORMAT);
	fMonth->SetText(text);
}
