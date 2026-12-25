/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the game that goes on by itself, the five saved games, and
 * where the person's files are, in ~/config/settings/TinRocket. The high
 * scores are in the same file (BGameKit::BHighScoreList).
 */
#ifndef SAVED_GAMES_H
#define SAVED_GAMES_H


#include <Rect.h>
#include <String.h>

#include "GameTypes.h"


extern const char* const kTinRocketSettings;


// The folder of the game files; empty when none was chosen yet.
BString					load_game_folder();
status_t				save_game_folder(const char* folder);


class SavedGames {
public:
	enum {
		kCurrent	= 0,
			// the game that goes on
		kFirstSlot	= 1,
		kLastSlot	= 5,
		kCount
	};

								SavedGames();

			void				Load();
			void				Save() const;

			bool				Has(int32 slot) const;
			const TinRocket::Progress& At(int32 slot) const;
			void				Put(int32 slot,
									const TinRocket::Progress& progress);
			void				Remove(int32 slot);

			// The rest of what the window keeps.
			BRect				windowFrame;
				// not valid when there is none
			bool				sound;

private:
			bool				fUsed[kCount];
			TinRocket::Progress	fGames[kCount];
};


#endif	// SAVED_GAMES_H
