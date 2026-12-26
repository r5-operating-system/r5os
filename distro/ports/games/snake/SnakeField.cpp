/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Snake.
 */


#include "SnakeField.h"

#include <InterfaceDefs.h>

#include <ctype.h>
#include <math.h>
#include <stdlib.h>

#include <algorithm>

#include <GameDrawing.h>


using namespace GameDrawing;
using namespace GlassTiles;


static const rgb_color kSeafoam = { 0x65, 0xB8, 0x91, 255 };
static const rgb_color kSky = { 0x38, 0x98, 0xFF, 255 };
static const bigtime_t kRingTime = 320000;
static const bigtime_t kDeathTime = 350000;


SnakeField::SnakeField()
	:
	ActionField("Snake", 480, 300),
	fStepTime(0.125f),
	fIntoStep(0),
	fAteAt(0),
	fDiedAt(0),
	fSquare(0)
{
}


SnakeField::~SnakeField()
{
	StopAndJoin();
}


void
SnakeField::Start(uint32 seed, bigtime_t step)
{
	Change change(this);
	fGame.Start(seed);
	fStepTime = step / 1000000.0f;
	fIntoStep = fStepTime;
		// the first step comes at once
	fAteAt = 0;
	fDiedAt = 0;
	SetReady();
}


int
SnakeField::Eggs()
{
	Change change(this);
	return fGame.Eggs();
}


void
SnakeField::Steer(SnakeGame::Direction direction)
{
	if (HasCard())
		return;
	{
		Change change(this);
		fGame.Turn(direction);
	}
	Run();
}


// #pragma mark - drawing


void
SnakeField::LayoutField()
{
	fSquare = std::max(1.0f, floorf(std::min(
		(Room().Width() + 1) / SnakeGame::kColumns,
		(Room().Height() + 1) / SnakeGame::kRows)));
	const float width = SnakeGame::kColumns * fSquare;
	const float height = SnakeGame::kRows * fSquare;
	const BPoint at(floorf((Room().Width() - width) / 2),
		floorf((Room().Height() - height) / 2));
	SetBoard(BRect(at.x, at.y, at.x + width, at.y + height));
}


BPoint
SnakeField::_Middle(SnakeGame::Cell cell) const
{
	return Board().LeftTop() + BPoint((cell.x + 0.5f) * fSquare,
		(cell.y + 0.5f) * fSquare);
}


// The color at `place` of the snake, from 0 at the tail to 1 at the head
static rgb_color
color_of(float place, float death)
{
	const rgb_color color = place < 0.5f
		? mix_color(kSeafoam, kSky, (uint8)(place * 510))
		: mix_color(kSky, kR5Blue, (uint8)((place - 0.5f) * 510));
	return mix_color(color, kWrongRed, (uint8)(death * 200));
}


void
SnakeField::_AddSnake(std::vector<Quad>& quads, bigtime_t now,
	float alpha) const
{
	// The way of the snake: from where the tail was, over the squares, to
	// the head. The first and the last piece grow with the step.
	const std::deque<SnakeGame::Cell>& cells = fGame.Cells();
	std::vector<SnakeGame::Cell> way(1, fGame.LastTail());
	way.insert(way.end(), cells.begin(), cells.end());
	const size_t pieces = way.size() - 1;
	const float t = fGame.IsOver() ? 1
		: std::max(0.0f, std::min(fIntoStep / fStepTime, 1.0f));
	const float width = fSquare * 0.72f;
	const float death = fDiedAt == 0 ? 0
		: progress(now, fDiedAt, kDeathTime);
	BRect room = Board();
	room.InsetBy(width / 2, width / 2);

	struct Piece {
		BPoint		from;
		BPoint		to;
		size_t		number;
	};
	std::vector<Piece> lines;
	for (size_t i = 0; i < pieces; i++) {
		int dx = way[i + 1].x - way[i].x;
		int dy = way[i + 1].y - way[i].y;
		if (dx == 0 && dy == 0)
			continue;
		const bool wraps = abs(dx) > 1 || abs(dy) > 1;
		if (wraps) {
			// Out at one side and in at the other
			dx = dx > 1 ? -1 : dx < -1 ? 1 : 0;
			dy = dy > 1 ? -1 : dy < -1 ? 1 : 0;
		}
		const BPoint step(dx * fSquare, dy * fSquare);
		const float from = i == 0 ? t : 0;
		const float to = i == pieces - 1 ? t : 1;
		const BPoint start = _Middle(way[i]);
		Piece piece = { start + BPoint(step.x * from, step.y * from),
			start + BPoint(step.x * to, step.y * to), i };
		if (!wraps) {
			lines.push_back(piece);
			continue;
		}
		const BPoint back = _Middle(way[i + 1]) - (start + step);
		Piece other = piece;
		other.from += back;
		other.to += back;
		if (clip_line(room, 0, piece.from, piece.to))
			lines.push_back(piece);
		if (clip_line(room, 0, other.from, other.to))
			lines.push_back(other);
	}
	for (size_t i = 0; i < lines.size(); i++) {
		add_line_glow(quads, lines[i].from, lines[i].to, width,
			fSquare * 0.3f, color_of((lines[i].number + 0.5f) / pieces,
				death), 0.3f * alpha);
	}
	// The body, and then the line of light on its back. A square is a few
	// short pieces, so that the color changes without a seam.
	const int parts = std::max(1, std::min(6, (int)(48 / pieces)));
	for (int pass = 0; pass < 2; pass++) {
		const BPoint up(0, pass == 0 ? 0 : -fSquare * 0.13f);
		for (size_t i = 0; i < lines.size(); i++) {
			const BPoint from = lines[i].from + up;
			const BPoint way = lines[i].to - lines[i].from;
			for (int j = 0; j < parts; j++) {
				const rgb_color color = color_of((lines[i].number
					+ (j + 0.5f) / parts) / pieces, death);
				add_line(quads, from + BPoint(way.x * j / parts,
						way.y * j / parts),
					from + BPoint(way.x * (j + 1) / parts,
						way.y * (j + 1) / parts),
					pass == 0 ? width : fSquare * 0.13f,
					pass == 0 ? color : mix_color(color, kWhite, 110),
					alpha);
			}
		}
	}
	if (lines.empty())
		return;

	const BPoint head = lines.back().to;
	const SnakeGame::Direction heading = fGame.Heading();
	const BPoint ahead(heading == SnakeGame::kLeft ? -1
			: heading == SnakeGame::kRight ? 1 : 0,
		heading == SnakeGame::kUp ? -1 : heading == SnakeGame::kDown ? 1 : 0);
	for (int side = -1; side <= 1; side += 2) {
		const BPoint eye = head + BPoint(
			(ahead.x * 0.12f - side * ahead.y * 0.17f) * fSquare,
			(ahead.y * 0.12f + side * ahead.x * 0.17f) * fSquare);
		const float size = fSquare * 0.25f;
		quads.push_back(make_quad(kQuadFill, centered(eye.x, eye.y, size,
			size), kWhite, alpha, size / 2));
		const BPoint pupil = eye + BPoint(ahead.x * fSquare * 0.04f,
			ahead.y * fSquare * 0.04f);
		quads.push_back(make_quad(kQuadFill, centered(pupil.x, pupil.y,
			size / 2, size / 2), make_color(15, 23, 42), alpha, size / 4));
	}
}


bool
SnakeField::DrawField(bigtime_t now, float alpha, Atlas& atlas,
	std::vector<Quad>& quads, SceneState& state)
{
	const float passed = Advance(now);
	if (IsRunningLocked()) {
		state = kSceneMoving;
		fIntoStep += passed;
		// After a long pause between two frames: at most one step.
		fIntoStep = std::min(fIntoStep, 2 * fStepTime);
		if (fIntoStep >= fStepTime) {
			fIntoStep -= fStepTime;
			const SnakeGame::Event event = fGame.Step();
			if (event != SnakeGame::kMoved)
				Report(1 << event);
			if (event == SnakeGame::kAte || event == SnakeGame::kFilled) {
				fAteAt = now;
				fAteWhere = _Middle(fGame.Cells().back());
			}
			if (event == SnakeGame::kDied)
				fDiedAt = now;
			if (fGame.IsOver())
				SetOver();
		}
	}
	if (fDiedAt != 0 && now < fDiedAt + kDeathTime)
		state = kSceneMoving;

	add_field(quads, Board(), IsDark(), alpha, BoardCorner());
	for (int y = 0; y < SnakeGame::kRows; y++) {
		for (int x = 0; x < SnakeGame::kColumns; x++) {
			if ((x + y) % 2 == 0)
				continue;
			const BPoint at = Board().LeftTop() + BPoint(x * fSquare,
				y * fSquare);
			// The squares in two corners follow the round corner.
			float top = 0;
			float bottom = 0;
			if (x == SnakeGame::kColumns - 1 && y == 0)
				top = std::min(BoardCorner(), fSquare);
			else if (x == 0 && y == SnakeGame::kRows - 1)
				bottom = std::min(BoardCorner(), fSquare);
			quads.push_back(make_quad(kQuadFill, BRect(at.x, at.y + top,
				at.x + fSquare, at.y + fSquare - bottom), kWhite,
				0.045f * alpha));
			const float corner = top + bottom;
			for (float line = 0; line < corner; line++) {
				const float high = std::min(1.0f, corner - line);
				const float up = line + high / 2;
				const float in = corner - sqrtf(2 * corner * up - up * up);
				quads.push_back(make_quad(kQuadFill, top > 0
					? BRect(at.x, at.y + line, at.x + fSquare - in,
						at.y + line + high)
					: BRect(at.x + in, at.y + fSquare - line - high,
						at.x + fSquare, at.y + fSquare - line), kWhite,
					0.045f * alpha));
			}
		}
	}
	if (fAteAt != 0 && now < fAteAt + kRingTime) {
		state = kSceneMoving;
		const float t = progress(now, fAteAt, kRingTime);
		const float size = fSquare * (0.8f + 1.4f * ease_out(t));
		BRect ring = centered(fAteWhere.x, fAteWhere.y, size, size);
		quads.push_back(make_quad(kQuadRing, ring & Board(), kGold,
			(1 - t) * alpha, size / 2, 2));
	}
	if (!fGame.IsOver() || fDiedAt != 0) {
		add_ball(quads, _Middle(fGame.Egg()), fSquare * 0.33f, kGold, alpha,
			0.7f);
	}
	_AddSnake(quads, now, alpha);
	return DrawSign(alpha, atlas, quads);
}


// #pragma mark - input


bool
SnakeField::FieldKey(char key)
{
	switch (tolower(key)) {
		case B_LEFT_ARROW:
		case 'a':
			Steer(SnakeGame::kLeft);
			return true;
		case B_RIGHT_ARROW:
		case 'd':
			Steer(SnakeGame::kRight);
			return true;
		case B_UP_ARROW:
		case 'w':
			Steer(SnakeGame::kUp);
			return true;
		case B_DOWN_ARROW:
		case 's':
			Steer(SnakeGame::kDown);
			return true;
		case B_SPACE:
		case 'p':
			if (!IsKeyRepeat())
				TogglePause();
			return true;
	}
	return false;
}
