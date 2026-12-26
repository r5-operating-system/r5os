/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The speaker of the game: one sound at a time, a square tone whose pitch
 * changes every tick. Makes the samples; the program plays them.
 */
#ifndef REDROCKS_SPEAKER_H
#define REDROCKS_SPEAKER_H


#include <vector>

#include "GameData.h"


class Speaker {
public:
							Speaker(const std::vector<Sound>& sounds,
								double samplesPerSecond);

			// A sound of a lower priority than the one that plays is not
			// heard. Sounds count from 1.
			bool			Play(int number);
			void			Stop();
			bool			IsPlaying() const { return fSound != NULL; }

			// The next `count` samples, -1 to 1.
			void			Render(float* samples, size_t count);

private:
			const std::vector<Sound>& fSounds;
			const double	fRate;
			const double	fSamplesPerTick;
			const Sound*	fSound;
			double			fTime;
				// in the sound, in samples
			double			fPhase;
				// in the tone, 0 to 1
};


#endif	// REDROCKS_SPEAKER_H
