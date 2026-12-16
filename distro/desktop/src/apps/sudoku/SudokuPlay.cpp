/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Sudoku for R5: the helper logic of the new way to play.
 */


#include "SudokuPlay.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>


namespace SudokuPlay {


namespace {

// The sketch (docs/design/sudoku-mockup/demo.html): a board of 440, the
// bar 10 under it and 44 high.
const float kSketchBoard = 440;
const float kSketchBarGap = 10;
const float kSketchBarHeight = 44;
const float kSketchCellGap = 3;
const float kSketchBarSpacing = 5;
const float kSketchBarMargin = 6;
// Room at the left and right of the bar for the tiles' shadow, round
// corners and the blue ring of the picked digit: the board fills the
// view's width, so a bar as wide as the board was cut off at both ends.
const float kBarSideRoom = 3;
	// under the bar, for the tiles' shadow and round corners


// The parts under a board of `side`: the gap, the bar and its margin.
void
bar_parts(float side, float& gap, float& height, float& margin)
{
	gap = std::max(6.0f, roundf(side * kSketchBarGap / kSketchBoard));
	height = std::max(16.0f, roundf(side * kSketchBarHeight / kSketchBoard));
	margin = std::max(4.0f, roundf(side * kSketchBarMargin / kSketchBoard));
}


}	// namespace


Layout::Layout()
	:
	fSize(9),
	fBlockSize(3),
	fLeft(0),
	fTop(0),
	fBoardSide(0),
	fEdge(0),
	fBoxGap(0),
	fCellGap(0),
	fCell(0),
	fBarGap(0),
	fBarHeight(0),
	fBarSpacing(0)
{
}


void
Layout::Set(float width, float height, uint32_t blockSize)
{
	if (blockSize < 2)
		blockSize = 2;
	if (blockSize * blockSize > kMaxSize)
		blockSize = 4;
	fBlockSize = blockSize;
	fSize = blockSize * blockSize;

	// The largest board whose bar, rounded as it is drawn, still fits.
	float ratio = (kSketchBoard + kSketchBarGap + kSketchBarHeight
		+ kSketchBarMargin) / kSketchBoard;
	// The ratio is only a first guess: the parts are rounded on their own.
	float side = floorf(std::min(width, height / ratio + 2));
	float margin;
	while (true) {
		bar_parts(side, fBarGap, fBarHeight, margin);
		if (side <= 1 || side + fBarGap + fBarHeight + margin <= height)
			break;
		side--;
	}
	if (side < 1)
		side = 1;
	fBoardSide = side;
	fBarSpacing = std::max(2.0f,
		roundf(side * kSketchBarSpacing / kSketchBoard));

	// Doubles' gap between the boxes and at the edge of the board.
	fEdge = std::max(4.0f, roundf(side * 0.018f));
	fBoxGap = fEdge;
	fCellGap = std::max(1.0f, roundf(side * kSketchCellGap / kSketchBoard));
	fCell = (side - 2 * fEdge - (blockSize - 1) * fBoxGap
		- blockSize * (blockSize - 1) * fCellGap) / fSize;
	if (fCell < 1)
		fCell = 1;

	fLeft = roundf((width - side) / 2);
	float total = side + fBarGap + fBarHeight + margin;
	fTop = std::max(0.0f, roundf((height - total) / 2));
}


Frame
Layout::Board() const
{
	Frame frame = { fLeft, fTop, fLeft + fBoardSide, fTop + fBoardSide };
	return frame;
}


float
Layout::CellRadius() const
{
	// As Doubles' tiles: small corners, 5 at the sketch's 43 wide square.
	return std::min(10.0f, std::max(3.0f, roundf(fCell * 0.12f)));
}


float
Layout::BoardRadius() const
{
	return std::min(12.0f, std::max(4.0f,
		roundf(fBoardSide * 8 / kSketchBoard)));
}


float
Layout::_CellLeft(uint32_t x) const
{
	uint32_t box = x / fBlockSize;
	uint32_t inBox = x % fBlockSize;
	float boxWidth = fBlockSize * fCell + (fBlockSize - 1) * fCellGap;
	return fEdge + box * (boxWidth + fBoxGap) + inBox * (fCell + fCellGap);
}


Frame
Layout::Cell(uint32_t x, uint32_t y) const
{
	Frame frame;
	frame.left = fLeft + _CellLeft(x);
	frame.top = fTop + _CellLeft(y);
	frame.right = frame.left + fCell;
	frame.bottom = frame.top + fCell;
	return frame;
}


Frame
Layout::Bar() const
{
	Frame frame;
	frame.left = fLeft + kBarSideRoom;
	frame.right = fLeft + fBoardSide - kBarSideRoom;
	frame.top = fTop + fBoardSide + fBarGap;
	frame.bottom = frame.top + fBarHeight;
	return frame;
}


Frame
Layout::DigitTile(uint32_t digit) const
{
	Frame bar = Bar();
	float tile = (bar.right - bar.left - (fSize - 1) * fBarSpacing) / fSize;
	uint32_t index = digit >= 1 ? std::min(digit, fSize) - 1 : 0;
	Frame frame;
	frame.left = bar.left + index * (tile + fBarSpacing);
	frame.right = frame.left + tile;
	frame.top = bar.top;
	frame.bottom = bar.bottom;
	return frame;
}


bool
Layout::CellAt(float x, float y, uint32_t& cellX, uint32_t& cellY) const
{
	if (!Board().Contains(x, y))
		return false;
	// Each square takes half of the gap on either side.
	bool found = false;
	for (uint32_t i = 0; i < fSize && !found; i++) {
		float left = fLeft + _CellLeft(i);
		float before = i == 0 ? fEdge : (i % fBlockSize == 0
			? fBoxGap : fCellGap) / 2;
		float after = i == fSize - 1 ? fEdge : ((i + 1) % fBlockSize == 0
			? fBoxGap : fCellGap) / 2;
		if (x >= left - before && x < left + fCell + after) {
			cellX = i;
			found = true;
		}
	}
	if (!found)
		return false;
	for (uint32_t i = 0; i < fSize; i++) {
		float top = fTop + _CellLeft(i);
		float before = i == 0 ? fEdge : (i % fBlockSize == 0
			? fBoxGap : fCellGap) / 2;
		float after = i == fSize - 1 ? fEdge : ((i + 1) % fBlockSize == 0
			? fBoxGap : fCellGap) / 2;
		if (y >= top - before && y < top + fCell + after) {
			cellY = i;
			return true;
		}
	}
	return false;
}


uint32_t
Layout::DigitAt(float x, float y) const
{
	if (!Bar().Contains(x, y))
		return 0;
	for (uint32_t digit = 1; digit <= fSize; digit++) {
		Frame tile = DigitTile(digit);
		if (x >= tile.left - fBarSpacing / 2
			&& x < tile.right + fBarSpacing / 2)
			return digit;
	}
	return 0;
}


/*static*/ float
Layout::HeightForWidth(float width)
{
	float side = floorf(width);
	float gap;
	float height;
	float margin;
	bar_parts(side, gap, height, margin);
	return side + gap + height + margin;
}


uint32_t
count_value(const uint32_t* values, uint32_t size, uint32_t value)
{
	uint32_t count = 0;
	for (uint32_t i = 0; i < size * size; i++) {
		if (values[i] == value)
			count++;
	}
	return count;
}


uint32_t
digits_left(const uint32_t* values, uint32_t size, uint32_t value)
{
	uint32_t count = count_value(values, size, value);
	return count >= size ? 0 : size - count;
}


namespace {

// Whether the squares hold every digit from 1 to size once.
bool
complete(const uint32_t* values, uint32_t size, const uint32_t* cells)
{
	uint32_t seen = 0;
	for (uint32_t i = 0; i < size; i++) {
		uint32_t value = values[cells[i]];
		if (value < 1 || value > size)
			return false;
		uint32_t bit = 1u << (value - 1);
		if ((seen & bit) != 0)
			return false;
		seen |= bit;
	}
	return true;
}


}	// namespace


uint32_t
completed_groups(const uint32_t* values, uint32_t size, uint32_t blockSize,
	uint32_t x, uint32_t y)
{
	if (size > kMaxSize || x >= size || y >= size || blockSize == 0)
		return 0;
	uint32_t cells[kMaxSize];
	uint32_t groups = 0;

	for (uint32_t i = 0; i < size; i++)
		cells[i] = y * size + i;
	if (complete(values, size, cells))
		groups |= kGroupRow;

	for (uint32_t i = 0; i < size; i++)
		cells[i] = i * size + x;
	if (complete(values, size, cells))
		groups |= kGroupColumn;

	uint32_t boxX = x / blockSize * blockSize;
	uint32_t boxY = y / blockSize * blockSize;
	for (uint32_t i = 0; i < size; i++)
		cells[i] = (boxY + i / blockSize) * size + boxX + i % blockSize;
	if (complete(values, size, cells))
		groups |= kGroupBox;

	return groups;
}


int32_t
hint_square(const uint32_t* values, const uint32_t* solution,
	const bool* initial, uint32_t count, int32_t picked)
{
	if (picked >= 0 && (uint32_t)picked < count && !initial[picked]
		&& values[picked] != solution[picked])
		return picked;
	for (uint32_t i = 0; i < count; i++) {
		if (!initial[i] && values[i] != solution[i])
			return (int32_t)i;
	}
	return -1;
}


void
format_time(int64_t seconds, char separator, char* buffer, size_t size)
{
	if (buffer == NULL || size == 0)
		return;
	if (seconds < 0)
		seconds = 0;
	snprintf(buffer, size, "%lld%c%02d", (long long)(seconds / 60),
		separator, (int)(seconds % 60));
}


uint32_t
next_digit(uint32_t digit, int32_t step, uint32_t size)
{
	if (size == 0)
		return 0;
	if (digit < 1 || digit > size)
		return step < 0 ? size : 1;
	int32_t next = ((int32_t)digit - 1 + step) % (int32_t)size;
	if (next < 0)
		next += size;
	return (uint32_t)next + 1;
}


void
move_selection(uint32_t& x, uint32_t& y, int32_t dx, int32_t dy,
	uint32_t size)
{
	if (size == 0)
		return;
	int32_t newX = ((int32_t)(x % size) + dx) % (int32_t)size;
	int32_t newY = ((int32_t)(y % size) + dy) % (int32_t)size;
	if (newX < 0)
		newX += size;
	if (newY < 0)
		newY += size;
	x = (uint32_t)newX;
	y = (uint32_t)newY;
}


}	// namespace SudokuPlay
