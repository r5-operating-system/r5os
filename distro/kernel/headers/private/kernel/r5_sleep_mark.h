/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the mark on the disk says after a wake that failed, and when the power
 * service may have the computer restarted (docs/POWER.md, section 6). Only
 * text and numbers, so that scripts/test-sleep-order.sh can run it.
 */
#ifndef _KERNEL_R5_SLEEP_MARK_H
#define _KERNEL_R5_SLEEP_MARK_H


#include <string.h>

#include <SupportDefs.h>


#define R5_SLEEP_MARK_SLEEPING	"sleeping"
	// the computer slept, or was on its way
#define R5_SLEEP_RESTARTED_REASON "after the last sleep %s, so the computer " \
	"restarted; an administrator has to turn sleep on again"
	// the refusal after a restart. Deskbar has a sentence for it
	// (SleepReason.h)

static const bigtime_t kSleepRestartLimit = 60000000;
	// The service asks for the screens at most twice, 10 seconds each time.


/*!	Why the computer restarted by itself after a wake, from the \a length bytes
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


/*!	The last sleep in S0ix that really took place. Whoever asked for it may ask
	once for a restart, right after the wake.
*/
struct r5_sleep_wake {
	bool		slept;
	int32		team;
	bigtime_t	time;
};


/*!	Whether \a team may have the computer restarted at \a now. A yes counts
	once.
*/
static inline bool
r5_sleep_take_restart(r5_sleep_wake* wake, int32 team, bigtime_t now)
{
	if (!wake->slept || wake->team != team)
		return false;
	wake->slept = false;
	return now - wake->time <= kSleepRestartLimit;
}


#endif	/* _KERNEL_R5_SLEEP_MARK_H */
