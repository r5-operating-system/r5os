/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SCREEN_PLACES_H
#define R5_SCREEN_PLACES_H


// Display scaling, a scale per screen (docs/design/SCALING.md): from the
// places of the screens in pixels, as they are stored, to their places in
// logical units and back. For app_server and the Display page.


#include <math.h>

#include <Rect.h>


/*!	The scale, in percent, of a screen the person chose none for. It becomes
	the recommended one with this one switch (V8, docs/design/SCALING.md); until
	then (owner, 24 Dec 2026: after phase 3 and a stick) it is 100. app_server
	and the Display page both ask here, so Defaults and Revert follow it.
*/
static const bool kR5ScaleUseRecommended = false;

static inline int32
r5_scale_without_choice(int32 recommended)
{
	return kR5ScaleUseRecommended ? recommended : 100;
}


/*!	Where a screen begins along the edge it shares with a placed one, in
	logical units, from where it begins in pixels (0: both begin at the same
	height). Two screens can have scales of their own, so no single factor
	does it: edges that line up in pixels, at the top, at the bottom or end to
	end, line up in units too, and everything between moves evenly. While the
	screens share a piece of the edge in pixels they do in units.
	When the larger screen in pixels is not the larger one in units, the order
	of "at the top" and "at the bottom" turns around. Then only the tops line
	up, so a place never moves back and goes to units and back unchanged.
*/
static inline int32
r5_scale_edge_offset(int32 offset, int32 placed, int32 placedUnits,
	int32 size, int32 sizeUnits)
{
	if (offset <= -size)
		return offset + size - sizeUnits;
	if (offset >= placed)
		return offset - placed + placedUnits;

	int32 bottom = placed - size;
	int32 bottomUnits = placedUnits - sizeUnits;
	if ((bottom < 0) != (bottomUnits < 0) || (bottom > 0) != (bottomUnits > 0)) {
		bottom = 0;
		bottomUnits = 0;
	}
	int32 pixels[4] = { -size, min_c(bottom, 0), max_c(bottom, 0), placed };
	int32 units[4] = { -sizeUnits, min_c(bottomUnits, 0),
		max_c(bottomUnits, 0), placedUnits };
	int32 i = 0;
	while (i < 2 && offset > pixels[i + 1])
		i++;
	int32 result = units[i + 1];
	if (pixels[i + 1] > pixels[i]) {
		result = units[i] + (int32)floor((offset - pixels[i])
			* (double)(units[i + 1] - units[i]) / (pixels[i + 1] - pixels[i])
			+ 0.5);
	}
	if (result <= -sizeUnits)
		result = 1 - sizeUnits;
	if (result >= placedUnits)
		result = placedUnits - 1;
	return result;
}


/*!	The place in logical units of a screen of that many units, from its place
	in pixels (\a real): on the same side of the placed screen it touches, at
	the matching height. An invalid frame when they do not touch. \a _shared
	is how much of the edge they share. app_server calls it that way
	(VirtualScreen); the Display page the other way round, with units for
	pixels, to store the places in pixels.
*/
static inline BRect
r5_place_beside(const BRect& real, int32 width, int32 height,
	const BRect& placedReal, const BRect& placed, int32& _shared)
{
	int32 besideTop = (int32)(real.top - placedReal.top);
	int32 besideLeft = (int32)(real.left - placedReal.left);
	int32 sharedY = (int32)(min_c(real.bottom, placedReal.bottom)
		- max_c(real.top, placedReal.top)) + 1;
	int32 sharedX = (int32)(min_c(real.right, placedReal.right)
		- max_c(real.left, placedReal.left)) + 1;
	bool atLeft = real.right + 1 == placedReal.left;
	bool atRight = real.left == placedReal.right + 1;
	bool above = real.bottom + 1 == placedReal.top;
	bool below = real.top == placedReal.bottom + 1;

	int32 left;
	int32 top;
	if ((atLeft || atRight) && sharedY >= 0) {
		_shared = sharedY;
		left = (int32)(atLeft ? placed.left - width : placed.right + 1);
		top = (int32)placed.top + r5_scale_edge_offset(besideTop,
			placedReal.IntegerHeight() + 1, placed.IntegerHeight() + 1,
			real.IntegerHeight() + 1, height);
	} else if ((above || below) && sharedX >= 0) {
		_shared = sharedX;
		top = (int32)(above ? placed.top - height : placed.bottom + 1);
		left = (int32)placed.left + r5_scale_edge_offset(besideLeft,
			placedReal.IntegerWidth() + 1, placed.IntegerWidth() + 1,
			real.IntegerWidth() + 1, width);
	} else
		return BRect();
	return BRect(left, top, left + width - 1, top + height - 1);
}


#endif	// R5_SCREEN_PLACES_H
