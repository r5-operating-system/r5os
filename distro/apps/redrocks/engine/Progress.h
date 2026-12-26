/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a person has in a game, between the levels: that is what is saved.
 */
#ifndef REDROCKS_PROGRESS_H
#define REDROCKS_PROGRESS_H


#include "Bytes.h"
#include "Numbers.h"


enum Part {
	kPartJoystick = 0,
	kPartBattery,
	kPartVacuum,
	kPartEverclear
};


struct Progress {
	int32_t		score = 0;
	int32_t		keens = 4;
		// left, beside the one that plays
	int32_t		shots = 0;
	bool		pogo = false;
	bool		parts[kPartCount] = {};
	bool		done[kLevelCount] = {};
	bool		placed = false;
		// the place on the map is known
	int32_t		mapX = 0;
	int32_t		mapY = 0;

	int CountDone() const;
	bool HasAllParts() const;
	// The score at which the next Keen comes.
	int32_t NextKeenAt() const;
	// Adds points; returns how many Keens they bring.
	int AddPoints(int32_t points);

	Bytes Save() const;
	// False, without a change, when the data is not a saved game.
	bool Restore(const uint8_t* data, size_t size);
};


#endif	// REDROCKS_PROGRESS_H
