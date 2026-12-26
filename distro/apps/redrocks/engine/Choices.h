/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the author chose where the facts do not say it
 * (docs/design/RED-ROCKS.md, "Own choices"). It is here in one place, so
 * that it is easy to change when a fact becomes known.
 */
#ifndef REDROCKS_CHOICES_H
#define REDROCKS_CHOICES_H


#include "Canvas.h"


// The two colours of the flashing border. The second is brown or bright
// yellow, by how the video card reads its number.
static const int kFlashColours[2] = { kColourCyan, kColourBrown };

// The least tile at the left top of the view in the flight of the ending.
static const int kFlightFirstColumn = 2;
static const int kFlightFirstRow = 2;

// How long a picture of a robot that turns, and of a stunned Yorp, stays.
static const int kRobotTurnPictureTicks = 25;
static const int kYorpStunnedPictureTicks = 32;

// Whether Keen is not seen while a teleporter works.
static const bool kHiddenInTeleporter = true;

// Whether the map has the sound of a wall only when he stands still.
static const bool kBlockedOnlyWhenStill = true;


#endif	// REDROCKS_CHOICES_H
