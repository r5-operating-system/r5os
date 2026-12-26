/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The help of a game.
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


HelpWindow::HelpWindow(BRect game, const HelpText* texts, size_t count)
	:
	BWindow(BRect(0, 0, 10, 10), B_TRANSLATE("Help"), B_TITLED_WINDOW,
		B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_CLOSE_ON_ESCAPE)
{
	const float width = roundf(be_plain_font->Size() * 34);
	BButton* close = new BButton("ok", B_TRANSLATE("OK"),
		new BMessage(B_QUIT_REQUESTED));
	BLayoutBuilder::Group<> window(this, B_VERTICAL);
	window.SetInsets(B_USE_WINDOW_INSETS);
	for (size_t i = 0; i < count; i++) {
		BStringView* title = new BStringView("title", texts[i].title);
		title->SetFont(be_bold_font);
		window.AddGroup(B_VERTICAL, 0)
			.Add(title)
			.Add(make_text(texts[i].text, width))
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
