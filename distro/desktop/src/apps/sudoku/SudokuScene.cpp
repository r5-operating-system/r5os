/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Sudoku for R5: the board and the number bar as glass quads. The look
 * is that of docs/design/SUDOKU.md and of the approved sketch
 * docs/design/sudoku-mockup/demo.html (owner, 15 Dec 2026); the pieces
 * are Doubles' own (GlassTiles).
 */


#include "SudokuScene.h"

#include <Font.h>

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "Atlas.h"


using namespace GlassTiles;
using SudokuPlay::Frame;


namespace {

// Timings, in microseconds, as Doubles' where Doubles has the same
// effect.
const bigtime_t kSwellTime = 200000;
	// a correct digit swells like a Doubles merge
const bigtime_t kShakeTime = 320000;
	// a wrong digit shakes (the sketch's .32 s)
const bigtime_t kStreakTime = 320000;
	// Doubles' streak of light
const bigtime_t kBoardFade = 180000;

// The given digits are Doubles' 2 tile, your own digits its 16 tile, the
// number bar its 4 tile (docs/design/SUDOKU.md, "Tiles" and choice 1).
const int32 kGivenTile = 2;
const int32 kOwnTile = 16;
const int32 kBarTile = 4;


BRect
to_rect(const Frame& frame)
{
	return BRect(frame.left, frame.top, frame.right, frame.bottom);
}


rgb_color
ink_color(bool dark)
{
	return dark ? make_color(0xe8, 0xed, 0xf5) : make_color(0x1c, 0x24, 0x30);
}


BFont
note_font(float size)
{
	// The notes are Manrope SemiBold (docs/design/SUDOKU.md, "Look").
	BFont font(be_plain_font);
	if (font.SetFamilyAndStyle("Manrope", "SemiBold") != B_OK)
		font = *be_plain_font;
	font.SetSize(std::max(6.0f, roundf(size)));
	return font;
}


}	// namespace


SudokuScene::SudokuScene()
	:
	fWidth(0),
	fHeight(0),
	fDark(false),
	fFadeOut(false),
	fFadeStart(0)
{
	memset(&fSnapshot, 0, sizeof(fSnapshot));
	fSnapshot.size = 9;
	fSnapshot.blockSize = 3;
	fSnapshot.selected = -1;
	fLayout.Set(0, 0, 3);
}


void
SudokuScene::SetSize(float width, float height)
{
	fWidth = width;
	fHeight = height;
	fLayout.Set(width, height, fSnapshot.blockSize);
}


void
SudokuScene::SetDark(bool dark)
{
	fDark = dark;
}


void
SudokuScene::SetSnapshot(const SudokuSnapshot& snapshot)
{
	bool resized = snapshot.blockSize != fSnapshot.blockSize;
	fSnapshot = snapshot;
	if (fSnapshot.size > SudokuPlay::kMaxSize)
		fSnapshot.size = SudokuPlay::kMaxSize;
	if (resized) {
		fLayout.Set(fWidth, fHeight, fSnapshot.blockSize);
		fSwells.clear();
		fShakes.clear();
		fStreaks.clear();
	}
}


void
SudokuScene::Swell(int32 cell, bigtime_t now)
{
	Effect effect = { cell, now };
	fSwells.push_back(effect);
}


void
SudokuScene::Shake(int32 cell, bigtime_t now)
{
	Effect effect = { cell, now };
	fShakes.push_back(effect);
}


void
SudokuScene::Streak(uint32 groups, uint32 x, uint32 y, bigtime_t now)
{
	uint32 size = fSnapshot.size;
	uint32 block = fSnapshot.blockSize;
	if (size == 0 || x >= size || y >= size)
		return;
	if ((groups & SudokuPlay::kGroupRow) != 0) {
		StreakEffect streak;
		streak.frame = fLayout.Cell(0, y);
		streak.frame.right = fLayout.Cell(size - 1, y).right;
		streak.horizontal = true;
		streak.start = now;
		fStreaks.push_back(streak);
	}
	if ((groups & SudokuPlay::kGroupColumn) != 0) {
		StreakEffect streak;
		streak.frame = fLayout.Cell(x, 0);
		streak.frame.bottom = fLayout.Cell(x, size - 1).bottom;
		streak.horizontal = false;
		streak.start = now;
		fStreaks.push_back(streak);
	}
	if ((groups & SudokuPlay::kGroupBox) != 0) {
		uint32 boxX = x / block * block;
		uint32 boxY = y / block * block;
		StreakEffect streak;
		streak.frame = fLayout.Cell(boxX, boxY);
		Frame last = fLayout.Cell(boxX + block - 1, boxY + block - 1);
		streak.frame.right = last.right;
		streak.frame.bottom = last.bottom;
		streak.horizontal = true;
		streak.start = now;
		fStreaks.push_back(streak);
	}
}


void
SudokuScene::FadeBoard(bool out, bigtime_t now)
{
	fFadeOut = out;
	fFadeStart = now;
}


SceneState
SudokuScene::Build(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads)
{
	SceneState state = kSceneStill;
	if (!_BuildAll(now, atlas, quads, state)) {
		// The atlas was full: start it again with what this frame needs.
		atlas.Reset();
		state = kSceneStill;
		_BuildAll(now, atlas, quads, state);
	}
	return state;
}


bool
SudokuScene::_InZone(uint32 x, uint32 y) const
{
	int32 selected = fSnapshot.selected;
	uint32 size = fSnapshot.size;
	if (selected < 0 || size == 0)
		return false;
	uint32 selectedX = selected % size;
	uint32 selectedY = selected / size;
	uint32 block = fSnapshot.blockSize;
	return x == selectedX || y == selectedY
		|| (x / block == selectedX / block && y / block == selectedY / block);
}


bool
SudokuScene::_BuildAll(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads,
	SceneState& state)
{
	quads.clear();
	if (fWidth < 1 || fHeight < 1)
		return true;

	uint32 size = fSnapshot.size;
	float radius = fLayout.CellRadius();

	// The fade for the best times: the board, the squares and the bar.
	float alpha = 1;
	if (fFadeStart != 0) {
		float t = progress(now, fFadeStart, kBoardFade);
		alpha = fFadeOut ? 1 - t : t;
		if (t < 1)
			state = kSceneMoving;
	}

	// The board and its empty squares; the row, column and box of the
	// picked square are a little lighter.
	add_board(quads, to_rect(fLayout.Board()), fDark, alpha,
		fLayout.BoardRadius());
	for (uint32 y = 0; y < size; y++) {
		for (uint32 x = 0; x < size; x++) {
			BRect cell = to_rect(fLayout.Cell(x, y));
			add_empty_cell(quads, cell, fDark, alpha, radius);
			if (_InZone(x, y) && fSnapshot.values[y * size + x] == 0) {
				// Over the empty square: white at .55 in the light theme
				// and .12 in the dark one, as the sketch.
				quads.push_back(make_quad(kQuadFill, cell, kWhite,
					(fDark ? 0.074f : 0.357f) * alpha, radius));
			}
		}
	}

	// A streak of light over a full and correct row, column or box.
	for (size_t i = 0; i < fStreaks.size(); i++) {
		const StreakEffect& streak = fStreaks[i];
		float t = progress(now, streak.start, kStreakTime);
		if (t >= 1)
			continue;
		state = kSceneMoving;
		add_streak(quads, to_rect(streak.frame), streak.horizontal,
			-0.6f + 2.2f * ease_out(t), alpha, radius);
	}

	// The tiles and the notes.
	for (uint32 y = 0; y < size; y++) {
		for (uint32 x = 0; x < size; x++) {
			if (!_AddCell(x, y, now, alpha, atlas, quads, state))
				return false;
		}
	}

	// The picked square has an R5 blue ring; every tile with its digit
	// gets Doubles' yellow merge ring with its soft glow.
	for (uint32 cell = 0; cell < size * size; cell++) {
		uint32 value = fSnapshot.values[cell];
		if (fSnapshot.sameDigit == 0 || value != fSnapshot.sameDigit)
			continue;
		BRect frame = to_rect(fLayout.Cell(cell % size, cell / size));
		frame.InsetBy(-1, -1);
		add_merge_ring(quads, frame, alpha, radius + 1);
	}
	if (fSnapshot.selected >= 0 && (uint32)fSnapshot.selected < size * size) {
		BRect frame = to_rect(fLayout.Cell(fSnapshot.selected % size,
			fSnapshot.selected / size));
		frame.InsetBy(-1, -1);
		quads.push_back(make_quad(kQuadRing, frame, kR5Blue, alpha,
			radius + 1, 2));
	}

	if (!_AddBar(alpha, atlas, quads))
		return false;

	// Drop what is over.
	std::vector<Effect> kept;
	for (size_t i = 0; i < fSwells.size(); i++) {
		if (now < fSwells[i].start + kSwellTime)
			kept.push_back(fSwells[i]);
	}
	fSwells.swap(kept);
	kept.clear();
	for (size_t i = 0; i < fShakes.size(); i++) {
		if (now < fShakes[i].start + kShakeTime)
			kept.push_back(fShakes[i]);
	}
	fShakes.swap(kept);
	std::vector<StreakEffect> streaks;
	for (size_t i = 0; i < fStreaks.size(); i++) {
		if (now < fStreaks[i].start + kStreakTime)
			streaks.push_back(fStreaks[i]);
	}
	fStreaks.swap(streaks);
	return true;
}


bool
SudokuScene::_AddCell(uint32 x, uint32 y, bigtime_t now, float alpha,
	Atlas& atlas, std::vector<Quad>& quads, SceneState& state)
{
	uint32 size = fSnapshot.size;
	uint32 cell = y * size + x;
	BRect frame = to_rect(fLayout.Cell(x, y));
	uint32 value = fSnapshot.values[cell];
	if (value == 0)
		return _AddNotes(cell, frame, alpha, atlas, quads);

	float radius = fLayout.CellRadius();
	float scale = 1;
	float dx = 0;
	for (size_t i = 0; i < fSwells.size(); i++) {
		if (fSwells[i].cell != (int32)cell)
			continue;
		float t = progress(now, fSwells[i].start, kSwellTime);
		if (t < 1) {
			scale = 1 + kStretch * sinf(M_PI * t);
			state = kSceneMoving;
		}
	}
	for (size_t i = 0; i < fShakes.size(); i++) {
		if (fShakes[i].cell != (int32)cell)
			continue;
		float t = progress(now, fShakes[i].start, kShakeTime);
		if (t < 1) {
			static const float kShake[] = { 0, 0, 0.2f, -4, 0.4f, 4,
				0.6f, -3, 0.8f, 2, 1, 0 };
			dx = keyframes(kShake, 6, t);
			state = kSceneMoving;
		}
	}

	TileLook look;
	if ((fSnapshot.flags[cell] & kSquareGiven) != 0)
		look = tile_look(kGivenTile, fDark);
	else if ((fSnapshot.flags[cell] & kSquareWrong) != 0)
		look = wrong_tile_look();
	else
		look = tile_look(kOwnTile, fDark);

	float side = fLayout.CellSide();
	float cx = (frame.left + frame.right) / 2 + dx;
	float cy = (frame.top + frame.bottom) / 2;
	BRect tile = centered(cx, cy, side * scale, side * scale);
	add_tile(quads, tile, look, alpha, radius);

	char text[8];
	snprintf(text, sizeof(text), "%u", (unsigned)value);
	BFont font = number_font(side * 0.55f);
	BRect source = atlas.Text(text, font, look.text);
	if (!source.IsValid())
		return false;
	quads.push_back(image_quad(atlas, source, cx, cy, scale, alpha));
	return true;
}


bool
SudokuScene::_AddNotes(uint32 cell, BRect frame, float alpha, Atlas& atlas,
	std::vector<Quad>& quads)
{
	uint32 notes = fSnapshot.notes[cell];
	if (notes == 0)
		return true;
	// The small pencil digits in a grid of the block size inside the
	// square (3 x 3 for the usual board).
	uint32 block = fSnapshot.blockSize;
	float step = (frame.Width() - 4) / block;
	BFont font = note_font(step * 0.85f);
	rgb_color ink = ink_color(fDark);
	for (uint32 digit = 1; digit <= fSnapshot.size; digit++) {
		if ((notes & (1u << (digit - 1))) == 0)
			continue;
		float noteAlpha = 0.7f;
		if (fSnapshot.markValidNotes
			&& (fSnapshot.validMasks[cell] & (1u << (digit - 1))) == 0)
			noteAlpha = 0.3f;
		char text[8];
		snprintf(text, sizeof(text), "%u", (unsigned)digit);
		BRect source = atlas.Text(text, font, ink);
		if (!source.IsValid())
			return false;
		uint32 index = digit - 1;
		float cx = frame.left + 2 + (index % block + 0.5f) * step;
		float cy = frame.top + 2 + (index / block + 0.5f) * step;
		quads.push_back(image_quad(atlas, source, roundf(cx), roundf(cy),
			1, noteAlpha * alpha));
	}
	return true;
}


bool
SudokuScene::_AddBar(float alpha, Atlas& atlas, std::vector<Quad>& quads)
{
	// The number bar: Doubles' light tile per digit, with how many are
	// still missing in its corner; grey when none are left.
	uint32 size = fSnapshot.size;
	float radius = fLayout.CellRadius() + 1;
	TileLook look = tile_look(kBarTile, fDark);
	Frame bar = fLayout.Bar();
	BFont digitFont = number_font(bar.Height() * 0.45f);
	BFont countFont(be_bold_font);
	countFont.SetSize(std::max(7.0f, roundf(bar.Height() * 0.21f)));
	for (uint32 digit = 1; digit <= size; digit++) {
		BRect tile = to_rect(fLayout.DigitTile(digit));
		uint32 left = SudokuPlay::digits_left(fSnapshot.values, size, digit);
		float tileAlpha = (left == 0 ? 0.3f : 1) * alpha;
		add_tile(quads, tile, look, tileAlpha, radius);

		char text[8];
		snprintf(text, sizeof(text), "%u", (unsigned)digit);
		BRect source = atlas.Text(text, digitFont, look.text);
		if (!source.IsValid())
			return false;
		quads.push_back(image_quad(atlas, source,
			(tile.left + tile.right) / 2, (tile.top + tile.bottom) / 2, 1, tileAlpha));

		if (left > 0) {
			snprintf(text, sizeof(text), "%u", (unsigned)left);
			BRect count = atlas.Text(text, countFont, look.text);
			if (!count.IsValid())
				return false;
			BSize shown = atlas.SizeOf(count);
			quads.push_back(image_quad(atlas, count,
				tile.right - 3 - shown.width / 2,
				tile.bottom - 1 - shown.height / 2, 1, 0.5f * tileAlpha));
		}

		if (digit == fSnapshot.pickedDigit) {
			BRect ring = tile;
			ring.InsetBy(-1, -1);
			quads.push_back(make_quad(kQuadRing, ring, kR5Blue, alpha,
				radius + 1, 2));
		}
	}
	return true;
}
