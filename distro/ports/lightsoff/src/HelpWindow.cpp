/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The help of Lights Off.
 */


#include "HelpWindow.h"

#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextView.h>

#include <math.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "HelpWindow"


static BTextView*
make_text(const char* text, float width)
{
	BTextView* view = new BTextView("text");
	view->MakeEditable(false);
	view->MakeSelectable(false);
	view->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	view->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	const rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	view->SetFontAndColor(be_plain_font, B_FONT_ALL, &ink);
	view->SetText(text);
	view->SetExplicitSize(BSize(width, B_SIZE_UNSET));
	return view;
}


HelpWindow::HelpWindow(BRect game)
	:
	BWindow(BRect(0, 0, 10, 10), B_TRANSLATE("Help"), B_TITLED_WINDOW,
		B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_CLOSE_ON_ESCAPE)
{
	const char* const kTexts[][2] = {
		{ B_TRANSLATE("The game"),
			B_TRANSLATE("Turn all the lights off. A light that you press "
				"goes on or off, and so do the lights above, below and "
				"beside it. The order does not matter.") },
		{ B_TRANSLATE("Puzzle packs"),
			B_TRANSLATE("Solve a puzzle with at most ten moves more than "
				"it needs, and the next level opens. Every pack keeps its "
				"own place. Classic is a good one to begin with.") },
		{ B_TRANSLATE("Random puzzles"),
			B_TRANSLATE("New puzzles, on a field from 3 by 3 to 8 by 8. "
				"The level is the number of moves that the puzzle needs.") },
		{ B_TRANSLATE("Going back"),
			B_TRANSLATE("Press the last light again, or use the buttons "
				"under the field. A move that you take back does not "
				"count.") },
		{ B_TRANSLATE("Keyboard"),
			B_TRANSLATE("The arrow keys move the ring and the space bar "
				"presses the light. Backspace takes a move back. Home goes "
				"to the start and End to your last move.") },
		{ B_TRANSLATE("Game controller"),
			B_TRANSLATE("The stick moves the ring and A presses the light. "
				"B takes a move back, X makes it again and Y shows the "
				"levels.") }
	};
	const float width = roundf(be_plain_font->Size() * 34);
	BButton* close = new BButton("ok", B_TRANSLATE("OK"),
		new BMessage(B_QUIT_REQUESTED));
	BLayoutBuilder::Group<> window(this, B_VERTICAL);
	window.SetInsets(B_USE_WINDOW_INSETS);
	for (size_t i = 0; i < sizeof(kTexts) / sizeof(kTexts[0]); i++) {
		BStringView* title = new BStringView("title", kTexts[i][0]);
		title->SetFont(be_bold_font);
		window.AddGroup(B_VERTICAL, 0)
			.Add(title)
			.Add(make_text(kTexts[i][1], width))
			.End();
	}
	window.AddGroup(B_HORIZONTAL)
		.AddGlue()
		.Add(close)
		.End();
	SetDefaultButton(close);
	// The height follows the wrapped text, which the smallest size of the
	// layout does not know (as in BFirstStartWindow::FitHeight()).
	BLayout* layout = GetLayout();
	const float windowWidth = layout->MinSize().width;
	float height = layout->PreferredSize().height;
	if (layout->HasHeightForWidth()) {
		float minimum;
		float maximum;
		layout->GetHeightForWidth(windowWidth, &minimum, &maximum, &height);
	}
	ResizeTo(windowWidth, height);
	CenterIn(game);
}
