/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the mark on the disk says after a sleep that failed, and when the power
 * service may have the computer restarted (docs/POWER.md, section 6). Only
 * text and numbers, so that scripts/test-sleep-order.sh can run it.
 */
#ifndef _KERNEL_R5_SLEEP_MARK_H
#define _KERNEL_R5_SLEEP_MARK_H


#include <string.h>

#include <SupportDefs.h>


#define R5_SLEEP_MARK_SLEEPING	"sleeping"
	// the computer slept, or was on its way
#define R5_SLEEP_RESTARTED_REASON "%s, so the computer restarted; an " \
	"administrator has to turn sleep on again"
	// the refusal after a restart. Deskbar has a sentence for it
	// (SleepReason.h)

static const bigtime_t kSleepRestartLimit = 90000000;
	// The service asks app_server at most three times: off once, on twice.
	// Each takes up to 20 seconds, 10 to send and 10 for the answer.


/*!	Why the computer restarted by itself around a sleep, from the \a length bytes
	of the mark. False: it did not, or the mark does not say why. Anything can
	be in a file, so a line with something else than text in it does not count.
*/
static inline bool
r5_sleep_mark_reason(const char* mark, size_t length, char* reason,
	size_t size)
{
	size_t used = 0;
	while (used < length && mark[used] != '\n') {
		if (mark[used] < ' ' || mark[used] > '~' || used + 1 >= size) {
			reason[0] = '\0';
			return false;
		}
		reason[used] = mark[used];
		used++;
	}
	reason[used] = '\0';
	return used > 0 && strcmp(reason, R5_SLEEP_MARK_SLEEPING) != 0;
}


/*!	Since when the screens are off for a sleep, and which team turned them off.
	When its driver cannot get them back, that team may ask once for a restart,
	whether the computer slept or not. The clock starts again when a sleep is
	over (r5_sleep_note_over()).
*/
struct r5_sleep_screens {
	bool		off;
	int32		team;
	bigtime_t	time;
};


static inline void
r5_sleep_note_off(r5_sleep_screens* screens, int32 team, bigtime_t now)
{
	screens->off = true;
	screens->team = team;
	screens->time = now;
}


/*!	\a team asked for a sleep, and that is over, whatever came of it. */
static inline void
r5_sleep_note_over(r5_sleep_screens* screens, int32 team, bigtime_t now)
{
	if (screens->off && screens->team == team)
		screens->time = now;
}


/*!	Whether \a team may speak for the screens. \a gone: the team that turned
	them off no longer exists, so its successor may.
*/
static inline bool
r5_sleep_owns_screens(const r5_sleep_screens* screens, int32 team, bool gone)
{
	return screens->off && (screens->team == team || gone);
}


/*!	Whether \a team may have the computer restarted at \a now. It counts once,
	also when it is too late.
*/
static inline bool
r5_sleep_take_restart(r5_sleep_screens* screens, int32 team, bool gone,
	bigtime_t now)
{
	if (!r5_sleep_owns_screens(screens, team, gone))
		return false;
	screens->off = false;
	return now - screens->time <= kSleepRestartLimit;
}


#endif	/* _KERNEL_R5_SLEEP_MARK_H */
