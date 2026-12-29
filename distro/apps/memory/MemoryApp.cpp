/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory: the application, the icons and About Memory.
 */


#include "MemoryApp.h"

#include <AboutWindow.h>
#include <Alert.h>
#include <Catalog.h>
#include <R5UI.h>
#include <String.h>

#include "GameAbout.h"
#include "MemoryPlay.h"
#include "MemoryWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MemoryApp"


const char* kMemorySignature = "application/x-vnd.R5-Memory";


MemoryApp::MemoryApp()
	:
	BApplication(kMemorySignature)
{
}


void
MemoryApp::ReadyToRun()
{
	// The faces are the icons of the installed programs, as in Haiku's
	// Pairs; the largest board needs 32 different ones.
	if (fIcons.Load() != B_OK) {
		BString text(B_TRANSLATE("Memory did not find enough program icons "
			"to start: it needs %needed%, and found %found%."));
		BString needed;
		needed << (int32)MemoryPlay::kMaxPairs;
		BString found;
		found << fIcons.CountIcons();
		text.ReplaceFirst("%needed%", needed);
		text.ReplaceFirst("%found%", found);
		BAlert* alert = new BAlert(B_TRANSLATE_SYSTEM_NAME("Memory"),
			text.String(), B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL,
			B_STOP_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go();
		PostMessage(B_QUIT_REQUESTED);
		return;
	}

	MemoryWindow* window = new MemoryWindow(&fIcons);
	window->Show();
}


void
MemoryApp::AboutRequested()
{
	// Haiku's standard About window, with R5's credits, as About Doubles;
	// Memory is Haiku's Pairs (docs/design/PAIRS.md, "Look").
	BAboutWindow* about = make_game_about_window(
		B_TRANSLATE_SYSTEM_NAME("Memory"), kMemorySignature,
		B_TRANSLATE("About R5"));
	about->AddDescription(B_TRANSLATE("Turn over two cards at a time and "
		"find the pairs with the same picture, in as little time and as "
		"few moves as you can.\n\n"
		"Part of R5 Operating System, from Haiku's Pairs."));
	about->AddCopyright(2008, "Ralf Schülke");
	about->AddCopyright(2014, "Haiku, Inc.");
	about->AddCopyright(2026, "R5 Operating System Contributors");
	about->AddExtraInfo(B_TRANSLATE("Memory is free software under the MIT "
		"license."));
	about->Show();
}


void
MemoryApp::MessageReceived(BMessage* message)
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
	MemoryApp app;
	app.Run();
	return 0;
}
