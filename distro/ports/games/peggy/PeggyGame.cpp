/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Peggy.
 */


#include "PeggyGame.h"

#include <string.h>

#include <algorithm>
#include <random>


PeggyGame::PeggyGame()
	:
	fTurn(0),
	fWon(false)
{
	memset(fHidden, 0, sizeof(fHidden));
	memset(fPegs, kEmpty, sizeof(fPegs));
}


void
PeggyGame::Start(uint32_t seed)
{
	// Any color in any hole, also the same one twice, as in Peggy 0.7.5.
	std::mt19937 random(seed);
	for (int i = 0; i < kHoles; i++)
		fHidden[i] = random() % kColors;
	memset(fPegs, kEmpty, sizeof(fPegs));
	fTurn = 0;
	fWon = false;
}


bool
PeggyGame::Restore(const int8_t* hidden, const int8_t* pegs, int turn)
{
	if (turn < 0 || turn >= kTurns)
		return false;
	for (int i = 0; i < kHoles; i++) {
		if (hidden[i] < 0 || hidden[i] >= kColors)
			return false;
	}
	for (int i = 0; i < kTurns * kHoles; i++) {
		const int row = i / kHoles;
		if (pegs[i] < kEmpty || pegs[i] >= kColors
			|| (row < turn && pegs[i] == kEmpty)
			|| (row > turn && pegs[i] != kEmpty))
			return false;
	}
	for (int row = 0; row < turn; row++) {
		if (memcmp(pegs + row * kHoles, hidden, kHoles) == 0)
			return false;
	}
	memcpy(fHidden, hidden, sizeof(fHidden));
	memcpy(fPegs, pegs, sizeof(fPegs));
	fTurn = turn;
	fWon = false;
	return true;
}


bool
PeggyGame::SetPeg(int hole, int color)
{
	if (IsOver() || hole < 0 || hole >= kHoles || color < kEmpty
		|| color >= kColors || fPegs[fTurn][hole] == color)
		return false;
	fPegs[fTurn][hole] = color;
	return true;
}


bool
PeggyGame::SwapPegs(int from, int to)
{
	if (IsOver() || from < 0 || from >= kHoles || to < 0 || to >= kHoles
		|| from == to)
		return false;
	std::swap(fPegs[fTurn][from], fPegs[fTurn][to]);
	return true;
}


int
PeggyGame::AddPeg(int color)
{
	if (IsOver())
		return -1;
	for (int i = 0; i < kHoles; i++) {
		if (fPegs[fTurn][i] == kEmpty)
			return SetPeg(i, color) ? i : -1;
	}
	return -1;
}


bool
PeggyGame::IsRowFull() const
{
	return !IsOver()
		&& std::count(fPegs[fTurn], fPegs[fTurn] + kHoles, kEmpty) == 0;
}


bool
PeggyGame::Check()
{
	if (!IsRowFull())
		return false;
	fWon = AnswerFor(fTurn).right == kHoles;
	fTurn++;
	return true;
}


PeggyGame::Answer
PeggyGame::AnswerFor(int turn) const
{
	Answer answer = { 0, 0 };
	int hidden[kColors] = {};
	int tried[kColors] = {};
	for (int i = 0; i < kHoles; i++) {
		if (fPegs[turn][i] == fHidden[i])
			answer.right++;
		else {
			hidden[fHidden[i]]++;
			if (fPegs[turn][i] != kEmpty)
				tried[fPegs[turn][i]]++;
		}
	}
	for (int i = 0; i < kColors; i++)
		answer.elsewhere += std::min(hidden[i], tried[i]);
	return answer;
}
