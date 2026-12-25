/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the row over the picture.
 */


#include "StatusView.h"

#include <Catalog.h>
#include <LayoutUtils.h>

#include <R5UI.h>
#include <Themes.h>

#include <math.h>
#include <algorithm>

#include "GameTypes.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StatusView"


using namespace TinRocket;


// Yellow, red, green and blue, as the doors they open.
static const rgb_color kKeyColors[] = {
	{ 235, 200, 40, 255 }, { 210, 50, 50, 255 }, { 50, 165, 70, 255 },
	{ 60, 110, 220, 255 }
};
static const int32 kKeyCount = 4;


static void
replace_number(BString& text, const char* place, int32 number)
{
	BString digits;
	digits << number;
	text.ReplaceFirst(place, digits);
}


StatusView::StatusView()
	:
	BView("status", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fKeys(0)
{
}


void
StatusView::SetTo(const Progress& progress, uint32 keys)
{
	BString text(B_TRANSLATE_COMMENT("Score %score%    Lives %lives%    "
		"Shots %shots%    Ship parts %parts% of %all%",
		"The row over the game; four spaces between the parts"));
	replace_number(text, "%score%", progress.score);
	replace_number(text, "%lives%", progress.lives);
	replace_number(text, "%shots%", progress.shots);
	replace_number(text, "%parts%", progress.CountParts());
	replace_number(text, "%all%", kPartCount);
	_SetText(text, keys);
}


void
StatusView::MakeEmpty()
{
	_SetText("", 0);
}


void
StatusView::_SetText(const char* text, uint32 keys)
{
	// The game calls this for every step; only a change is drawn.
	if (fText == text && fKeys == keys)
		return;
	fText = text;
	fKeys = keys;
	Invalidate();
}


void
StatusView::AttachedToWindow()
{
	BView::AttachedToWindow();
	// A real view colour, so the old text is erased on the glass too, as in
	// Doubles' score.
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


float
StatusView::_Height() const
{
	font_height height;
	be_bold_font->GetHeight(&height);
	return ceilf(height.ascent) + ceilf(height.descent) + 4;
}


void
StatusView::Draw(BRect updateRect)
{
	const BRect bounds = Bounds();
	font_height height;
	be_bold_font->GetHeight(&height);
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	SetFont(be_bold_font);
	SetHighColor(ui_color(B_PANEL_TEXT_COLOR));
	DrawString(fText.String(), BPoint(2, 2 + ceilf(height.ascent)));

	// The keys as small cards at the right.
	const float side = bounds.Height() - 4;
	const float width = floorf(side * 1.4f);
	const float radius = std::min(3.0f, BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CONTROL));
	float right = bounds.right - 1;
	for (int32 i = kKeyCount - 1; i >= 0; i--) {
		if ((fKeys & (1u << i)) == 0)
			continue;
		BRect card(right - width, 2, right, 2 + side);
		SetHighColor(kKeyColors[i]);
		r5_fill_round_rect(this, card, radius, radius);
		right -= width + 5;
	}
}


void
StatusView::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED)
		Invalidate();
	BView::MessageReceived(message);
}


BSize
StatusView::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(), BSize(100, _Height()));
}


BSize
StatusView::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(B_SIZE_UNLIMITED, _Height()));
}


BSize
StatusView::PreferredSize()
{
	return MinSize();
}
