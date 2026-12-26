/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Lights Off, without a window: pressing a light, going back
 * and forward, the puzzle packs, and new puzzles of a given number of
 * moves. They are the rules of DarkWyrm's and Owen Pan's Lights Off 1.1,
 * written again. tests/light_game_test.cpp runs them on the build computer.
 */
#ifndef LIGHT_GAME_H
#define LIGHT_GAME_H


#include <stddef.h>
#include <stdint.h>

#include <vector>


class LightGame {
public:
	enum {
		kMinSide = 3,
		kMaxSide = 8,
		kMaxMoves = 9999
	};

								LightGame();

			// `lights`: a bit for each light that is on, row by row.
			void				Start(int32_t side, uint64_t lights);
			// A game as it was left: `at` of the moves are made, the others
			// can be made again. False, and no change, when it is not a
			// game that Press() could have made.
			bool				Restore(int32_t side, uint64_t lights,
									const uint8_t* moves, size_t count,
									int32_t at);

			int32_t				Side() const { return fSide; }
			int32_t				CountLights() const { return fSide * fSide; }
			uint64_t			Lights() const { return fLights; }
			uint64_t			StartLights() const { return fStart; }
			bool				IsOn(int32_t index) const;
			bool				IsSolved() const { return fLights == 0; }

			// Turns the light and its neighbours. The light that was
			// pressed last takes that move back. False when nothing
			// changed.
			bool				Press(int32_t index);
			bool				Undo();
			bool				Redo();
			// All moves back, or all moves again.
			bool				Restart();
			bool				Restore();

			// The moves that are made.
			int32_t				Moves() const { return fAt; }
			bool				CanUndo() const { return fAt > 0; }
			bool				CanRedo() const
									{ return fAt < (int32_t)fMoves.size(); }
			const std::vector<uint8_t>& AllMoves() const { return fMoves; }

private:
			int32_t				fSide;
			uint64_t			fStart;
			uint64_t			fLights;
			std::vector<uint8_t> fMoves;
			int32_t				fAt;
};


namespace Puzzles {


enum {
	kPackCount = 11,
	kExtraMoves = 10
		// a level of a pack may take this many more than the fewest
};

// The key is the name of the pack in the settings of Lights Off 1.1.
const char*				pack_key(int32_t pack);
int32_t					pack_size(int32_t pack);
uint64_t				pack_lights(int32_t pack, int32_t level);
// The fewest moves of a level.
int32_t					pack_moves(int32_t pack, int32_t level);

// The number of levels of random puzzles on a field of that side. Level 0
// takes one move.
int32_t					random_levels(int32_t side);

// The lights that a press turns.
uint64_t				press_mask(int32_t side, int32_t index);
// The fewest moves that turn all lights off, or -1 when none do.
int32_t					fewest_moves(int32_t side, uint64_t lights);
// A puzzle whose fewest moves are `moves`, the same for the same seed.
uint64_t				random_puzzle(int32_t side, int32_t moves,
							uint64_t seed);


}	// namespace Puzzles


#endif	// LIGHT_GAME_H
