/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Which screen a touch screen belongs to (docs/design/TOUCH.md, section 2).
 * Its own file so that the host test can run it.
 */
#ifndef R5_TOUCH_SCREEN_PLACE_H
#define R5_TOUCH_SCREEN_PLACE_H


#include <math.h>

#include <Point.h>
#include <Rect.h>


// "be:screen_built_in" of app_server
enum {
	R5_BUILT_IN_UNKNOWN	= -1,
		// the graphics driver does not say what the screen is connected to
	R5_BUILT_IN_NO		= 0,
	R5_BUILT_IN_YES		= 1
};

struct r5_touch_screen_info {
	BRect	frame;
	int32	builtIn;
	BPoint	size;
		// in millimeters, 0 when not known
};


// r5_find_touch_screen(): no screen shows what is under this glass
const int32 R5_TOUCH_NO_SCREEN = -2;


/*!	A monitor gives its size in whole centimeters or millimeters, and the
	glass is a little larger or smaller than the picture.
*/
inline bool
r5_touch_same_size(BPoint screen, BPoint glass)
{
	const float kPlay = 0.06f;
	return screen.x > 0 && screen.y > 0 && glass.x > 0 && glass.y > 0
		&& fabsf(screen.x - glass.x) <= max_c(10.0f, glass.x * kPlay)
		&& fabsf(screen.y - glass.y) <= max_c(10.0f, glass.y * kPlay);
}


/*!	The index of the screen, -1 for the main screen when no screen is known,
	or R5_TOUCH_NO_SCREEN.

	A touch screen that is part of the computer belongs to the built-in
	screen. When every screen is known to be another one, the panel is off
	and the finger points at nothing. Any other touch screen belongs to the
	screen of its size, the main one first.
*/
inline int32
r5_find_touch_screen(const r5_touch_screen_info* screens, int32 count,
	BRect mainFrame, bool builtIn, BPoint size)
{
	int32 main = -1;
	int32 sameSize = -1;
	bool unknown = count == 0;
	for (int32 i = 0; i < count; i++) {
		if (screens[i].frame == mainFrame)
			main = i;
		if (screens[i].builtIn == R5_BUILT_IN_YES && builtIn)
			return i;
		if (screens[i].builtIn == R5_BUILT_IN_UNKNOWN)
			unknown = true;
		if (r5_touch_same_size(screens[i].size, size)
			&& screens[i].builtIn != (builtIn ? R5_BUILT_IN_NO
				: R5_BUILT_IN_YES)
			&& (sameSize < 0 || main == i)) {
			sameSize = i;
		}
	}

	if (builtIn && !unknown)
		return R5_TOUCH_NO_SCREEN;
	return sameSize >= 0 ? sameSize : main;
}


#endif	// R5_TOUCH_SCREEN_PLACE_H
