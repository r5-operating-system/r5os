/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The top of the window.
 */


#include "TopView.h"

#include <InterfaceDefs.h>
#include <Message.h>

#include <math.h>

#include <algorithm>

#include <GlassTiles.h>


static float
font_unit()
{
	return be_plain_font->Size() / 12;
}


TopView::TopView()
	:
	BView("moves and level", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
{
}


void
TopView::SetTexts(const char* moves, const char* movesNote,
	const char* level, const char* levelNote)
{
	const char* const kNew[4] = { moves, movesNote, level, levelNote };
	bool changed = false;
	for (int32 i = 0; i < 4; i++) {
		if (fTexts[i] != kNew[i]) {
			fTexts[i] = kNew[i];
			changed = true;
		}
	}
	if (!changed)
		return;
	InvalidateLayout();
	Invalidate();
}


void
TopView::_Fonts(BFont& large, BFont& small) const
{
	// as the numbers of the other games (ScoreView)
	large = GlassTiles::number_font(30 * font_unit());
	small = *be_bold_font;
	small.SetSize(roundf(13 * font_unit()));
}


void
TopView::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
TopView::Draw(BRect updateRect)
{
	(void)updateRect;
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	BFont large;
	BFont small;
	_Fonts(large, small);
	font_height height;
	large.GetHeight(&height);
	const float first = ceilf(height.ascent);
	const float bottom = first + ceilf(height.descent);
	small.GetHeight(&height);
	const float second = bottom + ceilf(height.ascent);

	const float right = Bounds().right;
	rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	SetHighColor(ink);
	SetFont(&large);
	DrawString(fTexts[0], BPoint(0, first));
	DrawString(fTexts[2], BPoint(right - large.StringWidth(fTexts[2]),
		first));
	ink.alpha = 190;
	SetHighColor(ink);
	SetFont(&small);
	DrawString(fTexts[1], BPoint(0, second));
	DrawString(fTexts[3], BPoint(right - small.StringWidth(fTexts[3]),
		second));
}


void
TopView::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED)
		Invalidate();
	else if (message->what == B_FONTS_UPDATED) {
		InvalidateLayout();
		Invalidate();
	}
	BView::MessageReceived(message);
}


BSize
TopView::MinSize()
{
	BFont large;
	BFont small;
	_Fonts(large, small);
	font_height height;
	large.GetHeight(&height);
	float total = ceilf(height.ascent) + ceilf(height.descent);
	small.GetHeight(&height);
	total += ceilf(height.ascent) + ceilf(height.descent);
	const float gap = 16 * font_unit();
	return BSize(ceilf(std::max(
		large.StringWidth(fTexts[0]) + large.StringWidth(fTexts[2]),
		small.StringWidth(fTexts[1]) + small.StringWidth(fTexts[3]))
			+ gap), total);
}


BSize
TopView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, MinSize().height);
}


BSize
TopView::PreferredSize()
{
	return MinSize();
}
