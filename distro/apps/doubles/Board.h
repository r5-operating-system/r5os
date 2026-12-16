/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the rules of the game (docs/design/DOUBLES.md). Only the C++
 * standard library, so the host test (tests/doubles_rules_test.cpp) builds
 * it on Linux as it is.
 */
#ifndef DOUBLES_BOARD_H
#define DOUBLES_BOARD_H


#include <stddef.h>
#include <stdint.h>


enum Direction {
	kDirectionLeft = 0,
	kDirectionRight,
	kDirectionUp,
	kDirectionDown
};


// Where a tile went in one move. A tile that merged went to the square of
// the tile it became (mergedInto, the id of the new tile).
struct TileMove {
	uint32_t			id;
	int8_t				fromX;
	int8_t				fromY;
	int8_t				toX;
	int8_t				toY;
	int32_t				value;
	uint32_t			mergedInto;
};


// A tile made by a merge: it has a new id and twice the value.
struct TileMerge {
	uint32_t			id;
	int8_t				x;
	int8_t				y;
	int32_t				value;
};


struct TileSpawn {
	uint32_t			id;
	int8_t				x;
	int8_t				y;
	int32_t				value;
};


class Board {
public:
	enum {
		kMinSize = 4,
		kMaxSize = 5,
		kMaxCells = kMaxSize * kMaxSize,
		kWinValue = 2048
	};

	struct MoveResult {
		TileMove		moves[kMaxCells];
		int32_t			moveCount;
		TileMerge		merges[kMaxCells];
		int32_t			mergeCount;
		int32_t			points;
		bool			reachedWin;
			// this move made the first 2048 of the game
		uint32_t		movedLines;
			// bit n: row (left, right) or column (up, down) n moved
	};

								Board(int32_t size = kMinSize,
									uint32_t seed = 1);

			// An empty board of that size (4 or 5), score 0, no undo,
			// and two new tiles.
			void				NewGame(int32_t size);
			void				NewGame() { NewGame(fSize); }

			int32_t				Size() const { return fSize; }
			int32_t				ValueAt(int32_t x, int32_t y) const;
			uint32_t			IdAt(int32_t x, int32_t y) const;
			int64_t				Score() const { return fScore; }
			int32_t				HighestTile() const;
			int32_t				CountTiles() const;

			// Slides every tile; false (and nothing changes) when no tile
			// can move that way. Does not add a new tile: call AddTile().
			bool				Move(Direction direction,
									MoveResult* result = NULL);
			bool				CanMove(Direction direction) const;
			bool				CanMove() const;

			// A 2 (nine times in ten) or a 4 on a random empty square.
			bool				AddTile(TileSpawn* spawn = NULL);
			// For tests and a saved game: a tile on that square.
			bool				PutTile(int32_t x, int32_t y, int32_t value,
									TileSpawn* spawn = NULL);

			// One move back: the board, score and win state from before
			// the last Move() and the tile added after it.
			bool				CanUndo() const { return fCanUndo; }
			bool				Undo();

			// 2048 was reached in this game; the player chose to play on.
			bool				HasWon() const { return fWon; }
			bool				KeepsGoing() const { return fKeepGoing; }
			void				SetKeepGoing(bool keepGoing)
									{ fKeepGoing = keepGoing; }

			// A saved game: size * size values row by row (0 empty).
			bool				Restore(int32_t size, const int32_t* values,
									int64_t score, bool won, bool keepGoing);
			void				GetValues(int32_t* values) const;

			void				SetSeed(uint32_t seed);

private:
			struct State {
				int32_t			values[kMaxCells];
				uint32_t		ids[kMaxCells];
				int64_t			score;
				bool			won;
				bool			keepGoing;
			};

			int32_t				_Index(int32_t x, int32_t y) const
									{ return y * fSize + x; }
			void				_LineCell(Direction direction, int32_t line,
									int32_t step, int32_t& x, int32_t& y)
									const;
			uint32_t			_Random();
			void				_Save(State& state) const;
			void				_Load(const State& state);

			int32_t				fSize;
			int32_t				fValues[kMaxCells];
			uint32_t			fIds[kMaxCells];
			uint32_t			fNextId;
			int64_t				fScore;
			bool				fWon;
			bool				fKeepGoing;
			uint32_t			fRandom;

			State				fUndo;
			bool				fCanUndo;
};


#endif	// DOUBLES_BOARD_H
