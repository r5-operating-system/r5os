/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Which screen a touch screen belongs to (docs/design/TOUCH.md, section 2).
 * Its own file so that the host test can run it.
 */
#ifndef R5_TOUCH_SCREEN_PLACE_H
#define R5_TOUCH_SCREEN_PLACE_H


#include <string.h>

#include <Point.h>
#include <Rect.h>

#include <touchscreen_settings.h>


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
	char	key[64];
		// r5_monitor_key(), "" for a screen without one
};


// r5_find_touch_screen(): no screen shows what is under this glass
const int32 R5_TOUCH_NO_SCREEN = -2;


/*!	The index of the screen, -1 for the main screen when no screen is known,
	or R5_TOUCH_NO_SCREEN.

	A touch screen that is part of the computer belongs to the built-in
	screen. When every screen is known to be another one, the panel is off
	and the finger points at nothing. Any other touch screen belongs to the
	screen that was chosen for it ("chosen", its key, or NULL). While that one
	is not there, or when none was chosen, it is the screen of its size, the
	main one first.
*/
inline int32
r5_find_touch_screen(const r5_touch_screen_info* screens, int32 count,
	BRect mainFrame, bool builtIn, BPoint size, const char* chosen)
{
	if (!builtIn && chosen != NULL && chosen[0] != '\0') {
		for (int32 i = 0; i < count; i++) {
			if (strcmp(screens[i].key, chosen) == 0)
				return i;
		}
	}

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
