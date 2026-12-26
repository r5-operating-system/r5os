/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of HexVexed.
 */


#include "HexGame.h"

#include <algorithm>
#include <random>


HexGame::HexGame()
	:
	fSide(kMinSide),
	fBase(10)
{
	Start(kMinSide, 10, 1);
}


int
HexGame::Beside(int place, int side) const
{
	// The columns 1, 3, ... are half a tile lower.
	int column = place % fSide;
	int row = place / fSide;
	const bool low = column % 2 != 0;
	switch (side) {
		case 0:
			column++;
			row += low ? 1 : 0;
			break;
		case 1:
			row++;
			break;
		case 2:
			column--;
			row += low ? 1 : 0;
			break;
		case 3:
			column--;
			row -= low ? 0 : 1;
			break;
		case 4:
			row--;
			break;
		case 5:
			column++;
			row -= low ? 0 : 1;
			break;
	}
	if (column < 0 || column >= fSide || row < 0 || row >= fSide)
		return -1;
	return row * fSide + column;
}


void
HexGame::Start(int side, int base, uint32_t seed)
{
	fSide = std::max((int)kMinSide, std::min(side, (int)kMaxSide));
	fBase = std::max(2, std::min(base, (int)kMaxBase));
	std::mt19937 random(seed);
	const int count = CountTiles();
	fTiles.assign(count, Tile());
	for (int i = 0; i < count; i++) {
		for (int j = 0; j < kSides; j++) {
			const int beside = Beside(i, j);
			fTiles[i].numbers[j] = beside >= 0 && beside < i
				? fTiles[beside].numbers[(j + kSides / 2) % kSides]
				: random() % fBase;
		}
	}
	// The tiles themselves change places, so that a tile's number says
	// nothing about where it belongs.
	for (int i = count - 1; i > 0; i--)
		std::swap(fTiles[i], fTiles[random() % (i + 1)]);
	std::vector<int8_t> places(2 * count, -1);
	for (int i = 0; i < count; i++)
		places[count + i] = i;
	fHistory.Start(places);
}


bool
HexGame::Restore(int side, int base, const int8_t* numbers,
	size_t numberCount, const int8_t* places, size_t placeCount)
{
	const size_t count = side * side;
	if (side < kMinSide || side > kMaxSide || base < 2 || base > kMaxBase
		|| numberCount != count * kSides || placeCount != 2 * count)
		return false;
	for (size_t i = 0; i < numberCount; i++) {
		if (numbers[i] < 0 || numbers[i] >= base)
			return false;
	}
	std::vector<bool> seen(count, false);
	for (size_t i = 0; i < placeCount; i++) {
		if (places[i] < -1 || places[i] >= (int)count)
			return false;
		if (places[i] >= 0) {
			if (seen[places[i]])
				return false;
			seen[places[i]] = true;
		}
	}
	if (std::count(seen.begin(), seen.end(), true) != (int)count)
		return false;

	HexGame game;
	game.fSide = side;
	game.fBase = base;
	game.fTiles.assign(count, Tile());
	for (size_t i = 0; i < numberCount; i++)
		game.fTiles[i / kSides].numbers[i % kSides] = numbers[i];
	std::vector<int8_t> loose(2 * count, -1);
	for (size_t i = 0; i < count; i++)
		loose[count + i] = i;
	game.fHistory.Start(loose);
	game.fHistory.Add(std::vector<int8_t>(places, places + placeCount));
	for (size_t i = 0; i < count; i++) {
		if (places[i] >= 0 && !game.CanMove(i, i))
			return false;
	}
	*this = game;
	return true;
}


bool
HexGame::CanMove(int from, int to) const
{
	const int count = CountTiles();
	if (from < 0 || from >= 2 * count || to < 0 || to >= 2 * count)
		return false;
	const int tile = TileAt(from);
	if (tile < 0 || (from != to && TileAt(to) >= 0))
		return false;
	if (to >= count)
		return true;
	for (int i = 0; i < kSides; i++) {
		const int beside = Beside(to, i);
		if (beside < 0 || beside == from)
			continue;
		const int other = TileAt(beside);
		if (other >= 0 && fTiles[other].numbers[(i + kSides / 2) % kSides]
				!= fTiles[tile].numbers[i])
			return false;
	}
	return true;
}


bool
HexGame::Move(int from, int to)
{
	if (from == to || !CanMove(from, to))
		return false;
	std::vector<int8_t> places = Places();
	std::swap(places[from], places[to]);
	fHistory.Add(places);
	return true;
}


int
HexGame::FreeLoosePlace() const
{
	for (int i = CountTiles(); i < 2 * CountTiles(); i++) {
		if (TileAt(i) < 0)
			return i;
	}
	return -1;
}


int
HexGame::CountPlaced() const
{
	const std::vector<int8_t>& places = Places();
	return CountTiles() - (int)std::count(places.begin(),
		places.begin() + CountTiles(), -1);
}
