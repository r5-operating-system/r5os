/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience: the application and About Patience.
 */


#include "PatienceApp.h"

#include <AboutWindow.h>
#include <Catalog.h>
#include <R5UI.h>

#include "GameAbout.h"
#include "PatienceWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PatienceApp"


const char* kPatienceSignature = "application/x-vnd.R5-Patience";


PatienceApp::PatienceApp()
	:
	BApplication(kPatienceSignature)
{
}


void
PatienceApp::ReadyToRun()
{
	PatienceWindow* window = new PatienceWindow();
	window->Show();
}


void
PatienceApp::AboutRequested()
{
	// Haiku's standard About window, with R5's credits, as About Doubles
	// (docs/design/PATIENCE.md, "Third-party").
	BAboutWindow* about = make_game_about_window(
		B_TRANSLATE_SYSTEM_NAME("Patience"), kPatienceSignature,
		B_TRANSLATE("About R5"));
	about->AddDescription(B_TRANSLATE("The classic card game: build the "
		"four suits from ace to king. Turn one card or three at a time.\n\n"
		"Part of R5 Operating System."));
	about->AddCopyright(2026, "R5 Operating System Contributors");
	about->AddExtraInfo(B_TRANSLATE("Patience is free software under the "
		"MIT license."));
	about->AddExtraInfo(B_TRANSLATE("Card faces: the English pattern "
		"playing cards by Dmitry Fomin, from Wikimedia Commons, under CC0 "
		"1.0 (public domain). The card back is R5's own."));
	about->Show();
}


void
PatienceApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgGameAboutR5:
			r5_settings_open_page("about");
			break;
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


int
main()
{
	PatienceApp app;
	app.Run();
	return 0;
}
