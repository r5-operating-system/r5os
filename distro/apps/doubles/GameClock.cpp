/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The clock text of an R5 game.
 */


#include "GameClock.h"

#include <stdio.h>


void
format_game_time(int64_t seconds, char* buffer, size_t size)
{
	if (buffer == NULL || size == 0)
		return;
	if (seconds < 0)
		seconds = 0;
	if (seconds >= 3600) {
		snprintf(buffer, size, "%lld:%02d:%02d", (long long)(seconds / 3600),
			(int)(seconds / 60 % 60), (int)(seconds % 60));
	} else {
		snprintf(buffer, size, "%d:%02d", (int)(seconds / 60),
			(int)(seconds % 60));
	}
}
