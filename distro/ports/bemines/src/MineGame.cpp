/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of BeMines.
 */


#include "MineGame.h"

#include <algorithm>
#include <random>


static const uint8_t kSavedMine = 0x80;


MineGame::MineGame()
	:
	fWidth(0),
	fHeight(0),
	fMineCount(0),
	fSeed(0),
	fLaid(false),
	fWon(false),
	fLost(false),
	fUsedSonar(false)
{
	Start(8, 8, 10, 1);
}


void
MineGame::Start(int32_t width, int32_t height, int32_t mines, uint32_t seed)
{
	fWidth = std::max((int32_t)kMinSide, std::min(width, (int32_t)kMaxSide));
	fHeight = std::max((int32_t)kMinSide,
		std::min(height, (int32_t)kMaxSide));
	const int32_t count = fWidth * fHeight;
	fMineCount = std::max((int32_t)1, std::min(mines, count - 1));
	fSeed = seed;
	fLaid = false;
	fWon = false;
	fLost = false;
	fUsedSonar = false;
	fMines.assign(count, 0);
	fStates.assign(count, kTileClosed);
}


int32_t
MineGame::CountFlags() const
{
	return std::count(fStates.begin(), fStates.end(), (uint8_t)kTileFlagged);
}


bool
MineGame::Contains(int32_t x, int32_t y) const
{
	return x >= 0 && y >= 0 && x < fWidth && y < fHeight;
}


TileState
MineGame::StateAt(int32_t x, int32_t y) const
{
	return Contains(x, y) ? (TileState)fStates[_Index(x, y)] : kTileClosed;
}


bool
MineGame::IsMine(int32_t x, int32_t y) const
{
	return Contains(x, y) && fMines[_Index(x, y)] != 0;
}


int32_t
MineGame::DigitAt(int32_t x, int32_t y) const
{
	int32_t digit = 0;
	for (int32_t dy = -1; dy <= 1; dy++) {
		for (int32_t dx = -1; dx <= 1; dx++) {
			if ((dx != 0 || dy != 0) && IsMine(x + dx, y + dy))
				digit++;
		}
	}
	return digit;
}


bool
MineGame::Open(int32_t x, int32_t y)
{
	if (IsOver() || !Contains(x, y) || StateAt(x, y) != kTileClosed)
		return false;
	if (!fLaid)
		_Lay(_Index(x, y));
	_OpenFrom(x, y);
	_CheckWin();
	return true;
}


bool
MineGame::Mark(int32_t x, int32_t y)
{
	if (IsOver() || !Contains(x, y))
		return false;
	uint8_t& state = fStates[_Index(x, y)];
	switch (state) {
		case kTileClosed:
			state = kTileFlagged;
			return true;
		case kTileFlagged:
			state = kTileQuestion;
			return true;
		case kTileQuestion:
			state = kTileClosed;
			return true;
		default:
			return false;
	}
}


bool
MineGame::OpenAround(int32_t x, int32_t y)
{
	if (IsOver() || !Contains(x, y) || StateAt(x, y) != kTileOpen)
		return false;
	int32_t flags = 0;
	for (int32_t dy = -1; dy <= 1; dy++) {
		for (int32_t dx = -1; dx <= 1; dx++) {
			if (StateAt(x + dx, y + dy) == kTileFlagged)
				flags++;
		}
	}
	if (flags == 0 || flags != DigitAt(x, y))
		return false;

	bool changed = false;
	for (int32_t dy = -1; dy <= 1 && !fLost; dy++) {
		for (int32_t dx = -1; dx <= 1 && !fLost; dx++) {
			if (Contains(x + dx, y + dy)
				&& StateAt(x + dx, y + dy) == kTileClosed) {
				_OpenFrom(x + dx, y + dy);
				changed = true;
			}
		}
	}
	_CheckWin();
	return changed;
}


bool
MineGame::Sonar(int32_t x, int32_t y)
{
	if (IsOver() || !Contains(x, y))
		return false;
	if (!fLaid)
		_Lay(-1);
	bool changed = false;
	for (int32_t dy = -1; dy <= 1; dy++) {
		for (int32_t dx = -1; dx <= 1; dx++) {
			if (!Contains(x + dx, y + dy))
				continue;
			uint8_t& state = fStates[_Index(x + dx, y + dy)];
			const uint8_t shown = IsMine(x + dx, y + dy)
				? kTileFlagged : kTileOpen;
			if (state != shown) {
				state = shown;
				changed = true;
			}
		}
	}
	if (changed)
		fUsedSonar = true;
	_CheckWin();
	return changed;
}


void
MineGame::Save(std::vector<uint8_t>& tiles) const
{
	tiles.resize(fStates.size());
	for (size_t i = 0; i < tiles.size(); i++)
		tiles[i] = fStates[i] | (fMines[i] != 0 ? kSavedMine : 0);
}


bool
MineGame::Restore(int32_t width, int32_t height, const uint8_t* tiles,
	int32_t count, bool usedSonar)
{
	if (width < kMinSide || width > kMaxSide || height < kMinSide
		|| height > kMaxSide || count != width * height || tiles == NULL)
		return false;
	int32_t mines = 0;
	bool closedLeft = false;
	for (int32_t i = 0; i < count; i++) {
		const bool mine = (tiles[i] & kSavedMine) != 0;
		const uint8_t state = tiles[i] & ~kSavedMine;
		if (state > kTileOpen || (mine && state == kTileOpen))
			return false;
		if (mine)
			mines++;
		else if (state != kTileOpen)
			closedLeft = true;
	}
	if (mines == 0 || !closedLeft)
		return false;

	Start(width, height, mines, 0);
	for (int32_t i = 0; i < count; i++) {
		fMines[i] = (tiles[i] & kSavedMine) != 0 ? 1 : 0;
		fStates[i] = tiles[i] & ~kSavedMine;
	}
	fLaid = true;
	fUsedSonar = usedSonar;
	return true;
}


void
MineGame::_Lay(int32_t freeIndex)
{
	// Every place but the free one, in a random order: the first ones get
	// the mines. This ends at any number of mines.
	std::vector<int32_t> places;
	places.reserve(fMines.size());
	for (int32_t i = 0; i < (int32_t)fMines.size(); i++) {
		if (i != freeIndex)
			places.push_back(i);
	}
	std::mt19937 random(fSeed);
	std::shuffle(places.begin(), places.end(), random);
	for (int32_t i = 0; i < fMineCount; i++)
		fMines[places[i]] = 1;
	fLaid = true;
}


void
MineGame::_OpenFrom(int32_t x, int32_t y)
{
	if (IsMine(x, y)) {
		fStates[_Index(x, y)] = kTileHit;
		fLost = true;
		return;
	}
	// A list and not a recursion: a large empty field would go thousands
	// of calls deep.
	std::vector<int32_t> waiting(1, _Index(x, y));
	fStates[waiting[0]] = kTileOpen;
	while (!waiting.empty()) {
		const int32_t index = waiting.back();
		waiting.pop_back();
		const int32_t cx = index % fWidth;
		const int32_t cy = index / fWidth;
		if (DigitAt(cx, cy) != 0)
			continue;
		for (int32_t dy = -1; dy <= 1; dy++) {
			for (int32_t dx = -1; dx <= 1; dx++) {
				if (Contains(cx + dx, cy + dy)
					&& StateAt(cx + dx, cy + dy) == kTileClosed) {
					waiting.push_back(_Index(cx + dx, cy + dy));
					fStates[waiting.back()] = kTileOpen;
				}
			}
		}
	}
}


void
MineGame::_CheckWin()
{
	if (fLost)
		return;
	for (size_t i = 0; i < fStates.size(); i++) {
		if (fMines[i] == 0 && fStates[i] != kTileOpen)
			return;
	}
	fWon = true;
	// What is left are mines: they get their flags.
	for (size_t i = 0; i < fStates.size(); i++) {
		if (fMines[i] != 0)
			fStates[i] = kTileFlagged;
	}
}
