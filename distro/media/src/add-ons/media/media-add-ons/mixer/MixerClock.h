/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _MIXER_CLOCK_H
#define _MIXER_CLOCK_H


#include <OS.h>


// Later than this the mixer does not make the buffers it missed: the computer
// slept, or everything stood still. No latency is this long.
static const bigtime_t kMaxMixerLag = 500000;


/*!	How many buffers the mixer leaves out when the next one is \a late. Their
	time is over. The sound card takes buffers no faster than it plays them, so
	making them all would keep the mixer behind for as long as it stood still.
*/
static inline bigtime_t
mixer_buffers_to_skip(bigtime_t late, bigtime_t bufferDuration)
{
	if (late <= kMaxMixerLag || bufferDuration <= 0)
		return 0;
	return late / bufferDuration;
}


// The computer does not go to sleep by itself while sound plays. Louder than
// this (-60 dB) counts; a program that only keeps its sound open does not.
static const float kAudiblePeak = 0.001f;
// Between two songs, or in a quiet passage, it still plays.
static const bigtime_t kSoundPause = 60000000;
// How soon a sound that starts is noticed, and how often the hold is looked at
static const bigtime_t kSoundStart = 1000000;
static const bigtime_t kSoundCheck = 10000000;


static inline bool
mixer_sound_plays(bigtime_t lastHeard, bigtime_t now)
{
	return lastHeard > 0 && now - lastHeard < kSoundPause;
}


/*!	How long to wait before the next look at whether sound plays. While the
	mixer stands still nothing can be heard, so once the pause is over there is
	nothing to look at until it starts again.
*/
static inline bigtime_t
mixer_next_sound_check(bool mixing, bigtime_t lastHeard, bigtime_t now)
{
	if (!mixer_sound_plays(lastHeard, now))
		return mixing ? kSoundStart : B_INFINITE_TIMEOUT;
	bigtime_t left = lastHeard + kSoundPause - now;
	return left < kSoundCheck ? left : kSoundCheck;
}


#endif	/* _MIXER_CLOCK_H */
