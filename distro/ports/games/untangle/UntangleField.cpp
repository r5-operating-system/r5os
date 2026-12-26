/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Untangle.
 */


#include "UntangleField.h"

#include <math.h>

#include <algorithm>

#include <GameDrawing.h>


using namespace GameDrawing;
using namespace GlassTiles;


static const bigtime_t kGlideTime = 200000;
static const rgb_color kFreeLine = { 125, 211, 168, 255 };
static const rgb_color kCrossedLine = { 255, 138, 61, 255 };
static const rgb_color kPointColor = { 56, 152, 255, 255 };


UntangleField::UntangleField()
	:
	GameField("Untangle", 440, 320),
	fChangedAt(0),
	fHeld(-1),
	fDragging(false),
	fCursor(0),
	fRadius(1)
{
}


UntangleField::~UntangleField()
{
	StopAndJoin();
}


bool
UntangleField::Start(int points, const char* puzzle, const PlaceList* places)
{
	Change change(this);
	if (!fGame.Start(points, puzzle))
		return false;
	if (places != NULL && !fGame.SetPlaces(*places))
		return false;
	fPlaces = fGame.Places();
	fChangedAt = 0;
	fHeld = -1;
	fCursor = 0;
	_FindCrossings();
	return true;
}


bool
UntangleField::StepMoves(MoveStep step)
{
	Change change(this);
	const PlaceList before = fPlaces;
	const bool held = fHeld >= 0;
	fHeld = -1;
	const bool moved = step == kOneBack ? fGame.Undo()
		: step == kOneForward ? fGame.Redo() : fGame.Restart();
	if (!moved && !held)
		return false;
	fBefore = before;
	fChangedAt = system_time();
	fPlaces = fGame.Places();
	_FindCrossings();
	return moved;
}


void
UntangleField::_FindCrossings()
{
	fGame.FindCrossings(fPlaces, fCrossed);
}


void
UntangleField::_Drop()
{
	if (fHeld < 0)
		return;
	bool moved;
	{
		Change change(this);
		moved = fGame.Move(fHeld, fPlaces[fHeld]);
		fPlaces = fGame.Places();
		fHeld = -1;
		_FindCrossings();
	}
	if (moved)
		Listener()->FieldChanged();
}


// #pragma mark - drawing


void
UntangleField::LayoutField()
{
	SetBoard(Room());
	fRadius = std::max(5.0f, std::min(Room().Width() / 440,
		Room().Height() / 320) * 9);
	fArea = Room();
	fArea.InsetBy(2 * fRadius, 2 * fRadius);
}


BPoint
UntangleField::_PointOf(UntangleGame::Place place) const
{
	return BPoint(fArea.left + place.x * fArea.Width() / UntangleGame::kField,
		fArea.top + place.y * fArea.Height() / UntangleGame::kField);
}


UntangleGame::Place
UntangleField::_PlaceOf(BPoint point) const
{
	point.ConstrainTo(fArea);
	const UntangleGame::Place place = {
		(int32_t)roundf((point.x - fArea.left) / fArea.Width()
			* UntangleGame::kField),
		(int32_t)roundf((point.y - fArea.top) / fArea.Height()
			* UntangleGame::kField) };
	return place;
}


bool
UntangleField::DrawField(bigtime_t now, float alpha, Atlas& /*atlas*/,
	std::vector<Quad>& quads, SceneState& state)
{
	add_field(quads, Board(), IsDark(), alpha, BoardCorner());
	std::vector<BPoint> points(fPlaces.size());
	float t = 1;
	if (fChangedAt != 0 && fBefore.size() == fPlaces.size())
		t = ease_out(progress(now, fChangedAt, kGlideTime));
	for (size_t i = 0; i < points.size(); i++) {
		points[i] = _PointOf(fPlaces[i]);
		if (t < 1) {
			const BPoint from = _PointOf(fBefore[i]);
			points[i].x = from.x + (points[i].x - from.x) * t;
			points[i].y = from.y + (points[i].y - from.y) * t;
		}
	}
	if (t < 1)
		state = kSceneMoving;

	const std::vector<UntangleGame::Line>& lines = fGame.Lines();
	const float width = fRadius * 0.28f;
	for (int pass = 0; pass < 2; pass++) {
		// The lines that still cross are on top.
		for (size_t i = 0; i < lines.size(); i++) {
			if (fCrossed[i] != (pass == 1))
				continue;
			const rgb_color color = fCrossed[i] ? kCrossedLine : kFreeLine;
			const BPoint from = points[lines[i].from];
			const BPoint to = points[lines[i].to];
			add_line_glow(quads, from, to, width, fRadius * 0.7f, color,
				0.45f * alpha);
			add_line(quads, from, to, width, color, alpha);
		}
	}
	for (size_t i = 0; i < points.size(); i++) {
		const bool held = (int)i == fHeld;
		add_ball(quads, points[i], held ? fRadius * 1.3f : fRadius,
			held ? kGold : kPointColor, alpha, 0.6f);
	}
	if (IsCursorShown() && fCursor < (int)points.size()) {
		const float size = fRadius * (fHeld == fCursor ? 3.4f : 2.8f);
		add_ring(quads, centered(points[fCursor].x, points[fCursor].y, size,
			size), size / 2, alpha);
	}
	return true;
}


// #pragma mark - input


void
UntangleField::FieldMouseDown(BPoint where, uint32 /*buttons*/)
{
	_Drop();
	int nearest = -1;
	float distance = fRadius * 2;
	for (size_t i = 0; i < fPlaces.size(); i++) {
		const BPoint way = where - _PointOf(fPlaces[i]);
		const float far = hypotf(way.x, way.y);
		if (far <= distance) {
			distance = far;
			nearest = i;
		}
	}
	if (nearest < 0)
		return;
	Change change(this);
	fHeld = nearest;
	fCursor = nearest;
	fDragging = true;
	fChangedAt = 0;
	fGrip = _PointOf(fPlaces[nearest]) - where;
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
}


void
UntangleField::MouseMoved(BPoint where, uint32 /*transit*/,
	const BMessage* /*dragMessage*/)
{
	if (!fDragging || fHeld < 0)
		return;
	Change change(this);
	fPlaces[fHeld] = _PlaceOf(where + fGrip);
	_FindCrossings();
}


void
UntangleField::MouseUp(BPoint /*where*/)
{
	if (fDragging) {
		fDragging = false;
		_Drop();
	}
}


void
UntangleField::MoveCursor(int32 dx, int32 dy)
{
	Change change(this);
	if (fHeld >= 0) {
		BPoint point = _PointOf(fPlaces[fHeld]);
		point += BPoint(dx * fArea.Width() / 24, dy * fArea.Height() / 18);
		fPlaces[fHeld] = _PlaceOf(point);
		_FindCrossings();
		return;
	}
	// The nearest point on that side; what lies aside counts double.
	const BPoint from = _PointOf(fPlaces[fCursor]);
	int best = -1;
	float least = 0;
	for (size_t i = 0; i < fPlaces.size(); i++) {
		const BPoint way = _PointOf(fPlaces[i]) - from;
		const float ahead = way.x * dx + way.y * dy;
		const float aside = fabsf(way.x * dy) + fabsf(way.y * dx);
		if ((int)i == fCursor || ahead <= 0.5f || aside > 2.5f * ahead)
			continue;
		const float far = ahead + 2 * aside;
		if (best < 0 || far < least) {
			best = i;
			least = far;
		}
	}
	if (best >= 0)
		fCursor = best;
}


void
UntangleField::PressCursor()
{
	if (fHeld >= 0) {
		_Drop();
		return;
	}
	Change change(this);
	fHeld = fCursor;
	fDragging = false;
	fChangedAt = 0;
}
