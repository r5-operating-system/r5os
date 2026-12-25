/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Display scaling, a scale per screen (docs/design/SCALING.md): where the
 * pointer goes when it moves over the edge of a screen.
 *
 * The pointer moves in pixels. Two screens of the same height in pixels can
 * have different heights in logical units, and windows go from one to the
 * other in units. So does the pointer: it leaves a screen at the unit where a
 * window would, and comes in at that unit of the next one.
 */
#ifndef R5_POINTER_MOVE_H
#define R5_POINTER_MOVE_H


#include <math.h>

#include <Rect.h>


/*!	One axis of a point in pixels, in the units of its screen. Past the last
	pixel is past the last unit, also where the screen ends in the middle of
	one: the pointer would stay at such an edge otherwise.
*/
static inline float
r5_pointer_to_units(float pixel, float first, float last, float firstUnit,
	float lastUnit, float scale)
{
	if (pixel > last)
		return lastUnit + 1 + (pixel - last - 1) / scale;
	return firstUnit + (pixel - first) / scale;
}


static inline float
r5_pointer_to_pixels(float unit, float firstUnit, float first, float last,
	float scale)
{
	float pixel = floorf(first + (unit - firstUnit) * scale);
	return pixel < first ? first : (pixel > last ? last : pixel);
}


/*!	The pixel the pointer goes to when it moves from \a from to \a to. The same
	as \a to on one screen, or when all screens have one scale; the nearest
	place on a screen where there is none.
	\a frames are the screens in pixels, \a logical in units.
*/
static inline BPoint
r5_move_pointer(const BRect* frames, const BRect* logical,
	const float* scales, int32 count, BPoint from, BPoint to)
{
	int32 home = -1;
	bool same = true;
	for (int32 i = 0; i < count; i++) {
		same = same && scales[i] == scales[0];
		if (home < 0 && frames[i].Contains(from))
			home = i;
	}
	if (same || home < 0 || frames[home].Contains(to))
		return to;

	const BRect& frame = frames[home];
	const BRect& units = logical[home];
	BPoint point(
		r5_pointer_to_units(to.x, frame.left, frame.right, units.left,
			units.right, scales[home]),
		r5_pointer_to_units(to.y, frame.top, frame.bottom, units.top,
			units.bottom, scales[home]));

	int32 best = home;
	float bestDistance = -1;
	for (int32 i = 0; i < count; i++) {
		// a screen has all of its last unit
		const BRect& next = logical[i];
		float x = point.x < next.left ? next.left - point.x
			: (point.x >= next.right + 1 ? point.x - next.right : 0);
		float y = point.y < next.top ? next.top - point.y
			: (point.y >= next.bottom + 1 ? point.y - next.bottom : 0);
		float distance = x * x + y * y;
		if (bestDistance < 0 || distance < bestDistance) {
			best = i;
			bestDistance = distance;
		}
	}
	return BPoint(
		r5_pointer_to_pixels(point.x, logical[best].left, frames[best].left,
			frames[best].right, scales[best]),
		r5_pointer_to_pixels(point.y, logical[best].top, frames[best].top,
			frames[best].bottom, scales[best]));
}


#endif	// R5_POINTER_MOVE_H
