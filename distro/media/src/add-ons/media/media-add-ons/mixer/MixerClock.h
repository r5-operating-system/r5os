/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _MIXER_CLOCK_H
#define _MIXER_CLOCK_H


#include <SupportDefs.h>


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


#endif	/* _MIXER_CLOCK_H */
