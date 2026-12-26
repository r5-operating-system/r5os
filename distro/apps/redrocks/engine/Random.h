/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Chance in the game.
 */
#ifndef REDROCKS_RANDOM_H
#define REDROCKS_RANDOM_H


#include <stdint.h>


class Random {
public:
	Random(uint32_t seed)
		:
		fState(seed != 0 ? seed : 1)
	{
	}

	// `n` times in 256.
	bool Chance(int n) { return (int)(_Next() & 0xff) < n; }

	// From 0 to `last`; low numbers come a little more often, because a
	// number that is too high is halved.
	int UpTo(int last)
	{
		int mask = 127;
		while (mask < last)
			mask = mask * 2 + 1;
		int value = (int)(_Next() & (uint32_t)mask);
		while (value > last)
			value /= 2;
		return value;
	}

private:
	uint32_t _Next()
	{
		// Marsaglia's xorshift; the high bits are the better ones.
		fState ^= fState << 13;
		fState ^= fState >> 17;
		fState ^= fState << 5;
		return fState >> 8;
	}

	uint32_t	fState;
};


#endif	// REDROCKS_RANDOM_H
