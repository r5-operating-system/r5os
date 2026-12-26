/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Snake.
 */


#include "SnakeGame.h"

#include <vector>


static bool
are_opposite(SnakeGame::Direction a, SnakeGame::Direction b)
{
	return a != b && a / 2 == b / 2;
}


SnakeGame::SnakeGame()
{
	Start(1);
}


void
SnakeGame::Start(uint32_t seed)
{
	fRandom.seed(seed);
	fCells.clear();
	fTurns.clear();
	for (int i = 0; i < kNewLength; i++) {
		const Cell cell = { i, kRows / 2 };
		fCells.push_back(cell);
	}
	fLastTail = fCells.front();
	fHeading = kRight;
	fEggs = 0;
	fOver = false;
	_LayEgg();
}


SnakeGame::Cell
SnakeGame::Beside(Cell cell, Direction direction)
{
	switch (direction) {
		case kLeft:
			cell.x = (cell.x + kColumns - 1) % kColumns;
			break;
		case kRight:
			cell.x = (cell.x + 1) % kColumns;
			break;
		case kUp:
			cell.y = (cell.y + kRows - 1) % kRows;
			break;
		case kDown:
			cell.y = (cell.y + 1) % kRows;
			break;
	}
	return cell;
}


bool
SnakeGame::_IsSnake(Cell cell, size_t from) const
{
	for (size_t i = from; i < fCells.size(); i++) {
		if (fCells[i] == cell)
			return true;
	}
	return false;
}


bool
SnakeGame::_LayEgg()
{
	std::vector<Cell> free;
	for (int y = 0; y < kRows; y++) {
		for (int x = 0; x < kColumns; x++) {
			const Cell cell = { x, y };
			// The first egg is not straight ahead.
			if (!_IsSnake(cell, 0) && (fEggs > 0 || y != kRows / 2))
				free.push_back(cell);
		}
	}
	if (free.empty())
		return false;
	fEgg = free[fRandom() % free.size()];
	return true;
}


bool
SnakeGame::Turn(Direction direction)
{
	const Direction last = fTurns.empty() ? fHeading : fTurns.back();
	if (fOver || direction == last || are_opposite(direction, last)
		|| fTurns.size() >= kMaxTurns)
		return false;
	fTurns.push_back(direction);
	return true;
}


SnakeGame::Event
SnakeGame::Step()
{
	if (fOver)
		return kDied;
	if (!fTurns.empty()) {
		fHeading = fTurns.front();
		fTurns.pop_front();
	}
	const Cell head = Beside(fCells.back(), fHeading);
	const bool eats = head == fEgg;
	// The tail goes on, unless the snake grows: its place is free then.
	if (_IsSnake(head, eats ? 0 : 1)) {
		fOver = true;
		return kDied;
	}
	fLastTail = fCells.front();
	fCells.push_back(head);
	if (!eats) {
		fCells.pop_front();
		return kMoved;
	}
	fEggs++;
	if (!_LayEgg()) {
		fOver = true;
		return kFilled;
	}
	return kAte;
}
