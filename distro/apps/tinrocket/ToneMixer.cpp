/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the sound of a PC speaker, made into samples.
 */


#include "ToneMixer.h"

#include <math.h>


namespace TinRocket {


static const float kStepsPerSecond = 140;
static const float kSpeakerClock = 1193182;
	// a step holds how many ticks of this clock one wave lasts
static const float kLoudness = 0.15f;


ToneMixer::ToneMixer()
	:
	fStep(0),
	fStepPart(0),
	fWave(0)
{
	fTone.priority = 0;
}


void
ToneMixer::Play(const Tone* tone)
{
	if (tone == NULL || (IsPlaying() && tone->priority < fTone.priority))
		return;
	fTone = *tone;
	fStep = 0;
	fStepPart = 0;
}


void
ToneMixer::Stop()
{
	fStep = fTone.steps.size();
}


void
ToneMixer::Fill(float* samples, size_t count, float rate)
{
	for (size_t i = 0; i < count; i++) {
		samples[i] = 0;
		if (rate < kStepsPerSecond || !IsPlaying())
			continue;
		uint16_t ticks = fTone.steps[fStep];
		// A tone too high for this rate would only be noise.
		float waves = ticks != 0 ? kSpeakerClock / ticks / rate : 0;
		if (waves > 0 && waves < 0.5f) {
			samples[i] = fWave < 0.5f ? kLoudness : -kLoudness;
			fWave += waves;
			fWave -= floorf(fWave);
		}
		fStepPart += kStepsPerSecond / rate;
		if (fStepPart >= 1) {
			fStepPart -= 1;
			fStep++;
		}
	}
}


}	// namespace TinRocket
