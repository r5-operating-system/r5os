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
#ifndef SENDAN_DATE_TIME_VIEW_H
#define SENDAN_DATE_TIME_VIEW_H


#include <GroupView.h>

#include <time.h>


class BStringView;

namespace BPrivate {
	class BCalendarView;
}

namespace BAppearanceKit {
	class BTextField;
	class BToolButton;
}


// A day in a calendar and a time beside it, typed the way Locale writes one
// ("8", "8:30", "8.30 PM"). It was a part of SendLaterWindow until
// TakeNotes needed the same. Its build script, in the repository r5-apps,
// compiles this file.
class DateTimeView : public BGroupView {
public:
								DateTimeView(const char* name, time_t start);

			// False when what was typed is not a time.
			bool				GetTime(time_t* when) const;

	virtual	void				AttachedToWindow();
			// The focus goes to the time.
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				MessageReceived(BMessage* message);

private:
								DateTimeView(const DateTimeView&);
			DateTimeView&		operator=(const DateTimeView&);

			void				_UpdateMonth();

			BPrivate::BCalendarView* fCalendar;
			BStringView*		fMonth;
			BAppearanceKit::BToolButton* fEarlier;
			BAppearanceKit::BToolButton* fLater;
			BAppearanceKit::BTextField* fTime;
};


#endif	// SENDAN_DATE_TIME_VIEW_H
