/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Nonogram.
 */


#include "NonogramField.h"

#include <InterfaceDefs.h>
#include <String.h>

#include <math.h>

#include <algorithm>

#include <GameDrawing.h>


using namespace GameDrawing;
using namespace GlassTiles;


// Of a square's side
static const float kNumberSize = 0.58f;
static const float kNumberStep = 0.78f;
	// from one number of a row to the next
static const float kNumberLine = 0.7f;
	// the same in a column


NonogramField::NonogramField()
	:
	GameField("Nonogram", 440, 440),
	fCursor(0),
	fDragging(false),
	fFrom(NonogramGame::kOpen),
	fTo(NonogramGame::kFull),
	fSquare(0),
	fGap(0)
{
}


NonogramField::~NonogramField()
{
	StopAndJoin();
}


bool
NonogramField::Start(int side, const char* puzzle, const uint8_t* squares,
	size_t count)
{
	Change change(this);
	if (!fGame.Start(side, puzzle)
		|| (squares != NULL && !fGame.SetSquares(squares, count)))
		return false;
	fCursor = 0;
	fDragging = false;
	LayoutField();
	return true;
}


bool
NonogramField::StepMoves(MoveStep step)
{
	_EndStroke();
	Change change(this);
	switch (step) {
		case kOneBack:
			return fGame.Undo();
		case kOneForward:
			return fGame.Redo();
		case kToStart:
			return fGame.Restart();
	}
	return false;
}


// #pragma mark - drawing


void
NonogramField::LayoutField()
{
	const int side = fGame.Side();
	if (side == 0 || Room().Width() < 1)
		return;
	SetBoard(Room());
	const float edge = roundf(8 * Unit());
	fGap = roundf(2 * Unit());
	const float gaps = (side - 1) / 5 * fGap;
	const float before = fGame.MostNumbers(true) * kNumberStep + 0.45f;
	const float above = fGame.MostNumbers(false) * kNumberLine + 0.45f;
	fSquare = std::max(1.0f, floorf(std::min(
		(Room().Width() - 2 * edge - gaps) / (side + before),
		(Room().Height() - 2 * edge - gaps) / (side + above))));
	// The numbers and the squares together in the middle
	fOrigin.x = roundf((Room().Width() - (side + before) * fSquare - gaps) / 2
		+ before * fSquare);
	fOrigin.y = roundf((Room().Height() - (side + above) * fSquare - gaps) / 2
		+ above * fSquare);
}


BRect
NonogramField::_Frame(int index) const
{
	const int column = index % fGame.Side();
	const int row = index / fGame.Side();
	const float x = fOrigin.x + column * fSquare + column / 5 * fGap;
	const float y = fOrigin.y + row * fSquare + row / 5 * fGap;
	return BRect(x, y, x + fSquare, y + fSquare);
}


bool
NonogramField::DrawField(bigtime_t /*now*/, float alpha, Atlas& atlas,
	std::vector<Quad>& quads, SceneState& /*state*/)
{
	add_field(quads, Board(), IsDark(), alpha, BoardCorner());
	const int side = fGame.Side();

	// The line of the ring stands out, so its numbers are quick to find.
	const BRect last = _Frame(side * side - 1);
	if (IsCursorShown()) {
		const BRect at = _Frame(fCursor);
		const float corner = TileCorner(fSquare);
		quads.push_back(make_quad(kQuadFill, BRect(roundf(4 * Unit()),
			at.top, last.right, at.bottom), kWhite, 0.1f * alpha, corner));
		quads.push_back(make_quad(kQuadFill, BRect(at.left,
			roundf(4 * Unit()), at.right, last.bottom), kWhite,
			0.1f * alpha, corner));
	}

	const float inset = std::max(0.5f, fSquare * 0.05f);
	for (int i = 0; i < side * side; i++) {
		BRect frame = _Frame(i);
		frame.InsetBy(inset, inset);
		const float corner = TileCorner(fSquare);
		if (fGame.At(i) == NonogramGame::kFull) {
			const TileLook look = { kR5Blue, 1, kWhite };
			add_tile_glass(quads, frame, look, alpha, corner);
			continue;
		}
		quads.push_back(make_quad(kQuadFill, frame, kWhite, 0.11f * alpha,
			corner));
		if (fGame.At(i) == NonogramGame::kCross) {
			const float arm = fSquare * 0.17f;
			const BPoint middle((frame.left + frame.right) / 2,
				(frame.top + frame.bottom) / 2);
			const float width = std::max(1.2f, fSquare * 0.075f);
			add_line(quads, middle + BPoint(-arm, -arm),
				middle + BPoint(arm, arm), width, kWhite, 0.5f * alpha);
			add_line(quads, middle + BPoint(-arm, arm),
				middle + BPoint(arm, -arm), width, kWhite, 0.5f * alpha);
		}
	}

	BFont font(be_bold_font);
	font.SetSize(std::max(6.0f, fSquare * kNumberSize));
	for (int line = 0; line < 2 * side; line++) {
		const std::vector<int>& numbers = fGame.Numbers(line);
		const bool column = line < side;
		const BRect frame = _Frame(column ? line : (line - side) * side);
		const float shown = fGame.IsLineDone(line) ? 0.42f : 1;
		const int count = std::max((int)numbers.size(), 1);
		for (int i = 0; i < count; i++) {
			// The last number is next to the field.
			const float back = count - 1 - i + 0.7f;
			BPoint center((frame.left + frame.right) / 2,
				(frame.top + frame.bottom) / 2);
			if (column)
				center.y = fOrigin.y - back * kNumberLine * fSquare;
			else
				center.x = fOrigin.x - back * kNumberStep * fSquare;
			// A line without a full square has the number 0.
			if (!add_text(atlas, quads,
					BString() << (numbers.empty() ? 0 : numbers[i]), font,
					kWhite, center, shown * alpha))
				return false;
		}
	}
	if (IsCursorShown())
		add_ring(quads, _Frame(fCursor), TileCorner(fSquare), alpha);
	return true;
}


// #pragma mark - input


int
NonogramField::_IndexAt(BPoint where) const
{
	const int side = fGame.Side();
	const float block = 5 * fSquare + fGap;
	const float x = where.x - fOrigin.x;
	const float y = where.y - fOrigin.y;
	if (x < 0 || y < 0 || fSquare <= 0)
		return -1;
	const int column = (int)(x / block) * 5
		+ std::min(4, (int)(fmodf(x, block) / fSquare));
	const int row = (int)(y / block) * 5
		+ std::min(4, (int)(fmodf(y, block) / fSquare));
	return column < side && row < side ? row * side + column : -1;
}


void
NonogramField::FieldMouseDown(BPoint where, uint32 buttons)
{
	_EndStroke();
	const int index = _IndexAt(where);
	if (index < 0)
		return;
	const NonogramGame::Square wanted
		= (buttons & B_SECONDARY_MOUSE_BUTTON) != 0
			|| (modifiers() & B_CONTROL_KEY) != 0
		? NonogramGame::kCross : NonogramGame::kFull;
	Change change(this);
	fCursor = index;
	fFrom = fGame.At(index);
	// Any mark goes away again with a click.
	fTo = fFrom == NonogramGame::kOpen ? wanted : NonogramGame::kOpen;
	fDragging = true;
	fLast = where;
	fGame.Begin();
	fGame.Set(index, fTo);
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
}


void
NonogramField::MouseMoved(BPoint where, uint32 /*transit*/,
	const BMessage* /*dragMessage*/)
{
	if (!fDragging)
		return;
	Change change(this);
	// All squares between this place and the last one
	const BPoint way = where - fLast;
	const int steps = 1 + (int)(hypotf(way.x, way.y) / (fSquare / 3));
	for (int i = 1; i <= steps; i++) {
		const int index = _IndexAt(fLast + BPoint(way.x * i / steps,
			way.y * i / steps));
		if (index >= 0 && fGame.At(index) == fFrom)
			fGame.Set(index, fTo);
	}
	fLast = where;
}


void
NonogramField::MouseUp(BPoint /*where*/)
{
	_EndStroke();
}


void
NonogramField::_EndStroke()
{
	if (!fDragging)
		return;
	fDragging = false;
	bool changed;
	{
		Change change(this);
		changed = fGame.End();
	}
	if (changed)
		Listener()->FieldChanged();
}


void
NonogramField::_Press(NonogramGame::Square square)
{
	_EndStroke();
	{
		Change change(this);
		fGame.Begin();
		fGame.Set(fCursor, fGame.At(fCursor) == square
			? NonogramGame::kOpen : square);
		fGame.End();
	}
	Listener()->FieldChanged();
}


bool
NonogramField::FieldKey(char key)
{
	if (!IsCursorShown() || (key != 'x' && key != 'X'))
		return false;
	_Press(NonogramGame::kCross);
	return true;
}


void
NonogramField::PushCross()
{
	if (IsCursorShown() && !HasCard())
		_Press(NonogramGame::kCross);
}


void
NonogramField::MoveCursor(int32 dx, int32 dy)
{
	Change change(this);
	const int side = fGame.Side();
	const int x = (fCursor % side + dx + side) % side;
	const int y = (fCursor / side + dy + side) % side;
	fCursor = y * side + x;
}


void
NonogramField::PressCursor()
{
	_Press(NonogramGame::kFull);
}
