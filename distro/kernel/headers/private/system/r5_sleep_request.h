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
	R5_SLEEP_ALLOW	= 2
		// an administrator turned sleep on again after a failed wake
};

#define R5_SLEEP_REASON_LENGTH	256


#endif	/* _SYSTEM_R5_SLEEP_REQUEST_H */
