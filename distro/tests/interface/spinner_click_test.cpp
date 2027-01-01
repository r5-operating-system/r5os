/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * spinner_click_test: one BSpinner in a window, for
 * scripts/spinner-click-guest.sh (GitHub #3698, Haiku #19814).
 *
 *   spinner_click_test SECONDS
 *
 * Shows a window with a BSpinner at value 10 and prints, on stdout:
 *   "button X Y"   the screen point in the middle of the + button
 *   "value N"      every value the spinner reports, as it comes
 * and after SECONDS "final N" before it quits.
 */


#include <stdio.h>
#include <stdlib.h>

#include <Application.h>
#include <LayoutBuilder.h>
#include <Spinner.h>
#include <Window.h>


static const uint32 kMsgValue = 'valu';
static const int32 kStartValue = 10;


class SpinnerWindow : public BWindow {
public:
	SpinnerWindow()
		:
		BWindow(BRect(150, 150, 450, 250), "Spinner click test",
			B_TITLED_WINDOW, B_NOT_ZOOMABLE | B_AUTO_UPDATE_SIZE_LIMITS
				| B_WILL_ACCEPT_FIRST_CLICK | B_QUIT_ON_WINDOW_CLOSE)
	{
		fSpinner = new BSpinner("spinner", "Value:", new BMessage(kMsgValue));
		fSpinner->SetRange(0, 1000);
		fSpinner->SetValue(kStartValue);
		BLayoutBuilder::Group<>(this, B_VERTICAL)
			.SetInsets(B_USE_WINDOW_SPACING)
			.Add(fSpinner);
	}

	void ReportButton()
	{
		BView* button = fSpinner->FindView("increment");
		if (button == NULL) {
			printf("no increment button\n");
			fflush(stdout);
			return;
		}
		BRect frame = button->ConvertToScreen(button->Bounds());
		printf("button %.0f %.0f\n", (frame.left + frame.right) / 2,
			(frame.top + frame.bottom) / 2);
		fflush(stdout);
	}

	int32 Value() const { return fSpinner->Value(); }

	virtual void MessageReceived(BMessage* message)
	{
		if (message->what == kMsgValue) {
			printf("value %" B_PRId32 "\n", fSpinner->Value());
			fflush(stdout);
			return;
		}
		BWindow::MessageReceived(message);
	}

private:
	BSpinner* fSpinner;
};


int
main(int argc, char** argv)
{
	bigtime_t seconds = argc > 1 ? atoi(argv[1]) : 60;
	BApplication app("application/x-vnd.R5-spinner-click-test");
	SpinnerWindow* window = new SpinnerWindow();
	window->Show();
	snooze(1000000);
	if (window->Lock()) {
		window->ReportButton();
		window->Unlock();
	}
	snooze(seconds * 1000000);
	if (window->Lock()) {
		printf("final %" B_PRId32 "\n", window->Value());
		fflush(stdout);
		window->Quit();
	}
	return 0;
}
