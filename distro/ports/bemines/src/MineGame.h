/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of BeMines, without a window: the field, opening tiles,
 * flags, opening around a number and the sonar. They are the rules of
 * DarkWyrm's Minefield and FieldView in BeMines 1.2.1, written again.
 * tests/mine_game_test.cpp runs them on the build computer.
 */
#ifndef MINE_GAME_H
#define MINE_GAME_H


#include <stdint.h>

#include <vector>


enum TileState {
	kTileClosed = 0,
	kTileFlagged,
	kTileQuestion,
	kTileOpen,
	kTileHit
		// the mine that ended the game
};


class MineGame {
public:
	enum {
		kMinSide = 2,
		kMaxSide = 80
	};

								MineGame();

			// A new field. The sizes are kept within kMinSide and
			// kMaxSide, and at least one tile has no mine. The mines are
			// laid at the first opened tile or sonar.
			void				Start(int32_t width, int32_t height,
									int32_t mines, uint32_t seed);

			int32_t				Width() const { return fWidth; }
			int32_t				Height() const { return fHeight; }
			int32_t				MineCount() const { return fMineCount; }
			int32_t				CountFlags() const;
			bool				Contains(int32_t x, int32_t y) const;

			TileState			StateAt(int32_t x, int32_t y) const;
			bool				IsMine(int32_t x, int32_t y) const;
			// The number of mines around a tile.
			int32_t				DigitAt(int32_t x, int32_t y) const;

			// The first opened tile never has a mine. Opening a tile with
			// no mines around it opens those around it too. False when
			// nothing changed.
			bool				Open(int32_t x, int32_t y);
			// Closed, flag, question mark, closed.
			bool				Mark(int32_t x, int32_t y);
			// Opens the tiles around an open number that has as many
			// flags around it.
			bool				OpenAround(int32_t x, int32_t y);
			// Shows what is under the tile and the eight around it: mines
			// get a flag. True when it showed something new.
			bool				Sonar(int32_t x, int32_t y);

			bool				IsStarted() const { return fLaid; }
			bool				IsWon() const { return fWon; }
			bool				IsLost() const { return fLost; }
			bool				IsOver() const { return fWon || fLost; }
			bool				UsedSonar() const { return fUsedSonar; }

			// The game in progress as bytes, one per tile, for the
			// settings file.
			void				Save(std::vector<uint8_t>& tiles) const;
			// False, and nothing changed, when the bytes are not a game
			// that can go on.
			bool				Restore(int32_t width, int32_t height,
									const uint8_t* tiles, int32_t count,
									bool usedSonar);

private:
			int32_t				_Index(int32_t x, int32_t y) const
									{ return y * fWidth + x; }
			void				_Lay(int32_t freeIndex);
			void				_OpenFrom(int32_t x, int32_t y);
			void				_CheckWin();

			int32_t				fWidth;
			int32_t				fHeight;
			int32_t				fMineCount;
			uint32_t			fSeed;
			bool				fLaid;
			bool				fWon;
			bool				fLost;
			bool				fUsedSonar;
			std::vector<uint8_t> fMines;
			std::vector<uint8_t> fStates;
};


#endif	// MINE_GAME_H
