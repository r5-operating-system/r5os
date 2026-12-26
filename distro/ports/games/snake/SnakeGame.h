/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Snake. The size of the field, the length of a new snake,
 * the turns that are remembered and the edges that lead to the other side
 * are those of smooth-snake by Alexey Kutepov.
 */
#ifndef SNAKE_GAME_H
#define SNAKE_GAME_H


#include <stdint.h>

#include <deque>
#include <random>


class SnakeGame {
public:
	enum {
		kColumns = 16,
		kRows = 10,
		kNewLength = 3,
		kMaxTurns = 3
			// that wait for the next steps
	};
	enum Direction {
		kLeft = 0,
		kRight,
		kUp,
		kDown
	};
	enum Event {
		kMoved = 0,
		kAte,
		kDied,
		kFilled
			// no room for another egg: won
	};
	struct Cell {
		int				x;
		int				y;

		bool operator==(const Cell& other) const
			{ return x == other.x && y == other.y; }
	};

								SnakeGame();

			void				Start(uint32_t seed);

			// The tail first, the head last.
			const std::deque<Cell>& Cells() const { return fCells; }
			// Where the tail was before the last step; the tail itself
			// when the snake grew.
			Cell				LastTail() const { return fLastTail; }
			Cell				Egg() const { return fEgg; }
			Direction			Heading() const { return fHeading; }
			int					Eggs() const { return fEggs; }
			bool				IsOver() const { return fOver; }

			// False for a turn back into the snake, or too many turns.
			bool				Turn(Direction direction);
			Event				Step();

	static	Cell				Beside(Cell cell, Direction direction);

private:
			bool				_IsSnake(Cell cell, size_t from) const;
			bool				_LayEgg();

			std::deque<Cell>	fCells;
			std::deque<Direction> fTurns;
			Direction			fHeading;
			Cell				fLastTail;
			Cell				fEgg;
			int					fEggs;
			bool				fOver;
			std::mt19937		fRandom;
};


#endif	// SNAKE_GAME_H
