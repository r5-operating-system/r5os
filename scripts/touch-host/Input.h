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
#define B_PINCH_CHANGED		'_PNC'
#define B_TOUCH_CHANGED		'_TCH'
enum {
	B_TOUCH_PHASE_BEGAN			= 1,
	B_TOUCH_PHASE_MOVED			= 2,
	B_TOUCH_PHASE_STATIONARY	= 3,
	B_TOUCH_PHASE_ENDED			= 4,
	B_TOUCH_PHASE_CANCELED		= 5
};


#endif	// TOUCH_HOST_INPUT_H
