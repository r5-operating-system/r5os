/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * WavePebble 3D: the old-school frame counter in the bottom-right corner
 * (owner, 13 Dec 2026; docs/design/PEBBLE-3D.md, "Frame rate"). A 3 x 5
 * pixel font of our own, each font pixel 3 x 3 units, in the yellow
 * of the window tab with a black pixel shadow. It is drawn as one small
 * square per font pixel, so the pixels stay sharp.
 */
#ifndef WAVEPEBBLE3D_COUNTER_H
#define WAVEPEBBLE3D_COUNTER_H


#include <SupportDefs.h>


// One square of the counter, in screen pixels from the top left, with an
// sRGB colour.
struct PixelRect {
	float rect[4];		// x, y, width, height
	float color[4];
};


// Lays out the lines right-aligned in the bottom-right corner of a picture
// of width x height pixels, `scale` pixels to a unit. Returns how many
// squares it wrote.
int32 counter_layout(const char* const* lines, int32 lineCount, uint32 width,
	uint32 height, float scale, PixelRect* out, int32 maximum);


#endif	// WAVEPEBBLE3D_COUNTER_H
