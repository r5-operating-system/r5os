/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * Private to Tracker and the Settings Wallpaper page: the wallpaper on
 * every screen (issue #4747, docs/SETTINGS.md "Wallpaper"). Both read the
 * same be:bgndimginfo records and must place a picture the same way, so the
 * fits are computed here once. Not a public call.
 */
#ifndef _R5_WALLPAPER_H
#define _R5_WALLPAPER_H


#include <Rect.h>
#include <Screen.h>
#include <String.h>

#include "../graphics/r5_monitor_key.h"
#include "R5WallpaperFit.h"


// The picture R5 sets on a new Desktop (home-desktop.rdef, and
// AccountAdmin.cpp for a new account), with Fill on every screen: what
// Defaults on the Wallpaper page puts back.
#define R5_WALLPAPER_DEFAULT_PATH "/boot/system/data/artwork/r5-wallpaper.jpg"


namespace BPrivate {


// Fields R5 adds to each record of Tracker's be:bgndimginfo message. A
// Haiku program that does not know them skips them; when the Backgrounds
// program saves, it writes the records again without them (one picture on
// every screen, the fit back to its own four).
#define R5_BACKGROUND_FIT		"r5:bgndimginfofit"
	// int32, one of r5_wallpaper_fit
#define R5_BACKGROUND_SCREEN	"r5:bgndimginfoscreen"
	// string, the monitor key (r5_monitor_key()); missing or "" is every
	// screen


/*!	One screen of the desktop, in client coordinates (the main screen at
	(0, 0); docs/DISPLAY-CORE.md).
*/
struct r5_wallpaper_screen {
	int32		id;
	BRect		frame;
	bool		main;
	BString		key;
};


/*!	Every screen, the main screen first, in the order app_server gives
	them (the order the Display page numbers them in). Returns how many
	were written to \a screens, at most \a max.
*/
static inline int32
r5_wallpaper_screens(r5_wallpaper_screen* screens, int32 max)
{
	if (screens == NULL || max <= 0)
		return 0;
	BScreen screen(B_MAIN_SCREEN_ID);
	int32 count = 0;
	while (screen.IsValid() && count < max) {
		r5_wallpaper_screen& item = screens[count];
		item.id = count == 0 ? B_MAIN_SCREEN_ID.id : screen.ID().id;
		item.frame = screen.Frame();
		item.main = count == 0;
		item.key = "";
		monitor_info info;
		if (screen.GetMonitorInfo(&info) == B_OK) {
			char key[64];
			r5_monitor_key(&info, key, sizeof(key));
			item.key = key;
		}
		// A screen without monitor information still needs its own
		// record; app_server's screen id stands in for the key.
		if (item.key.Length() == 0)
			item.key.SetToFormat("screen-%" B_PRId32, screen.ID().id);
		count++;
		if (screen.SetToNext() != B_OK)
			break;
	}
	return count;
}


}	// namespace BPrivate


#endif	// _R5_WALLPAPER_H
