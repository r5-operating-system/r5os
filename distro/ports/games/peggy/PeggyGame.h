/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Peggy: a hidden row of four colors, and nine turns.
 */
#ifndef PEGGY_GAME_H
#define PEGGY_GAME_H


#include <stdint.h>


class PeggyGame {
public:
	enum {
		kHoles = 4,
		kTurns = 9,
		kColors = 6,
		kEmpty = -1
	};
	struct Answer {
		int				right;
							// the right color in the right hole
		int				elsewhere;
							// a right color in another hole
	};

								PeggyGame();

			void				Start(uint32_t seed);
			// The hidden row and the pegs so far; false, and nothing
			// changes, when that is no game.
			bool				Restore(const int8_t* hidden,
									const int8_t* pegs, int turn);

			int					Turn() const { return fTurn; }
			int					PegAt(int turn, int hole) const
									{ return fPegs[turn][hole]; }
			int					HiddenAt(int hole) const
									{ return fHidden[hole]; }

			// In the row of this turn. kEmpty takes a peg out.
			bool				SetPeg(int hole, int color);
			bool				SwapPegs(int from, int to);
			// Into the first empty hole. Returns it, or -1.
			int					AddPeg(int color);
			bool				IsRowFull() const;
			// The row is done: true when it was full.
			bool				Check();
			Answer				AnswerFor(int turn) const;

			bool				IsWon() const { return fWon; }
			bool				IsLost() const
									{ return !fWon && fTurn >= kTurns; }
			bool				IsOver() const { return fWon || IsLost(); }

private:
			int8_t				fHidden[kHoles];
			int8_t				fPegs[kTurns][kHoles];
			int					fTurn;
			bool				fWon;
};


#endif	// PEGGY_GAME_H
