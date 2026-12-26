/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Puzzles from Simon Tatham's Portable Puzzle Collection.
 */


#include "PuzzleMaker.h"

#include <stdint.h>
#include <string.h>

#include <random>

extern "C" {
#include "puzzles.h"
}


std::string
make_puzzle(const char* parameters)
{
	std::string puzzle;
	game_params* chosen = thegame.default_params();
	thegame.decode_params(chosen, parameters);
	if (thegame.validate_params(chosen, true) == NULL) {
		std::random_device device;
		uint32_t seed[4];
		for (int i = 0; i < 4; i++)
			seed[i] = device();
		random_state* random = random_new((const char*)seed, sizeof(seed));
		char* solution = NULL;
		char* description = thegame.new_desc(chosen, random, &solution,
			false);
		puzzle = description;
		sfree(description);
		sfree(solution);
		random_free(random);
	}
	thegame.free_params(chosen);
	return puzzle;
}
