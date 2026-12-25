/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host stand-in, see HostKits.h. The phases are those of Input.h.
 */
#ifndef TOUCH_HOST_INPUT_H
#define TOUCH_HOST_INPUT_H


#include "HostKits.h"


enum { B_TABLET_POINTING_DEVICE = 3 };
enum {
	B_WHEEL_PHASE_NONE		= 0,
	B_WHEEL_PHASE_BEGAN		= 1,
	B_WHEEL_PHASE_CHANGED	= 2,
	B_WHEEL_PHASE_ENDED		= 3
};


#endif	// TOUCH_HOST_INPUT_H
