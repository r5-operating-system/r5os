/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: what the game keeps in its program, KEEN1.EXE: what each tile
 * does, the points, and the texts of the statues. They are read out of the
 * person's own copy each time; nothing of it is written to disk.
 */
#ifndef PROGRAM_FILE_H
#define PROGRAM_FILE_H


#include "ByteReader.h"

#include <string>


namespace TinRocket {


// What a tile does when it is touched (TileTable::Action()).
enum TileAction {
	kTileInFront		= -1,
		// drawn over the hero
	kTileNothing		= 0,
	kTileDeadly			= 1,
	kTileFirstDoor		= 2,
	kTileLastDoor		= 5,
	kTileFirstPoints	= 6,
	kTileLastPoints		= 10,
	kTileFirstPart		= 11,
	kTileLastPart		= 14,
	kTileRaygun			= 15,
	kTilePogo			= 16,
	kTileExit			= 17,
	kTileFirstKey		= 18,
	kTileLastKey		= 21,
	kTileStatue			= 22,
	kTileSecret			= 24,
	kTileLastAction		= 24
		// 23 is in the table, but no level has such a tile
};

enum TileSide {
	kSideTop,
	kSideRight,
	kSideBottom,
	kSideLeft
};

// What Side() gives for the top of a tile.
enum {
	kTopOpen	= 0,
	kTopSolid	= 1,
	kTopSlide	= 2,
		// walking does not slow down by itself
	kTopIce		= 3
};


class TileTable {
public:
	enum {
		kTileCount	= 611
	};

								TileTable();

			// False when there is no such table at `offset`.
			bool				Load(const ByteReader& program, size_t offset);

			int32_t				Action(int32_t tile) const;
			int32_t				Side(TileSide side, int32_t tile) const;
			bool				IsOpen(int32_t tile) const;
				// open on all four sides
			int32_t				Picture(int32_t tile, uint32_t phase) const;
				// the tile to draw for `tile` at this moment

private:
			enum {
				kAnimation,
				kAction,
				kFirstSide,
				kColumnCount	= 6
			};

			int32_t				_Value(int32_t column, int32_t tile) const;

			int16_t				fValues[kColumnCount][kTileCount];
			int16_t				fFirstPicture[kTileCount];
};


class ProgramFile {
public:
			// False for a file that is not the game's program, or another
			// version of it.
			bool				Load(const ByteVector& file);

			const TileTable&	Tiles() const { return fTiles; }
			int32_t				PointsFor(int32_t action) const;
				// for kTileFirstPoints to kTileLastPoints
			const std::string&	StatueText(int32_t index) const;
				// lines end with \n; empty when there is none

private:
			bool				_Unpack(const ByteVector& file,
									ByteVector& program) const;
			void				_LoadStatueTexts(const ByteReader& program);

			TileTable			fTiles;
			int32_t				fPoints[5];
			std::vector<std::string> fStatueTexts;
			std::string			fNoText;
};


}	// namespace TinRocket


#endif	// PROGRAM_FILE_H
