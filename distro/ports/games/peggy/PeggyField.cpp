/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Peggy.
 */


#include "PeggyField.h"

#include <math.h>
#include <string.h>

#include <algorithm>

#include <GameDrawing.h>


using namespace GameDrawing;
using namespace GlassTiles;


// The board, in units of its own that grow with the window
static const float kWidth = 262;
static const float kHeight = 340;
static const float kRowStep = 31;
static const float kPeg = 12;
static const float kColorPeg = 15;
static const bigtime_t kAnswerTime = 130000;
	// for every small peg of an answer


PeggyField::PeggyField()
	:
	GameField("Peggy", 290, 340),
	fCursor(0),
	fDragged(-1),
	fDragHole(-1),
	fDragMoved(false),
	fCheckedAt(0),
	fUnit(1)
{
}


PeggyField::~PeggyField()
{
	StopAndJoin();
}


void
PeggyField::Start(uint32 seed)
{
	Change change(this);
	fGame.Start(seed);
	fCursor = 0;
	fDragged = -1;
	fCheckedAt = 0;
}


bool
PeggyField::Restore(const int8_t* hidden, const int8_t* pegs, int turn)
{
	Change change(this);
	return fGame.Restore(hidden, pegs, turn);
}


bool
PeggyField::StepMoves(MoveStep step)
{
	if (fGame.IsOver() || step == kOneForward)
		return false;
	Change change(this);
	bool changed = false;
	for (int i = PeggyGame::kHoles - 1; i >= 0; i--) {
		if (fGame.SetPeg(i, PeggyGame::kEmpty)) {
			changed = true;
			if (step == kOneBack)
				break;
		}
	}
	return changed;
}


void
PeggyField::_Changed()
{
	WakeScene();
	Listener()->FieldChanged();
}


void
PeggyField::Check()
{
	{
		Change change(this);
		if (!fGame.Check())
			return;
		fCursor = 0;
		fDragged = -1;
		fCheckedAt = system_time();
	}
	_Changed();
}


// #pragma mark - drawing


void
PeggyField::LayoutField()
{
	fUnit = std::min(Room().Width() / kWidth, Room().Height() / kHeight);
	const float left = floorf((Room().Width() - kWidth * fUnit) / 2);
	const float top = floorf((Room().Height() - kHeight * fUnit) / 2);
	SetBoard(BRect(left, top, left + kWidth * fUnit, top + kHeight * fUnit));
}


BPoint
PeggyField::_At(float x, float y) const
{
	return BPoint(Board().left + x * fUnit, Board().top + y * fUnit);
}


BPoint
PeggyField::_Hole(int turn, int hole) const
{
	// The first turn is at the bottom, as in Peggy.
	return _At(30 + hole * 34, kHeight - 22 - turn * kRowStep);
}


BPoint
PeggyField::_Color(int color) const
{
	return _At(234, 85 + color * 42);
}


BRect
PeggyField::_AnswerFrame() const
{
	const BPoint middle = _Hole(fGame.Turn(), 0);
	const float x = _At(178, 0).x;
	return centered(x, middle.y, 34 * fUnit, 28 * fUnit);
}


bool
PeggyField::DrawField(bigtime_t now, float alpha, Atlas& atlas,
	std::vector<Quad>& quads, SceneState& state)
{
	add_field(quads, Board(), IsDark(), alpha, BoardCorner());

	// The hidden row
	const float hiddenY = _At(0, 25).y;
	BFont mark(be_bold_font);
	mark.SetSize(13 * fUnit);
	for (int i = 0; i < PeggyGame::kHoles; i++) {
		const BPoint center(_Hole(0, i).x, hiddenY);
		if (fGame.IsOver()) {
			add_ball(quads, center, kPeg * fUnit,
				kSixColors[fGame.HiddenAt(i)], alpha, 0.5f);
			continue;
		}
		quads.push_back(make_quad(kQuadFill, centered(center.x, center.y,
			24 * fUnit, 24 * fUnit), kWhite, 0.1f * alpha, 12 * fUnit));
		if (!add_text(atlas, quads, "?", mark, kWhite, center, 0.6f * alpha))
			return false;
	}
	quads.push_back(make_quad(kQuadFill, BRect(_At(14, 0).x,
		_At(0, 45).y, _At(200, 0).x, _At(0, 46).y), kWhite, 0.16f * alpha));

	if (!fGame.IsOver()) {
		const BPoint first = _Hole(fGame.Turn(), 0);
		quads.push_back(make_quad(kQuadFill, BRect(_At(8, 0).x,
			first.y - 15 * fUnit, _At(204, 0).x, first.y + 15 * fUnit),
			kWhite, 0.12f * alpha, TileCorner(32 * fUnit)));
	}
	for (int turn = 0; turn < PeggyGame::kTurns; turn++) {
		const bool current = turn == fGame.Turn() && !fGame.IsOver();
		for (int i = 0; i < PeggyGame::kHoles; i++) {
			const BPoint center = _Hole(turn, i);
			const int color = fGame.PegAt(turn, i);
			if (color != PeggyGame::kEmpty
				&& !(current && fDragMoved && fDragged >= 0
					&& fDragHole == i)) {
				add_ball(quads, center, kPeg * fUnit, kSixColors[color],
					alpha);
				continue;
			}
			const float size = (current ? 22 : 12) * fUnit;
			quads.push_back(make_quad(kQuadFill, centered(center.x,
				center.y, size, size), kWhite, (current ? 0.18f : 0.12f)
					* alpha, size / 2));
		}

		// The answer: gold is the right place, white another place.
		PeggyGame::Answer answer = { 0, 0 };
		if (turn < fGame.Turn())
			answer = fGame.AnswerFor(turn);
		for (int i = 0; i < PeggyGame::kHoles; i++) {
			const BPoint center(_At(170.5f + i % 2 * 15, 0).x,
				_Hole(turn, 0).y + (i / 2 * 14 - 7) * fUnit);
			const float size = 9 * fUnit;
			float shown = 0;
			if (i < answer.right + answer.elsewhere) {
				shown = turn < fGame.Turn() - 1 || fCheckedAt == 0 ? 1
					: progress(now, fCheckedAt + i * kAnswerTime,
						kAnswerTime);
				if (shown < 1)
					state = kSceneMoving;
			}
			if (shown < 1) {
				quads.push_back(make_quad(kQuadFill, centered(center.x,
					center.y, size, size), kWhite, 0.13f * alpha,
					size / 2));
			}
			if (shown > 0) {
				quads.push_back(make_quad(kQuadFill, centered(center.x,
					center.y, size, size), i < answer.right ? kGold : kWhite,
					shown * alpha, size / 2));
			}
		}
	}
	if (fGame.IsRowFull()) {
		// Click here, too, to check the row.
		quads.push_back(make_quad(kQuadRing, _AnswerFrame(), kTabYellow,
			0.9f * alpha, TileCorner(28 * fUnit), 2));
	}

	for (int i = 0; i < PeggyGame::kColors; i++) {
		add_ball(quads, _Color(i), kColorPeg * fUnit, kSixColors[i],
			fGame.IsOver() ? 0.4f * alpha : alpha);
	}
	if (IsCursorShown() && !fGame.IsOver()) {
		const BPoint center = _Hole(fGame.Turn(), fCursor);
		const float size = 28 * fUnit;
		add_ring(quads, centered(center.x, center.y, size, size), size / 2,
			alpha);
	}
	if (fDragged >= 0 && fDragMoved) {
		add_ball(quads, fPointer, (kPeg + 2) * fUnit, kSixColors[fDragged],
			alpha, 0.6f);
	}
	return true;
}


// #pragma mark - input


int
PeggyField::_HoleAt(BPoint where) const
{
	if (fGame.IsOver())
		return -1;
	for (int i = 0; i < PeggyGame::kHoles; i++) {
		const BPoint way = where - _Hole(fGame.Turn(), i);
		if (fabsf(way.x) <= 17 * fUnit && fabsf(way.y) <= 16 * fUnit)
			return i;
	}
	return -1;
}


void
PeggyField::FieldMouseDown(BPoint where, uint32 buttons)
{
	if (fGame.IsOver())
		return;
	const int hole = _HoleAt(where);
	if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
		if (hole >= 0) {
			LockScene();
			const bool removed = fGame.SetPeg(hole, PeggyGame::kEmpty);
			UnlockScene();
			if (removed)
				_Changed();
		}
		return;
	}
	if (fGame.IsRowFull() && _AnswerFrame().Contains(where)) {
		Check();
		return;
	}
	int color = -1;
	if (hole >= 0)
		color = fGame.PegAt(fGame.Turn(), hole);
	for (int i = 0; i < PeggyGame::kColors; i++) {
		const BPoint way = where - _Color(i);
		if (hypotf(way.x, way.y) <= 20 * fUnit)
			color = i;
	}
	if (color < 0)
		return;
	Change change(this);
	fDragged = color;
	fDragHole = hole;
	fDragMoved = false;
	fDragStart = where;
	fPointer = where;
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
}


void
PeggyField::MouseMoved(BPoint where, uint32 /*transit*/,
	const BMessage* /*dragMessage*/)
{
	if (fDragged < 0)
		return;
	Change change(this);
	fPointer = where;
	if (fabsf(where.x - fDragStart.x) > 4 || fabsf(where.y - fDragStart.y) > 4)
		fDragMoved = true;
}


void
PeggyField::MouseUp(BPoint where)
{
	if (fDragged < 0)
		return;
	bool changed = false;
	{
		Change change(this);
		const int color = fDragged;
		const int to = _HoleAt(where);
		fDragged = -1;
		if (!fDragMoved) {
			// A click on a color goes into the first empty hole.
			if (fDragHole < 0)
				changed = fGame.AddPeg(color) >= 0;
		} else if (fDragHole >= 0) {
			changed = to >= 0 ? fGame.SwapPegs(fDragHole, to)
				: fGame.SetPeg(fDragHole, PeggyGame::kEmpty);
		} else if (to >= 0)
			changed = fGame.SetPeg(to, color);
	}
	if (changed)
		_Changed();
}


bool
PeggyField::FieldKey(char key)
{
	if (key < '1' || key >= '1' + PeggyGame::kColors || fGame.IsOver())
		return false;
	bool changed;
	{
		Change change(this);
		if (IsCursorShown()) {
			changed = fGame.SetPeg(fCursor, key - '1');
			fCursor = std::min(fCursor + 1, PeggyGame::kHoles - 1);
		} else
			changed = fGame.AddPeg(key - '1') >= 0;
	}
	if (changed)
		_Changed();
	return true;
}


void
PeggyField::MoveCursor(int32 dx, int32 dy)
{
	bool changed = false;
	{
		Change change(this);
		if (dx != 0)
			fCursor = (fCursor + dx + PeggyGame::kHoles) % PeggyGame::kHoles;
		else {
			// Up and down go through the colors, and through "no peg".
			const int count = PeggyGame::kColors + 1;
			const int color = fGame.PegAt(fGame.Turn(), fCursor) + 1;
			changed = fGame.SetPeg(fCursor,
				(color + dy + count) % count - 1);
		}
	}
	if (changed)
		_Changed();
}


void
PeggyField::PressCursor()
{
	Check();
}
