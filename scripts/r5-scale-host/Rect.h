/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SCALE_HOST_RECT_H
#define R5_SCALE_HOST_RECT_H


// What src/servers/app/R5Scale.h and R5WallpaperFit.h use of <Rect.h> and <Region.h>, for
// scripts/test-r5-scale.cpp on the host.


#include <stddef.h>
#include <stdint.h>

#include <algorithm>
#include <vector>


#define min_c(a, b) ((a) > (b) ? (b) : (a))
#define max_c(a, b) ((a) > (b) ? (a) : (b))


typedef int32_t int32;
typedef uint32_t uint32;
typedef uint64_t uint64;


struct clipping_rect {
	int32	left;
	int32	top;
	int32	right;
	int32	bottom;
};


struct BPoint {
	BPoint(float x, float y)
		:
		x(x),
		y(y)
	{
	}

	float	x;
	float	y;
};


class BRect {
public:
	BRect()
		:
		left(0),
		top(0),
		right(-1),
		bottom(-1)
	{
	}

	BRect(float l, float t, float r, float b)
		:
		left(l),
		top(t),
		right(r),
		bottom(b)
	{
	}

	bool IsValid() const { return left <= right && top <= bottom; }
	bool operator==(const BRect& other) const
	{
		return left == other.left && top == other.top && right == other.right
			&& bottom == other.bottom;
	}
	float Width() const { return right - left; }
	float Height() const { return bottom - top; }
	int32 IntegerWidth() const { return (int32)(right - left); }
	int32 IntegerHeight() const { return (int32)(bottom - top); }
	bool Contains(BPoint point) const
	{
		return point.x >= left && point.x <= right && point.y >= top
			&& point.y <= bottom;
	}

	float	left;
	float	top;
	float	right;
	float	bottom;
};


class BRegion {
public:
	int32 CountRects() const { return (int32)fRects.size(); }
	clipping_rect RectAt(int32 index) const { return fRects[index]; }
	clipping_rect RectAtInt(int32 index) const { return fRects[index]; }
	void Include(const clipping_rect& rect)
	{
		_Exclude(rect);
		fRects.push_back(rect);
	}

	void Include(const BRegion* region)
	{
		std::vector<clipping_rect> rects(region->fRects);
		for (const clipping_rect& rect : rects)
			Include(rect);
	}

	void Exclude(const BRegion* region)
	{
		std::vector<clipping_rect> rects(region->fRects);
		for (const clipping_rect& rect : rects)
			_Exclude(rect);
	}

	void IntersectWith(const BRegion* region)
	{
		BRegion outside(*this);
		outside.Exclude(region);
		Exclude(&outside);
	}

	void OffsetBy(int32 x, int32 y)
	{
		for (clipping_rect& rect : fRects) {
			rect.left += x;
			rect.right += x;
			rect.top += y;
			rect.bottom += y;
		}
	}

private:
	void _Exclude(const clipping_rect& cut)
	{
		std::vector<clipping_rect> rest;
		for (clipping_rect rect : fRects) {
			if (cut.left > rect.right || cut.right < rect.left
				|| cut.top > rect.bottom || cut.bottom < rect.top) {
				rest.push_back(rect);
				continue;
			}
			if (rect.top < cut.top) {
				rest.push_back({ rect.left, rect.top, rect.right,
					cut.top - 1 });
				rect.top = cut.top;
			}
			if (rect.bottom > cut.bottom) {
				rest.push_back({ rect.left, cut.bottom + 1, rect.right,
					rect.bottom });
				rect.bottom = cut.bottom;
			}
			if (rect.left < cut.left)
				rest.push_back({ rect.left, rect.top, cut.left - 1,
					rect.bottom });
			if (rect.right > cut.right)
				rest.push_back({ cut.right + 1, rect.top, rect.right,
					rect.bottom });
		}
		fRects = rest;
	}

	std::vector<clipping_rect> fRects;
};


#endif	// R5_SCALE_HOST_RECT_H
