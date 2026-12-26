/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The buttons for fingers over the picture: how they are drawn.
 */


#include "PictureView.h"

#include <Bitmap.h>
#include <InterfaceDefs.h>

#include <R5Icons.h>


// The alpha of the fill of a button, and of it while a finger is on it.
const uint8 kPadAlpha = 110;
const uint8 kPadPressedAlpha = 190;

const float kGlyphGrid = 24;
	// R5's glyphs are drawn on this grid, with lines of 2 (docs/ICONS.md)


void
PictureView::_DrawArrow(Arrow which, BPoint center, float side)
{
	// R5's arrow, turned a quarter as often as is needed. All arrows of the
	// pad have the same size.
	std::unique_ptr<BBitmap>& arrow = fArrows[which];
	if (!arrow) {
		arrow.reset(r5_glyph_bitmap(R5_GLYPH_FORWARD, side,
			ui_color(B_PANEL_TEXT_COLOR)));
		if (!arrow)
			return;
		const int32 last = arrow->Bounds().IntegerWidth();
		const int32 row = arrow->BytesPerRow() / sizeof(uint32);
		uint32* const bits = (uint32*)arrow->Bits();
		const std::vector<uint32> from(bits, bits + row * (last + 1));
		for (int32 y = 0; y <= last; y++) {
			for (int32 x = 0; x <= last; x++) {
				int32 fromX = x;
				int32 fromY = y;
				for (int32 i = 0; i < which; i++) {
					const int32 before = fromX;
					fromX = fromY;
					fromY = last - before;
				}
				bits[y * row + x] = from[fromY * row + fromX];
			}
		}
	}
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	DrawBitmap(arrow.get(), arrow->Bounds(), BRect(center.x - side / 2,
		center.y - side / 2, center.x + side / 2 - 1,
		center.y + side / 2 - 1), B_FILTER_BITMAP_BILINEAR);
}


void
PictureView::_DrawTouchPad()
{
	PushState();
	SetDrawingMode(B_OP_ALPHA);
	const rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	const float side = fTouchPad.PartAt(kTouchJump).radius;
	const float unit = side / kGlyphGrid;
	for (int32 i = 0; i < kTouchPartCount; i++) {
		const TouchPad::Circle& part = fTouchPad.PartAt(i);
		const BPoint center(part.x, part.y);
		const float r = part.radius;
		const bool pressed = fTouchPad.IsPressed(i);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		rgb_color fill = ui_color(pressed ? B_CONTROL_HIGHLIGHT_COLOR
			: B_PANEL_BACKGROUND_COLOR);
		fill.alpha = pressed ? kPadPressedAlpha : kPadAlpha;
		SetHighColor(fill);
		FillEllipse(center, r, r);
		rgb_color line = ink;
		line.alpha = kPadPressedAlpha;
		SetHighColor(line);
		SetPenSize(1);
		StrokeEllipse(center, r - 0.5f, r - 0.5f);

		// R5 has no glyphs for a pogo stick and a shot; these two are lines
		// on the same grid.
		SetHighColor(ink);
		SetPenSize(2 * unit);
		SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
		const auto stroke = [&](float x1, float y1, float x2, float y2) {
			const BPoint middle(kGlyphGrid / 2, kGlyphGrid / 2);
			const BPoint from = BPoint(x1, y1) - middle;
			const BPoint to = BPoint(x2, y2) - middle;
			StrokeLine(center + BPoint(from.x * unit, from.y * unit),
				center + BPoint(to.x * unit, to.y * unit));
		};
		switch (i) {
			case kTouchDirections:
			{
				const float away = r * 0.62f;
				_DrawArrow(kArrowRight, center + BPoint(away, 0), side);
				_DrawArrow(kArrowDown, center + BPoint(0, away), side);
				_DrawArrow(kArrowLeft, center - BPoint(away, 0), side);
				_DrawArrow(kArrowUp, center - BPoint(0, away), side);
				break;
			}
			case kTouchJump:
				_DrawArrow(kArrowUp, center, side);
				break;
			case kTouchPogo:
				stroke(6, 5, 18, 5);
				stroke(12, 5, 12, 21);
				stroke(8, 16, 16, 16);
				break;
			case kTouchShoot:
				stroke(3, 12, 9, 12);
				FillEllipse(center + BPoint(5 * unit, 0), 4 * unit, 4 * unit);
				break;
		}
	}
	PopState();
}
