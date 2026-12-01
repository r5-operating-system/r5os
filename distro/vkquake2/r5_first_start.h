/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * First-start window for vkQuake2: lets the user download the official Quake II
 * demo (verified by SHA-256, unpacking only baseq2/ data) or pick an existing
 * baseq2 folder (Steam, GOG, retail).
 */
#ifndef R5_FIRST_START_H
#define R5_FIRST_START_H

#include <String.h>

/* Checks whether game data is already configured under <settings>/vkQuake2.
 * If so, fills outBasedir and outCddir (may be empty) and returns true. */
bool r5_find_existing_game_data(BString& outBasedir, BString& outCddir);

/* Shows the modal First-Start window using BAppearanceKit.
 * Returns true if game data is now ready (outBasedir / outCddir populated),
 * or false if the user cancelled / closed the window. */
bool r5_run_first_start_dialog(BString& outBasedir, BString& outCddir);

#endif /* R5_FIRST_START_H */
