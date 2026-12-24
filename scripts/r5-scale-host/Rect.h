/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SCALE_HOST_RECT_H
#define R5_SCALE_HOST_RECT_H


// What src/servers/app/R5Scale.h uses of <Rect.h> and <Region.h>, for
// scripts/test-r5-scale.cpp on the host.


#include <stddef.h>
#include <stdint.h>

#include <vector>


typedef int32_t int32;
typedef uint32_t uint32;


struct clipping_rect {
	int32	left;
	int32	top;
	int32	right;
	int32	bottom;
};


class BRect {
public:
	BRect(float l, float t, float r, float b)
		:
		left(l),
		top(t),
		right(r),
		bottom(b)
	{
	}

	bool IsValid() const { return left <= right && top <= bottom; }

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
	void Include(const clipping_rect& rect) { fRects.push_back(rect); }

private:
	std::vector<clipping_rect> fRects;
};


#endif	// R5_SCALE_HOST_RECT_H
