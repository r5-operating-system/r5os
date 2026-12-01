/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * Private to libbe: the screen under a point, for windows that open beside
 * a click or an item (menus, tool tips). Not a public call.
 */
#ifndef _R5_SCREEN_AT_H
#define _R5_SCREEN_AT_H


#include <Rect.h>
#include <Screen.h>
#include <Window.h>


namespace BPrivate {


/*!	The frame of the screen that holds \a where, in screen coordinates (the
	main screen is at (0, 0), a screen left of or above it is negative;
	docs/DISPLAY-CORE.md). \a where on no screen: the frame of the screen of
	\a window (BScreen(window)). With one screen this is that screen's frame.
*/
static inline BRect
r5_screen_frame_at(BPoint where, BWindow* window)
{
	BScreen screen(B_MAIN_SCREEN_ID);
	// The limit only stops a list that would not end.
	for (int32 i = 0; i < 16 && screen.IsValid(); i++) {
		BRect frame = screen.Frame();
		if (frame.Contains(where))
			return frame;
		if (screen.SetToNext() != B_OK)
			break;
	}
	return BScreen(window).Frame();
}


}	// namespace BPrivate


#endif	// _R5_SCREEN_AT_H
