/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Files in the layout of the game's, with made-up contents, for the host
 * tests of Tin Rocket. Nothing in them comes from the game.
 */
#ifndef MADE_UP_FILES_H
#define MADE_UP_FILES_H


#include "GameTypes.h"

#include <string>
#include <vector>


namespace MadeUp {


using TinRocket::ByteVector;


// The tiles of the made-up program.
enum Tile {
	kEmpty		= 0,
	kSolid		= 1,
	kPlatform	= 2,
		// solid on top only
	kDeadly		= 3,
	kDoor		= 4,
	kKey		= 5,
	kPoints		= 6,
	kPart		= 7,
	kRaygun		= 8,
	kPogo		= 9,
	kExit		= 10,
	kStatue		= 11,
	kSecret		= 12,
	kIce		= 13,
	kInFront	= 14,
	kMoving		= 16
		// to 19
};


void add_word(ByteVector& bytes, uint32_t value);
void set_word(ByteVector& bytes, size_t offset, uint32_t value);

ByteVector program();
	// not packed
ByteVector packed_program();
	// unpacked by a stub of its own, as PKLITE does
ByteVector sounds();

struct PictureFiles {
			ByteVector			head;
			ByteVector			tiles;
			ByteVector			sprites;
};
PictureFiles pictures(bool packed);

// A map out of lines of characters:
//   # solid, = platform, ! deadly, D door, k key, $ points, p part,
//   r raygun, o pogo, E exit, S statue, X secret, i ice, f in front,
//   H the hero (P on the world map), y yorp, g garg, v vorticon, b butler, t tank, c cannon,
//   j chain, 1 to 9 a level (on the world map), R the ship, T a teleporter,
//   B closed until level 1 is done
ByteVector map(const std::vector<std::string>& lines);
// The same map of `width` by `height` out of any two numbers.
ByteVector raw_map(int32_t width, int32_t height,
	const std::vector<uint16_t>& tiles, const std::vector<uint16_t>& objects);

// Everything above, read. The levels and maps are left empty.
bool load(TinRocket::GameData& data);


}	// namespace MadeUp


#endif	// MADE_UP_FILES_H
