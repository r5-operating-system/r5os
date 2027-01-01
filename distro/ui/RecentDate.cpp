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


#include "R5UI.h"

#include <Catalog.h>
#include <DateFormat.h>
#include <String.h>
#include <TimeFormat.h>

#include <time.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5ui: Recent date"


/*!	Takes the year out of a date pattern (ICU's: letters are fields, text in
	single quotes stays as it is), with what stands between it and the field
	beside it: "MMM d, y" becomes "MMM d", "y/MM/dd" becomes "MM/dd". A point
	belongs to the number before it and stays: "dd.MM.y" becomes "dd.MM.".
*/
static BString
pattern_without_year(const BString& pattern)
{
	const char* text = pattern.String();
	const int32 length = pattern.Length();
	int32 year = -1;
	int32 yearEnd = -1;
	int32 before = 0;
		// the end of the last field before the year
	int32 after = -1;
		// the start of the first field after it
	bool quoted = false;
	for (int32 index = 0; index < length; index++) {
		const char c = text[index];
		if (c == '\'') {
			quoted = !quoted;
			continue;
		}
		if (quoted || !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')))
			continue;
		if (c == 'y' || c == 'u') {
			if (year < 0)
				year = index;
			yearEnd = index + 1;
		} else if (year < 0)
			before = index + 1;
		else if (after < 0)
			after = index;
	}
	if (year < 0)
		return pattern;

	BString result;
	if (after >= 0) {
		// The field that follows takes the year's place.
		result.SetTo(text, year);
		result.Append(text + after, length - after);
		return result;
	}
	if (before < yearEnd && before > 0 && before < year && text[before] == '.')
		before++;
	result.SetTo(text, before);
	return result;
}


static time_t
midnight(const struct tm& today, int32 days)
{
	// By the calendar, not by 24 hours: a day with a clock change has 23 or
	// 25.
	struct tm day = today;
	day.tm_mday += days;
	day.tm_hour = 0;
	day.tm_min = 0;
	day.tm_sec = 0;
	day.tm_isdst = -1;
	return mktime(&day);
}


status_t
r5_recent_date_string(time_t when, bool withTime, BString* _text)
{
	if (_text == NULL)
		return B_BAD_VALUE;

	const time_t now = time(NULL);
	struct tm today;
	struct tm then;
	if (localtime_r(&now, &today) == NULL
		|| localtime_r(&when, &then) == NULL) {
		return B_BAD_VALUE;
	}

	const time_t start = midnight(today, 0);
	const bool isToday = when >= start && when < midnight(today, 1);
	const bool isYesterday = when < start && when >= midnight(today, -1);
	if (isToday || isYesterday) {
		if (!withTime) {
			_text->SetTo(isToday
				? B_TRANSLATE("Today") : B_TRANSLATE("Yesterday"));
			return B_OK;
		}
		BString clock;
		status_t status
			= BTimeFormat().Format(clock, when, B_SHORT_TIME_FORMAT);
		if (status != B_OK)
			return status;
		BString text(isToday
			? B_TRANSLATE_COMMENT("Today, %time%",
				"A file's date: \"Today, 9:12 AM\". Do not translate %time%.")
			: B_TRANSLATE_COMMENT("Yesterday, %time%",
				"A file's date: \"Yesterday, 6:05 PM\". Do not translate "
				"%time%."));
		text.ReplaceFirst("%time%", clock);
		*_text = text;
		return B_OK;
	}

	BDateFormat format;
	if (then.tm_year == today.tm_year) {
		BString pattern;
		if (format.GetDateFormat(B_MEDIUM_DATE_FORMAT, pattern) == B_OK) {
			format.SetDateFormat(B_MEDIUM_DATE_FORMAT,
				pattern_without_year(pattern));
		}
	}
	BString text;
	const status_t status = format.Format(text, when, B_MEDIUM_DATE_FORMAT);
	if (status == B_OK)
		*_text = text;
	return status;
}
