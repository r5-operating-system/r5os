/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Nonogram: the squares and the numbers along the sides.
 */
#ifndef NONOGRAM_GAME_H
#define NONOGRAM_GAME_H


#include <stdint.h>

#include <vector>

#include <MoveHistory.h>


class NonogramGame {
public:
	enum {
		kMaxSide = 30
	};
	enum Square {
		kOpen = 0,
		kFull,
		kCross
	};

								NonogramGame();

			// A puzzle as Simon Tatham's pattern.c describes it: the
			// numbers of every column and then of every row, "3.1/2//4".
			bool				Start(int side, const char* puzzle);

			int					Side() const { return fSide; }
			// Line 0 to side - 1 are the columns, after those the rows.
			const std::vector<int>& Numbers(int line) const
									{ return fNumbers[line]; }
			// The most numbers any column, or any row, has.
			int					MostNumbers(bool rows) const;
			Square				At(int index) const
									{ return (Square)Squares()[index]; }
			const std::vector<uint8_t>& Squares() const
									{ return fDrawing ? fDrawn
										: fHistory.Now(); }
			bool				SetSquares(const uint8_t* squares,
									size_t count);

			// One stroke of the mouse is one move: Begin(), Set() for
			// every square and End(), which returns whether something
			// changed.
			void				Begin();
			void				Set(int index, Square square);
			bool				End();

			bool				Undo() { return fHistory.Undo(); }
			bool				Redo() { return fHistory.Redo(); }
			bool				Restart() { return fHistory.GoTo(0); }
			bool				CanUndo() const
									{ return fHistory.CanUndo(); }
			bool				CanRedo() const
									{ return fHistory.CanRedo(); }

			// The full squares of the line are what its numbers say.
			bool				IsLineDone(int line) const;
			bool				IsSolved() const;

private:
			int					fSide;
			std::vector<std::vector<int> > fNumbers;
			MoveHistory<std::vector<uint8_t> > fHistory;
			std::vector<uint8_t> fDrawn;
			bool				fDrawing;
};


#endif	// NONOGRAM_GAME_H
