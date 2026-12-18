/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Media, the app for audio work (issue #5680). It keeps Haiku's signature,
 * so the Deskbar speaker, Device Manager and scripts still open it.
 * "--page <id>" opens it on that page, as "--page" opens Settings; Cortex
 * opens the Routing page this way.
 */


#include <Application.h>
#include <Messenger.h>
#include <String.h>

#include <string.h>

#include "MediaAppWindow.h"
#include "TipManager.h"


static const char* kSignature = "application/x-vnd.Haiku-Media";


class MediaApp : public BApplication {
public:
	MediaApp()
		:
		BApplication(kSignature),
		fWindow(NULL)
	{
	}

	virtual void ArgvReceived(int32 argc, char** argv)
	{
		// Media is a single launch: a second start sends its arguments
		// here.
		for (int32 i = 1; i + 1 < argc; i++) {
			if (strcmp(argv[i], "--page") == 0)
				fPage = argv[i + 1];
		}
		if (fWindow != NULL)
			_ShowPage();
	}

	virtual bool QuitRequested()
	{
		// Two of Cortex's windows never agree to quit, and one refusal
		// keeps the whole application running without a window: the
		// add-ons palette of Routing (it asks the page to close it) and
		// the tool tips (Routing, the palette). They are closed first, as
		// Cortex's RouteApp::QuitRequested() does.
		if (fWindowMessenger.LockTarget()) {
			fWindow->PrepareToQuit();
			fWindow->Unlock();
		}
		CORTEX_NAMESPACE::TipManager::QuitInstance();
		return BApplication::QuitRequested();
	}

	virtual void ReadyToRun()
	{
		fWindow = new MediaAppWindow();
		fWindowMessenger = BMessenger(fWindow);
		_ShowPage();
		fWindow->Show();
	}

private:
	void _ShowPage()
	{
		// LockTarget(): the window may be gone while the application quits.
		if (fPage.IsEmpty() || !fWindowMessenger.LockTarget())
			return;
		fWindow->SelectPage(fPage.String());
		fWindow->Activate();
		fWindow->Unlock();
		fPage.Truncate(0);
	}

	MediaAppWindow*	fWindow;
	BMessenger		fWindowMessenger;
	BString			fPage;
};


int
main()
{
	MediaApp app;
	app.Run();
	return 0;
}
