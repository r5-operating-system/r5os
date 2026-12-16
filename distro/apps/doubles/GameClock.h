/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The clock text of an R5 game (docs/design/PAIRS.md, "Score"): seconds
 * as "4:07", or "1:02:07" from an hour on. Only the C++ standard library,
 * so a host test builds it as it is. First user: Memory.
 */
#ifndef GAME_CLOCK_H
#define GAME_CLOCK_H


#include <stddef.h>
#include <stdint.h>


void					format_game_time(int64_t seconds, char* buffer,
							size_t size);


#endif	// GAME_CLOCK_H
