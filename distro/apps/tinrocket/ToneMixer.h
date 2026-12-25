/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the sound of a PC speaker, made into samples. One tone at a
 * time, as the speaker had: a new sound takes over unless a more important
 * one is playing.
 */
#ifndef TONE_MIXER_H
#define TONE_MIXER_H


#include "ToneSet.h"


namespace TinRocket {


class ToneMixer {
public:
								ToneMixer();

			void				Play(const Tone* tone);
				// copies it; NULL plays nothing
			void				Stop();
			// `count` samples, each from -1 to 1, at `rate` a second.
			void				Fill(float* samples, size_t count, float rate);

			bool				IsPlaying() const { return fStep
									< fTone.steps.size(); }

private:
			Tone				fTone;
			size_t				fStep;
			float				fStepPart;
				// how far the step is, 0 to 1
			float				fWave;
				// how far the wave is, 0 to 1
};


}	// namespace TinRocket


#endif	// TONE_MIXER_H
