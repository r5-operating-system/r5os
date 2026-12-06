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
#include <Screen.h>


class QuickPreviewApp : public BApplication {
public:
	QuickPreviewApp()
		:
		BApplication("application/x-vnd.R5-QuickPreview"),
		fWindow(NULL)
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
		_Window()->PostMessage(message);
	}

	virtual void ReadyToRun()
	{
		// started without a file: nothing to show
		if (fWindow == NULL)
			Quit();
	}

private:
	PreviewWindow* _Window()
	{
		if (fWindow != NULL) {
			if (fWindow->Lock()) {
				fWindow->Unlock();
				return fWindow;
			}
		}

		// two thirds of the screen, centred, the first time
		BRect screen = BScreen().Frame();
		BRect frame(0, 0, floorf(screen.Width() * 2 / 3),
			floorf(screen.Height() * 2 / 3));
		frame.OffsetTo(floorf((screen.Width() - frame.Width()) / 2),
			floorf((screen.Height() - frame.Height()) / 2));
		BRect saved = PreviewWindow::SavedFrame(frame);
		if (screen.Contains(saved.LeftTop()) && saved.Width() < screen.Width())
			frame = saved;

		fWindow = new PreviewWindow(frame);
		fWindow->Show();
		return fWindow;
	}

	PreviewWindow*	fWindow;
};


int
main()
{
	QuickPreviewApp app;
	app.Run();
	return 0;
}
