/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::format_game_time(): the clock text of a game, for its clock
 * and its best times (docs/LIBR5.md, "Game Kit"; R5Book game-kit.html).
 * libr5game.so. Added 16 Dec 2026 for Memory; Patience, Sudoku and
 * BHighScoreView use it too. Only the C++ standard library, so a host
 * test builds it as it is.
 */
#ifndef _GAME_TIME_H
#define _GAME_TIME_H


#include <stddef.h>
#include <stdint.h>


namespace BGameKit {


// Seconds as "4:07", or "1:02:07" from an hour on; a negative time is
// "0:00". The text is cut to fit `size`, and always ends with a 0 byte.
void					format_game_time(int64_t seconds, char* buffer,
							size_t size);


}	// namespace BGameKit


#endif	// _GAME_TIME_H
