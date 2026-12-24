/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef WINDOW_OUTLINE_H
#define WINDOW_OUTLINE_H


/*!	The round outline of a window (docs/APP-SERVER-COMPOSITOR.md, "The window
	outline"). A window's outline is a few rectangles with a radius per
	corner: from its decorator (Decorator::GetOutline(), decorator ABI 2) or,
	for a program's own window, from set_window_corner_radius() in libr5ui.

	From it come these regions in screen coordinates:
	- cut: the corner pixels that are not part of the window. They leave the
	  window's full region and its content region, so the windows and the
	  desktop behind draw there, in the CPU mode and in the GPU mode.
	- edge: the pixels the arc crosses (GPU mode only). They stay in the
	  window but do not hide what lies behind: the compositor blends them.
	- area: every pixel of the window inside a corner's square (GPU mode
	  only). The compositor draws these itself (effects mode 6, or mode 3
	  for glass): the window's pixel, the decorator's edge line
	  (Decorator::GetEdgeLine()) carried round the arc, and the whole
	  blended over what lies behind by its coverage.
	- rim (CPU mode only): the window's outermost pixels along the stepped
	  arc, a 4-connected line. With a decorator edge line the window keeps
	  them out of its content and paints them in the line's colour, so the
	  line follows the stepped corner (step 1.5, 22 Nov 2026).
	In the CPU mode there is no edge and no area: a pixel more than half
	covered is the window's, the rest is cut (a stepped arc).

	One formula decides all of it, here and in effects.comp: a corner is a
	circle around an integer point. Inside a corner's square that circle is
	the signed distance of the rounded rectangle, d = distance - radius, and
	a pixel's coverage is clamp(0.5 - d, 0, 1). The edge line covers a pixel
	by clamp(d + width + 0.5, 0, 1): fully up to the outer edge, fading only
	inwards, so the content does not show through it.
*/


#include <math.h>

#include <Region.h>

#include "decorator/Decorator.h"


// The largest radius drawn; a larger one is drawn with this one.
#define R5_WINDOW_CORNER_MAX_RADIUS		64


struct window_corner {
	int32			centerX;	// the circle's centre, between pixels
	int32			centerY;
	int32			radius;
	clipping_rect	square;		// the radius x radius pixels of the corner
	int32			kind;		// 0 left top, 1 right top, 2 left bottom,
								// 3 right bottom
	int32			lined;		// carries the decorator's edge line: the
								// frame's corners (the first rectangle)
								// do, a tab's do not
};


struct window_outline {
	window_outline()
		:
		cornerCount(0)
	{
	}

	bool IsSquare() const { return cornerCount == 0; }

	void MakeSquare()
	{
		cornerCount = 0;
		cut.MakeEmpty();
		edge.MakeEmpty();
		area.MakeEmpty();
		rim.MakeEmpty();
	}

	int32				cornerCount;
	window_corner		corners[R5_WINDOW_OUTLINE_MAX_RECTS * 4];
	BRegion				cut;
	BRegion				edge;
	BRegion				area;
	BRegion				rim;
};


//! The share of pixel (x, y) that lies inside \a corner, 0 to 1.
static inline float
window_corner_coverage(const window_corner& corner, int32 x, int32 y)
{
	float dx = (float)x + 0.5f - (float)corner.centerX;
	float dy = (float)y + 0.5f - (float)corner.centerY;
	float coverage = (float)corner.radius + 0.5f - sqrtf(dx * dx + dy * dy);
	if (coverage < 0.0f)
		return 0.0f;
	if (coverage > 1.0f)
		return 1.0f;
	return coverage;
}


// Below this a pixel is outside, above 1 minus it inside (GPU mode).
static const float kWindowCornerEpsilon = 1.0f / 512.0f;


static inline void
window_outline_add_run(BRegion& region, int32 left, int32 right, int32 y)
{
	if (left > right)
		return;
	clipping_rect run;
	run.left = left;
	run.right = right;
	run.top = y;
	run.bottom = y;
	region.Include(run);
}


/*!	The corner of \a rect at \a kind (0 left top, 1 right top, 2 left bottom,
	3 right bottom) with \a radius, into \a corner. False for radius 0.
	\a maxRadius is in the units of \a rect (display scaling).
*/
static inline bool
window_outline_corner(const clipping_rect& rect, int32 kind, float radius,
	window_corner& corner, int32 maxRadius = R5_WINDOW_CORNER_MAX_RADIUS)
{
	int32 width = rect.right - rect.left + 1;
	int32 height = rect.bottom - rect.top + 1;
	int32 r = (int32)floorf(radius + 0.5f);
	if (r > maxRadius)
		r = maxRadius;
	if (r > width / 2)
		r = width / 2;
	if (r > height / 2)
		r = height / 2;
	if (r <= 0)
		return false;

	bool right = kind == 1 || kind == 3;
	bool bottom = kind >= 2;
	corner.radius = r;
	corner.kind = kind;
	corner.lined = true;
	corner.centerX = right ? rect.right + 1 - r : rect.left + r;
	corner.centerY = bottom ? rect.bottom + 1 - r : rect.top + r;
	corner.square.left = right ? rect.right - r + 1 : rect.left;
	corner.square.right = corner.square.left + r - 1;
	corner.square.top = bottom ? rect.bottom - r + 1 : rect.top;
	corner.square.bottom = corner.square.top + r - 1;
	return true;
}


static inline clipping_rect
window_outline_clipping_rect(const BRect& frame)
{
	clipping_rect rect;
	rect.left = (int32)floorf(frame.left);
	rect.top = (int32)floorf(frame.top);
	rect.right = (int32)floorf(frame.right);
	rect.bottom = (int32)floorf(frame.bottom);
	return rect;
}


/*!	CPU mode: whether pixel (x, y) of \a rect is the window's, with
	\a corner the corner whose square holds it (a pixel more than half
	covered). Outside the square every pixel of the rectangle is.
*/
static inline bool
window_outline_kept(const clipping_rect& rect, const window_corner& corner,
	int32 x, int32 y)
{
	if (x < rect.left || x > rect.right || y < rect.top || y > rect.bottom)
		return false;
	if (x < corner.square.left || x > corner.square.right
		|| y < corner.square.top || y > corner.square.bottom)
		return true;
	return window_corner_coverage(corner, x, y) >= 0.5f;
}


/*!	CPU mode: the outermost pixels of the stepped arc in \a corner's square,
	those with a neighbour (left, right, above, below) that is not the
	window's: a line without gaps along the steps.
*/
static inline void
window_outline_add_rim(const clipping_rect& rect, const window_corner& corner,
	BRegion& rim)
{
	for (int32 y = corner.square.top; y <= corner.square.bottom; y++) {
		for (int32 x = corner.square.left; x <= corner.square.right; x++) {
			if (!window_outline_kept(rect, corner, x, y))
				continue;
			if (!window_outline_kept(rect, corner, x - 1, y)
				|| !window_outline_kept(rect, corner, x + 1, y)
				|| !window_outline_kept(rect, corner, x, y - 1)
				|| !window_outline_kept(rect, corner, x, y + 1))
				window_outline_add_run(rim, x, x, y);
		}
	}
}


/*!	Builds \a outline from \a count rectangles. \a blended: the GPU mode,
	where the compositor blends the edge; otherwise the arc is stepped.
	A pixel cut by one rectangle but inside another stays.
	Display scaling: the compositor builds the outline from rectangles in
	pixels, with its own \a maxRadius. The logical outline of the same window
	then only says what the window need not draw; a unit that comes within
	\a slack of the arc stays drawn, because some of its pixels may show.
*/
static inline void
window_outline_build(const window_outline_rect* rects, int32 count,
	bool blended, window_outline& outline,
	int32 maxRadius = R5_WINDOW_CORNER_MAX_RADIUS, float slack = 0.0f)
{
	outline.MakeSquare();
	if (count > R5_WINDOW_OUTLINE_MAX_RECTS)
		count = R5_WINDOW_OUTLINE_MAX_RECTS;

	BRegion inside[R5_WINDOW_OUTLINE_MAX_RECTS];
	BRegion squares[R5_WINDOW_OUTLINE_MAX_RECTS];
	for (int32 i = 0; i < count; i++) {
		if (!rects[i].rect.IsValid())
			continue;
		clipping_rect rect = window_outline_clipping_rect(rects[i].rect);
		float radii[4] = { rects[i].leftTop, rects[i].rightTop,
			rects[i].leftBottom, rects[i].rightBottom };

		inside[i].Set(rect);
		for (int32 kind = 0; kind < 4; kind++) {
			window_corner corner;
			if (!window_outline_corner(rect, kind, radii[kind], corner,
					maxRadius))
				continue;
			// The edge line runs along the frame, the first rectangle; a
			// tab draws its own edge, if it has one (Default (R5 Modern),
			// 22 Nov 2026).
			corner.lined = i == 0;
			outline.corners[outline.cornerCount++] = corner;
			squares[i].Include(corner.square);
			if (!blended && corner.lined)
				window_outline_add_rim(rect, corner, outline.rim);
			bool right = kind == 1 || kind == 3;
			for (int32 y = corner.square.top; y <= corner.square.bottom;
					y++) {
				// From the outer side in: cut, then edge, then inside.
				int32 cutEnd = -1;
				int32 edgeEnd = -1;
				for (int32 step = 0; step < corner.radius; step++) {
					int32 x = right ? corner.square.right - step
						: corner.square.left + step;
					float coverage = window_corner_coverage(corner, x, y);
					bool outside = blended
						? coverage <= kWindowCornerEpsilon : coverage < 0.5f;
					if (outside && slack > 0.0f) {
						window_corner wider = corner;
						wider.radius += (int32)ceilf(slack);
						outside = window_corner_coverage(wider, x, y)
							<= kWindowCornerEpsilon;
					}
					bool partly = blended
						&& coverage < 1.0f - kWindowCornerEpsilon;
					if (outside)
						cutEnd = step;
					else if (partly)
						edgeEnd = step;
					else
						break;
				}
				int32 edgeStart = cutEnd + 1;
				if (edgeEnd < edgeStart)
					edgeEnd = edgeStart - 1;
				clipping_rect cut;
				clipping_rect edge;
				if (right) {
					cut.left = corner.square.right - cutEnd;
					cut.right = corner.square.right;
					edge.left = corner.square.right - edgeEnd;
					edge.right = corner.square.right - edgeStart;
				} else {
					cut.left = corner.square.left;
					cut.right = corner.square.left + cutEnd;
					edge.left = corner.square.left + edgeStart;
					edge.right = corner.square.left + edgeEnd;
				}
				window_outline_add_run(outline.cut, cut.left, cut.right, y);
				window_outline_add_run(outline.edge, edge.left, edge.right,
					y);
				BRegion row;
				window_outline_add_run(row, cut.left, cut.right, y);
				window_outline_add_run(row, edge.left, edge.right, y);
				inside[i].Exclude(&row);
			}
		}
	}

	// A corner pixel that lies inside another rectangle is that one's, and
	// is drawn as a plain pixel.
	BRegion solid;
	for (int32 i = 0; i < count; i++)
		solid.Include(&inside[i]);
	for (int32 i = 0; i < count && blended; i++) {
		BRegion others;
		for (int32 j = 0; j < count; j++) {
			if (j != i)
				others.Include(&inside[j]);
		}
		BRegion area(squares[i]);
		area.Exclude(&others);
		outline.area.Include(&area);
		// The edge line reaches into the frame's own pixels inside its arc;
		// where another rectangle lies behind the corner (Default (R5
		// Modern)'s tab card) those stay in the area too, so the line is as
		// wide as at the other corners (external review, 23 Nov 2026). The
		// pixels the arc does not fully cover stay the other rectangle's.
		if (i == 0) {
			BRegion own(squares[i]);
			own.IntersectWith(&inside[i]);
			outline.area.Include(&own);
		}
	}
	outline.edge.Exclude(&solid);
	outline.cut.Exclude(&solid);
	outline.cut.Exclude(&outline.edge);
	outline.area.Exclude(&outline.cut);
	outline.rim.Exclude(&outline.cut);
}


/*!	Input: the corner of the first rectangle (the frame) whose cut holds
	\a where, 0 to 3 as window_corner::kind; -1 when the point is not in a
	cut corner of the frame, or lies inside one of the other rectangles.
	Cut means less than half covered, in both modes (Default (R5 Modern):
	that wedge is the resize corner, 22 Nov 2026).
*/
static inline int32
window_outline_cut_corner(const window_outline_rect* rects, int32 count,
	BPoint where)
{
	if (count <= 0 || !rects[0].rect.IsValid())
		return -1;
	int32 x = (int32)floorf(where.x);
	int32 y = (int32)floorf(where.y);
	clipping_rect frame = window_outline_clipping_rect(rects[0].rect);
	if (x < frame.left || x > frame.right || y < frame.top
		|| y > frame.bottom)
		return -1;
	float radii[4] = { rects[0].leftTop, rects[0].rightTop,
		rects[0].leftBottom, rects[0].rightBottom };
	for (int32 kind = 0; kind < 4; kind++) {
		window_corner corner;
		if (!window_outline_corner(frame, kind, radii[kind], corner))
			continue;
		if (x < corner.square.left || x > corner.square.right
			|| y < corner.square.top || y > corner.square.bottom)
			continue;
		if (window_corner_coverage(corner, x, y) >= 0.5f)
			return -1;
		for (int32 i = 1; i < count && i < R5_WINDOW_OUTLINE_MAX_RECTS;
				i++) {
			if (!rects[i].rect.IsValid())
				continue;
			clipping_rect other = window_outline_clipping_rect(rects[i].rect);
			if (x >= other.left && x <= other.right && y >= other.top
				&& y <= other.bottom)
				return -1;
		}
		return kind;
	}
	return -1;
}


/*!	A window's outline, kept until its rectangles, radii or mode change, so
	the regions are built once and not at every clipping rebuild.
*/
struct window_outline_cache {
	window_outline_cache()
		:
		count(0),
		blended(false),
		scaled(false),
		valid(false)
	{
	}

	window_outline_rect	rects[R5_WINDOW_OUTLINE_MAX_RECTS];
	int32				count;
	bool				blended;
	bool				scaled;
	bool				valid;
	window_outline		outline;
};


//!	Whether two outlines come from the same rectangles and radii.
static inline bool
window_outline_rects_equal(const window_outline_rect* a,
	const window_outline_rect* b, int32 count)
{
	for (int32 i = 0; i < count; i++) {
		if (a[i].rect != b[i].rect || a[i].leftTop != b[i].leftTop
			|| a[i].rightTop != b[i].rightTop
			|| a[i].leftBottom != b[i].leftBottom
			|| a[i].rightBottom != b[i].rightBottom)
			return false;
	}
	return true;
}


#endif	// WINDOW_OUTLINE_H
