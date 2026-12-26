/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Nonogram.
 */


#include "NonogramGame.h"

#include <ctype.h>
#include <stdlib.h>

#include <algorithm>


NonogramGame::NonogramGame()
	:
	fSide(0),
	fDrawing(false)
{
	fHistory.Start(std::vector<uint8_t>());
}


bool
NonogramGame::Start(int side, const char* puzzle)
{
	if (side < 2 || side > kMaxSide || puzzle == NULL)
		return false;
	std::vector<std::vector<int> > numbers(1);
	for (; *puzzle != '\0'; puzzle++) {
		if (*puzzle == '/') {
			numbers.push_back(std::vector<int>());
			continue;
		}
		if (*puzzle == '.')
			continue;
		if (!isdigit((unsigned char)*puzzle))
			return false;
		char* end;
		const long number = strtol(puzzle, &end, 10);
		if (number < 1 || number > side)
			return false;
		numbers.back().push_back((int)number);
		puzzle = end - 1;
	}
	if ((int)numbers.size() != 2 * side)
		return false;
	for (size_t i = 0; i < numbers.size(); i++) {
		int needed = (int)numbers[i].size() - 1;
		for (size_t j = 0; j < numbers[i].size(); j++)
			needed += numbers[i][j];
		if (needed > side)
			return false;
	}
	fSide = side;
	fNumbers = numbers;
	fHistory.Start(std::vector<uint8_t>(side * side, kOpen));
	fDrawing = false;
	return true;
}


int
NonogramGame::MostNumbers(bool rows) const
{
	size_t most = 1;
	for (int i = 0; i < fSide; i++)
		most = std::max(most, fNumbers[rows ? fSide + i : i].size());
	return (int)most;
}


bool
NonogramGame::SetSquares(const uint8_t* squares, size_t count)
{
	if (count != (size_t)(fSide * fSide))
		return false;
	for (size_t i = 0; i < count; i++) {
		if (squares[i] > kCross)
			return false;
	}
	fHistory.Add(std::vector<uint8_t>(squares, squares + count));
	return true;
}


void
NonogramGame::Begin()
{
	fDrawn = fHistory.Now();
	fDrawing = true;
}


void
NonogramGame::Set(int index, Square square)
{
	if (fDrawing && index >= 0 && index < fSide * fSide)
		fDrawn[index] = square;
}


bool
NonogramGame::End()
{
	if (!fDrawing)
		return false;
	fDrawing = false;
	if (fDrawn == fHistory.Now())
		return false;
	fHistory.Add(fDrawn);
	return true;
}


bool
NonogramGame::IsLineDone(int line) const
{
	const std::vector<uint8_t>& squares = Squares();
	const bool row = line >= fSide;
	std::vector<int> found;
	int length = 0;
	for (int i = 0; i <= fSide; i++) {
		const bool full = i < fSide && squares[row
			? (line - fSide) * fSide + i : i * fSide + line] == kFull;
		if (full)
			length++;
		else if (length > 0) {
			found.push_back(length);
			length = 0;
		}
	}
	return found == fNumbers[line];
}


bool
NonogramGame::IsSolved() const
{
	if (fSide == 0)
		return false;
	for (int i = 0; i < 2 * fSide; i++) {
		if (!IsLineDone(i))
			return false;
	}
	return true;
}
