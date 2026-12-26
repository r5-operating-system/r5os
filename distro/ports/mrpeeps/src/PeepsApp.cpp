/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Mr. Peeps for R5.
 */


#include <Application.h>
#include <Catalog.h>
#include <Entry.h>

#include <AboutPanel.h>

#include "MrPeeps.h"
#include "PeepsWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PeepsApp"


const char* const kSignature = "application/x-vnd.wgp-MrPeeps";


class PeepsApp : public BApplication {
public:
								PeepsApp();

	virtual	void				ArgvReceived(int32 count, char** arguments);
	virtual	void				RefsReceived(BMessage* message);
	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				AboutRequested();

private:
			void				_ShowWindow();

			PeepsWindow*		fWindow;
				// the program ends when it closes
};


PeepsApp::PeepsApp()
	:
	BApplication(kSignature),
	fWindow(NULL)
{
}


void
PeepsApp::_ShowWindow()
{
	if (fWindow == NULL) {
		fWindow = new PeepsWindow;
		fWindow->Show();
	} else if (fWindow->Lock()) {
		if (fWindow->IsMinimized())
			fWindow->Minimize(false);
		fWindow->Activate();
		fWindow->Unlock();
	}
}


void
PeepsApp::ArgvReceived(int32 count, char** arguments)
{
	BMessage refs(B_REFS_RECEIVED);
	for (int32 i = 1; i < count; i++) {
		entry_ref ref;
		if (get_ref_for_path(arguments[i], &ref) == B_OK
			&& BEntry(&ref).Exists()) {
			refs.AddRef("refs", &ref);
		}
	}
	if (refs.HasRef("refs"))
		RefsReceived(&refs);
}


void
PeepsApp::RefsReceived(BMessage* message)
{
	_ShowWindow();
	fWindow->PostMessage(message);
}


void
PeepsApp::ReadyToRun()
{
	_ShowWindow();
}


void
PeepsApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_SILENT_RELAUNCH:
			_ShowWindow();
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
PeepsApp::AboutRequested()
{
	BAppearanceKit::BAboutPanel* about = new BAppearanceKit::BAboutPanel(
		"Mr. Peeps", kSignature);
	about->SetVersionNote(B_TRANSLATE("Enhanced for R5 Operating System"),
		MRPEEPS_VERSION);
	about->SetDescription(B_TRANSLATE("The people you know, with their "
		"addresses, birthdays and pictures."));
	about->AddInfo("Mr. Peeps!", "Jon Yoder (DarkWyrm)");
	about->AddInfo(B_TRANSLATE("The version for R5"),
		"R5 Operating System Contributors");
	about->AddInfo(B_TRANSLATE("License"), "MIT");
	about->Show();
}


int
main()
{
	PeepsApp app;
	app.Run();
	return 0;
}
