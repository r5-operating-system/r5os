/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host unit test of R5 Sudoku's helper logic (SudokuPlay.cpp): the layout
 * and its hit testing, also at a display scale, the counts of the number bar, full rows, columns
 * and boxes, the square a hint fills, the time format and the moves of
 * the picked square and digit. SudokuPlay.cpp only needs the C++ standard
 * library; scripts/test-sudoku-play.sh builds it with AddressSanitizer and
 * UBSan. Prints "sudoku_play_test: ok" or every failure.
 */


#include <math.h>
#include <stdio.h>
#include <string.h>

#include <vector>

#include "GlassQuad.h"
#include "SudokuPlay.h"


using namespace SudokuPlay;


static int sFailures = 0;


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			printf("sudoku_play_test: FAIL line %d: %s\n", __LINE__, \
				#condition); \
			sFailures++; \
		} \
	} while (0)


// A solved 9 x 9 board.
static const uint32_t kSolved[81] = {
	5, 3, 4, 6, 7, 8, 9, 1, 2,
	6, 7, 2, 1, 9, 5, 3, 4, 8,
	1, 9, 8, 3, 4, 2, 5, 6, 7,
	8, 5, 9, 7, 6, 1, 4, 2, 3,
	4, 2, 6, 8, 5, 3, 7, 9, 1,
	7, 1, 3, 9, 2, 4, 8, 5, 6,
	9, 6, 1, 5, 3, 7, 2, 8, 4,
	2, 8, 7, 4, 1, 9, 6, 3, 5,
	3, 4, 5, 2, 8, 6, 1, 7, 9
};


static void
test_layout()
{
	Layout layout;
	float height = Layout::HeightForWidth(440);
	CHECK(fabsf(height - 500) < 0.5f);
	layout.Set(440, height, 3);
	CHECK(layout.Size() == 9);
	CHECK(layout.BoardSide() == 440);
	CHECK(layout.BoxGap() == 8);
	CHECK(layout.CellGap() == 3);
	CHECK(layout.CellSide() > 40 && layout.CellSide() < 46);

	// The squares stay inside the board, in order, without overlap.
	Frame board = layout.Board();
	for (uint32_t i = 0; i < 9; i++) {
		Frame cell = layout.Cell(i, i);
		CHECK(cell.left >= board.left && cell.right <= board.right);
		CHECK(cell.top >= board.top && cell.bottom <= board.bottom);
		if (i > 0)
			CHECK(cell.left > layout.Cell(i - 1, 0).right);
	}
	CHECK(fabsf(layout.Cell(8, 8).right - board.right + layout.BoxGap())
		< 0.01f);

	// A click in a square, and in the gap next to it, finds it.
	uint32_t x = 99;
	uint32_t y = 99;
	Frame cell = layout.Cell(4, 7);
	CHECK(layout.CellAt(cell.left + 2, cell.top + 2, x, y));
	CHECK(x == 4 && y == 7);
	CHECK(layout.CellAt(cell.right + 1, cell.bottom + 1, x, y));
	CHECK(x == 4 && y == 7);
	CHECK(!layout.CellAt(board.left - 1, board.top + 10, x, y));

	// The bar is under the board; each tile gives its digit.
	Frame bar = layout.Bar();
	CHECK(bar.top > board.bottom);
	// Room for the tiles' shadow and ring at both ends of the bar.
	CHECK(bar.left >= board.left + 3 && bar.right <= board.right - 3);
	CHECK(layout.DigitTile(1).left >= bar.left
		&& layout.DigitTile(9).right <= bar.right + 0.01f);
	CHECK(bar.bottom <= height + 0.5f);
	for (uint32_t digit = 1; digit <= 9; digit++) {
		Frame tile = layout.DigitTile(digit);
		CHECK(layout.DigitAt((tile.left + tile.right) / 2,
			(tile.top + tile.bottom) / 2) == digit);
	}
	CHECK(layout.DigitAt(bar.left + 1, bar.top - 1) == 0);
	CHECK(layout.CellAt(bar.left + 5, bar.top + 5, x, y) == false);

	// A wide view centres the board; a 16 x 16 board fits too.
	layout.Set(800, height, 3);
	CHECK(layout.Board().left == 180);
	layout.Set(440, height, 4);
	CHECK(layout.Size() == 16);
	CHECK(layout.Cell(15, 15).right <= layout.Board().right);
	layout.Set(0, 0, 3);
	CHECK(layout.CellSide() >= 1);
}


// The whole bar, with room for its shadow, fits in the view at every size
// from the smallest window to four times the default (a board of 1760),
// at the height the view asks for and at heights a little off from it.
static void
test_bar_fits()
{
	Layout layout;
	for (float width = 299; width <= 1800; width += 1) {
		float wanted = Layout::HeightForWidth(width);
		for (float height = wanted - 7; height <= wanted + 7; height += 1) {
			layout.Set(width, height, 3);
			Frame bar = layout.Bar();
			if (bar.bottom + 4 > height || layout.Board().right > width) {
				printf("sudoku_play_test: bar cut off at %g x %g\n", width,
					height);
				sFailures++;
				return;
			}
		}
		layout.Set(width, wanted, 3);
		if (layout.BoardSide() != floorf(width)) {
			printf("sudoku_play_test: board %g for width %g\n",
				layout.BoardSide(), width);
			sFailures++;
			return;
		}
	}
}


static void
test_counts()
{
	uint32_t values[81];
	memcpy(values, kSolved, sizeof(values));
	CHECK(count_value(values, 9, 5) == 9);
	CHECK(digits_left(values, 9, 5) == 0);
	values[0] = 0;
	values[10] = 0;
	CHECK(digits_left(values, 9, 5) == 1);
	CHECK(digits_left(values, 9, 7) == 1);
	CHECK(count_value(values, 9, 0) == 2);
}


static void
test_groups()
{
	uint32_t values[81];
	memcpy(values, kSolved, sizeof(values));
	CHECK(completed_groups(values, 9, 3, 4, 4)
		== (kGroupRow | kGroupColumn | kGroupBox));

	// An empty square elsewhere in the column.
	values[0 * 9 + 4] = 0;
	CHECK(completed_groups(values, 9, 3, 4, 4) == (kGroupRow | kGroupBox));

	// A duplicate does not count as full.
	memcpy(values, kSolved, sizeof(values));
	values[4 * 9 + 0] = 5;
	CHECK((completed_groups(values, 9, 3, 0, 4) & kGroupRow) == 0);
	CHECK(completed_groups(values, 9, 3, 9, 0) == 0);
}


static void
test_hint()
{
	uint32_t values[81];
	bool initial[81];
	memcpy(values, kSolved, sizeof(values));
	for (int i = 0; i < 81; i++)
		initial[i] = i % 2 == 0;

	CHECK(hint_square(values, kSolved, initial, 81, -1) == -1);
	values[11] = 0;
	values[35] = 9;
	CHECK(hint_square(values, kSolved, initial, 81, -1) == 11);
	CHECK(hint_square(values, kSolved, initial, 81, 35) == 35);
	// A picked given or correct square: the first one that needs it.
	CHECK(hint_square(values, kSolved, initial, 81, 2) == 11);
	CHECK(hint_square(values, kSolved, initial, 81, 13) == 11);
}


static void
test_moves()
{
	CHECK(next_digit(0, 1, 9) == 1);
	CHECK(next_digit(0, -1, 9) == 9);
	CHECK(next_digit(9, 1, 9) == 1);
	CHECK(next_digit(1, -1, 9) == 9);
	CHECK(next_digit(4, 1, 9) == 5);

	uint32_t x = 0;
	uint32_t y = 0;
	move_selection(x, y, -1, 0, 9);
	CHECK(x == 8 && y == 0);
	move_selection(x, y, 1, -1, 9);
	CHECK(x == 0 && y == 8);
	move_selection(x, y, 0, 1, 9);
	CHECK(x == 0 && y == 0);
}


static Quad
to_quad(const Frame& frame)
{
	Quad quad = {};
	quad.rect[0] = frame.left;
	quad.rect[1] = frame.top;
	quad.rect[2] = frame.right - frame.left;
	quad.rect[3] = frame.bottom - frame.top;
	quad.shape[1] = kQuadGlass;
	return quad;
}


// The board at a display scale: the picture is in pixels, the pointer in
// units (docs/design/SCALING.md).
static void
test_hits_at_scale()
{
	Layout layout;
	layout.Set(440, Layout::HeightForWidth(440), 3);
	static const float kScales[] = { 1, 1.25f, 1.5f, 1.75f, 2, 2.5f, 3 };
	for (float scale : kScales) {
		std::vector<Quad> quads;
		for (uint32_t i = 0; i < 81; i++)
			quads.push_back(to_quad(layout.Cell(i % 9, i / 9)));
		for (uint32_t digit = 1; digit <= 9; digit++)
			quads.push_back(to_quad(layout.DigitTile(digit)));
		scale_quads(quads, scale, 1024);
		for (size_t i = 0; i < quads.size(); i++) {
			const float* rect = quads[i].rect;
			for (float share : { 0.02f, 0.5f, 0.98f }) {
				float x = (rect[0] + rect[2] * share) / scale;
				float y = (rect[1] + rect[3] * share) / scale;
				uint32_t cellX = 9;
				uint32_t cellY = 9;
				if (i < 81) {
					CHECK(layout.CellAt(x, y, cellX, cellY));
					CHECK(cellY * 9 + cellX == i);
				} else
					CHECK(layout.DigitAt(x, y) == i - 80);
			}
		}
	}
}


int
main()
{
	test_layout();
	test_hits_at_scale();
	test_bar_fits();
	test_counts();
	test_groups();
	test_hint();
	test_moves();
	if (sFailures != 0) {
		printf("sudoku_play_test: %d failed\n", sFailures);
		return 1;
	}
	printf("sudoku_play_test: ok\n");
	return 0;
}
