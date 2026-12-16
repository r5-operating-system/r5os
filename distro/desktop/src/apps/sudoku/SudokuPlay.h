/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Sudoku for R5: the helper logic of the new way to play (docs/design/
 * SUDOKU.md): the board and number bar layout, the digits still missing,
 * a full and correct row, column or box, the square a hint fills, the
 * clock text and moving the selection. Haiku's generator, solver and
 * field are not touched. Only the C++ standard library, so the host test
 * (tests/sudoku_play_test.cpp) builds it on Linux as it is.
 */
#ifndef SUDOKU_PLAY_H
#define SUDOKU_PLAY_H


#include <stddef.h>
#include <stdint.h>


namespace SudokuPlay {


enum {
	kMaxSize = 16,
	kMaxCells = kMaxSize * kMaxSize
};

// The groups through a square (completed_groups()).
enum {
	kGroupRow = 0x01,
	kGroupColumn = 0x02,
	kGroupBox = 0x04
};


struct Frame {
	float				left;
	float				top;
	float				right;
	float				bottom;

	float				Width() const { return right - left; }
	float				Height() const { return bottom - top; }
	bool				Contains(float x, float y) const
							{ return x >= left && x <= right && y >= top
								&& y <= bottom; }
};


// Where the board, its squares and the number bar lie in a view of
// `width` by `height` pixels. On the board of the sketch (440 wide) the
// boxes are 8 apart with an 8 edge (Doubles' gap), the squares in a box
// 3 apart, the bar 10 under the board, 44 high, its tiles 5 apart.
class Layout {
public:
								Layout();

			void				Set(float width, float height,
									uint32_t blockSize);

			uint32_t			Size() const { return fSize; }
			uint32_t			BlockSize() const { return fBlockSize; }
			float				BoardSide() const { return fBoardSide; }
			Frame				Board() const;
			float				CellSide() const { return fCell; }
			float				BoxGap() const { return fBoxGap; }
			float				CellGap() const { return fCellGap; }
			float				CellRadius() const;
			float				BoardRadius() const;
			Frame				Cell(uint32_t x, uint32_t y) const;
			// The tile of `digit` (1 to Size()) in the number bar.
			Frame				DigitTile(uint32_t digit) const;
			Frame				Bar() const;

			// The square at a point (a gap counts to its nearest square),
			// or false outside the board.
			bool				CellAt(float x, float y, uint32_t& cellX,
									uint32_t& cellY) const;
			// The digit of the bar tile at a point, or 0.
			uint32_t			DigitAt(float x, float y) const;

	// The height of a view of `width` that shows the whole board and bar.
	static	float				HeightForWidth(float width);

private:
			float				_CellLeft(uint32_t x) const;

			uint32_t			fSize;
			uint32_t			fBlockSize;
			float				fLeft;
			float				fTop;
			float				fBoardSide;
			float				fEdge;
			float				fBoxGap;
			float				fCellGap;
			float				fCell;
			float				fBarGap;
			float				fBarHeight;
			float				fBarSpacing;
};


// How often `value` is on the board, and how many are still missing.
uint32_t				count_value(const uint32_t* values, uint32_t size,
							uint32_t value);
uint32_t				digits_left(const uint32_t* values, uint32_t size,
							uint32_t value);

// The groups through (x, y), kGroupRow, kGroupColumn and kGroupBox, that
// are full and hold every digit once.
uint32_t				completed_groups(const uint32_t* values,
							uint32_t size, uint32_t blockSize, uint32_t x,
							uint32_t y);

// The square a hint fills: the picked square when it is not a given
// digit and does not hold its digit of the solution; otherwise the first
// such square, row by row. -1 when every square is right.
int32_t					hint_square(const uint32_t* values,
							const uint32_t* solution, const bool* initial,
							uint32_t count, int32_t picked);

// "4:12" with ':', or "4.12" with '.' (the pixel list), from seconds.
void					format_time(int64_t seconds, char separator,
							char* buffer, size_t size);

// The next digit from 1 to size, `step` on, round the ends (a shoulder
// of the controller).
uint32_t				next_digit(uint32_t digit, int32_t step,
							uint32_t size);

// Moves (x, y) by (dx, dy) and comes back on the other side, as Haiku's
// keyboard focus does.
void					move_selection(uint32_t& x, uint32_t& y, int32_t dx,
							int32_t dy, uint32_t size);


}	// namespace SudokuPlay


#endif	// SUDOKU_PLAY_H
