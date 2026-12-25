/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the game's sounds, from SOUNDS.CK1. A sound is a row of
 * speaker tones, 140 a second, each the divisor of the PC's timer clock; 0
 * is silence.
 */
#ifndef TONE_SET_H
#define TONE_SET_H


#include "ByteReader.h"


namespace TinRocket {


struct Tone {
								Tone() : priority(0) {}

			uint8_t				priority;
				// a sound does not break off one with a higher priority
			std::vector<uint16_t> steps;
};


class ToneSet {
public:
			bool				Load(const ByteVector& data);

			// Numbered from 1, as in the game; NULL when it is not there.
			const Tone*			ToneAt(int32_t number) const;

private:
			std::vector<Tone>	fTones;
};


}	// namespace TinRocket


#endif	// TONE_SET_H
