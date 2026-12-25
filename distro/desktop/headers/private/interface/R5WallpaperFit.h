/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Where a wallpaper goes on a screen, for Tracker, the Settings Wallpaper
 * page (both through R5Wallpaper.h) and app_server, which works the same
 * place out in the pixels of a scaled screen. No BScreen here: app_server
 * has a Screen.h of its own.
 */
#ifndef _R5_WALLPAPER_FIT_H
#define _R5_WALLPAPER_FIT_H


#include <Rect.h>

#include <math.h>


namespace BPrivate {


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


}	// namespace BPrivate


#endif	// _R5_WALLPAPER_FIT_H
