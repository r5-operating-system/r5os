/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the application and About Doubles.
 */


#include "DoublesApp.h"

#include <AboutWindow.h>
#include <Catalog.h>
#include <R5UI.h>

#include "DoublesWindow.h"
#include "GameAbout.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DoublesApp"


const char* kDoublesSignature = "application/x-vnd.R5-Doubles";


DoublesApp::DoublesApp()
	:
	BApplication(kDoublesSignature)
{
}


void
DoublesApp::ReadyToRun()
{
	DoublesWindow* window = new DoublesWindow();
	window->Show();
}


void
DoublesApp::AboutRequested()
{
	// Haiku's standard About window for a program, with R5's credits
	// (docs/design/DOUBLES.md, "From R5"; owner, 15 Dec 2026).
	BAboutWindow* about = make_game_about_window(
		B_TRANSLATE_SYSTEM_NAME("Doubles"), kDoublesSignature,
		B_TRANSLATE("About R5"));
	about->AddDescription(B_TRANSLATE("A sliding number game: tiles with "
		"the same number become one when they meet. Reach 2048.\n\n"
		"Part of R5 Operating System."));
	about->AddCopyright(2026, "R5 Operating System Contributors");
	about->AddExtraInfo(B_TRANSLATE("Doubles is free software under the "
		"MIT license."));
	about->Show();
}


void
DoublesApp::MessageReceived(BMessage* message)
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
	DoublesApp app;
	app.Run();
	return 0;
}
