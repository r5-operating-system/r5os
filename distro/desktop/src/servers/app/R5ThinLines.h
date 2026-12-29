/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Lines of one unit on a screen whose scale is not whole (125, 150, 175 and
 * 250 %; docs/design/SCALING.md, "Lines of one width").
 *
 * A unit has one pixel more at some places than at others. A line of one unit
 * has the same width everywhere: the scale rounded down, at least one pixel.
 * Where its unit has more, a pixel is spare, and what touches the line gets
 * it. app_server sees loose drawing calls, so this class remembers the last
 * ones and gives each new shape its edges in pixels:
 *
 *  - A line lies at the left or top of its unit, or at the right or bottom
 *    when a line across ends there (the right and bottom of a frame).
 *  - A line or a fill that touches a line starts where that line ends.
 *  - A frame inside a frame, or a round shape inside one, stays in its place:
 *    the outer one is the colour of the background there (R5's fields), and
 *    gets its spare pixels back. So controls below each other stay aligned.
 *  - A round shape one unit inside the one drawn just before it leaves a ring
 *    of the width of a line, also round the corners: the two arcs have one
 *    centre. With two units all round it is twice the scale, rounded down.
 *  - A fill inside another fill, or inside a round rectangle, does the same
 *    side by side: one unit that is left at a side is a line there. So a
 *    square card, a fill in the colour of the line and a smaller one over it
 *    (r5ui_fill_framed()), has a line of one width.
 *  - A corner of at most three units counts in widths of a line, as it looks
 *    at 100 %. The square contents of a frame (a list in a scroll view) cover
 *    the inside of such an arc. With a larger one the frame would not close.
 *  - Three to five lines side by side where nothing was painted before (the
 *    frame of a Classic window): the first and the last ones keep the width
 *    of a line, the middle one gets all the spare pixels.
 *  - The spare pixel shows what was painted there before, or the colour of
 *    the fill that touches it. When neither is known the line covers it too,
 *    as it did without this class. So a pixel is never left unpainted; what
 *    touches the line afterwards still takes it.
 *
 * Only shapes of one view with the same clipping (SetClipping()) know each
 * other: an edge may move over its unit only where the clipping lets it
 * through. A fill that only grows towards a line of its view may have another
 * clipping, as nothing is left open then.
 *
 * Not used at a whole scale. The caller holds the lock of what it draws in.
 */
#ifndef R5_THIN_LINES_H
#define R5_THIN_LINES_H


#include "R5Scale.h"


// Left, top, right, bottom; right and bottom are edges, not the last unit
// or pixel.
struct r5_edges {
	int32	v[4];

	r5_edges()
	{
		v[0] = v[1] = v[2] = v[3] = 0;
	}

	r5_edges(int32 left, int32 top, int32 right, int32 bottom)
	{
		v[0] = left;
		v[1] = top;
		v[2] = right;
		v[3] = bottom;
	}

	int32 Size(int32 axis) const { return v[axis + 2] - v[axis]; }
	bool IsEmpty() const { return v[0] >= v[2] || v[1] >= v[3]; }

	clipping_rect Rect() const
	{
		clipping_rect rect;
		rect.left = v[0];
		rect.top = v[1];
		rect.right = v[2] - 1;
		rect.bottom = v[3] - 1;
		return rect;
	}
};


// The pixels of a shape: rects in the colour of the drawing call, and spare
// pixels in the colour of a fill beside a line.
struct r5_thin_pixels {
	r5_edges	rects[12];
	int32		count;
	r5_edges	spares[8];
	uint32		colors[8];
	int32		spareCount;

	r5_thin_pixels()
		:
		count(0),
		spareCount(0)
	{
	}

	void Add(const r5_edges& rect)
	{
		if (!rect.IsEmpty() && count < 12)
			rects[count++] = rect;
	}

	void AddSpare(const r5_edges& rect, uint32 color)
	{
		if (!rect.IsEmpty() && spareCount < 8) {
			spares[spareCount] = rect;
			colors[spareCount++] = color;
		}
	}
};


class R5ThinLines {
public:
	enum round_kind {
		kRoundRect,
		kEllipse
	};

	R5ThinLines()
		:
		fViewID(0),
		fClippingID(0),
		fOrder(0),
		fRoundKind(kRoundRect)
	{
		ForgetLines();
	}

	static int32 Width(float scale)
	{
		return max_c((int32)1, (int32)floorf(scale));
	}

	void SetMap(const r5_scale_map& map)
	{
		fMap = map;
		ForgetLines();
		fPainted = BRegion();
	}

	bool IsActive() const { return fMap.IsFractional(); }

	// What clips the drawing apart from what has to be drawn again: the view
	// and the clipping of the program.
	void SetClipping(uint64 view, uint64 clipping)
	{
		fViewID = view;
		fClippingID = view * 31 + clipping;
	}

	void ForgetLines()
	{
		fLineCount = 0;
		fFillCount = 0;
		fRoundValid = false;
		fRoundKnown = false;
	}

	// pixels
	void AddPainted(const BRegion& region)
	{
		fPainted.Include(&region);
		// lines are wide in what is forgotten, never wrong
		if (fPainted.CountRects() > kMaxPainted)
			fPainted = BRegion();
	}

	void RemovePainted(const BRegion& region) { fPainted.Exclude(&region); }

	void CopyPainted(const BRegion& from, int32 x, int32 y)
	{
		BRegion copied(from);
		copied.IntersectWith(&fPainted);
		BRegion to(from);
		to.OffsetBy(x, y);
		fPainted.Exclude(&to);
		copied.OffsetBy(x, y);
		AddPainted(copied);
	}

	/*!	Whether \a units is drawn as a line: one unit in one direction and at
		least three in the other. A point is not: programs build pictures of
		them.
	*/
	static bool IsLine(const r5_edges& units)
	{
		return (units.Size(0) == 1 && units.Size(1) >= kMinLength)
			|| (units.Size(1) == 1 && units.Size(0) >= kMinLength);
	}

	//! A line that comes later in the same line array.
	void Announce(const r5_edges& units)
	{
		if (!IsLine(units))
			return;
		item line;
		line.units = units;
		line.clipping = fClippingID;
		line.axis = units.Size(0) == 1 ? 0 : 1;
		line.announced = true;
		_Remember(line);
	}

	/*!	A line. \a strip is a rectangle that is filled: two of them side by
		side are an area (a gradient drawn in rows), and fill it. \a solid: it
		has the one colour \a color.
	*/
	void Line(const r5_edges& units, bool strip, bool solid, uint32 color,
		const BRegion* clipping, r5_thin_pixels& _pixels)
	{
		fRoundValid = false;
		item line;
		_PlaceLine(units, strip, kSideOfLines, line);
		line.solid = solid;
		line.color = color;
		r5_edges spare;
		_PlaceEnds(line, spare);
		if (_SpreadRun(line, _pixels)) {
			_pixels.Add(line.pixels);
			_Remember(line);
			return;
		}
		line.wide = _Spare(line, spare, clipping, _pixels);
		r5_edges drawn(line.pixels);
		if (line.wide)
			_Join(drawn, spare, line.axis);
		_pixels.Add(drawn);
		_Remember(line);
	}

	/*!	The outline of a rectangle, a pen of one unit. False when it is too
		small to have an inside. \a solid: it has the one colour \a color.
	*/
	bool Frame(const r5_edges& units, bool solid, uint32 color,
		const BRegion* clipping, r5_thin_pixels& _pixels)
	{
		if (units.Size(0) < kMinLength || units.Size(1) < kMinLength)
			return false;
		fRoundValid = false;
		item sides[4];
		r5_edges outer;
		r5_edges inner;
		_FillFrameAround(units, &_pixels);
		_PlaceFrame(units, sides, outer, inner);
		for (int32 i = 0; i < 4; i++) {
			sides[i].solid = solid;
			sides[i].color = color;
			r5_edges spare = _FrameSpare(units, outer, inner, i);
			sides[i].wide = _Spare(sides[i], spare, clipping, _pixels);
			if (sides[i].wide)
				inner.v[i] = spare.v[i ^ 2];
		}
		_AddRing(outer, inner, _pixels);
		for (int32 i = 0; i < 4; i++)
			_Remember(sides[i]);
		return true;
	}

	/*!	A filled rectangle. rects[0] is all of it; more are the spare pixels
		of lines that touch a part of a side, for a fill of one colour.
	*/
	void Fill(const r5_edges& units, bool solid, uint32 color,
		r5_thin_pixels& _pixels)
	{
		fRoundValid = false;
		r5_edges pixels = _Edges(units);
		_PlaceInside(units, pixels);
		_Touch(units, pixels, &_pixels);
		// the whole fill first
		r5_thin_pixels parts(_pixels);
		_pixels.count = 0;
		_pixels.Add(pixels);
		for (int32 i = 0; i < parts.count; i++)
			_pixels.Add(parts.rects[i]);

		_DropLines(units);
		if (units.Size(0) < kMinLength || units.Size(1) < kMinLength)
			return;
		item fill;
		fill.units = units;
		fill.pixels = pixels;
		fill.clipping = fClippingID;
		fill.solid = solid;
		fill.color = color;
		_RememberFill(fill);
	}

	//! Something without edges of its own is drawn over all of \a units.
	void Cover(const r5_edges& units)
	{
		fRoundValid = false;
		_DropLines(units);
		int32 kept = 0;
		for (int32 i = 0; i < fFillCount; i++) {
			if (!_Contains(units, fFills[i].units))
				fFills[kept++] = fFills[i];
		}
		fFillCount = kept;
		if (_Contains(units, fRound.units))
			fRoundKnown = false;
	}

	/*!	A filled rectangle with round corners, or a filled ellipse. \a radii
		are those of the corners in pixels, across and down; NULL for an
		ellipse.
	*/
	r5_edges Round(const r5_edges& units, round_kind kind, float* radii,
		r5_thin_pixels& _pixels)
	{
		_FillFrameAround(units, &_pixels);
		r5_edges pixels = _Edges(units);
		_Touch(units, pixels, NULL);
		// what it is drawn over has no spare pixels to give any more
		_DropLines(units);
		float given[2] = { 0, 0 };
		for (int32 i = 0; i < 2 && radii != NULL; i++) {
			given[i] = radii[i];
			radii[i] = _Radius(units, given[i], 0);
		}
		if (fRoundValid && fRoundKind == kind
			&& fRound.clipping == fClippingID) {
			const int32 ring = _Ring(fRound.units, units);
			if (ring == 1 || (ring == 2 && kind == kRoundRect)) {
				const int32 width = Width(ring * fMap.scale);
				r5_edges inside = _Inset(fRound.pixels, width);
				if (!inside.IsEmpty()) {
					pixels = inside;
					for (int32 i = 0; i < 2 && radii != NULL; i++) {
						float less = (fRoundGiven[i] - given[i]) / fMap.scale;
						if (given[i] > 0 && less > ring - 0.1f
							&& less < ring + 0.1f)
							radii[i] = max_c(0.0f, fRoundRadii[i] - width);
					}
				}
			}
		}
		for (int32 i = 0; i < 2; i++) {
			fRoundGiven[i] = given[i];
			fRoundRadii[i] = radii != NULL ? radii[i] : 0;
		}
		fRound.units = units;
		fRound.pixels = pixels;
		fRound.clipping = fClippingID;
		fRound.order = ++fOrder;
		fRoundKind = kind;
		fRoundValid = true;
		fRoundKnown = true;
		return pixels;
	}

	/*!	The outline of one: the pixels between \a _outer and \a _inner. False
		when it is too small. \a outerRadii and \a innerRadii as in Round().
	*/
	bool RoundFrame(const r5_edges& units, const BRegion* clipping,
		float* outerRadii, float* innerRadii, r5_edges& _outer,
		r5_edges& _inner)
	{
		if (units.Size(0) < kMinLength || units.Size(1) < kMinLength)
			return false;
		bool over = fRoundValid && fRound.clipping == fClippingID
			&& _Contains(fRound.units, units);
		fRoundValid = false;
		_DropFrame(units);
		item sides[4];
		_PlaceFrame(units, sides, _outer, _inner);
		for (int32 i = 0; i < 2 && outerRadii != NULL; i++) {
			if (outerRadii[i] <= 0)
				continue;
			outerRadii[i] = _Radius(units, outerRadii[i], 0.5f);
			innerRadii[i] = _InnerRadius(outerRadii[i]);
		}
		for (int32 i = 0; i < 4; i++) {
			r5_edges spare = _FrameSpare(units, _outer, _inner, i);
			// one shape, one colour: a spare pixel of another colour is not
			// drawn apart
			if (over || _IsUnder(sides[i], spare, clipping))
				continue;
			sides[i].wide = true;
			_inner.v[i] = spare.v[i ^ 2];
		}
		for (int32 i = 0; i < 4; i++) {
			sides[i].round = true;
			_Remember(sides[i]);
		}
		return true;
	}

private:
	enum {
		kMaxLines		= 64,
		kMaxFills		= 16,
		kMaxPainted		= 1024,
		kMinLength		= 3,
		// lines side by side get fewer pixels than their units have; more
		// than this and one of them is a pixel wider
		kMaxShift		= 2,
		// the same for fills inside each other: three rings are even
		kMaxInsideShift	= 3,
		// corners up to this many units are made of lines
		kSmallRadius	= 3,
		// lines side by side that share their spare pixels
		kMinRun			= 3,
		kMaxRun			= 5
	};
	enum line_side {
		kSideOfLines,
		kSideFirst,
		kSideLast
	};

	struct item {
		item()
			:
			view(0),
			clipping(0),
			order(0),
			axis(0),
			announced(false),
			strip(false),
			area(false),
			wide(false),
			last(false),
			frame(false),
			round(false),
			run(0),
			solid(false),
			color(0)
		{
		}

		r5_edges	units;
		r5_edges	pixels;
		uint64		view;
		uint64		clipping;
		// which was drawn first
		uint32		order;
		// the direction in which a line is one unit
		int32		axis;
		bool		announced;
		bool		strip;
		// one of several strips, with all pixels of its unit
		bool		area;
		// the spare pixel was painted in the colour of the line as well;
		// pixels does not have it
		bool		wide;
		// at the right or bottom of its unit
		bool		last;
		// a side of a frame; of one with round corners
		bool		frame;
		bool		round;
		// the place in a run of lines side by side on nothing, from 1; 0 for
		// a line on something
		int32		run;
		bool		solid;
		uint32		color;
	};

	/*!	A corner of at most kSmallRadius units, and \a more for the half of a
		pen, in widths of a line. Not when the shape is hardly larger than
		its corners: that is a dot or the end of a bar.
	*/
	float _Radius(const r5_edges& units, float radius, float more) const
	{
		const float inUnits = radius / fMap.scale;
		if (inUnits > kSmallRadius + more + 0.01f
			|| units.Size(0) <= 4 * inUnits || units.Size(1) <= 4 * inUnits)
			return radius;
		return inUnits * Width(fMap.scale);
	}

	//! The arc one line inside another one, round the same point.
	float _InnerRadius(float radius) const
	{
		return max_c(0.0f, radius - Width(fMap.scale));
	}

	int32 _Edge(int32 axis, int32 unit) const
	{
		return axis == 0 ? fMap.EdgeX(unit) : fMap.EdgeY(unit);
	}

	r5_edges _Edges(const r5_edges& units) const
	{
		return r5_edges(_Edge(0, units.v[0]), _Edge(1, units.v[1]),
			_Edge(0, units.v[2]), _Edge(1, units.v[3]));
	}

	static r5_edges _Inset(const r5_edges& pixels, int32 width)
	{
		return r5_edges(pixels.v[0] + width, pixels.v[1] + width,
			pixels.v[2] - width, pixels.v[3] - width);
	}

	//! How many units \a outer is larger at every side; 0 when they differ.
	static int32 _Ring(const r5_edges& outer, const r5_edges& inner)
	{
		const int32 ring = inner.v[0] - outer.v[0];
		if (ring <= 0 || inner.IsEmpty() || inner.v[1] - outer.v[1] != ring
			|| outer.v[2] - inner.v[2] != ring
			|| outer.v[3] - inner.v[3] != ring)
			return 0;
		return ring;
	}

	/*!	The sides of a fill inside the last one that is under all of it. What
		is left of that one at a side is a line when it is one unit, or two
		all round. Where a line was drawn since, _Touch() has the answer.
	*/
	void _PlaceInside(const r5_edges& units, r5_edges& _pixels) const
	{
		const item* outer = NULL;
		for (int32 i = fFillCount - 1; i >= 0 && outer == NULL; i--) {
			if (fFills[i].clipping == fClippingID
				&& _Contains(fFills[i].units, units))
				outer = fFills + i;
		}
		if (fRoundKnown && fRoundKind == kRoundRect
			&& fRound.clipping == fClippingID
			&& _Contains(fRound.units, units)
			&& (outer == NULL || fRound.order > outer->order))
			outer = &fRound;
		if (outer == NULL)
			return;

		const int32 ring = _Ring(outer->units, units);
		r5_edges inside(_pixels);
		for (int32 i = 0; i < 4; i++) {
			const int32 sign = i < 2 ? 1 : -1;
			const int32 left = (units.v[i] - outer->units.v[i]) * sign;
			if ((left > 1 && ring != 2) || _IsLineAt(units, i))
				continue;
			inside.v[i] = outer->pixels.v[i]
				+ (left == 0 ? 0 : sign * Width(left * fMap.scale));
			if ((_pixels.v[i] - inside.v[i]) * sign > kMaxInsideShift)
				inside.v[i] = _pixels.v[i] - sign * kMaxInsideShift;
		}
		if (!inside.IsEmpty())
			_pixels = inside;
	}

	//! Whether a line lies against side \a side of \a units, or a part of it.
	bool _IsLineAt(const r5_edges& units, int32 side) const
	{
		const int32 axis = side & 1;
		for (int32 i = 0; i < fLineCount; i++) {
			const item& line = fLines[i];
			if (line.axis == axis && !line.announced
				&& line.clipping == fClippingID
				&& line.units.v[side ^ 2] == units.v[side]
				&& _Overlap(line.units, units, 1 - axis))
				return true;
		}
		return false;
	}

	static bool _Contains(const r5_edges& a, const r5_edges& b)
	{
		return a.v[0] <= b.v[0] && a.v[1] <= b.v[1] && a.v[2] >= b.v[2]
			&& a.v[3] >= b.v[3];
	}

	static bool _Overlap(const r5_edges& a, const r5_edges& b, int32 axis)
	{
		return a.v[axis] < b.v[axis + 2] && b.v[axis] < a.v[axis + 2];
	}

	static void _Join(r5_edges& edges, const r5_edges& other, int32 axis)
	{
		edges.v[axis] = min_c(edges.v[axis], other.v[axis]);
		edges.v[axis + 2] = max_c(edges.v[axis + 2], other.v[axis + 2]);
	}

	//! The pixels of a line in the direction in which it is one unit.
	void _PlaceLine(const r5_edges& units, bool strip, line_side side,
		item& _line) const
	{
		const int32 axis = units.Size(0) == 1 ? 0 : 1;
		_PlaceLine(units, axis, strip, side, _line);
	}

	void _PlaceLine(const r5_edges& units, int32 axis, bool strip,
		line_side side, item& _line) const
	{
		const int32 along = 1 - axis;
		const int32 unit = units.v[axis];
		const int32 first = _Edge(axis, unit);
		const int32 last = _Edge(axis, unit + 1);
		const int32 width = Width(fMap.scale);

		_line.units = units;
		_line.pixels = _Edges(units);
		_line.clipping = fClippingID;
		_line.axis = axis;
		_line.strip = strip;
		_line.frame = side != kSideOfLines;

		int32& from = _line.pixels.v[axis];
		int32& to = _line.pixels.v[axis + 2];

		const item* before = NULL;
		const item* after = NULL;
		// a line on an area of strips is not beside its strips
		const bool onArea = !strip && _IsOnArea(units, axis);
		for (int32 i = fLineCount - 1; i >= 0; i--) {
			const item& other = fLines[i];
			if (other.announced || other.axis != axis
				|| other.clipping != fClippingID
				|| !_Overlap(other.units, units, along))
				continue;
			int32 place = other.units.v[axis];
			if (_line.frame && other.frame && place != unit)
				continue;
			if (other.strip && ((onArea && other.area)
					|| _IsCovered(other, units)))
				continue;
			if (place == unit && !other.area && before == NULL
				&& after == NULL) {
				// the same line again, or a part of it
				from = other.pixels.v[axis];
				to = other.pixels.v[axis + 2];
				_line.last = other.last;
				return;
			}
			if (place == unit - 1 && before == NULL)
				before = &other;
			else if (place == unit + 1 && after == NULL)
				after = &other;
		}

		if (strip && ((before != NULL && before->strip)
				|| (after != NULL && after->strip))) {
			_line.area = true;
			if (before != NULL)
				from = before->pixels.v[axis + 2];
			if (after != NULL)
				to = after->pixels.v[axis];
			if (from >= to) {
				from = first;
				to = last;
			}
			return;
		}

		if (before != NULL && after != NULL) {
			from = before->pixels.v[axis + 2];
			to = after->pixels.v[axis];
			if (from < to)
				return;
			from = first;
			to = last;
		}

		if (before != NULL) {
			from = before->pixels.v[axis + 2];
			to = from + width;
			if (last - to > kMaxShift)
				to++;
			return;
		}
		if (after != NULL) {
			to = after->pixels.v[axis];
			from = to - width;
			if (from - first > kMaxShift)
				from--;
			_line.last = true;
			return;
		}

		_line.last = side == kSideLast
			|| (side == kSideOfLines && _EndsAcross(units, axis));
		if (_line.last)
			from = last - width;
		else
			to = first + width;
	}

	bool _IsOnArea(const r5_edges& units, int32 axis) const
	{
		for (int32 i = fLineCount - 1; i >= 0; i--) {
			const item& other = fLines[i];
			if (other.area && other.axis == axis
				&& other.clipping == fClippingID
				&& other.units.v[axis] == units.v[axis]
				&& _Overlap(other.units, units, 1 - axis))
				return true;
		}
		return false;
	}

	//! Whether a fill was drawn over \a strip where a line at \a units is.
	bool _IsCovered(const item& strip, const r5_edges& units) const
	{
		for (int32 i = 0; i < fFillCount; i++) {
			if (fFills[i].order > strip.order
				&& fFills[i].clipping == fClippingID
				&& _Contains(fFills[i].units, units))
				return true;
		}
		return false;
	}

	/*!	Whether a line across ends in the unit of this one, as the top of a
		frame ends in its right side.
	*/
	bool _EndsAcross(const r5_edges& units, int32 axis) const
	{
		const int32 along = 1 - axis;
		const int32 unit = units.v[axis];
		for (int32 i = fLineCount - 1; i >= 0; i--) {
			const item& other = fLines[i];
			if (other.axis == axis || other.clipping != fClippingID
				|| other.units.v[along] > units.v[along + 2]
				|| other.units.v[along + 2] < units.v[along])
				continue;
			// a frame's lines can stop one unit before the corner
			if (other.units.v[axis + 2] == unit + 1
				|| (other.units.v[axis + 2] == unit
					&& _AtEnd(other.units, units, along)))
				return true;
			if (other.units.v[axis] == unit
				|| (other.units.v[axis] == unit + 1
					&& _AtEnd(other.units, units, along)))
				return false;
		}
		return false;
	}

	//! Whether the line \a across is at one of the ends of \a units.
	static bool _AtEnd(const r5_edges& across, const r5_edges& units,
		int32 along)
	{
		int32 place = across.v[along];
		return place == units.v[along] || place == units.v[along + 2] - 1
			|| place == units.v[along] - 1 || place == units.v[along + 2];
	}

	//! The ends of a line, against the lines across, and its spare pixels.
	void _PlaceEnds(item& line, r5_edges& _spare) const
	{
		const int32 axis = line.axis;
		const int32 along = 1 - axis;
		bool foundFirst = false;
		bool foundLast = false;
		for (int32 i = fLineCount - 1; i >= 0; i--) {
			const item& other = fLines[i];
			if (other.announced || other.axis == axis
				|| other.clipping != fClippingID
				|| other.units.v[axis] > line.units.v[axis + 2]
				|| other.units.v[axis + 2] < line.units.v[axis])
				continue;
			int32 place = other.units.v[along];
			if (!foundFirst && (place == line.units.v[along]
					|| place + 1 == line.units.v[along])) {
				line.pixels.v[along] = other.pixels.v[
					place == line.units.v[along] ? along : along + 2];
				foundFirst = true;
			}
			if (!foundLast && (place + 1 == line.units.v[along + 2]
					|| place == line.units.v[along + 2])) {
				line.pixels.v[along + 2] = other.pixels.v[
					place == line.units.v[along + 2] ? along : along + 2];
				foundLast = true;
			}
		}

		_spare = line.pixels;
		if (line.area) {
			_spare = r5_edges();
			return;
		}
		if (line.last) {
			_spare.v[axis] = _Edge(axis, line.units.v[axis]);
			_spare.v[axis + 2] = line.pixels.v[axis];
		} else {
			_spare.v[axis] = line.pixels.v[axis + 2];
			_spare.v[axis + 2] = _Edge(axis, line.units.v[axis + 2]);
		}
	}

	//! A line that is painted over is gone.
	void _DropLines(const r5_edges& units)
	{
		int32 kept = 0;
		for (int32 i = 0; i < fLineCount; i++) {
			if (!_Contains(units, fLines[i].units))
				fLines[kept++] = fLines[i];
		}
		fLineCount = kept;
	}

	//! The frames that an outline at \a units is drawn over.
	void _DropFrame(const r5_edges& units)
	{
		int32 kept = 0;
		for (int32 i = 0; i < fLineCount; i++) {
			const item& line = fLines[i];
			const int32 axis = line.axis;
			if (!line.frame || !_Contains(units, line.units)
				|| (line.units.v[axis] != units.v[axis]
					&& line.units.v[axis + 2] != units.v[axis + 2]))
				fLines[kept++] = line;
		}
		fLineCount = kept;
	}

	/*!	Lines side by side of which nobody else gets the spare pixels, as
		nothing was painted there: the frame of a window. The lines already
		drawn are drawn again in their colours where they move.
	*/
	bool _SpreadRun(item& line, r5_thin_pixels& _pixels)
	{
		if (line.strip || !line.solid || _FillAt(line) != NULL)
			return false;
		BRegion under;
		under.Include(_Edges(line.units).Rect());
		under.IntersectWith(&fPainted);
		if (under.CountRects() > 0)
			return false;

		const int32 axis = line.axis;
		const int32 unit = line.units.v[axis];
		line.run = 1;
		int32 step = 0;
		for (int32 i = fLineCount - 1; i >= 0 && step == 0; i--) {
			const item& other = fLines[i];
			int32 away = unit - other.units.v[axis];
			if (other.run > 0 && other.run < kMaxRun && other.axis == axis
				&& other.clipping == fClippingID && (away == 1 || away == -1)
				&& _Overlap(other.units, line.units, 1 - axis)) {
				step = away;
				line.run = other.run + 1;
			}
		}
		if (line.run < kMinRun)
			return false;

		const int32 count = line.run;
		item* run[kMaxRun];
		run[count - 1] = &line;
		for (int32 k = 0; k < count - 1; k++) {
			run[k] = NULL;
			for (int32 i = fLineCount - 1; i >= 0 && run[k] == NULL; i--) {
				item& other = fLines[i];
				if (other.run == k + 1 && other.axis == axis
					&& other.clipping == fClippingID
					&& other.units.v[axis] == unit - (count - 1 - k) * step)
					run[k] = &other;
			}
			if (run[k] == NULL)
				return false;
		}

		const int32 width = Width(fMap.scale);
		const int32 length = _Edge(axis, max_c(unit,
			run[0]->units.v[axis]) + 1) - _Edge(axis, min_c(unit,
			run[0]->units.v[axis]));
		const int32 start = step > 0 ? run[0]->pixels.v[axis]
			: run[0]->pixels.v[axis + 2];
		// the first line is at the outside of the run, or something else is
		if (start != _Edge(axis, run[0]->units.v[axis] + (step > 0 ? 0 : 1)))
			return false;
		const int32 middle = count / 2;
		for (int32 k = 0; k < count; k++) {
			int32 from = k <= middle ? k * width
				: length - (count - k) * width;
			int32 to = k < middle ? (k + 1) * width
				: length - (count - 1 - k) * width;
			run[k]->pixels.v[axis] = step > 0 ? start + from : start - to;
			run[k]->pixels.v[axis + 2] = step > 0 ? start + to : start - from;
			run[k]->wide = false;
			if (k > 0 && k < count - 1)
				_pixels.AddSpare(run[k]->pixels, run[k]->color);
		}
		return true;
	}

	//! The four sides, in the order of r5_edges.
	void _PlaceFrame(const r5_edges& units, item* sides, r5_edges& _outer,
		r5_edges& _inner) const
	{
		for (int32 i = 0; i < 4; i++) {
			r5_edges side(units);
			if (i < 2)
				side.v[i ^ 2] = units.v[i] + 1;
			else
				side.v[i ^ 2] = units.v[i] - 1;
			_PlaceLine(side, i & 1, false, i < 2 ? kSideFirst : kSideLast,
				sides[i]);
			_outer.v[i] = sides[i].pixels.v[i];
			_inner.v[i] = sides[i].pixels.v[i ^ 2];
		}
		for (int32 i = 0; i < 4; i++) {
			const int32 along = 1 - (i & 1);
			sides[i].pixels.v[along] = _outer.v[along];
			sides[i].pixels.v[along + 2] = _outer.v[along + 2];
		}
	}

	//! The spare pixels inside side \a i of a frame.
	r5_edges _FrameSpare(const r5_edges& units, const r5_edges& outer,
		const r5_edges& inner, int32 i) const
	{
		r5_edges spare(outer);
		const int32 axis = i & 1;
		const int32 along = 1 - axis;
		if (i < 2) {
			spare.v[i] = inner.v[i];
			spare.v[i ^ 2] = _Edge(axis, units.v[i] + 1);
		} else {
			spare.v[i ^ 2] = _Edge(axis, units.v[i] - 1);
			spare.v[i] = inner.v[i];
		}
		spare.v[along] = inner.v[along];
		spare.v[along + 2] = inner.v[along + 2];
		return spare;
	}

	static void _AddRing(const r5_edges& outer, const r5_edges& inner,
		r5_thin_pixels& _pixels)
	{
		if (inner.IsEmpty()) {
			_pixels.Add(outer);
			return;
		}
		_pixels.Add(r5_edges(outer.v[0], outer.v[1], outer.v[2],
			inner.v[1]));
		_pixels.Add(r5_edges(outer.v[0], inner.v[3], outer.v[2],
			outer.v[3]));
		_pixels.Add(r5_edges(outer.v[0], inner.v[1], inner.v[0],
			inner.v[3]));
		_pixels.Add(r5_edges(inner.v[2], inner.v[1], outer.v[2],
			inner.v[3]));
	}

	/*!	What the spare pixels of a line show. True when the line has to paint
		them itself.
	*/
	bool _Spare(const item& line, const r5_edges& spare,
		const BRegion* clipping, r5_thin_pixels& _pixels) const
	{
		if (spare.IsEmpty())
			return false;
		const item* fill = _FillAt(line);
		if (fill != NULL && !_Contains(fill->units, line.units)) {
			// drawn before the line, up to its unit
			if (!fill->solid)
				return true;
			_pixels.AddSpare(spare, fill->color);
			return false;
		}
		return !_IsUnder(line, spare, clipping);
	}

	//! Whether something was painted under the spare pixels of a line.
	bool _IsUnder(const item& line, const r5_edges& spare,
		const BRegion* clipping) const
	{
		if (spare.IsEmpty())
			return true;
		const item* fill = _FillAt(line);
		if (fill != NULL)
			return _Contains(fill->units, line.units);
		BRegion rest;
		rest.Include(spare.Rect());
		if (clipping != NULL)
			rest.IntersectWith(clipping);
		rest.Exclude(&fPainted);
		return rest.CountRects() == 0;
	}

	//! The last fill under a line, or against the side with the spare pixels.
	const item* _FillAt(const item& line) const
	{
		const int32 axis = line.axis;
		const int32 along = 1 - axis;
		for (int32 i = fFillCount - 1; i >= 0; i--) {
			const item& fill = fFills[i];
			if (fill.clipping != fClippingID)
				continue;
			if (_Contains(fill.units, line.units))
				return fFills + i;
			// a frame's line is as long as the frame, its fill two shorter
			if (fill.units.v[along] > line.units.v[along] + 1
				|| fill.units.v[along + 2] < line.units.v[along + 2] - 1)
				continue;
			if (line.last ? fill.units.v[axis + 2] == line.units.v[axis]
					: fill.units.v[axis] == line.units.v[axis + 2])
				return fFills + i;
		}
		return NULL;
	}

	/*!	Moves the sides of a fill to the lines they touch. A line along a part
		of a side gives its spare pixels as a rectangle of their own.
	*/
	void _Touch(const r5_edges& units, r5_edges& _pixels,
		r5_thin_pixels* _parts) const
	{
		bool found[4] = { false, false, false, false };
		for (int32 i = fLineCount - 1; i >= 0; i--) {
			const item& line = fLines[i];
			if (line.announced || line.area || line.view != fViewID)
				continue;
			// a round shape in a frame with corners, see _FillFrameAround()
			if (_parts == NULL && line.frame && !line.round)
				continue;
			const int32 axis = line.axis;
			const int32 along = 1 - axis;
			int32 side;
			int32 edge;
			if (line.units.v[axis + 2] == units.v[axis]) {
				side = axis;
				edge = line.pixels.v[axis + 2];
			} else if (line.units.v[axis] == units.v[axis + 2]) {
				side = axis + 2;
				edge = line.pixels.v[axis];
			} else
				continue;
			if (found[side] || !_Overlap(line.units, units, along))
				continue;
			if (line.clipping != fClippingID) {
				int32 own = _Edge(axis, units.v[side]);
				if (side < 2 ? edge > own : edge < own)
					continue;
			}
			if (line.units.v[along] <= units.v[along]
				&& line.units.v[along + 2] >= units.v[along + 2]) {
				_pixels.v[side] = edge;
				found[side] = true;
				continue;
			}
			if (_parts == NULL)
				continue;
			r5_edges part;
			int32 own = _Edge(axis, units.v[side]);
			part.v[axis] = min_c(edge, own);
			part.v[axis + 2] = max_c(edge, own);
			part.v[along] = _Edge(along, max_c(line.units.v[along],
				units.v[along]));
			part.v[along + 2] = _Edge(along, min_c(line.units.v[along + 2],
				units.v[along + 2]));
			// a line that reaches into the fill's place is painted over
			if (side < 2 ? edge < own : edge > own)
				_parts->Add(part);
		}
	}

	/*!	A frame or a round shape one unit inside a frame: the outer one gets
		its spare pixels, in its own colour.
	*/
	void _FillFrameAround(const r5_edges& units, r5_thin_pixels* _pixels)
	{
		for (int32 i = 0; i < fLineCount; i++) {
			item& line = fLines[i];
			if (!line.frame || line.round || line.wide || !line.solid
				|| line.clipping != fClippingID)
				continue;
			const int32 axis = line.axis;
			const int32 along = 1 - axis;
			if (line.units.v[along] != units.v[along] - 1
				|| line.units.v[along + 2] != units.v[along + 2] + 1)
				continue;
			r5_edges spare(line.pixels);
			if (line.units.v[axis + 2] == units.v[axis]) {
				spare.v[axis] = line.pixels.v[axis + 2];
				spare.v[axis + 2] = _Edge(axis, units.v[axis]);
				line.pixels.v[axis + 2] = spare.v[axis + 2];
			} else if (line.units.v[axis] == units.v[axis + 2]) {
				spare.v[axis] = _Edge(axis, units.v[axis + 2]);
				spare.v[axis + 2] = line.pixels.v[axis];
				line.pixels.v[axis] = spare.v[axis];
			} else
				continue;
			_pixels->AddSpare(spare, line.color);
		}
	}

	void _Remember(const item& line)
	{
		if (fLineCount == kMaxLines) {
			for (int32 i = 1; i < kMaxLines; i++)
				fLines[i - 1] = fLines[i];
			fLineCount--;
		}
		fLines[fLineCount] = line;
		fLines[fLineCount].view = fViewID;
		fLines[fLineCount++].order = ++fOrder;
	}

	void _RememberFill(const item& fill)
	{
		if (fFillCount == kMaxFills) {
			for (int32 i = 1; i < kMaxFills; i++)
				fFills[i - 1] = fFills[i];
			fFillCount--;
		}
		fFills[fFillCount] = fill;
		fFills[fFillCount].view = fViewID;
		fFills[fFillCount++].order = ++fOrder;
	}

	r5_scale_map	fMap;
	uint64			fViewID;
	uint64			fClippingID;
	uint32			fOrder;
	item			fLines[kMaxLines];
	int32			fLineCount;
	item			fFills[kMaxFills];
	int32			fFillCount;
	item			fRound;
	round_kind		fRoundKind;
	// it is the last thing that was drawn; it is still there
	bool			fRoundValid;
	bool			fRoundKnown;
	// its corners in pixels, as given and as drawn
	float			fRoundGiven[2];
	float			fRoundRadii[2];
	// pixels that a fill painted since they last had to be drawn again
	BRegion			fPainted;
};


#endif	// R5_THIN_LINES_H
