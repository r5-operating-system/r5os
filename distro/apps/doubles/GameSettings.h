/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The settings file and the window place of a game, shared by Patience
 * and Memory. The file in B_USER_SETTINGS_DIRECTORY is a flattened
 * BMessage that BGameKit::BHighScoreList shares: a game writes only its
 * own fields and keeps the best times.
 */
#ifndef GAME_SETTINGS_H
#define GAME_SETTINGS_H


#include <Rect.h>
#include <Size.h>


class BMessage;
class BWindow;


// Reads the file `name` into `settings`.
status_t				load_game_settings(const char* name,
							BMessage& settings);

// Writes the game's own fields into the file `name`: every field in
// `owned` is removed first (so one that `values` leaves out is gone), the
// other fields (the best times) stay, and the fields of `values` are
// added. A new file is written beside it and renamed over it, so a crash
// never leaves half a file (r5_replace_file()).
status_t				save_game_settings(const char* name,
							const BMessage& values,
							const char* const* owned, size_t ownedCount);

// The room for a game window: the screen without the strip along the
// Deskbar's edge. `maxSize` gets the largest frame size that fits there
// with the tab and the border.
BRect					game_window_room(BWindow* window, BSize& maxSize);

// A saved frame: smaller only when the screen became smaller, then back
// on the screen with its tab and border.
void					keep_game_window_on_screen(BWindow* window);


#endif	// GAME_SETTINGS_H
