/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the rules of the game (docs/design/DOUBLES.md).
 */


#include "Board.h"

#include <string.h>


Board::Board(int32_t size, uint32_t seed)
	:
	fSize(kMinSize),
	fNextId(1),
	fScore(0),
	fWon(false),
	fKeepGoing(false),
	fRandom(1),
	fCanUndo(false)
{
	SetSeed(seed);
	memset(&fUndo, 0, sizeof(fUndo));
	NewGame(size);
}


void
Board::SetSeed(uint32_t seed)
{
	// xorshift32 must not start at 0
	fRandom = seed != 0 ? seed : 0x9e3779b9;
}


void
Board::NewGame(int32_t size)
{
	if (size < kMinSize)
		size = kMinSize;
	if (size > kMaxSize)
		size = kMaxSize;
	fSize = size;
	memset(fValues, 0, sizeof(fValues));
	memset(fIds, 0, sizeof(fIds));
	fScore = 0;
	fWon = false;
	fKeepGoing = false;
	fCanUndo = false;
	AddTile();
	AddTile();
}


int32_t
Board::ValueAt(int32_t x, int32_t y) const
{
	if (x < 0 || y < 0 || x >= fSize || y >= fSize)
		return 0;
	return fValues[_Index(x, y)];
}


uint32_t
Board::IdAt(int32_t x, int32_t y) const
{
	if (x < 0 || y < 0 || x >= fSize || y >= fSize)
		return 0;
	return fIds[_Index(x, y)];
}


int32_t
Board::HighestTile() const
{
	int32_t highest = 0;
	for (int32_t i = 0; i < fSize * fSize; i++) {
		if (fValues[i] > highest)
			highest = fValues[i];
	}
	return highest;
}


int32_t
Board::CountTiles() const
{
	int32_t count = 0;
	for (int32_t i = 0; i < fSize * fSize; i++) {
		if (fValues[i] != 0)
			count++;
	}
	return count;
}


// The square at `step` along `line`, counted from the side the tiles move
// to: step 0 is where the first tile of the line ends up.
void
Board::_LineCell(Direction direction, int32_t line, int32_t step, int32_t& x,
	int32_t& y) const
{
	switch (direction) {
		case kDirectionLeft:
			x = step;
			y = line;
			break;
		case kDirectionRight:
			x = fSize - 1 - step;
			y = line;
			break;
		case kDirectionUp:
			x = line;
			y = step;
			break;
		case kDirectionDown:
		default:
			x = line;
			y = fSize - 1 - step;
			break;
	}
}


bool
Board::Move(Direction direction, MoveResult* result)
{
	if (!CanMove(direction))
		return false;

	State before;
	_Save(before);

	MoveResult local = MoveResult();
	MoveResult& out = result != NULL ? *result : local;
	memset(&out, 0, sizeof(out));

	int32_t values[kMaxCells];
	uint32_t ids[kMaxCells];
	memset(values, 0, sizeof(values));
	memset(ids, 0, sizeof(ids));

	for (int32_t line = 0; line < fSize; line++) {
		int32_t target = 0;
			// the next free step in this line
		int32_t lastValue = 0;
		int32_t lastIndex = -1;
			// the tile at target - 1, as long as it may still merge
		int32_t lastMove = -1;
		for (int32_t step = 0; step < fSize; step++) {
			int32_t x, y;
			_LineCell(direction, line, step, x, y);
			int32_t value = fValues[_Index(x, y)];
			if (value == 0)
				continue;
			uint32_t id = fIds[_Index(x, y)];

			TileMove& move = out.moves[out.moveCount++];
			move.id = id;
			move.fromX = (int8_t)x;
			move.fromY = (int8_t)y;
			move.value = value;
			move.mergedInto = 0;

			if (lastIndex >= 0 && lastValue == value) {
				// Merge with the tile before it. The new tile is not
				// merged again in this move.
				int32_t merged = value * 2;
				uint32_t newId = fNextId++;
				values[lastIndex] = merged;
				ids[lastIndex] = newId;
				int32_t tx, ty;
				_LineCell(direction, line, target - 1, tx, ty);
				move.toX = (int8_t)tx;
				move.toY = (int8_t)ty;
				move.mergedInto = newId;
				out.moves[lastMove].mergedInto = newId;

				TileMerge& merge = out.merges[out.mergeCount++];
				merge.id = newId;
				merge.x = (int8_t)tx;
				merge.y = (int8_t)ty;
				merge.value = merged;
				out.points += merged;
				if (merged >= kWinValue && !fWon) {
					fWon = true;
					out.reachedWin = true;
				}
				if (tx != x || ty != y)
					out.movedLines |= 1u << line;
				lastIndex = -1;
				lastValue = 0;
				continue;
			}

			int32_t tx, ty;
			_LineCell(direction, line, target, tx, ty);
			int32_t index = _Index(tx, ty);
			values[index] = value;
			ids[index] = id;
			move.toX = (int8_t)tx;
			move.toY = (int8_t)ty;
			if (tx != x || ty != y)
				out.movedLines |= 1u << line;
			lastIndex = index;
			lastValue = value;
			lastMove = out.moveCount - 1;
			target++;
		}
	}

	memcpy(fValues, values, sizeof(fValues));
	memcpy(fIds, ids, sizeof(fIds));
	fScore += out.points;
	fUndo = before;
	fCanUndo = true;
	return true;
}


bool
Board::CanMove(Direction direction) const
{
	for (int32_t line = 0; line < fSize; line++) {
		bool seenEmpty = false;
		int32_t previous = 0;
		for (int32_t step = 0; step < fSize; step++) {
			int32_t x, y;
			_LineCell(direction, line, step, x, y);
			int32_t value = fValues[_Index(x, y)];
			if (value == 0) {
				seenEmpty = true;
				previous = 0;
				continue;
			}
			// A tile behind an empty square slides; two equal tiles next
			// to each other (no empty square between) merge.
			if (seenEmpty || value == previous)
				return true;
			previous = value;
		}
	}
	return false;
}


bool
Board::CanMove() const
{
	return CanMove(kDirectionLeft) || CanMove(kDirectionRight)
		|| CanMove(kDirectionUp) || CanMove(kDirectionDown);
}


uint32_t
Board::_Random()
{
	// xorshift32 (Marsaglia): enough for where a tile appears.
	uint32_t x = fRandom;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	fRandom = x;
	return x;
}


bool
Board::AddTile(TileSpawn* spawn)
{
	int32_t empty[kMaxCells];
	int32_t count = 0;
	for (int32_t i = 0; i < fSize * fSize; i++) {
		if (fValues[i] == 0)
			empty[count++] = i;
	}
	if (count == 0)
		return false;
	int32_t index = empty[_Random() % (uint32_t)count];
	int32_t value = _Random() % 10 == 0 ? 4 : 2;
	return PutTile(index % fSize, index / fSize, value, spawn);
}


bool
Board::PutTile(int32_t x, int32_t y, int32_t value, TileSpawn* spawn)
{
	if (x < 0 || y < 0 || x >= fSize || y >= fSize || value <= 0)
		return false;
	int32_t index = _Index(x, y);
	if (fValues[index] != 0)
		return false;
	fValues[index] = value;
	fIds[index] = fNextId++;
	if (spawn != NULL) {
		spawn->id = fIds[index];
		spawn->x = (int8_t)x;
		spawn->y = (int8_t)y;
		spawn->value = value;
	}
	return true;
}


bool
Board::Undo()
{
	if (!fCanUndo)
		return false;
	_Load(fUndo);
	fCanUndo = false;
	return true;
}


bool
Board::Restore(int32_t size, const int32_t* values, int64_t score, bool won,
	bool keepGoing)
{
	if (size < kMinSize || size > kMaxSize || values == NULL || score < 0)
		return false;
	for (int32_t i = 0; i < size * size; i++) {
		// only powers of two from 2 up, or empty
		int32_t value = values[i];
		if (value < 0 || value == 1 || (value & (value - 1)) != 0)
			return false;
	}
	fSize = size;
	memset(fValues, 0, sizeof(fValues));
	memset(fIds, 0, sizeof(fIds));
	for (int32_t i = 0; i < size * size; i++) {
		fValues[i] = values[i];
		if (values[i] != 0)
			fIds[i] = fNextId++;
	}
	fScore = score;
	fWon = won;
	fKeepGoing = keepGoing;
	fCanUndo = false;
	return true;
}


void
Board::GetValues(int32_t* values) const
{
	for (int32_t i = 0; i < fSize * fSize; i++)
		values[i] = fValues[i];
}


void
Board::_Save(State& state) const
{
	memcpy(state.values, fValues, sizeof(fValues));
	memcpy(state.ids, fIds, sizeof(fIds));
	state.score = fScore;
	state.won = fWon;
	state.keepGoing = fKeepGoing;
}


void
Board::_Load(const State& state)
{
	memcpy(fValues, state.values, sizeof(fValues));
	memcpy(fIds, state.ids, sizeof(fIds));
	fScore = state.score;
	fWon = state.won;
	fKeepGoing = state.keepGoing;
}
