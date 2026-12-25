/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

// Display scaling: the map from logical units to pixels and back, the real
// distro/desktop/src/servers/app/R5Scale.h (docs/design/SCALING.md).

#include "R5PointerMove.h"
#include "R5Scale.h"
#include "R5ScreenPlaces.h"
#include "R5WallpaperFit.h"

#include <stdio.h>


using namespace BPrivate;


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


// The map of a window at left, on a screen that starts at (0, 0), as
// VirtualScreen::R5MapFor() makes it.
static r5_scale_map
window_map(float scale, int32 left)
{
	r5_scale_map screen;
	screen.scale = scale;
	r5_scale_map map;
	map.scale = scale;
	map.left = map.top = left;
	map.realLeft = map.realTop = screen.EdgeX(left);
	return map;
}


// A window that hangs over the edges of the screen: the units it draws
// (Window::_ClipToBuffer() from UnitX(0) on, and one past the last unit of
// the screen) have every pixel of the screen.
static void
test_screen_edges(int32 percent)
{
	const float scale = percent / 100.0f;
	for (int32 left = -400; left <= 400; left++) {
		r5_scale_map map = window_map(scale, left);
		int32 first = map.UnitX(0);
		CHECK(first == 0 || first == -1, "%d %%: pixel 0 is in unit %d of a "
			"window at %d", (int)percent, (int)first, (int)left);
		CHECK(map.EdgeX(first) <= 0 && map.EdgeX(first + 1) > 0,
			"%d %%: window at %d does not draw pixel 0", (int)percent,
			(int)left);
		static const int32 kSizes[] = { 1366, 1920, 2560, 1080 };
		for (size_t i = 0; i < sizeof(kSizes) / sizeof(kSizes[0]); i++) {
			int32 units = r5_scale_logical_size(kSizes[i], scale);
			int32 last = map.UnitX(kSizes[i] - 1);
			CHECK(last <= units, "%d %%: pixel %d is in unit %d of %d of a "
				"window at %d", (int)percent, (int)kSizes[i] - 1, (int)last,
				(int)units, (int)left);
		}
	}
	// the two cases of the review of #5934
	if (percent == 125)
		CHECK(window_map(scale, -2).UnitX(0) == -1, "125 %%, a window at -2");
	if (percent == 150)
		CHECK(window_map(scale, -3).UnitX(0) == -1, "150 %%, a window at -3");
}


// The wallpaper of a second screen (Compositor::_AddParts()): drawn on the
// screen's own grid it starts at the screen's first pixel and has the last
// one, wherever the screen is. Of a picture with the pixels of the screen,
// every pixel then has a pixel of its own when the scale divides the size.
static void
test_screen_picture(int32 percent)
{
	const float scale = percent / 100.0f;
	static const int32 kSizes[] = { 1366, 1920, 2560, 1080, 1441 };
	for (int32 place = -3000; place <= 3000; place += 37) {
		for (size_t i = 0; i < sizeof(kSizes) / sizeof(kSizes[0]); i++) {
			int32 units = r5_scale_logical_size(kSizes[i], scale);
			r5_scale_map grid;
			grid.scale = scale;
			grid.left = grid.top = place;
			grid.realLeft = grid.realTop = place * 2 + 5;
			clipping_rect view = { place, place, place + units - 1,
				place + units - 1 };
			clipping_rect real = grid.ToReal(view);
			CHECK(real.left == grid.realLeft && real.top == grid.realTop,
				"%d %%: the picture of a screen at %d starts at %d",
				(int)percent, (int)place, (int)real.left);
			int32 width = real.right - real.left + 1;
			CHECK(width >= kSizes[i] && width - kSizes[i] < scale + 1,
				"%d %%: a picture of %d pixels for %d", (int)percent,
				(int)width, (int)kSizes[i]);
			if (kSizes[i] * 100 % percent == 0)
				CHECK(width == kSizes[i], "%d %%: %d pixels for %d",
					(int)percent, (int)width, (int)kSizes[i]);
		}
	}
}


// The place of a wallpaper on a scaled screen (View::R5PicturePlace()): a
// picture with the pixels of the screen is shown 1:1, whatever the size and
// the scale, and one of another size covers the screen or lies in it.
static void
test_wallpaper(int32 percent)
{
	const float scale = percent / 100.0f;
	static const struct { int32 width; int32 height; } kScreens[] = {
		{ 2560, 1440 }, { 1920, 1200 }, { 1366, 768 }, { 3840, 2160 },
		{ 2880, 1800 }
	};
	for (size_t i = 0; i < sizeof(kScreens) / sizeof(kScreens[0]); i++) {
		const int32 w = kScreens[i].width;
		const int32 h = kScreens[i].height;
		const BRect frame(-1707, 40, -1708 + r5_scale_logical_size(w, scale),
			39 + r5_scale_logical_size(h, scale));
		const BRect real(-2560, 61, -2561 + w, 60 + h);
		r5_scale_map grid;
		grid.scale = scale;
		grid.left = -1707;
		grid.top = 40;
		grid.realLeft = -2560;
		grid.realTop = 61;

		// Span over this screen alone is the screen
		CHECK(r5_scale_span(frame, frame, real, grid) == real,
			"%dx%d at %d %%: the span is not the screen", (int)w, (int)h,
			(int)percent);
		static const int32 kFits[] = { R5_WALLPAPER_FILL, R5_WALLPAPER_FIT,
			R5_WALLPAPER_STRETCH, R5_WALLPAPER_SPAN };
		for (size_t f = 0; f < sizeof(kFits) / sizeof(kFits[0]); f++) {
			BRect place = r5_wallpaper_destination(BRect(0, 0, w - 1, h - 1),
				real, kFits[f], BPoint(0, 0));
			CHECK(place == real, "%dx%d at %d %%, fit %d: not 1:1 but "
				"%g,%g %g,%g", (int)w, (int)h, (int)percent, (int)kFits[f],
				place.left, place.top, place.right, place.bottom);

			// a picture of another shape
			place = r5_wallpaper_destination(BRect(0, 0, 3999, 2249), real,
				kFits[f], BPoint(0, 0));
			bool covers = place.left <= real.left && place.top <= real.top
				&& place.right >= real.right && place.bottom >= real.bottom;
			bool inside = place.left >= real.left - 1
				&& place.top >= real.top - 1 && place.right <= real.right + 1
				&& place.bottom <= real.bottom + 1;
			CHECK(kFits[f] == R5_WALLPAPER_FIT ? inside : covers,
				"%dx%d at %d %%, fit %d: a picture of 4000x2250", (int)w,
				(int)h, (int)percent, (int)kFits[f]);
		}

		// the grid of the window (Window::R5Anchor()) and of the screen
		CHECK(r5_scale_same_grid(grid, grid), "%d %%: not its own grid",
			(int)percent);
		r5_scale_map off = grid;
		off.realLeft++;
		CHECK(!r5_scale_same_grid(off, grid), "%d %%: a pixel off",
			(int)percent);
	}
}


// The administrator prompt (AppServer::R5ReadShownScreen()): Sign in reads
// strips of 64 rows in the units of its own screen, from the screen of a
// person with another scale. Together they are that screen, once.
static void
test_read_shown(int32 percent)
{
	static const struct { int32 width; int32 height; } kSizes[] = {
		{ 1920, 1200 }, { 2560, 1440 }, { 1366, 768 }, { 1280, 800 }
	};
	static const int32 kCount = sizeof(kSizes) / sizeof(kSizes[0]);
	const float scale = percent / 100.0f;
	for (int32 i = 0; i < kCount; i++) {
		for (int32 j = 0; j < kCount; j++) {
			// the reader's screen, and the shown one right of another
			const int32 width = r5_scale_logical_size(kSizes[i].width, scale);
			const int32 height = r5_scale_logical_size(kSizes[i].height,
				scale);
			const BRect real(0, 0, kSizes[i].width - 1, kSizes[i].height - 1);
			const BRect shown(1920, 40, 1919 + kSizes[j].width,
				39 + kSizes[j].height);
			r5_scale_map grid;
			grid.scale = scale;
			CHECK(r5_scale_onto(BRect(0, 0, width - 1, height - 1), grid, real,
				shown) == shown, "%d %%, %d on %d: not the whole screen",
				(int)percent, (int)i, (int)j);
			float next = shown.top;
			for (int32 top = 0; top < height; top += 64) {
				BRect strip = r5_scale_onto(BRect(0, top, width - 1,
					min_c(top + 64, height) - 1), grid, real, shown);
				CHECK(strip.IsValid() && strip.top == next
					&& strip.left == shown.left && strip.right == shown.right,
					"%d %%, %d on %d: the strip at %d", (int)percent, (int)i,
					(int)j, (int)top);
				if (percent == 100 && i == j) {
					CHECK(strip.top == shown.top + top,
						"100 %%: the strip at %d moved", (int)top);
				}
				next = strip.bottom + 1;
			}
			CHECK(next == shown.bottom + 1, "%d %%, %d on %d: ends at %g",
				(int)percent, (int)i, (int)j, next);
		}
	}
}


// Two windows that touch in units, each on its own grid: they touch in
// pixels at 100, 200 and 300 %, else they can be one pixel apart or over
// each other, never more ("Known limits" in docs/design/SCALING.md).
static void
test_two_windows(int32 percent)
{
	const float scale = percent / 100.0f;
	int32 count = 0;
	int32 gaps = 0;
	int32 overlaps = 0;
	for (int32 left = 0; left < 200; left++) {
		r5_scale_map one = window_map(scale, left);
		for (int32 width = 1; width <= 200; width++) {
			r5_scale_map other = window_map(scale, left + width);
			int32 distance = other.EdgeX(left + width)
				- one.EdgeX(left + width);
			CHECK(distance >= -1 && distance <= 1, "%d %%: windows at %d and "
				"%d are %d apart", (int)percent, (int)left,
				(int)(left + width), (int)distance);
			CHECK(one.IsFractional() || distance == 0, "%d %%: windows at %d "
				"and %d do not touch", (int)percent, (int)left,
				(int)(left + width));
			count++;
			gaps += distance > 0;
			overlaps += distance < 0;
		}
	}
	printf("%d %%: of %d pairs of touching windows %d have a gap of a pixel, "
		"%d overlap by one\n", (int)percent, (int)count, (int)gaps,
		(int)overlaps);
}


// The mouse counts on the grid of the screen, a window is drawn on its own
// ("Known limits" in docs/design/SCALING.md): the unit a click reports is the
// one that is shown there or the one beside it, and always the same one at
// 100, 200 and 300 %.
static void
test_mouse(int32 percent)
{
	const float scale = percent / 100.0f;
	r5_scale_map screen;
	screen.scale = scale;
	int32 count = 0;
	int32 beside = 0;
	for (int32 left = -20; left < 200; left++) {
		r5_scale_map window = window_map(scale, left);
		for (int32 pixel = 0; pixel < 1000; pixel++) {
			int32 off = screen.UnitX(pixel) - window.UnitX(pixel);
			CHECK(off >= -1 && off <= 1, "%d %%: pixel %d of a window at %d "
				"is %d units off", (int)percent, (int)pixel, (int)left,
				(int)off);
			CHECK(window.IsFractional() || off == 0, "%d %%: pixel %d of a "
				"window at %d is not its own unit", (int)percent, (int)pixel,
				(int)left);
			count++;
			beside += off != 0;
		}
	}
	// the case of the second review of #5934
	if (percent == 125) {
		CHECK(window_map(scale, 2).UnitX(5) == 3 && screen.UnitX(5) == 4,
			"125 %%, pixel 5 of a window at 2");
	}
	printf("%d %%: %d of %d pixels report the unit beside the one shown\n",
		(int)percent, (int)beside, (int)count);
}


// The spare edge pixel: two windows with borders (left of and above the
// anchor too) that touch in units leave no pixel between them, and neither
// writes over the other.
static void
test_seam(int32 percent)
{
	const float scale = percent / 100.0f;
	const int32 kBorder = 5;
	r5_scale_map screen;
	screen.scale = scale;
	int32 before = 0;
	int32 widest = 0;
	int32 seams = 0;
	for (int32 left = 0; left < 60; left++) {
		for (int32 width = 20; width < 60; width++) {
			// frames: [left, left + width) and the next one beside its border
			int32 next = left + width + 2 * kBorder;
			clipping_rect units[2] = {
				{ left - kBorder, 0, left + width + kBorder - 1, 9 },
				{ next - kBorder, 0, next + width + kBorder - 1, 9 }
			};
			r5_scale_map maps[2] = { window_map(scale, left),
				window_map(scale, next) };
			BRegion grid[2];
			BRegion shape[2];
			for (int32 i = 0; i < 2; i++) {
				// one row high: only the columns count here
				maps[i].top = maps[i].realTop = 0;
				grid[i].Include(screen.ToReal(units[i]));
				shape[i].Include(maps[i].ToReal(units[i]));
			}
			int32 gap = shape[1].RectAtInt(0).left
				- shape[0].RectAtInt(0).right - 1;
			before += gap > 0;
			if (gap > widest)
				widest = gap;

			BRegion all(shape[0]);
			all.Include(&shape[1]);
			for (int32 i = 0; i < 2; i++) {
				r5_seam seam;
				seam.x = i == 0 ? 1 : -1;
				seam.y = 0;
				if (!r5_find_seam(grid[i], shape[i], shape[i], grid[1 - i],
						shape[1 - i], seam))
					continue;
				seams++;
				CHECK(gap > 0, "%d %%: a spare pixel without a gap, windows "
					"at %d and %d", (int)percent, (int)left, (int)next);
				BRegion source(seam.Source());
				source.Exclude(&shape[i]);
				CHECK(source.CountRects() == 0, "%d %%: a spare pixel from "
					"outside the window", (int)percent);
				BRegion over(seam.area);
				over.IntersectWith(&all);
				CHECK(over.CountRects() == 0, "%d %%: a spare pixel over a "
					"window", (int)percent);
				all.Include(&seam.area);
			}
			// what is left of the row from the first window to the last
			clipping_rect row = shape[0].RectAtInt(0);
			row.right = shape[1].RectAtInt(0).right;
			BRegion left_over;
			left_over.Include(row);
			left_over.Exclude(&all);
			CHECK(left_over.CountRects() == 0, "%d %%: a gap stays between "
				"windows at %d and %d", (int)percent, (int)left, (int)next);
		}
	}
	CHECK(scale != floorf(scale) || (before == 0 && seams == 0),
		"%d %%: a whole scale has a spare pixel", (int)percent);
	printf("%d %%: %d of 2400 pairs with borders had a gap (at most %d "
		"pixels), none has with the spare pixel\n", (int)percent, (int)before,
		(int)widest);
}


// Which steps a screen may have, and the one R5 recommends.
static void
test_offered()
{
	static const struct {
		int32	width;
		int32	height;
		int32	largest;
	} kScreens[] = {
		// owner, 24 Dec 2026: these two
		{ 1280, 800, 125 }, { 1920, 1080, 175 },
		{ 800, 600, 100 }, { 1024, 768, 100 }, { 1366, 768, 125 },
		{ 1600, 900, 150 }, { 1920, 1200, 200 }, { 2560, 1440, 200 },
		{ 2560, 1600, 250 }, { 2880, 1620, 250 }, { 3840, 2160, 300 },
		{ 1080, 1920, 100 }
	};
	for (size_t i = 0; i < sizeof(kScreens) / sizeof(kScreens[0]); i++) {
		int32 width = kScreens[i].width;
		int32 height = kScreens[i].height;
		int32 largest = r5_scale_largest_fit(width, height, 300);
		CHECK(largest == kScreens[i].largest, "%dx%d goes to %d %%",
			(int)width, (int)height, (int)largest);
		// a step that fits makes every smaller one fit
		for (int32 j = 0; j < kR5ScaleStepCount; j++) {
			CHECK(r5_scale_fits(width, height, kR5ScaleSteps[j])
					== (kR5ScaleSteps[j] <= largest),
				"%dx%d at %d %%", (int)width, (int)height,
				(int)kR5ScaleSteps[j]);
			CHECK(r5_scale_largest_fit(width, height, kR5ScaleSteps[j])
					== (kR5ScaleSteps[j] < largest ? kR5ScaleSteps[j] : largest),
				"%dx%d wants %d %%", (int)width, (int)height,
				(int)kR5ScaleSteps[j]);
		}
	}
	CHECK(r5_scale_largest_fit(3840, 2160, 0) == 100, "no choice");
	CHECK(r5_scale_largest_fit(0, 0, 300) == 100, "no screen");

	static const struct {
		int32	width;
		int32	height;
		float	cmWidth;
		float	cmHeight;
		int32	step;
	} kMonitors[] = {
		{ 1920, 1080, 53.1f, 29.9f, 100 },	// 24 inch
		{ 2560, 1440, 59.7f, 33.6f, 100 },	// 27 inch
		{ 3840, 2160, 59.7f, 33.6f, 125 },	// 27 inch
		{ 3840, 2160, 69.7f, 39.2f, 125 },	// 31.5 inch
		{ 1920, 1080, 38.2f, 21.5f, 100 },	// 17.3 inch laptop
		{ 3840, 2160, 121.0f, 68.0f, 100 },	// a television
		{ 1920, 1080, 34.4f, 19.4f, 125 },	// 15.6 inch laptop
		{ 1920, 1080, 30.9f, 17.4f, 125 },	// 14 inch laptop
		{ 1920, 1080, 29.4f, 16.5f, 125 },	// 13.3 inch laptop
		{ 2560, 1600, 30.2f, 18.8f, 175 },	// 14 inch laptop
		{ 3840, 2160, 29.4f, 16.5f, 250 },	// 13.3 inch laptop
		{ 1280, 800, 21.7f, 13.6f, 125 },	// 10.1 inch: 150 % has no room
		{ 1366, 768, 34.4f, 19.4f, 100 },	// 15.6 inch laptop
		{ 1920, 1080, 16.0f, 9.0f, 100 },	// its shape, not its size
		{ 1920, 1080, 0.0f, 0.0f, 100 },	// not known
	};
	for (size_t i = 0; i < sizeof(kMonitors) / sizeof(kMonitors[0]); i++) {
		int32 step = r5_scale_recommended(kMonitors[i].width,
			kMonitors[i].height, kMonitors[i].cmWidth, kMonitors[i].cmHeight);
		CHECK(step == kMonitors[i].step, "monitor %d: %d %% recommended",
			(int)i, (int)step);
	}
}


static BRect
unit_frame(const BRect& real, float scale)
{
	return BRect(0, 0,
		r5_scale_logical_size(real.IntegerWidth() + 1, scale) - 1,
		r5_scale_logical_size(real.IntegerHeight() + 1, scale) - 1);
}


static bool
overlap(const BRect& a, const BRect& b)
{
	return a.left <= b.right && b.left <= a.right && a.top <= b.bottom
		&& b.top <= a.bottom;
}


/*!	A second screen at every place around the first one, each with a scale of
	its own: beside it in units too, and back to pixels (the Display page) at
	the same place.
*/
static void
test_places(int32 percent, int32 otherPercent)
{
	const float scale = percent / 100.0f;
	const float otherScale = otherPercent / 100.0f;
	const BRect main(0, 0, 1919, 1079);
	const int32 kWidth = 2560;
	const int32 kHeight = 1440;
	const BRect units = unit_frame(main, scale);
	const BRect otherUnits = unit_frame(BRect(0, 0, kWidth - 1, kHeight - 1),
		otherScale);
	const int32 width = otherUnits.IntegerWidth() + 1;
	const int32 height = otherUnits.IntegerHeight() + 1;

	for (int32 side = 0; side < 4; side++) {
		bool beside = side < 2;
		int32 size = beside ? kHeight : kWidth;
		int32 room = beside ? 1080 : 1920;
		float last = -100000;
		for (int32 offset = -size; offset <= room; offset += 7) {
			BRect real;
			real.left = side == 0 ? -kWidth : (side == 1 ? 1920 : offset);
			real.top = side == 2 ? -kHeight : (side == 3 ? 1080 : offset);
			real.right = real.left + kWidth - 1;
			real.bottom = real.top + kHeight - 1;
			int32 shared = 0;
			BRect place = r5_place_beside(real, width, height, main, units,
				shared);
			CHECK(place.IsValid() && !overlap(place, units),
				"%d/%d %%, side %d, %d: overlap", (int)percent,
				(int)otherPercent, (int)side, (int)offset);
			float along = beside ? place.top : place.left;
			CHECK(along >= last, "%d/%d %%, side %d, %d: moves back",
				(int)percent, (int)otherPercent, (int)side, (int)offset);
			last = along;
			if (shared <= 0)
				continue;
			BRect back = r5_place_beside(place, kWidth, kHeight, units, main,
				shared);
			CHECK(back.IsValid() && shared > 0,
				"%d/%d %%, side %d, %d: no longer beside it", (int)percent,
				(int)otherPercent, (int)side, (int)offset);
			float wrong = fabsf((beside ? back.top : back.left) - offset);
			// at most a unit of the larger scale, and one for rounding
			CHECK(wrong <= max_c(scale, otherScale) * 2 + 1,
				"%d/%d %%, side %d, %d: %g pixels off", (int)percent,
				(int)otherPercent, (int)side, (int)offset, wrong);
			if (percent == otherPercent && percent == 100)
				CHECK(wrong == 0 && along == offset, "100 %% changed");
		}
	}

	// what lines up in pixels lines up in units, and the other way round
	int32 shared;
	BRect top = r5_place_beside(BRect(1920, 0, 1920 + kWidth - 1,
		kHeight - 1), width, height, main, units, shared);
	CHECK(top.top == 0, "%d/%d %%: the tops", (int)percent,
		(int)otherPercent);
	BRect bottom = r5_place_beside(BRect(1920, 1080 - kHeight,
		1920 + kWidth - 1, 1079), width, height, main, units, shared);
	// the other screen is the higher one in pixels
	if (height > units.IntegerHeight() + 1) {
		CHECK(bottom.bottom == units.bottom, "%d/%d %%: the bottoms",
			(int)percent, (int)otherPercent);
	}
	CHECK(!r5_place_beside(BRect(5000, 0, 5099, 99), 100, 100, main, units,
		shared).IsValid(), "a place beside nothing");
}


/*!	The pointer over the edge between two screens, at every height and back:
	it arrives on the other screen where a window would, and never stays
	behind.
*/
static void
test_pointer(int32 percent, int32 otherPercent)
{
	float scales[2] = { percent / 100.0f, otherPercent / 100.0f };
	BRect frames[2] = { BRect(0, 0, 1919, 1079),
		BRect(1920, -200, 1920 + 2559, 1239) };
	BRect logical[2];
	logical[0] = unit_frame(frames[0], scales[0]);
	BRect size = unit_frame(frames[1], scales[1]);
	int32 shared;
	logical[1] = r5_place_beside(frames[1], size.IntegerWidth() + 1,
		size.IntegerHeight() + 1, frames[0], logical[0], shared);

	for (int32 y = 0; y < 1080; y++) {
		BPoint to = r5_move_pointer(frames, logical, scales, 2,
			BPoint(1919, y), BPoint(1920, y));
		float before = y / scales[0];
		if (percent != otherPercent && (before < logical[1].top
				|| before >= logical[1].bottom + 1)) {
			// no screen beside this one there, in units
			CHECK(to.x == 1919 && fabsf(to.y - y) <= scales[0],
				"%d/%d %%: at %d it goes to %g, %g", (int)percent,
				(int)otherPercent, (int)y, to.x, to.y);
			continue;
		}
		CHECK(frames[1].Contains(to) && to.x < 1920 + scales[1],
			"%d/%d %%: right at %d gives %g, %g", (int)percent,
			(int)otherPercent, (int)y, to.x, to.y);
		if (percent == otherPercent)
			CHECK(to.x == 1920 && to.y == y, "the same scale moved it");
		float after = logical[1].top + (to.y - frames[1].top) / scales[1];
		CHECK(fabsf(before - after) <= 1.01f, "%d/%d %%: %g units became %g",
			(int)percent, (int)otherPercent, before, after);
		BPoint back = r5_move_pointer(frames, logical, scales, 2, to,
			BPoint(1919, to.y));
		CHECK(frames[0].Contains(back) && back.x > 1919 - scales[0] - 1
			&& fabsf(back.y - y) <= max_c(scales[0], scales[1]) + 1,
			"%d/%d %%: back at %d gives %g, %g", (int)percent,
			(int)otherPercent, (int)y, back.x, back.y);
	}
	// where there is no screen the pointer stays on one
	for (int32 x = -50; x < 4600; x += 13) {
		BPoint up = r5_move_pointer(frames, logical, scales, 2,
			BPoint(960, 0), BPoint(x, -40));
		if (percent != otherPercent) {
			CHECK(frames[0].Contains(up) || frames[1].Contains(up),
				"%d/%d %%: off every screen", (int)percent,
				(int)otherPercent);
		}
	}
	BPoint inside = r5_move_pointer(frames, logical, scales, 2,
		BPoint(5, 5), BPoint(700, 300));
	CHECK(inside.x == 700 && inside.y == 300, "moved on one screen");
}


int
main()
{
	test_identity();
	test_offered();
	static const int32 kSteps[] = { 100, 125, 150, 175, 200, 250, 300 };
	for (int32 step : kSteps) {
		for (int32 other : kSteps) {
			test_places(step, other);
			test_pointer(step, other);
		}
	}
	for (size_t i = 0; i < sizeof(kSteps) / sizeof(kSteps[0]); i++) {
		CHECK(r5_scale_is_step(kSteps[i]), "%d is no step", (int)kSteps[i]);
		test_step(kSteps[i], 0, 0);
		test_step(kSteps[i], 137, 211);
		test_step(kSteps[i], -64, -80);
		test_screen_edges(kSteps[i]);
		test_screen_picture(kSteps[i]);
		test_wallpaper(kSteps[i]);
		test_read_shown(kSteps[i]);
		test_two_windows(kSteps[i]);
		test_mouse(kSteps[i]);
		test_seam(kSteps[i]);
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
