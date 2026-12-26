/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Flood.
 */


#include "FloodGame.h"

#include <stdlib.h>

#include <algorithm>


FloodGame::FloodGame()
	:
	fSide(1),
	fLimit(1),
	fFlooded(1, true)
{
	fHistory.Start(std::vector<uint8_t>(1, 0));
}


bool
FloodGame::Start(int side, const char* puzzle)
{
	if (side < 2 || side > kMaxSide || puzzle == NULL)
		return false;
	std::vector<uint8_t> grid;
	for (int i = 0; i < side * side; i++, puzzle++) {
		if (*puzzle < '0' || *puzzle >= '0' + kColors)
			return false;
		grid.push_back(*puzzle - '0');
	}
	if (*puzzle != ',')
		return false;
	const int limit = atoi(puzzle + 1);
	if (limit < 1 || limit > side * side)
		return false;
	fSide = side;
	fLimit = limit;
	fHistory.Start(grid);
	_FindFlooded();
	return true;
}


void
FloodGame::_FindFlooded()
{
	const std::vector<uint8_t>& grid = fHistory.Now();
	fFlooded.assign(grid.size(), false);
	std::vector<int> open(1, 0);
	fFlooded[0] = true;
	while (!open.empty()) {
		const int at = open.back();
		open.pop_back();
		const int x = at % fSide;
		const int y = at / fSide;
		const int next[4] = { x > 0 ? at - 1 : -1,
			x + 1 < fSide ? at + 1 : -1, y > 0 ? at - fSide : -1,
			y + 1 < fSide ? at + fSide : -1 };
		for (int i = 0; i < 4; i++) {
			if (next[i] >= 0 && !fFlooded[next[i]]
				&& grid[next[i]] == grid[0]) {
				fFlooded[next[i]] = true;
				open.push_back(next[i]);
			}
		}
	}
}


int
FloodGame::CountFlooded() const
{
	return (int)std::count(fFlooded.begin(), fFlooded.end(), true);
}


bool
FloodGame::Fill(int color)
{
	if (color < 0 || color >= kColors || color == ColorAt(0) || IsSolved()
		|| IsLost())
		return false;
	std::vector<uint8_t> grid = fHistory.Now();
	for (size_t i = 0; i < grid.size(); i++) {
		if (fFlooded[i])
			grid[i] = color;
	}
	fHistory.Add(grid);
	_FindFlooded();
	return true;
}


bool
FloodGame::Undo()
{
	if (!fHistory.Undo())
		return false;
	_FindFlooded();
	return true;
}


bool
FloodGame::Redo()
{
	if (!fHistory.Redo())
		return false;
	_FindFlooded();
	return true;
}


bool
FloodGame::Restart()
{
	if (!fHistory.GoTo(0))
		return false;
	_FindFlooded();
	return true;
}


bool
FloodGame::IsSolved() const
{
	return CountFlooded() == fSide * fSide;
}


std::string
FloodGame::Fills() const
{
	std::string fills;
	for (size_t i = 1; i <= fHistory.Moves(); i++)
		fills += (char)('0' + fHistory.At(i)[0]);
	return fills;
}
