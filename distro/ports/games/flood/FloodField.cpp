/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Flood.
 */


#include "FloodField.h"

#include <math.h>

#include <algorithm>

#include <GameDrawing.h>


using namespace GameDrawing;
using namespace GlassTiles;


static const bigtime_t kWaveStep = 14000;
	// later for every square further from the corner
static const bigtime_t kColorTime = 140000;


FloodField::FloodField()
	:
	GameField("Flood", 320, 320),
	fChangedAt(0),
	fCursor(0),
	fSquare(0)
{
}


FloodField::~FloodField()
{
	StopAndJoin();
}


bool
FloodField::Start(int side, const char* puzzle, const char* fills)
{
	Change change(this);
	if (!fGame.Start(side, puzzle))
		return false;
	for (; *fills != '\0'; fills++)
		fGame.Fill(*fills - '0');
	fCursor = 0;
	fChangedAt = 0;
	LayoutField();
	return true;
}


void
FloodField::_Remember()
{
	fBefore.resize(fGame.Side() * fGame.Side());
	for (size_t i = 0; i < fBefore.size(); i++) {
		fBefore[i].color = fGame.ColorAt(i);
		fBefore[i].flooded = fGame.IsFlooded(i);
	}
	fChangedAt = system_time();
}


bool
FloodField::StepMoves(MoveStep step)
{
	Change change(this);
	_Remember();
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


void
FloodField::_Fill(int color)
{
	{
		Change change(this);
		_Remember();
		if (!fGame.Fill(color))
			return;
	}
	Listener()->FieldChanged();
}


// #pragma mark - drawing


void
FloodField::LayoutField()
{
	const int side = fGame.Side();
	if (side == 0 || Room().Width() < 1)
		return;
	const float edge = roundf(5 * Unit());
	const float room = std::min(Room().Width(), Room().Height()) - 2 * edge;
	fSquare = std::max(1.0f, floorf(room / side));
	const float size = side * fSquare + 2 * edge;
	const BPoint at(floorf((Room().Width() - size) / 2),
		floorf((Room().Height() - size) / 2));
	SetBoard(BRect(at.x, at.y, at.x + size, at.y + size));
	fOrigin = at + BPoint(edge, edge);
}


BRect
FloodField::_Frame(int index) const
{
	const float x = fOrigin.x + index % fGame.Side() * fSquare;
	const float y = fOrigin.y + index / fGame.Side() * fSquare;
	return BRect(x, y, x + fSquare, y + fSquare);
}


void
FloodField::_AddSquare(std::vector<Quad>& quads, int index, const Look& look,
	float alpha) const
{
	BRect frame = _Frame(index);
	if (look.flooded) {
		// One area: a little larger, so that no line stays between two.
		frame.InsetBy(-0.25f, -0.25f);
		quads.push_back(make_quad(kQuadFill, frame, kSixColors[look.color],
			alpha));
		return;
	}
	frame.InsetBy(std::max(0.5f, fSquare * 0.04f),
		std::max(0.5f, fSquare * 0.04f));
	const TileLook glass = { kSixColors[look.color], 1, kWhite };
	add_tile_glass(quads, frame, glass, alpha, TileCorner(fSquare));
}


bool
FloodField::DrawField(bigtime_t now, float alpha, Atlas& /*atlas*/,
	std::vector<Quad>& quads, SceneState& state)
{
	add_field(quads, Board(), IsDark(), alpha, BoardCorner());
	const int side = fGame.Side();
	const int count = side * side;
	const bigtime_t last = fChangedAt + 2 * side * kWaveStep + kColorTime;
	const bool changing = fChangedAt != 0 && now < last
		&& fBefore.size() == (size_t)count;
	if (changing)
		state = kSceneMoving;
	for (int i = 0; i < count; i++) {
		const Look look = { fGame.ColorAt(i), fGame.IsFlooded(i) };
		float shown = 1;
		if (changing && (look.color != fBefore[i].color
				|| look.flooded != fBefore[i].flooded)) {
			shown = ease_out(progress(now, fChangedAt
				+ (i % side + i / side) * kWaveStep, kColorTime));
			if (shown < 1)
				_AddSquare(quads, i, fBefore[i], alpha);
		}
		if (shown > 0)
			_AddSquare(quads, i, look, shown * alpha);
	}
	if (IsCursorShown())
		add_ring(quads, _Frame(fCursor), TileCorner(fSquare), alpha);
	return true;
}


// #pragma mark - input


void
FloodField::FieldMouseDown(BPoint where, uint32 /*buttons*/)
{
	const int side = fGame.Side();
	const int x = (int)floorf((where.x - fOrigin.x) / fSquare);
	const int y = (int)floorf((where.y - fOrigin.y) / fSquare);
	if (x >= 0 && x < side && y >= 0 && y < side) {
		fCursor = y * side + x;
		_Fill(fGame.ColorAt(fCursor));
	}
}


bool
FloodField::FieldKey(char key)
{
	if (key < '1' || key >= '1' + FloodGame::kColors)
		return false;
	_Fill(key - '1');
	return true;
}


void
FloodField::MoveCursor(int32 dx, int32 dy)
{
	Change change(this);
	const int side = fGame.Side();
	const int x = (fCursor % side + dx + side) % side;
	const int y = (fCursor / side + dy + side) % side;
	fCursor = y * side + x;
}


void
FloodField::PressCursor()
{
	_Fill(fGame.ColorAt(fCursor));
}
