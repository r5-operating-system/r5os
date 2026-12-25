/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * How long it is silent after everything stood still (a sleep, or a device that
 * was late). This is a model of the mixer's loop (MixerCore::_MixThread()), not
 * that loop itself; only MixerClock.h is the real code. What the model has:
 *  - The mixer has three buffers, and the sound card gives one back each time
 *    it has played one.
 *  - The mixer waits for a buffer for half its length, and keeps its lock.
 *  - What the programs send needs that lock, one buffer at a time.
 *  - A buffer is silent when no program has sent anything for its time yet.
 */


#include <stdio.h>

#include <algorithm>

#include "MixerClock.h"


static const bigtime_t kBuffer = 64000;		// 6144 frames at 96 kHz
static const bigtime_t kInput = 42667;		// 2048 frames at 48 kHz
static const bigtime_t kWork = 200;			// mixing or taking one buffer
static const int kPrograms = 2;


/*!	The time from the moment the programs run again to the first buffer with
	sound. Everything stood still for \a stop.
*/
static bigtime_t
silence(bigtime_t stop, bool skipMixer, bool skipPrograms)
{
	bigtime_t now = 0;
	bigtime_t mixer = -stop;		// the time of the next buffer
	bigtime_t program[kPrograms];	// up to when each has sent its sound
	for (int i = 0; i < kPrograms; i++)
		program[i] = -stop;
	int turn = 0;
	int freeBuffers = 0;
	bigtime_t nextFree = kBuffer;

	while (now < 100000000) {
		if (skipMixer)
			mixer += mixer_buffers_to_skip(now - mixer, kBuffer) * kBuffer;
		if (skipPrograms) {
			for (int i = 0; i < kPrograms; i++) {
				if (now - program[i] > kMaxMixerLag)
					program[i] = now;
			}
		}

		// Until the mixer has work, the programs have the lock.
		while (now < mixer) {
			int i = program[0] <= program[1] ? 0 : 1;
			if (program[i] > now + 100000) {
				now = mixer;
				break;
			}
			program[i] += kInput;
			now += kWork;
		}

		// The mixer has the lock.
		while (nextFree <= now) {
			freeBuffers = std::min(freeBuffers + 1, 3);
			nextFree += kBuffer;
		}
		bool sound = mixer < std::max(program[0], program[1]);
		now += kWork;
		if (freeBuffers == 0) {
			bigtime_t limit = now + kBuffer / 2;
			if (nextFree <= limit) {
				now = nextFree;
				nextFree += kBuffer;
				freeBuffers++;
			} else
				now = limit;
		}
		if (freeBuffers > 0) {
			freeBuffers--;
			if (sound)
				return now;
		}
		mixer += kBuffer;

		// One buffer of a program gets the lock before the mixer has it again.
		if (program[turn] < now + 100000)
			program[turn] += kInput;
		turn = (turn + 1) % kPrograms;
		now += kWork;
	}
	return now;
}


int
main()
{
	int failures = 0;
	for (bigtime_t stop : { 300000, 600000, 2000000, 2900000, 22000000,
			24000000 }) {
		bigtime_t before = silence(stop, false, false);
		bigtime_t mixerOnly = silence(stop, true, false);
		bigtime_t both = silence(stop, true, true);
		bool good = mixerOnly < 1000000 && both < 1000000;
		printf("%s stood still for %.1f s: silent for %.2f s before, %.2f s "
			"when the mixer skips, %.2f s when the programs do, too\n",
			good ? "PASS" : "FAIL", stop / 1e6, before / 1e6, mixerOnly / 1e6,
			both / 1e6);
		if (!good)
			failures++;
	}
	if (mixer_buffers_to_skip(kMaxMixerLag, kBuffer) != 0
		|| mixer_buffers_to_skip(-5, kBuffer) != 0
		|| mixer_buffers_to_skip(22000000, 0) != 0
		|| mixer_buffers_to_skip(22000000, kBuffer) != 343) {
		printf("FAIL the number of buffers to skip\n");
		failures++;
	}
	if (mixer_sound_plays(0, 5000000)
		|| !mixer_sound_plays(100000000, 100000000 + kSoundPause - 1)
		|| mixer_sound_plays(100000000, 100000000 + kSoundPause)) {
		printf("FAIL whether sound plays\n");
		failures++;
	}
	if (failures == 0)
		printf("the mixer after a stop: all passed\n");
	return failures == 0 ? 0 : 1;
}
