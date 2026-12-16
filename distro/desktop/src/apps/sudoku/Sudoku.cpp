/*
 * Copyright 2007-2011, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */


#include "Sudoku.h"

#include "SudokuWindow.h"

#include <stdlib.h>

#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
#include <TextView.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <AboutWindow.h>
#include <R5UI.h>

#include "GameAbout.h"
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Sudoku"


const char* kSignature = "application/x-vnd.Haiku-Sudoku";


Sudoku::Sudoku()
	:
	BApplication(kSignature)
{
}


Sudoku::~Sudoku()
{
}


void
Sudoku::ReadyToRun()
{
	fWindow = new SudokuWindow();
	fWindow->Show();
}


void
Sudoku::RefsReceived(BMessage* message)
{
	fWindow->PostMessage(message);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
Sudoku::MessageReceived(BMessage* message)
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


void
Sudoku::AboutRequested()
{
	// Haiku's standard About window, with Haiku's authors first and R5's
	// credits after them, as About Doubles (docs/design/SUDOKU.md,
	// choice 4).
	BAboutWindow* about = make_game_about_window(
		B_TRANSLATE_SYSTEM_NAME("Sudoku"), kSignature,
		B_TRANSLATE("About R5"));
	about->AddDescription(B_TRANSLATE("Fill the board so that every row, "
		"every column and every box holds each digit once.\n\n"
		"Part of R5 Operating System, from Haiku's Sudoku."));
	about->AddCopyright(2007, "Axel Dörfler");
	about->AddCopyright(2026, "R5 Operating System Contributors");
	about->AddExtraInfo(B_TRANSLATE("Sudoku is free software under the "
		"MIT license."));
	about->Show();
}
// SPDX-SnippetEnd


//	#pragma mark -


int
main(int /*argc*/, char** /*argv*/)
{
	srand(system_time() % INT_MAX);

	Sudoku sudoku;
	sudoku.Run();

	return 0;
}
