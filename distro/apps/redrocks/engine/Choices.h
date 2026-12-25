/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the author chose where the facts did not say it
 * (docs/design/RED-ROCKS.md, "Own choices"). All of it is here, so that it
 * is easy to change when the fact becomes known. The numbers are those of
 * the list in that document.
 */
#ifndef REDROCKS_CHOICES_H
#define REDROCKS_CHOICES_H


#include <algorithm>

#include "Canvas.h"
#include "Numbers.h"


// 1. The place of a teleporter: tiles when it is smaller than the map, else
// 1/256 pixel.
inline int
teleporter_square(int32_t place, int mapSize)
{
	return place < mapSize ? std::max(0, (int)place) : place / kTile;
}

// 2. The ending. The first text is for the ship; so many at the end are for
// the last flight, and the others for the finale.
static const int kTextsAtLastFlight = 1;
static const int kEndingReadTime = 420;
	// refreshes that a text stays without a key
static const bool kKeySkipsFlight = true;
static const bool kTextSwitchesLight = true;
static const int kFlightFirstColumn = 2;
static const int kFlightFirstRow = 2;
	// the least tile at the left top of the view

// 3. Whether he is on the pogo stick again after a shot from it.
static const bool kPogoAfterShot = false;

// 4. Where a shot starts, from the left side of who fires it.
static const int32_t kShotStartRight = kTile;
static const int32_t kShotStartLeft = 0;

// 5. The edge of the exit that he goes behind: from the column of the exit
// tile, and from the row where he is.
static const int kExitEdgeColumn = 2;
static const int kExitEdgeRows = 2;

// 6. How much lower than its tile he starts on the map.
static const int32_t kMapStartDown = 0;

// 7. Whether a closed door also stops creatures and shots when the sides of
// its tiles are open.
static const bool kDoorsStopAll = false;

// 8. The looks.
static const int kFlashColours[2] = { kColourRed, kColourYellow };
static const int kRobotTurnPictureTicks = 25;
static const int kYorpStunnedPictureTicks = 32;
static const bool kHiddenInTeleporter = true;
static const bool kBlockedOnlyWhenStill = true;
	// the sound of a wall on the map


#endif	// REDROCKS_CHOICES_H
