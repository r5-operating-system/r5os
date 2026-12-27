/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * _kern_r5_sleep(): what the power service asks the kernel about sleep
 * (docs/POWER.md, section 6). Only uid 0 may call it; programs go through
 * BPowerRoster and the service.
 */
#ifndef _SYSTEM_R5_SLEEP_REQUEST_H
#define _SYSTEM_R5_SLEEP_REQUEST_H


#include <SupportDefs.h>


enum {
	R5_SLEEP_CHECK	= 0,
		// can the computer sleep now? B_OK, or an error and the reason
	R5_SLEEP_ENTER	= 1,
		// sleep. Returns after the wake, or when the sleep did not happen.
		// The reason then names the step or the driver. After a wake it names
		// the first device that did not come back, or is empty.
	R5_SLEEP_ALLOW	= 2,
		// an administrator turned sleep on again after a failed wake
	R5_SLEEP_IS_S0IX	= 3,
		// 1 when the computer's sleep is suspend to idle: no firmware turns
		// the devices off then, so the screens have to go off before it. 0
		// with S3, and when sleep is off
	R5_SLEEP_RESTART	= 4,
		// The screens do not come back, although their driver tried it twice:
		// restart the computer. Only after R5_SLEEP_SCREENS_OFF of the same
		// team, or of one that no longer exists; once, and at most 90 seconds
		// after that call or after the R5_SLEEP_ENTER that followed. Else
		// B_NOT_ALLOWED. After the start sleep is off, and the reason of
		// R5_SLEEP_CHECK says what happened.
	R5_SLEEP_SCREENS_OFF	= 5,
		// The caller turns the screens off now, for a sleep. B_NOT_ALLOWED
		// when R5_SLEEP_IS_S0IX is 0
	R5_SLEEP_SCREENS_ON		= 6
		// they are on again, or never went off
};

#define R5_SLEEP_REASON_LENGTH	256


// What can wake the computer. For R5_SLEEP_ENTER only the R5_WAKE_CHOICES
// count, the ones that the Power page has a check box for: the buttons and the
// clock always wake it. Drivers report them with r5_sleep_note_wake().
enum {
	R5_WAKE_POWER_BUTTON	= 1 << 0,
	R5_WAKE_SLEEP_BUTTON	= 1 << 1,
	R5_WAKE_LID				= 1 << 2,
		// it was opened; a computer that sleeps with an open lid goes on
	R5_WAKE_KEYBOARD		= 1 << 3,
	R5_WAKE_CLOCK			= 1 << 4,
	R5_WAKE_POINTER			= 1 << 5
		// a mouse, a touchpad or a pointing stick
};

#define R5_WAKE_CHOICES	(R5_WAKE_LID | R5_WAKE_KEYBOARD | R5_WAKE_POINTER)


#endif	/* _SYSTEM_R5_SLEEP_REQUEST_H */
