/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * PhotoGrabber for R5.
 */


#include <Application.h>
#include <Catalog.h>

#include <AboutPanel.h>

#include "GrabberWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "GrabberApp"


static const char* const kSignature = "application/x-vnd-Fishpond.PhotoGrabber";


class GrabberApp : public BApplication {
public:
								GrabberApp();

	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				AboutRequested();

private:
			GrabberWindow*		fWindow;
				// the program ends when it closes
};


GrabberApp::GrabberApp()
	:
	BApplication(kSignature),
	fWindow(NULL)
{
}


void
GrabberApp::ReadyToRun()
{
	fWindow = new GrabberWindow;
	fWindow->Show();
}


void
GrabberApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_SILENT_RELAUNCH:
			if (fWindow != NULL && fWindow->Lock()) {
				if (fWindow->IsMinimized())
					fWindow->Minimize(false);
				fWindow->Activate();
				fWindow->Unlock();
			}
			break;
		case kMsgAbout:
			AboutRequested();
			break;
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


void
GrabberApp::AboutRequested()
{
	BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
		"PhotoGrabber", kSignature);
	about->SetVersionNote(B_TRANSLATE("Enhanced for R5 Operating System"),
		PHOTOGRABBER_VERSION);
	about->SetDescription(B_TRANSLATE("Copies the photos of a memory card to "
		"your Pictures."));
	about->AddInfo("PhotoGrabber", "Jan-Rixt Van Hoye");
	about->AddInfo(B_TRANSLATE("The version for R5"),
		"R5 Operating System Contributors");
	about->AddInfo(B_TRANSLATE("License"), "MIT");
	about->Show();
}


int
main()
{
	GrabberApp app;
	app.Run();
	return 0;
}
