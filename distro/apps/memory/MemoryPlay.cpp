/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory: the rules and the board layout (docs/design/PAIRS.md).
 */


#include "MemoryPlay.h"

#include <algorithm>
#include <math.h>
#include <string.h>

#include <vector>


namespace MemoryPlay {


namespace {

// docs/design/PAIRS.md, "Look", and the sketch: the board's edge and the
// space between the cards.
const float kEdge = 8;
const float kGap = 4;
const float kIconShare = 0.72f;
	// the icon fills 72 % of the card, as in the sketch

}	// namespace


// #pragma mark - Random


Random::Random(uint32_t seed)
	:
	fState(seed != 0 ? seed : 0x9e3779b9u)
{
}


uint32_t
Random::Next()
{
	// xorshift32
	uint32_t x = fState;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	fState = x;
	return x;
}


uint32_t
Random::Below(uint32_t limit)
{
	if (limit == 0)
		return 0;
	return Next() % limit;
}


bool
pick_faces(uint32_t available, uint32_t count, uint32_t seed,
	uint32_t* faces)
{
	if (faces == NULL || count > available)
		return false;
	// The first `count` places of a Fisher-Yates shuffle of every number
	// below `available` (at most a few hundred icons).
	std::vector<uint32_t> all(available);
	for (uint32_t i = 0; i < available; i++)
		all[i] = i;
	Random random(seed);
	for (uint32_t i = 0; i < count; i++) {
		std::swap(all[i], all[i + random.Below(available - i)]);
		faces[i] = all[i];
	}
	return true;
}


// #pragma mark - Game


Game::Game()
	:
	fSide(0),
	fOpenCount(0),
	fMoves(0),
	fFoundPairs(0)
{
	memset(fFaces, 0, sizeof(fFaces));
	memset(fFound, 0, sizeof(fFound));
	fOpen[0] = -1;
	fOpen[1] = -1;
}


bool
Game::Deal(uint32_t side, const uint32_t* faces, uint32_t seed)
{
	if (faces == NULL || side < kMinSide || side > kMaxSide
		|| (side * side) % 2 != 0)
		return false;

	fSide = side;
	uint32_t count = side * side;
	for (uint32_t i = 0; i < count; i++)
		fFaces[i] = faces[i / 2];
	Random random(seed);
	for (uint32_t i = count - 1; i > 0; i--)
		std::swap(fFaces[i], fFaces[random.Below(i + 1)]);

	memset(fFound, 0, sizeof(fFound));
	fOpen[0] = -1;
	fOpen[1] = -1;
	fOpenCount = 0;
	fMoves = 0;
	fFoundPairs = 0;
	return true;
}


uint32_t
Game::Face(uint32_t card) const
{
	return card < CardCount() ? fFaces[card] : 0;
}


bool
Game::IsOpen(uint32_t card) const
{
	if (card >= CardCount())
		return false;
	if (fFound[card])
		return true;
	for (uint32_t i = 0; i < fOpenCount; i++) {
		if (fOpen[i] == (int32_t)card)
			return true;
	}
	return false;
}


bool
Game::IsFound(uint32_t card) const
{
	return card < CardCount() && fFound[card];
}


bool
Game::IsWon() const
{
	return fSide != 0 && fFoundPairs == PairCount();
}


int32_t
Game::OpenCard(uint32_t index) const
{
	return index < fOpenCount ? fOpen[index] : -1;
}


TurnResult
Game::Turn(uint32_t card)
{
	TurnResult result;
	result.result = kTurnIgnored;
	result.other = -1;
	result.closed[0] = -1;
	result.closed[1] = -1;
	if (card >= CardCount() || IsWon() || fFound[card])
		return result;

	// A third card while a miss is still open turns the miss back first
	// (docs/design/PAIRS.md, "Controls"). A tap on one of the miss's own
	// cards only turns it back.
	if (fOpenCount == 2) {
		bool own = fOpen[0] == (int32_t)card || fOpen[1] == (int32_t)card;
		result.closed[0] = fOpen[0];
		result.closed[1] = fOpen[1];
		CloseMiss();
		if (own)
			return result;
	} else if (IsOpen(card))
		return result;

	if (fOpenCount == 0) {
		fOpen[0] = (int32_t)card;
		fOpenCount = 1;
		result.result = kTurnFirst;
		return result;
	}

	int32_t first = fOpen[0];
	fMoves++;
	result.other = first;
	if (fFaces[first] == fFaces[card]) {
		fFound[first] = true;
		fFound[card] = true;
		fFoundPairs++;
		fOpen[0] = -1;
		fOpenCount = 0;
		result.result = kTurnMatch;
	} else {
		fOpen[1] = (int32_t)card;
		fOpenCount = 2;
		result.result = kTurnMiss;
	}
	return result;
}


bool
Game::CloseMiss()
{
	if (fOpenCount != 2)
		return false;
	fOpen[0] = -1;
	fOpen[1] = -1;
	fOpenCount = 0;
	return true;
}


// #pragma mark - Layout


Layout::Layout()
	:
	fSide(kBeginnerSide),
	fLeft(0),
	fTop(0),
	fBoardSide(0),
	fEdge(kEdge),
	fGap(kGap),
	fCard(0),
	fAtlasSize(0),
	fAtlasPadding(0),
	fAtlasScale(1)
{
}


void
Layout::Set(float width, float height, uint32_t side)
{
	if (side < kMinSide)
		side = kMinSide;
	if (side > kMaxSide)
		side = kMaxSide;
	fSide = side;

	float board = floorf(std::min(width, height));
	if (board < 1)
		board = 1;
	fBoardSide = board;
	fEdge = kEdge;
	fGap = kGap;
	fCard = (board - 2 * fEdge - (side - 1) * fGap) / side;
	if (fCard < 1)
		fCard = 1;
	fLeft = roundf((width - board) / 2);
	fTop = std::max(0.0f, roundf((height - board) / 2));
}


Frame
Layout::Board() const
{
	Frame frame = { fLeft, fTop, fLeft + fBoardSide, fTop + fBoardSide };
	return frame;
}


float
Layout::CardRadius() const
{
	// As Doubles' tiles: small corners.
	return std::min(10.0f, std::max(3.0f, roundf(fCard * 0.1f)));
}


float
Layout::BoardRadius() const
{
	// 8 on the sketch's board (docs/design/PAIRS.md, "Owner's rule").
	return std::min(12.0f, std::max(4.0f, roundf(fBoardSide * 8 / 480)));
}


void
Layout::SetAtlas(int32_t size, int32_t padding, float scale)
{
	fAtlasSize = size;
	fAtlasPadding = padding;
	fAtlasScale = scale > 0 ? scale : 1;
}


float
Layout::IconSide() const
{
	float side = floorf(fCard * kIconShare);
	if (fAtlasSize > 0) {
		// A large window on a large screen: every icon of the board must
		// fit in the atlas, or the board could not be drawn whole.
		side = std::min(side, max_icon_side(fSide * fSide / 2, fAtlasSize,
			fAtlasPadding) / fAtlasScale);
	}
	return std::max(1.0f, side);
}


float
max_icon_side(uint32_t count, int32_t atlasSize, int32_t padding)
{
	if (count == 0)
		count = 1;
	// As many columns as rows: the atlas fills its rows from the left.
	int32_t columns = (int32_t)ceilf(sqrtf((float)count));
	float side = floorf((float)atlasSize / columns) - 2 * padding;
	return std::max(1.0f, side);
}


Frame
Layout::Card(uint32_t card) const
{
	uint32_t x = card % fSide;
	uint32_t y = card / fSide;
	Frame frame;
	frame.left = fLeft + fEdge + x * (fCard + fGap);
	frame.top = fTop + fEdge + y * (fCard + fGap);
	frame.right = frame.left + fCard;
	frame.bottom = frame.top + fCard;
	return frame;
}


int32_t
Layout::CardAt(float x, float y) const
{
	if (!Board().Contains(x, y))
		return -1;
	// Each card takes half of the gap on either side; the edge goes to
	// the outer cards.
	float step = fCard + fGap;
	int32_t column = (int32_t)floorf((x - fLeft - fEdge + fGap / 2) / step);
	int32_t row = (int32_t)floorf((y - fTop - fEdge + fGap / 2) / step);
	column = std::max(0, std::min((int32_t)fSide - 1, column));
	row = std::max(0, std::min((int32_t)fSide - 1, row));
	return row * (int32_t)fSide + column;
}


int32_t
move_ring(int32_t card, int32_t dx, int32_t dy, uint32_t side)
{
	if (side == 0)
		return -1;
	int32_t count = (int32_t)(side * side);
	if (card < 0 || card >= count)
		return 0;
	int32_t s = (int32_t)side;
	int32_t x = (card % s + dx % s + s) % s;
	int32_t y = (card / s + dy % s + s) % s;
	return y * s + x;
}


}	// namespace MemoryPlay
