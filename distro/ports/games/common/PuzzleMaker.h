/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Puzzles from Simon Tatham's Portable Puzzle Collection: its own code
 * makes them, unchanged. One game of it is linked into a program.
 */
#ifndef PUZZLE_MAKER_H
#define PUZZLE_MAKER_H


#include <string>


// A new puzzle as the game describes it (new_desc() in puzzles.h), or an
// empty text when it does not know `parameters`, such as "15x15".
std::string				make_puzzle(const char* parameters);


#endif	// PUZZLE_MAKER_H
