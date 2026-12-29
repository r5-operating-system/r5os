// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Stand-in for scripts/test-pdf-shapes.sh.
#pragma once
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

typedef int32_t int32;
typedef uint32_t uint32;
typedef int32 status_t;
enum { B_OK = 0 };

struct BPoint {
	float x, y;
	BPoint() : x(0), y(0) {}
	BPoint(float x, float y) : x(x), y(y) {}
	void Set(float newX, float newY) { x = newX; y = newY; }
	BPoint operator+(const BPoint& o) const { return BPoint(x + o.x, y + o.y); }
	BPoint operator-(const BPoint& o) const { return BPoint(x - o.x, y - o.y); }
	BPoint& operator+=(const BPoint& o) { x += o.x; y += o.y; return *this; }
	BPoint& operator-=(const BPoint& o) { x -= o.x; y -= o.y; return *this; }
	bool operator==(const BPoint& o) const { return x == o.x && y == o.y; }
	bool operator!=(const BPoint& o) const { return !(*this == o); }
};
