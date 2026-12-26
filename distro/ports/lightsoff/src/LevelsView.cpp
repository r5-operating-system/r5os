/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The levels of a pack.
 */


#include "LevelsView.h"

#include <InterfaceDefs.h>
#include <Message.h>
#include <Window.h>

#include <math.h>
#include <stdio.h>

#include <algorithm>

#include <GlassTiles.h>
#include <Themes.h>


static float
font_unit()
{
	return be_plain_font->Size() / 12;
}


LevelsView::LevelsView()
	:
	BView("levels", B_WILL_DRAW | B_NAVIGABLE | B_FULL_UPDATE_ON_RESIZE),
	fCount(0),
	fOpen(0),
	fDone(0),
	fCurrent(-1),
	fCursor(0),
	fCursorShown(false),
	fHover(-1)
{
}


void
LevelsView::SetLevels(int32 count, int32 open, int32 done, int32 current)
{
	fCount = count;
	fOpen = open;
	fDone = done;
	fCurrent = current;
	fCursor = current >= 0 ? current : std::max((int32)0, open - 1);
	if (fCursor >= count)
		fCursor = 0;
	fHover = -1;
	Invalidate();
}


void
LevelsView::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
LevelsView::_Layout(int32& columns, float& side, float& gap) const
{
	// Five in a row, or ten, or fifteen: the one with the largest boxes.
	gap = roundf(5 * font_unit());
	columns = 5;
	side = 0;
	for (int32 tried = 5; tried <= 20; tried += 5) {
		const int32 rows = std::max((int32)1, (fCount + tried - 1) / tried);
		const float fits = floorf(std::min(
			(Bounds().Width() + 1 - gap * (tried - 1)) / tried,
			(Bounds().Height() + 1 - gap * (rows - 1)) / rows));
		if (fits > side) {
			side = fits;
			columns = tried;
		}
	}
	side = std::max(1.0f, std::min(side, roundf(48 * font_unit())));
}


BRect
LevelsView::_Frame(int32 level) const
{
	int32 columns;
	float side;
	float gap;
	_Layout(columns, side, gap);
	const float used = columns * side + (columns - 1) * gap;
	const float left = floorf((Bounds().Width() + 1 - used) / 2)
		+ (level % columns) * (side + gap);
	const float top = (level / columns) * (side + gap);
	return BRect(left, top, left + side - 1, top + side - 1);
}


int32
LevelsView::_LevelAt(BPoint where) const
{
	for (int32 i = 0; i < fCount; i++) {
		if (_Frame(i).Contains(where))
			return i;
	}
	return -1;
}


void
LevelsView::Draw(BRect updateRect)
{
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	if (fCount == 0)
		return;

	const float corner = std::min(BAppearanceKit::theme_corner_radius(
		BAppearanceKit::B_THEME_CORNER_CONTROL),
		_Frame(0).Width() / 4);
	const rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	const rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	const bool dark = ui_color(B_PANEL_BACKGROUND_COLOR).IsDark();
	BFont font = GlassTiles::number_font((_Frame(0).Width() + 1) * 0.38f);
	SetFont(&font);
	font_height height;
	font.GetHeight(&height);

	for (int32 i = 0; i < fCount; i++) {
		const BRect frame = _Frame(i);
		if (!frame.InsetByCopy(-3, -3).Intersects(updateRect))
			continue;
		const bool done = i < fDone;
		const bool open = i < fOpen;
		rgb_color fill = done ? accent : text;
		if (!done)
			fill.alpha = !open ? 10 : i == fHover ? 46 : dark ? 34 : 26;
		else if (i == fHover)
			fill = tint_color(accent, B_LIGHTEN_1_TINT);
		SetHighColor(fill);
		FillRoundRect(frame, corner, corner);
		if (i == fCurrent || (fCursorShown && IsFocus() && i == fCursor)) {
			// the level being played, or the ring of the keyboard
			SetHighColor(i == fCursor && fCursorShown && IsFocus()
				? GlassTiles::kTabYellow : accent);
			SetPenSize(2);
			StrokeRoundRect(frame.InsetByCopy(-2, -2), corner + 1,
				corner + 1);
			SetPenSize(1);
		}

		rgb_color ink = text;
		if (done)
			ink = accent.IsDark() ? GlassTiles::kWhite
				: GlassTiles::kDarkSlate;
		else if (!open)
			ink.alpha = 90;
		SetHighColor(ink);
		char number[12];
		snprintf(number, sizeof(number), "%d", (int)i + 1);
		DrawString(number, BPoint(
			roundf((frame.left + frame.right + 1 - StringWidth(number)) / 2),
			roundf((frame.top + frame.bottom + 1 + height.ascent
				- height.descent) / 2)));
	}
}


void
LevelsView::MakeFocus(bool focus)
{
	BView::MakeFocus(focus);
	Invalidate();
}


void
LevelsView::_Choose(int32 level)
{
	if (level < 0 || level >= fOpen)
		return;
	BMessage chosen(kMsgLevelChosen);
	chosen.AddInt32("level", level);
	Window()->PostMessage(&chosen);
}


void
LevelsView::MouseDown(BPoint where)
{
	MakeFocus(true);
	fCursorShown = false;
	_Choose(_LevelAt(where));
}


void
LevelsView::MouseMoved(BPoint where, uint32 transit, const BMessage*)
{
	int32 hover = transit == B_EXITED_VIEW || transit == B_OUTSIDE_VIEW
		? -1 : _LevelAt(where);
	if (hover >= fOpen)
		hover = -1;
	if (hover != fHover) {
		fHover = hover;
		Invalidate();
	}
}


void
LevelsView::MoveCursor(int32 dx, int32 dy)
{
	if (fCursorShown) {
		int32 columns;
		float side;
		float gap;
		_Layout(columns, side, gap);
		const int32 moved = fCursor + dx + dy * columns;
		if (moved >= 0 && moved < fCount)
			fCursor = moved;
	}
	fCursorShown = true;
	Invalidate();
}


void
LevelsView::ChooseCursor()
{
	if (fCursorShown)
		_Choose(fCursor);
	else
		MoveCursor(0, 0);
}


void
LevelsView::KeyDown(const char* bytes, int32 numBytes)
{
	switch (bytes[0]) {
		case B_UP_ARROW:
			MoveCursor(0, -1);
			break;
		case B_DOWN_ARROW:
			MoveCursor(0, 1);
			break;
		case B_LEFT_ARROW:
			MoveCursor(-1, 0);
			break;
		case B_RIGHT_ARROW:
			MoveCursor(1, 0);
			break;
		case B_SPACE:
		case B_ENTER:
			ChooseCursor();
			break;
		case B_ESCAPE:
			Window()->PostMessage(kMsgCloseLevels);
			break;
		default:
			BView::KeyDown(bytes, numBytes);
			break;
	}
}


void
LevelsView::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED
		|| message->what == B_FONTS_UPDATED)
		Invalidate();
	BView::MessageReceived(message);
}


BSize
LevelsView::MinSize()
{
	const float side = roundf(200 * font_unit());
	return BSize(side, side);
}


BSize
LevelsView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
}
