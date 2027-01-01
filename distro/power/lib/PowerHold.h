/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The R5 Power Kit, libr5power.so: the plain C part of the screen holds
 * (docs/design/KEEP-SCREEN-ON.md; docs/LIBR5.md, "Power Kit"). C code and
 * ports include this header; C++ programs get it with <PowerRoster.h>,
 * which also declares BPowerKit::BPowerHold.
 *
 * A function that shipped does not change. New ones go at the end.
 */
#ifndef _R5_POWER_HOLD_H
#define _R5_POWER_HOLD_H


#include <SupportDefs.h>


// Added 15 Dec 2026: a program keeps the screen on, or the computer awake,
// while it holds. The lock screen still locks. B_HOLD_DISPLAY_ON counts only for
// the person on screen. B_HOLD_SYSTEM_AWAKE counts for everyone, also behind
// the lock (since 25 Dec 2026).
enum power_hold_flags {
	B_HOLD_DISPLAY_ON			= 0x01,
		// no screen saver and no display off, and so no sleep without use
	B_HOLD_SYSTEM_AWAKE			= 0x02
		// the computer does not go to sleep because nobody uses it. A person
		// who closes the lid or asks for a sleep still gets it
};


#ifdef __cplusplus
extern "C" {
#endif

// "_token" names the hold for r5_power_release(); only the team that took
// it can drop it. B_OK; B_NO_INIT without the power service (Safe mode);
// B_BAD_VALUE; B_BUSY over a limit. Both wait at most a moment: when the
// service is busy they are B_OK and it carries them out in order. After an
// error nothing is held.
status_t	r5_power_hold(uint32 flags, const char* reason, int32* _token);
status_t	r5_power_release(int32 token);

#ifdef __cplusplus
}
#endif


#endif	// _R5_POWER_HOLD_H
