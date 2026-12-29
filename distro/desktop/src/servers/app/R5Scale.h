/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Display scaling (docs/design/SCALING.md): from the logical units
 * programs, windows and decorators use to the pixels of the screen, and back.
 *
 * A map belongs to one window or one screen. Its anchor is a whole logical
 * point (a window's left top corner) that lies on a whole pixel, so the
 * drawing of a window does not depend on where the window is, and a window
 * that moves keeps its pixels.
 *
 * A rectangle is mapped by its edges: the right edge of a rectangle and the
 * left edge of the one next to it are the same number, so rectangles that
 * touch in logical units touch in pixels, without a gap and without overlap.
 *
 * At a scale of 1 the anchor maps to itself (r5_scale_map::IsIdentity()),
 * and every function here returns what it was given.
 */
#ifndef R5_SCALE_H
#define R5_SCALE_H


#include <math.h>

#include <Rect.h>
#include <Region.h>


struct r5_scale_map {
	float	scale;
	int32	left;
	int32	top;
	int32	realLeft;
	int32	realTop;

	r5_scale_map()
		:
		scale(1.0f),
		left(0),
		top(0),
		realLeft(0),
		realTop(0)
	{
	}

	bool IsIdentity() const
	{
		return scale == 1.0f && left == realLeft && top == realTop;
	}

	bool operator==(const r5_scale_map& other) const
	{
		return scale == other.scale && left == other.left && top == other.top
			&& realLeft == other.realLeft && realTop == other.realTop;
	}

	bool operator!=(const r5_scale_map& other) const
	{
		return !(*this == other);
	}

	// A factor that is not whole: the bitmap filter (V7) and the scroll
	// depend on it.
	bool IsFractional() const
	{
		return scale != floorf(scale);
	}

	// A length (a shadow's radius, a corner), at least 1 when it was.
	int32 Length(int32 length) const
	{
		return (int32)floor(length * (double)scale + 0.5);
	}

	// Without rounding.
	double ExactX(double x) const
	{
		return realLeft + (x - left) * scale;
	}

	double ExactY(double y) const
	{
		return realTop + (y - top) * scale;
	}

	// The pixel edge at a logical edge. floor(+ 0.5), not round(): the same
	// step on both sides of the anchor.
	int32 EdgeX(double x) const
	{
		return realLeft + (int32)floor((x - left) * scale + 0.5);
	}

	int32 EdgeY(double y) const
	{
		return realTop + (int32)floor((y - top) * scale + 0.5);
	}

	clipping_rect ToReal(const clipping_rect& r) const
	{
		if (IsIdentity())
			return r;
		clipping_rect real;
		real.left = EdgeX(r.left);
		real.top = EdgeY(r.top);
		real.right = EdgeX((double)r.right + 1) - 1;
		real.bottom = EdgeY((double)r.bottom + 1) - 1;
		return real;
	}

	BRect ToReal(const BRect& r) const
	{
		if (IsIdentity() || !r.IsValid())
			return r;
		return BRect(EdgeX(r.left), EdgeY(r.top),
			EdgeX((double)r.right + 1) - 1, EdgeY((double)r.bottom + 1) - 1);
	}

	void ToReal(BRegion& region) const
	{
		if (IsIdentity())
			return;
		BRegion real;
		for (int32 i = 0; i < region.CountRects(); i++)
			real.Include(ToReal(region.RectAtInt(i)));
		region = real;
	}

	// Whether a move by this logical distance is a whole number of pixels:
	// only then can pixels be copied instead of drawn again.
	bool IsWhole(int32 distance) const
	{
		double real = distance * (double)scale;
		return real == floor(real);
	}

	// The whole logical unit a pixel lies in.
	int32 FromRealX(double x) const
	{
		return left + (int32)floor((x - realLeft) / scale);
	}

	int32 FromRealY(double y) const
	{
		return top + (int32)floor((y - realTop) / scale);
	}

	// The logical unit a pixel belongs to: the exact inverse of the edges
	// above. A click is only in what is drawn there when both use one map.
	int32 UnitX(int32 pixel) const
	{
		if (IsIdentity())
			return pixel;
		return left + (int32)ceil((pixel - realLeft + 0.5) / scale) - 1;
	}

	int32 UnitY(int32 pixel) const
	{
		if (IsIdentity())
			return pixel;
		return top + (int32)ceil((pixel - realTop + 0.5) / scale) - 1;
	}

	// Every logical unit that has a pixel of the rectangle.
	clipping_rect FromReal(const clipping_rect& r) const
	{
		if (IsIdentity())
			return r;
		// an edge can round half a pixel away from its exact place
		clipping_rect logical;
		logical.left = FromRealX(r.left - 0.5);
		logical.top = FromRealY(r.top - 0.5);
		logical.right = FromRealX(r.right + 1.5);
		logical.bottom = FromRealY(r.bottom + 1.5);
		return logical;
	}
};


// The number of logical units a screen of that many pixels has: up, so the
// last pixels belong to a unit as well (1920 at 175 % is 1097.14: 1098).
static inline int32
r5_scale_logical_size(int32 pixels, float scale)
{
	if (scale == 1.0f)
		return pixels;
	return (int32)ceil(pixels / (double)scale);
}


/*!	The rectangle \a all around several screens, in units, as pixels for the
	screen \a frame with the pixels \a real and the grid \a grid. Where it ends
	with the screen it ends with the screen's pixels: a unit there can have
	fewer pixels than the others.
*/
static inline BRect
r5_scale_span(const BRect& all, const BRect& frame, const BRect& real,
	const r5_scale_map& grid)
{
	BRect span = grid.ToReal(all);
	if (all.left == frame.left)
		span.left = real.left;
	if (all.top == frame.top)
		span.top = real.top;
	if (all.right == frame.right)
		span.right = real.right;
	if (all.bottom == frame.bottom)
		span.bottom = real.bottom;
	return span;
}


/*!	The pixels of the screen \a target that belong to \a part, units of a
	screen with the pixels \a real and the grid \a grid. With as many pixels on
	both it is the same place; else all of one screen is all of the other.
	Parts that touch stay together.
*/
static inline BRect
r5_scale_onto(const BRect& part, const r5_scale_map& grid, const BRect& real,
	const BRect& target)
{
	const double width = (double)real.right - real.left + 1;
	const double height = (double)real.bottom - real.top + 1;
	const double toX = ((double)target.right - target.left + 1) / width;
	const double toY = ((double)target.bottom - target.top + 1) / height;
	// the last unit can reach past the last pixel
	double left = min_c(max_c(grid.EdgeX(part.left) - real.left, 0), width);
	double top = min_c(max_c(grid.EdgeY(part.top) - real.top, 0), height);
	double right = min_c(max_c(grid.EdgeX((double)part.right + 1) - real.left,
		0), width);
	double bottom = min_c(max_c(grid.EdgeY((double)part.bottom + 1) - real.top,
		0), height);
	return BRect(target.left + floor(left * toX + 0.5),
		target.top + floor(top * toY + 0.5),
		target.left + floor(right * toX + 0.5) - 1,
		target.top + floor(bottom * toY + 0.5) - 1);
}


// Whether everything on a screen is at its own pixels on the grid of another
// one: its first unit starts at its first pixel.
static inline bool
r5_scale_same_grid(const r5_scale_map& grid, const r5_scale_map& screen)
{
	return grid.scale == screen.scale
		&& grid.EdgeX(screen.left) == screen.realLeft
		&& grid.EdgeY(screen.top) == screen.realTop;
}


// The steps of the design (V4), in percent.
static const int32 kR5ScaleSteps[] = { 100, 125, 150, 175, 200, 250, 300 };
static const int32 kR5ScaleStepCount
	= sizeof(kR5ScaleSteps) / sizeof(kR5ScaleSteps[0]);

// A step is offered while the smallest Settings window fits on the screen
// (owner, 24 Dec 2026): 910 by 560 (SetSizeLimits() in SettingsWindow.cpp),
// with a border of 5 units on every side and a tab of 21.
static const int32 kR5ScaleMinWidth = 911 + 2 * 5;
static const int32 kR5ScaleMinHeight = 561 + 2 * 5 + 21;


static inline bool
r5_scale_is_step(int32 percent)
{
	for (int32 i = 0; i < kR5ScaleStepCount; i++) {
		if (kR5ScaleSteps[i] == percent)
			return true;
	}
	return false;
}


// Whether a screen of that many pixels may have the step. 100 % always.
static inline bool
r5_scale_fits(int32 width, int32 height, int32 percent)
{
	if (percent <= 100)
		return true;
	return r5_scale_logical_size(width, percent / 100.0f) >= kR5ScaleMinWidth
		&& r5_scale_logical_size(height, percent / 100.0f)
			>= kR5ScaleMinHeight;
}


// The largest step up to percent that fits: a chosen step stays stored when
// the screen gets a smaller mode, and comes back with the larger one.
static inline int32
r5_scale_largest_fit(int32 width, int32 height, int32 percent)
{
	int32 best = 100;
	for (int32 i = 0; i < kR5ScaleStepCount; i++) {
		if (kR5ScaleSteps[i] <= percent
			&& r5_scale_fits(width, height, kR5ScaleSteps[i]))
			best = kR5ScaleSteps[i];
	}
	return best;
}


// The recommendation aims at this many logical pixels per inch (owner, 25 Dec
// 2026: 125 % is enough on a 14 inch screen of 1920x1080). From 120.5 to 125.5
// that is so from 13.3 to 15.6 inch; 123 is in the middle.
static const float kR5ScaleRecommendedDensity = 123.0f;
// Some televisions give their shape as their size (16 by 9 cm).
static const float kR5ScaleSmallestDiagonal = 8.0f;


/*!	The recommended step for a screen of that many pixels and centimeters
	(monitor_info): nearest to kR5ScaleRecommendedDensity. 100 when the size
	is not known.
*/
static inline int32
r5_scale_recommended(int32 width, int32 height, float cmWidth, float cmHeight)
{
	if (width <= 0 || height <= 0 || !(cmWidth > 0) || !(cmHeight > 0))
		return 100;
	double inches = sqrt((double)cmWidth * cmWidth
		+ (double)cmHeight * cmHeight) / 2.54;
	if (inches < kR5ScaleSmallestDiagonal)
		return 100;
	double wanted = sqrt((double)width * width + (double)height * height)
		/ inches / kR5ScaleRecommendedDensity * 100;
	int32 best = 0;
	for (int32 i = 1; i < kR5ScaleStepCount; i++) {
		if (fabs(kR5ScaleSteps[i] - wanted)
				< fabs(kR5ScaleSteps[best] - wanted))
			best = i;
	}
	return r5_scale_largest_fit(width, height, kR5ScaleSteps[best]);
}


// The spare edge pixel (owner, 24 Dec 2026). Two windows that touch in units
// are drawn on grids of their own, so a pixel between them can be nobody's.
// On the grid of the screen it belongs to one of the two; the compositor
// shows that window's last pixel there once more.
struct r5_seam {
	BRegion	area;
	// the pixel of area at (a, b) is the one at (a - x, b - y) again
	int32	x;
	int32	y;

	BRegion Source() const
	{
		BRegion source(area);
		source.OffsetBy(-x, -y);
		return source;
	}
};


/*!	The pixels a window shows once more in the direction \a seam.x, seam.y
	(-1, 0 or 1) because another window begins there; true when there are any.
	All regions are in pixels. A grid is what a window has on the grid of the
	screen, a shape what it draws, and \a source the part of its shape that
	may be shown twice (not the arc of a round corner).
*/
static inline bool
r5_find_seam(const BRegion& grid, const BRegion& shape, const BRegion& source,
	const BRegion& otherGrid, const BRegion& otherShape, r5_seam& seam)
{
	seam.area = grid;
	seam.area.Exclude(&shape);
	if (seam.area.CountRects() == 0)
		return false;
	BRegion shifted(source);
	shifted.OffsetBy(seam.x, seam.y);
	seam.area.IntersectWith(&shifted);
	shifted = otherGrid;
	shifted.OffsetBy(-seam.x, -seam.y);
	seam.area.IntersectWith(&shifted);
	seam.area.Exclude(&otherGrid);
	seam.area.Exclude(&otherShape);
	return seam.area.CountRects() > 0;
}


#endif	// R5_SCALE_H
