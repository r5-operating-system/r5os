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


#include "SendLaterWindow.h"

#include "DateTimeView.h"
#include "Sendan.h"

#include <Alert.h>
#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <StringView.h>

#include <AccentButton.h>
#include <Note.h>

#include <time.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SendLaterWindow"


static const uint32 kMsgChosen = 'slok';


SendLaterWindow::SendLaterWindow(BWindow* parent, BMessenger target)
	:
	BWindow(BRect(0, 0, 359, 299), B_TRANSLATE("Send later"),
		B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL,
		B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fTarget(target)
{
	if (parent != NULL)
		AddToSubset(parent);

	// Tomorrow at this hour, rounded up to the half hour, to start with;
	// mktime() carries 24:00 over into the next day (code review W8).
	time_t now = time(NULL);
	struct tm then;
	localtime_r(&now, &then);
	then.tm_mday++;
	if (then.tm_min < 30)
		then.tm_min = 30;
	else {
		then.tm_min = 0;
		then.tm_hour++;
	}
	then.tm_sec = 0;
	then.tm_isdst = -1;
	time_t start = mktime(&then);

	BStringView* question = new BStringView("question",
		B_TRANSLATE("When should this message go?"));
	question->SetFont(be_bold_font);

	fWhen = new DateTimeView("when", start);

	BAppearanceKit::BNote* note = new BAppearanceKit::BNote(B_TRANSLATE(
		"Sendan sends it at that time while the computer is on. If it is off "
		"then, the message goes as soon as it starts again."));

	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	// The window's main action (docs/APPEARANCE-KIT.md, code review R3).
	BButton* chosen = new BAppearanceKit::BAccentButton("send later",
		B_TRANSLATE("Send later"), new BMessage(kMsgChosen));

	BLayoutBuilder::Group<>(this, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.SetInsets(B_USE_WINDOW_INSETS)
		.Add(question)
		.Add(fWhen)
		.Add(note)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel)
			.Add(chosen)
		.End();
	chosen->MakeDefault(true);
	if (parent != NULL) {
		BRect frame = parent->Frame();
		MoveTo(frame.left + (frame.Width() - Frame().Width()) / 2,
			frame.top + (frame.Height() - Frame().Height()) / 3);
	} else
		CenterOnScreen();
}


void
SendLaterWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgChosen:
		{
			time_t when;
			if (!fWhen->GetTime(&when)) {
				BAlert* alert = new BAlert(B_TRANSLATE("Send later"),
					B_TRANSLATE("Type a time such as 08:30."),
					B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
					B_WARNING_ALERT);
				alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
				alert->Go(NULL);
				fWhen->MakeFocus(true);
				break;
			}
			if (when <= time(NULL)) {
				BAlert* alert = new BAlert(B_TRANSLATE("Send later"),
					B_TRANSLATE("That time has passed. Choose a time that is "
						"still to come."),
					B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
					B_WARNING_ALERT);
				alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
				alert->Go(NULL);
				break;
			}
			BMessage later(kMsgSendLater);
			later.AddInt64("when", (int64)when);
			fTarget.SendMessage(&later);
			Quit();
			break;
		}
		default:
			BWindow::MessageReceived(message);
			break;
	}
}
