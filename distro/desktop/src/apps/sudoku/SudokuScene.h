/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Sudoku for R5: what the board and the number bar show at a given
 * moment, as Doubles' glass quads (docs/design/SUDOKU.md, "Look" and
 * "Effects"). The board glass, the empty squares, the tiles, the merge
 * ring, the streak of light and the numbers come from GlassTiles, the
 * same code Doubles draws with.
 */
#ifndef SUDOKU_SCENE_H
#define SUDOKU_SCENE_H


#include <GraphicsDefs.h>
#include <OS.h>
#include <Point.h>

#include <vector>

#include "GlassTiles.h"
#include "SudokuPlay.h"


class Atlas;


// The flags of a square in a SudokuSnapshot.
enum {
	kSquareGiven = 0x01,
		// a digit of the puzzle
	kSquareWrong = 0x02,
		// a digit that clashes (Haiku's "Mark invalid values")
	kSquareNoteFaint = 0x04
		// with "Mark valid hints": notes that cannot fit are faint
};


// The state of the game as the scene shows it.
struct SudokuSnapshot {
	uint32				size;
	uint32				blockSize;
	uint32				values[SudokuPlay::kMaxCells];
	uint32				notes[SudokuPlay::kMaxCells];
		// Haiku's hint mask: bit n is the note n + 1
	uint32				validMasks[SudokuPlay::kMaxCells];
	uint8				flags[SudokuPlay::kMaxCells];
	int32				selected;
		// x + y * size, or -1
	uint32				sameDigit;
		// the digit that gets the yellow rings, or 0
	uint32				pickedDigit;
		// the digit picked with the shoulders of a controller, or 0
	bool				markValidNotes;
};


class SudokuScene {
public:
								SudokuScene();

			void				SetSize(float width, float height);
			void				SetDark(bool dark);
			const SudokuPlay::Layout& Layout() const { return fLayout; }

			void				SetSnapshot(const SudokuSnapshot& snapshot);

			// A correct digit swells, a wrong one shakes, a full row,
			// column or box gets a streak of light.
			void				Swell(int32 cell, bigtime_t now);
			void				Shake(int32 cell, bigtime_t now);
			void				Streak(uint32 groups, uint32 x, uint32 y,
									bigtime_t now);

			// The board and the bar fade out (for the best times) or back
			// in.
			void				FadeBoard(bool out, bigtime_t now);

			SceneState			Build(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads);

private:
			struct Effect {
				int32			cell;
				bigtime_t		start;
			};
			struct StreakEffect {
				SudokuPlay::Frame frame;
				bool			horizontal;
				bigtime_t		start;
			};

			bool				_BuildAll(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads,
									SceneState& state);
			bool				_AddCell(uint32 x, uint32 y,
									bigtime_t now, float alpha,
									Atlas& atlas, std::vector<Quad>& quads,
									SceneState& state);
			bool				_AddNotes(uint32 cell, BRect frame,
									float alpha, Atlas& atlas,
									std::vector<Quad>& quads);
			bool				_AddBar(float alpha, Atlas& atlas,
									std::vector<Quad>& quads);
			bool				_InZone(uint32 x, uint32 y) const;

			SudokuPlay::Layout	fLayout;
			float				fWidth;
			float				fHeight;
			bool				fDark;
			SudokuSnapshot		fSnapshot;

			std::vector<Effect>	fSwells;
			std::vector<Effect>	fShakes;
			std::vector<StreakEffect> fStreaks;

			bool				fFadeOut;
			bigtime_t			fFadeStart;
};


#endif	// SUDOKU_SCENE_H
