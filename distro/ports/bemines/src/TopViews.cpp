/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The top of the window.
 */


#include "TopViews.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <Font.h>
#include <Message.h>
#include <String.h>

#include <GlassTiles.h>
#include <R5Icons.h>
#include <R5UI.h>

#include <math.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TopViews"


static float
font_unit()
{
	return be_plain_font->Size() / 12;
}


// #pragma mark - MinesView


MinesView::MinesView()
	:
	BView("mines left", B_WILL_DRAW),
	fCount(0)
{
}


void
MinesView::SetCount(int32 count)
{
	if (count == fCount)
		return;
	fCount = count;
	InvalidateLayout();
	Invalidate();
}


void
MinesView::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	SetToolTip(B_TRANSLATE("Mines without a flag"));
}


BFont
MinesView::_Font() const
{
	// As the time at the other side (ScoreView).
	return GlassTiles::number_font(30 * font_unit());
}


void
MinesView::Draw(BRect updateRect)
{
	(void)updateRect;
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	const rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	BFont font = _Font();
	font_height height;
	font.GetHeight(&height);
	const float baseline = ceilf(height.ascent);
	const float side = roundf(24 * font_unit());
	BBitmap* flag = r5_glyph_bitmap(R5_GLYPH_FLAG, side, ink);
	if (flag != NULL) {
		// in the middle of the digits, which have no part below the line
		r5_draw_bitmap_1to1(this, flag, BRect(0, 0, side - 1,
			baseline + height.descent - 1));
		delete flag;
	}
	BString text;
	text << fCount;
	SetFont(&font);
	SetHighColor(ink);
	DrawString(text.String(), BPoint(side + roundf(6 * font_unit()),
		baseline));
}


void
MinesView::MessageReceived(BMessage* message)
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
MinesView::MinSize()
{
	return PreferredSize();
}


BSize
MinesView::MaxSize()
{
	return PreferredSize();
}


BSize
MinesView::PreferredSize()
{
	BFont font = _Font();
	font_height height;
	font.GetHeight(&height);
	BString text;
	text << fCount;
	return BSize(ceilf(roundf(24 * font_unit()) + roundf(6 * font_unit())
		+ font.StringWidth(text.String())),
		ceilf(height.ascent) + ceilf(height.descent));
}


// #pragma mark - FaceButton


FaceButton::FaceButton(const TileSet& tiles, BMessage* message)
	:
	BToolButton("face", "", message),
	fTiles(tiles),
	fFace(kFacePlain),
	fPicture(NULL)
{
}


FaceButton::~FaceButton()
{
	delete fPicture;
}


void
FaceButton::SetFace(Face face)
{
	if (face == fFace)
		return;
	fFace = face;
	TilesChanged();
}


void
FaceButton::TilesChanged()
{
	delete fPicture;
	fPicture = NULL;
		// made again when it is drawn
	Invalidate();
}


void
FaceButton::Draw(BRect updateRect)
{
	// The face of a tool button under the mouse and pressed, then the
	// picture.
	BToolButton::Draw(updateRect);
	if (fPicture == NULL)
		fPicture = fTiles.MakeFace(fFace, 40 * font_unit());
	if (fPicture != NULL)
		r5_draw_bitmap_1to1(this, fPicture, Bounds());
}


void
FaceButton::MessageReceived(BMessage* message)
{
	if (message->what == B_FONTS_UPDATED) {
		TilesChanged();
		InvalidateLayout();
	}
	BToolButton::MessageReceived(message);
}


BSize
FaceButton::MinSize()
{
	const float side = roundf(50 * font_unit());
	return BSize(side - 1, side - 1);
}


BSize
FaceButton::MaxSize()
{
	return MinSize();
}


BSize
FaceButton::PreferredSize()
{
	return MinSize();
}
