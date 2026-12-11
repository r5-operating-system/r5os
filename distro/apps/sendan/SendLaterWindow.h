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
#ifndef SENDAN_SEND_LATER_WINDOW_H
#define SENDAN_SEND_LATER_WINDOW_H


#include <Messenger.h>
#include <Window.h>


class BStringView;

namespace BPrivate {
	class BCalendarView;
}

namespace BAppearanceKit {
	class BTextField;
}


// "Choose a time…" of Send later (docs/design/MAIL.md, decision 28): a
// calendar and a time. "Send later" sends kMsgSendLater with "when" (a
// time_t, int64) to the target and closes the window.
class SendLaterWindow : public BWindow {
public:
								SendLaterWindow(BWindow* parent,
									BMessenger target);

	virtual	void				MessageReceived(BMessage* message);

private:
			void				_UpdateMonth();
			bool				_ChosenTime(time_t* when);

			BMessenger			fTarget;
			BPrivate::BCalendarView* fCalendar;
			BStringView*		fMonth;
			BAppearanceKit::BTextField* fTime;
};


#endif	// SENDAN_SEND_LATER_WINDOW_H
