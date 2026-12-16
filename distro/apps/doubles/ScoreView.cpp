/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the score and the best score.
 */


#include "ScoreView.h"

#include <Bitmap.h>
#include <Catalog.h>
#include <Polygon.h>
#include <R5Icons.h>

#include <algorithm>
#include <math.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ScoreView"


static const rgb_color kCrownGold = { 0xff, 0xb8, 0x00, 255 };


static BString
number_text(int64 value)
{
	BString text;
	text.SetToFormat("%" B_PRId64, value);
	return text;
}


ScoreView::ScoreView()
	:
	BView("score", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
{
	SetScores(0, 0);
}


void
ScoreView::SetScores(int64 score, int64 best)
{
	// What a screen reader would say; the view itself shows only numbers.
	BString tip(B_TRANSLATE("Score %score%, best %best%"));
	tip.ReplaceFirst("%score%", number_text(score));
	tip.ReplaceFirst("%best%", number_text(best));
	SetTexts(number_text(score).String(), number_text(best).String(),
		tip.String());
}


void
ScoreView::SetTexts(const char* value, const char* best, const char* label)
{
	// The clock calls this four times a second: only what changed is set
	// again, so an open tooltip is not made anew each time.
	if (fLabel != label) {
		fLabel = label;
		SetToolTip(label);
	}
	if (fValue == value && fBestText == best)
		return;
	bool wider = fValue.Length() != BString(value).Length()
		|| fBestText != best;
	fValue = value;
	fBestText = best;
	if (wider)
		InvalidateLayout();
	Invalidate();
}


void
ScoreView::SetExtra(const char* extra)
{
	BString text(extra != NULL ? extra : "");
	if (fExtra == text)
		return;
	fExtra = text;
	InvalidateLayout();
	Invalidate();
}


float
ScoreView::_ExtraWidth(const BFont& best) const
{
	// A gap, the card glyph (as tall as the crown), and the number.
	if (fExtra.IsEmpty())
		return 0;
	float side = roundf(best.Size());
	return roundf(side * 0.5f) + side + best.StringWidth(fExtra.String());
}


void
ScoreView::AttachedToWindow()
{
	BView::AttachedToWindow();
	// A real view colour, so app_server erases the old score before each
	// draw (at alpha 0 on glass); B_TRANSPARENT_COLOR would mean "do not
	// erase" and a new score was drawn over the old one. The window makes
	// the view glass after Show().
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
ScoreView::_Fonts(BFont& score, BFont& best) const
{
	float unit = be_plain_font->Size() / 12;
	score = *be_bold_font;
	if (score.SetFamilyAndStyle("Manrope", "ExtraBold") != B_OK)
		score = *be_bold_font;
	score.SetSize(roundf(30 * unit));
	best = *be_bold_font;
	best.SetSize(roundf(15 * unit));
}


void
ScoreView::Draw(BRect updateRect)
{
	BFont scoreFont;
	BFont bestFont;
	_Fonts(scoreFont, bestFont);
	BRect bounds = Bounds();
	rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);

	// Text with alpha, so the glass stays behind it.
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);

	font_height scoreHeight;
	scoreFont.GetHeight(&scoreHeight);
	const BString& score = fValue;
	SetFont(&scoreFont);
	SetHighColor(ink);
	float baseline = ceilf(scoreHeight.ascent);
	DrawString(score.String(), BPoint(bounds.right
		- scoreFont.StringWidth(score.String()), baseline));

	font_height bestHeight;
	bestFont.GetHeight(&bestHeight);
	const BString& best = fBestText;
	SetFont(&bestFont);
	rgb_color soft = ink;
	soft.alpha = 191;
		// the best score is a little softer
	SetHighColor(soft);
	float bestBaseline = baseline + ceilf(scoreHeight.descent) + 3
		+ ceilf(bestHeight.ascent);
	float bestWidth = bestFont.StringWidth(best.String());
	float extraWidth = _ExtraWidth(bestFont);
	DrawString(best.String(), BPoint(bounds.right - extraWidth - bestWidth,
		bestBaseline));
	// The crown and the card glyph stand in the same square, as tall as
	// the digits.
	float side = roundf(bestFont.Size());
	float top = bestBaseline - bestHeight.ascent + 1;
	if (!fExtra.IsEmpty()) {
		// Patience's moves: R5's card glyph, then the number, as soft as
		// the best time (docs/design/PATIENCE.md, choice 5).
		float textWidth = bestFont.StringWidth(fExtra.String());
		BBitmap* card = r5_glyph_bitmap(R5_GLYPH_CARD, side, soft);
		if (card != NULL) {
			DrawBitmap(card, BPoint(roundf(bounds.right - textWidth - side),
				roundf(top)));
			delete card;
		}
		DrawString(fExtra.String(), BPoint(bounds.right - textWidth,
			bestBaseline));
	}

	// The gold crown before the best.
	float right = bounds.right - extraWidth - bestWidth - 4;
	float s = side / 24;
	BPoint crown[] = {
		BPoint(right - side + 3 * s, top + 18 * s),
		BPoint(right - side + 2 * s, top + 7 * s),
		BPoint(right - side + 7.5f * s, top + 11 * s),
		BPoint(right - side + 12 * s, top + 4 * s),
		BPoint(right - side + 16.5f * s, top + 11 * s),
		BPoint(right - side + 22 * s, top + 7 * s),
		BPoint(right - side + 21 * s, top + 18 * s)
	};
	rgb_color gold = kCrownGold;
	gold.alpha = 230;
	SetHighColor(gold);
	FillPolygon(crown, 7);
}


void
ScoreView::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED)
		Invalidate();
	BView::MessageReceived(message);
}


BSize
ScoreView::MinSize()
{
	return PreferredSize();
}


BSize
ScoreView::MaxSize()
{
	BSize size = PreferredSize();
	size.width = B_SIZE_UNLIMITED;
	return size;
}


BSize
ScoreView::PreferredSize()
{
	BFont scoreFont;
	BFont bestFont;
	_Fonts(scoreFont, bestFont);
	font_height scoreHeight;
	font_height bestHeight;
	scoreFont.GetHeight(&scoreHeight);
	bestFont.GetHeight(&bestHeight);
	float width = std::max(
		scoreFont.StringWidth(fValue.String()),
		bestFont.StringWidth(fBestText.String()) + bestFont.Size()
			+ 4 + _ExtraWidth(bestFont));
	float height = ceilf(scoreHeight.ascent) + ceilf(scoreHeight.descent) + 3
		+ ceilf(bestHeight.ascent) + ceilf(bestHeight.descent);
	return BSize(ceilf(width), height);
}
