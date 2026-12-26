/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What Red Rocks keeps for a person: where the game files are, the games
 * that were saved, the sound and the window. Nothing of the game files is
 * in it.
 */
#ifndef REDROCKS_SETTINGS_H
#define REDROCKS_SETTINGS_H


#include <OS.h>
#include <Rect.h>
#include <String.h>

#include "Progress.h"


extern const char* const kSettingsName;
	// in B_USER_SETTINGS_DIRECTORY; BHighScoreList keeps its list there too

static const int32 kSavedGameCount = 5;


struct SavedGame {
	bool		used = false;
	Progress	game;
	int64		time = 0;
		// seconds since 1970
};

struct Settings {
	BString		folder;
		// with the game files
	BRect		frame;
		// invalid before the window was used
	bool		sound = true;
	SavedGame	current;
		// the game that goes on
	SavedGame	places[kSavedGameCount];

	void		Load();
	status_t	Save() const;
};


#endif	// REDROCKS_SETTINGS_H
