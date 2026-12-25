/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Files of a game that does not exist, for the tests: the right formats
 * with contents of our own. Nothing here comes from the real files.
 */
#ifndef REDROCKS_MADE_UP_FILES_H
#define REDROCKS_MADE_UP_FILES_H


#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string>

#include "GameData.h"


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			fprintf(stderr, "%s:%d: failed: %s\n", __FILE__, __LINE__, \
				#condition); \
			exit(1); \
		} \
	} while (false)


// What the tiles of the made-up game do.
enum {
	kSolid = 1,
	kPlatform = 2,
		// closed at the top only
	kSlipperyFloor = 3,
	kSlidingFloor = 4,
	kSpikes = 5,
	kYellowDoor = 6,
	kYellowDoorLow = 7,
	kPoints1000 = 8,
	kJoystick = 9,
	kBattery = 10,
	kVacuum = 11,
	kEverclear = 12,
	kRaygunTile = 13,
	kPogoTile = 14,
	kExitTile = 15,
	kYellowKey = 16,
	kStatueTile = 17,
	kSecretTile = 18,
	kFrontTile = 19,
	kMovingTile = 20,
		// four pictures
	kDarkPoints = 305
};


void					put16(Bytes& out, int value);
void					put32(Bytes& out, uint32_t value);

Bytes					pack_lzw(const Bytes& data);
Bytes					pack_words(const Bytes& data);
Bytes					pack_runs(const Bytes& data);
Bytes					pack_program(const Bytes& data);

// Two tiles of wall round a room, with a floor at row `height` - 3.
Level					make_room(int width, int height);
Bytes					level_file(const Level& level);


class MadeUpFiles : public FileSource {
public:
							MadeUpFiles();

	virtual	bool			Read(const std::string& name, Bytes& data);

			std::map<std::string, Bytes> files;
			Bytes			program;
				// unpacked
};


#endif	// REDROCKS_MADE_UP_FILES_H
