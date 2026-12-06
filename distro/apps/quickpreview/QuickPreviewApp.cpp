/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Quick Preview: Tracker sends the files as B_REFS_RECEIVED. A file on the
 * command line works too: QuickPreview /boot/home/picture.jpg
 */


#include "PreviewWindow.h"

#include <Application.h>
#include <ControlLook.h>
#include <Entry.h>
#include <Messenger.h>
#include <Screen.h>


class QuickPreviewApp : public BApplication {
public:
	QuickPreviewApp()
		:
		BApplication("application/x-vnd.R5-QuickPreview")
	{
	}

	virtual void ArgvReceived(int32 argc, char** argv)
	{
		BMessage refs(B_REFS_RECEIVED);
		for (int32 i = 1; i < argc; i++) {
			entry_ref ref;
			if (get_ref_for_path(argv[i], &ref) == B_OK)
				refs.AddRef("refs", &ref);
		}
		if (refs.HasRef("refs"))
			RefsReceived(&refs);
	}

	virtual void RefsReceived(BMessage* message)
	{
		// the window takes the files in its own thread
		// Through a messenger: the window may have closed a moment ago, and
		// then a new one opens.
		if (fWindow.IsValid()
			&& fWindow.SendMessage(message, (BHandler*)NULL, 1000000) == B_OK) {
			return;
		}

		BRect tracker;
		if (message->FindRect(kPreviewWindowFrameField, &tracker) != B_OK)
			tracker = BRect();
		PreviewWindow* window = _NewWindow(tracker);
		fWindow = BMessenger(window);
		window->PostMessage(message);
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgPreviewWindowClosed:
			{
				// From now on files open a new window; the window sends
				// back the ones it still gets (#4935, Q5).
				BMessenger closed;
				if (message->FindMessenger("window", &closed) != B_OK)
					break;
				if (closed == fWindow)
					fWindow = BMessenger();
				// after every file this sent to it: the window can go
				closed.SendMessage(kMsgPreviewWindowQuit);
				break;
			}
			case kMsgPreviewWindowGone:
				// after the files the closed window sent back
				if (!fWindow.IsValid())
					Quit();
				break;
			default:
				BApplication::MessageReceived(message);
				break;
		}
	}

	virtual void ReadyToRun()
	{
		// started without a file: nothing to show
		if (!fWindow.IsValid())
			Quit();
	}

private:
	// `tracker` is the frame of the Tracker window the files come from, or
	// an invalid rectangle.
	PreviewWindow* _NewWindow(BRect tracker)
	{

		// the screen of the Tracker window, else the main screen (#4935, Q1)
		BRect screen = BScreen().Frame();
		if (tracker.IsValid()) {
			BPoint center((tracker.left + tracker.right) / 2,
				(tracker.top + tracker.bottom) / 2);
			BScreen other(B_MAIN_SCREEN_ID);
			while (other.IsValid()) {
				if (other.Frame().Contains(center)) {
					screen = other.Frame();
					break;
				}
				if (other.SetToNext() != B_OK)
					break;
			}
		}

		// two thirds of the screen the first time, then the size it had
		BRect frame(0, 0, floorf(screen.Width() * 2 / 3),
			floorf(screen.Height() * 2 / 3));
		frame.OffsetTo(screen.left + floorf((screen.Width() - frame.Width()) / 2),
			screen.top + floorf((screen.Height() - frame.Height()) / 2));
		BRect saved = PreviewWindow::SavedFrame(frame);
		if (saved.Width() < screen.Width() && saved.Height() < screen.Height())
			frame = saved;

		if (tracker.IsValid()) {
			// next to the Tracker window, lower than its top, and on the
			// screen: it covers the Tracker window rather than leave it
			float spacing = be_control_look->DefaultItemSpacing();
			frame.OffsetTo(tracker.right + spacing,
				tracker.top + spacing * 4);
			if (frame.right > screen.right - spacing) {
				// no room on the right: the left side, if it fits there
				float left = tracker.left - spacing - frame.Width();
				if (left >= screen.left + spacing)
					frame.OffsetTo(left, frame.top);
			}
			if (frame.right > screen.right - spacing)
				frame.OffsetBy(screen.right - spacing - frame.right, 0);
			if (frame.bottom > screen.bottom - spacing)
				frame.OffsetBy(0, screen.bottom - spacing - frame.bottom);
			if (frame.left < screen.left + spacing)
				frame.OffsetTo(screen.left + spacing, frame.top);
			if (frame.top < screen.top + spacing * 3)
				frame.OffsetTo(frame.left, screen.top + spacing * 3);
		} else if (!screen.Contains(frame.LeftTop())) {
			frame.OffsetTo(
				screen.left + floorf((screen.Width() - frame.Width()) / 2),
				screen.top + floorf((screen.Height() - frame.Height()) / 2));
		}

		PreviewWindow* window = new PreviewWindow(frame);
		window->Show();
		return window;
	}

	BMessenger		fWindow;
};


int
main()
{
	QuickPreviewApp app;
	app.Run();
	// no picture or text is still being read while the kits go away
	// (#4935, Q2)
	PreviewWindow::WaitForLoads();
	return 0;
}
