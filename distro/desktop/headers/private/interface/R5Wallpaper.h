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

#include <math.h>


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


// The first four are Haiku's own modes (B_BACKGROUND_MODE_*), so a record
// written by Haiku reads the same. The fit is the same for every screen;
// Span puts one picture across the rectangle around all screens.
enum r5_wallpaper_fit {
	R5_WALLPAPER_MANUAL		= 0,	// at the stored offset, own size
	R5_WALLPAPER_CENTER		= 1,	// in the middle, own size
	R5_WALLPAPER_FILL		= 2,	// covers the screen, edges cropped
	R5_WALLPAPER_TILE		= 3,	// repeated
	R5_WALLPAPER_FIT		= 4,	// whole picture, bars of the desktop colour
	R5_WALLPAPER_STRETCH	= 5,	// covers the screen, shape not kept
	R5_WALLPAPER_SPAN		= 6		// one picture over all screens, cropped
};


/*!	The Haiku mode written next to an R5 fit, for programs that only know
	B_BACKGROUND_MODE: Fit, Stretch and Span become Haiku's scaled mode.
*/
static inline int32
r5_wallpaper_haiku_mode(int32 fit)
{
	if (fit >= R5_WALLPAPER_MANUAL && fit <= R5_WALLPAPER_TILE)
		return fit;
	return R5_WALLPAPER_FILL;
}


static inline bool
r5_wallpaper_valid_fit(int32 fit)
{
	return fit >= R5_WALLPAPER_MANUAL && fit <= R5_WALLPAPER_SPAN;
}


/*!	Where a picture of \a picture's size goes for the fit \a fit in
	\a area (a screen, or for Span the rectangle around all screens), in
	the coordinates of \a area. For Tile it is the first tile; Haiku's
	desktop starts the tiles in the middle, and so does this. \a offset is
	the Manual place from the top left of \a area.
*/
static inline BRect
r5_wallpaper_destination(BRect picture, BRect area, int32 fit,
	BPoint offset)
{
	float pictureWidth = picture.Width() + 1;
	float pictureHeight = picture.Height() + 1;
	float areaWidth = area.Width() + 1;
	float areaHeight = area.Height() + 1;
	if (pictureWidth < 1 || pictureHeight < 1 || areaWidth < 1
		|| areaHeight < 1)
		return area;

	switch (fit) {
		case R5_WALLPAPER_STRETCH:
			return area;

		case R5_WALLPAPER_FILL:
		case R5_WALLPAPER_SPAN:
		case R5_WALLPAPER_FIT:
		{
			float scaleX = areaWidth / pictureWidth;
			float scaleY = areaHeight / pictureHeight;
			float scale = fit == R5_WALLPAPER_FIT
				? fminf(scaleX, scaleY) : fmaxf(scaleX, scaleY);
			float width = pictureWidth * scale;
			float height = pictureHeight * scale;
			float left = area.left + floorf((areaWidth - width) / 2);
			float top = area.top + floorf((areaHeight - height) / 2);
			return BRect(left, top, left + ceilf(width) - 1,
				top + ceilf(height) - 1);
		}

		case R5_WALLPAPER_CENTER:
		case R5_WALLPAPER_TILE:
		{
			float left = area.left + floorf((areaWidth - pictureWidth) / 2);
			float top = area.top + floorf((areaHeight - pictureHeight) / 2);
			return BRect(left, top, left + pictureWidth - 1,
				top + pictureHeight - 1);
		}

		case R5_WALLPAPER_MANUAL:
		default:
			return BRect(area.left + offset.x, area.top + offset.y,
				area.left + offset.x + pictureWidth - 1,
				area.top + offset.y + pictureHeight - 1);
	}
}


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
