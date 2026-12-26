/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The speaker of the game.
 */


#include "Speaker.h"

#include <math.h>


static const double kHighestTone = 0.45;
	// of the sample rate; what is above it cannot be heard


// The area under a square wave from 0 to `phase`.
static double
square_area(double phase)
{
	const double whole = floor(phase);
	const double part = phase - whole;
	return part < 0.5 ? part : 1 - part;
}


Speaker::Speaker(const std::vector<Sound>& sounds, double samplesPerSecond)
	:
	fSounds(sounds),
	fRate(samplesPerSecond),
	fSamplesPerTick(samplesPerSecond * kTimerPerTick / kTimerRate),
	fSound(NULL),
	fTime(0),
	fPhase(0)
{
}


bool
Speaker::Play(int number)
{
	if (number < 1 || number > (int)fSounds.size())
		return false;
	const Sound& sound = fSounds[number - 1];
	if (sound.values.empty()
		|| (fSound != NULL && sound.priority < fSound->priority))
		return false;
	fSound = &sound;
	fTime = 0;
	return true;
}


void
Speaker::Stop()
{
	fSound = NULL;
}


void
Speaker::Render(float* samples, size_t count)
{
	for (size_t i = 0; i < count; i++) {
		samples[i] = 0;
		if (fSound == NULL)
			continue;
		const size_t tick = (size_t)(fTime / fSamplesPerTick);
		if (tick >= fSound->values.size()) {
			fSound = NULL;
			continue;
		}
		fTime += 1;
		const uint16_t value = fSound->values[tick];
		if (value == 0)
			continue;
		const double step = (double)kTimerRate / value / fRate;
		if (step > kHighestTone)
			continue;
		// The mean of the wave over this sample, so that a high tone does
		// not whistle along with the sample rate.
		samples[i] = (float)((square_area(fPhase + step)
			- square_area(fPhase)) / step);
		fPhase += step;
		fPhase -= floor(fPhase);
	}
}
