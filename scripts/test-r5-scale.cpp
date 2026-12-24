/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

// Display scaling: the map from logical units to pixels and back, the real
// distro/desktop/src/servers/app/R5Scale.h (docs/design/SCALING.md).

#include "R5Scale.h"

#include <stdio.h>


static int sFailed = 0;


#define CHECK(condition, ...) \
	do { \
		if (!(condition)) { \
			if (sFailed++ < 20) { \
				printf("FAIL line %d: ", __LINE__); \
				printf(__VA_ARGS__); \
				printf("\n"); \
			} \
		} \
	} while (false)


static void
test_identity()
{
	r5_scale_map map;
	CHECK(map.IsIdentity(), "a new map is not 1:1");
	CHECK(!map.IsFractional(), "1 is a fraction");
	for (int32 i = -3000; i <= 3000; i++) {
		CHECK(map.EdgeX(i) == i && map.EdgeY(i) == i, "edge %d", (int)i);
		CHECK(map.UnitX(i) == i && map.UnitY(i) == i, "unit %d", (int)i);
		CHECK(map.Length(i) == i, "length %d", (int)i);
		CHECK(map.IsWhole(i), "whole %d", (int)i);
	}
	// a rectangle of a program is not rounded at 100 %
	BRect rect = map.ToReal(BRect(0.25f, -1.5f, 7.75f, 9.125f));
	CHECK(rect.left == 0.25f && rect.top == -1.5f && rect.right == 7.75f
		&& rect.bottom == 9.125f, "a rectangle changed at 100 %%");
	CHECK(r5_scale_logical_size(1920, 1.0f) == 1920, "1920 changed");
}


static void
test_step(int32 percent, int32 left, int32 realLeft)
{
	r5_scale_map map;
	map.scale = percent / 100.0f;
	map.left = left;
	map.top = -left;
	map.realLeft = realLeft;
	map.realTop = realLeft + 7;
	CHECK(map.EdgeX(left) == realLeft, "%d %%: the anchor moved",
		(int)percent);

	for (int32 i = left - 2000; i < left + 2000; i++) {
		// touching units touch in pixels, and none is lost
		clipping_rect one = { i, i, i, i };
		clipping_rect next = { i + 1, i + 1, i + 1, i + 1 };
		clipping_rect real = map.ToReal(one);
		CHECK(real.right >= real.left && real.bottom >= real.top,
			"%d %%: unit %d has no pixel", (int)percent, (int)i);
		CHECK(map.ToReal(next).left == real.right + 1,
			"%d %%: a gap after unit %d", (int)percent, (int)i);
		int32 width = real.right - real.left + 1;
		CHECK(width == (int32)floorf(map.scale)
				|| width == (int32)ceilf(map.scale),
			"%d %%: unit %d is %d pixels", (int)percent, (int)i, (int)width);
		// a click on any of its pixels is in the unit
		for (int32 x = real.left; x <= real.right; x++) {
			CHECK(map.UnitX(x) == i, "%d %%: pixel %d is in unit %d, not %d",
				(int)percent, (int)x, (int)map.UnitX(x), (int)i);
		}
		for (int32 y = real.top; y <= real.bottom; y++)
			CHECK(map.UnitY(y) == i, "%d %%: row %d", (int)percent, (int)y);
		// damage in pixels covers every unit it touches
		clipping_rect back = map.FromReal(real);
		CHECK(back.left <= i && back.right >= i && back.top <= i
			&& back.bottom >= i, "%d %%: damage of unit %d", (int)percent,
			(int)i);
	}

	// a scroll that is copied gives the pixels a new drawing would give
	for (int32 distance = -200; distance <= 200; distance++) {
		if (!map.IsWhole(distance))
			continue;
		int32 pixels = map.Length(distance);
		for (int32 i = left - 50; i < left + 50; i++) {
			CHECK(map.EdgeX(i + distance) == map.EdgeX(i) + pixels,
				"%d %%: scroll %d at %d", (int)percent, (int)distance,
				(int)i);
		}
	}

	// every pixel of a screen belongs to a unit of it
	static const int32 kSizes[] = { 1366, 1920, 2560, 3840, 768, 1080, 1440,
		2160 };
	r5_scale_map screen;
	screen.scale = map.scale;
	for (size_t i = 0; i < sizeof(kSizes) / sizeof(kSizes[0]); i++) {
		int32 size = r5_scale_logical_size(kSizes[i], map.scale);
		CHECK(screen.UnitX(kSizes[i] - 1) < size,
			"%d %%: the last pixel of %d", (int)percent, (int)kSizes[i]);
		CHECK(screen.EdgeX(size) >= kSizes[i],
			"%d %%: %d units do not cover %d", (int)percent, (int)size,
			(int)kSizes[i]);
	}
}


int
main()
{
	test_identity();
	static const int32 kSteps[] = { 100, 125, 150, 175, 200, 250, 300 };
	for (size_t i = 0; i < sizeof(kSteps) / sizeof(kSteps[0]); i++) {
		CHECK(r5_scale_is_step(kSteps[i]), "%d is no step", (int)kSteps[i]);
		test_step(kSteps[i], 0, 0);
		test_step(kSteps[i], 137, 211);
		test_step(kSteps[i], -64, -80);
	}
	CHECK(!r5_scale_is_step(0) && !r5_scale_is_step(110)
		&& !r5_scale_is_step(400), "a scale that is no step");
	if (sFailed > 0) {
		printf("%d checks failed\n", sFailed);
		return 1;
	}
	printf("r5 scale: all checks passed\n");
	return 0;
}
