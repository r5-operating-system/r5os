/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of HexVexed: tiles of six numbers, a grid to fill and a grid
 * with the loose tiles.
 */
#ifndef HEX_GAME_H
#define HEX_GAME_H


#include <stdint.h>

#include <vector>

#include <MoveHistory.h>


class HexGame {
public:
	enum {
		kMinSide = 3,
		kMaxSide = 7,
		kSides = 6,
		kMaxBase = 16
	};
	// The sides of a tile, clockwise from the lower right one. The side
	// across from it is (side + kSides / 2) % kSides.
	struct Tile {
		int8_t			numbers[kSides];
	};

								HexGame();

			void				Start(int side, int base, uint32_t seed);
			// As it was saved: `places` has the tile in each place, or -1.
			bool				Restore(int side, int base,
									const int8_t* numbers, size_t numberCount,
									const int8_t* places, size_t placeCount);

			int					Side() const { return fSide; }
			int					Base() const { return fBase; }
			int					CountTiles() const { return fSide * fSide; }
			const Tile&			TileOf(int tile) const
									{ return fTiles[tile]; }
			// Place 0 to CountTiles() - 1 is the grid to fill, row by row;
			// after those come the places of the loose tiles.
			int					TileAt(int place) const
									{ return fHistory.Now()[place]; }
			const std::vector<int8_t>& Places() const
									{ return fHistory.Now(); }

			bool				CanMove(int from, int to) const;
			// The place beside it, or -1; both in the grid to fill.
			int					Beside(int place, int side) const;
			bool				Move(int from, int to);
			// The first free place for loose tiles.
			int					FreeLoosePlace() const;
			bool				Undo() { return fHistory.Undo(); }
			bool				Redo() { return fHistory.Redo(); }
			bool				Restart() { return fHistory.GoTo(0); }
			bool				CanUndo() const
									{ return fHistory.CanUndo(); }
			bool				CanRedo() const
									{ return fHistory.CanRedo(); }

			int					CountPlaced() const;
			bool				IsSolved() const
									{ return CountPlaced() == CountTiles(); }

private:
			int					fSide;
			int					fBase;
			std::vector<Tile>	fTiles;
			MoveHistory<std::vector<int8_t> > fHistory;
};


#endif	// HEX_GAME_H
