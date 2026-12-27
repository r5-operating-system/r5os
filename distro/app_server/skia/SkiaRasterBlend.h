/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * 7 Dec 2026 (Skia CPU, generated/SKIA-CPU-SPEED-PLAN.md): kR5BlendSkSL and
 * kR5GradientSkSL (SkiaShaders.h) in C++, for a raster target. Skia runs a
 * runtime effect on the CPU through its interpreter, one pixel at a time
 * over every pixel of the drawn bounds; a full-window gradient and a pen-9
 * ellipse of the app_quit_stress blocker took about 75 ms that way, three
 * times Skia on Lavapipe. Here the same integer arithmetic runs compiled,
 * straight on the window's memory, and skips the pixels without coverage.
 * The GPU keeps the shaders; both follow the same rules, so a change to
 * one is a change to the other.
 *
 * All buffers are 32-bit BGRA bytes as Skia's kBGRA_8888 premultiplied
 * surfaces hold them (the R5 shader treats the bytes as Haiku's own). The
 * coordinates are screen pixels.
 */
#ifndef SKIA_RASTER_BLEND_H
#define SKIA_RASTER_BLEND_H


#include <SupportDefs.h>


/*!	kR5GradientSkSL's uniforms, with the 256 colours of the ramp
	(Painter::_MakeGradient()) as bytes B, G, R, A.
*/
struct r5_raster_gradient {
	int32		type;
	float		row0[3];
	float		row1[3];
	float		d2;
	float		focus[3];
	uint32		ramp[256];
};


/*!	A plane of pixels: bits point at the pixel of screen position (left,
	top); width and height bound it (0: unbounded, the caller made it to
	cover what is drawn).
*/
struct r5_raster_plane {
	const uint8*	bits = NULL;
	int32			bytesPerRow = 0;
	int32			left = 0;
	int32			top = 0;
	int32			width = 0;
	int32			height = 0;
};


/*!	kR5BlendSkSL's uniforms, for sampling 0 (Skia's own sampling of the
	source; Painter's scaled bitmap sampling stays with the shader).
*/
struct r5_raster_blend {
	int32		mode = 0;
	int32		alphaKind = 0;
	int32		solid = 0;
	int32		solidLow = 0;
	int32		useColors = 0;
	// 0 none, 1 the coverage in alpha, 2 subpixel text (one per channel)
	int32		hasCover = 0;
	int32		hasMask = 0;
	int32		special = 0;
	int32		blendAlpha = 0;
	int32		linear = 0;
	// a window with glass views (glass in SkiaShaders.h)
	int32		glass = 0;
	// r, g, b, a
	int32		high[4] = { 0, 0, 0, 0 };
	int32		low[4] = { 0, 0, 0, 0 };
	uint8		pattern[8] = { 0 };
	int32		patOffsetX = 0;
	int32		patOffsetY = 0;
	// B_TRANSPARENT_MAGIC_RGBA32 as it is in memory
	uint32		magic = 0;
	// false: the shader got no copy of the destination and reads 0
	bool		readsDestination = true;

	r5_raster_plane				cover;
	r5_raster_plane				mask;
	// the source colour per pixel (useColors or special), unless gradient
	r5_raster_plane				colors;
	const r5_raster_gradient*	gradient = NULL;
};


/*!	Draws the rectangle (screen pixels, right and bottom included) into
	dst, a plane that covers it, as the R5 shader would with kSrc.
*/
void r5_raster_blend_rect(const r5_raster_blend& blend,
	const r5_raster_plane& dst, int32 left, int32 top, int32 right,
	int32 bottom);

/*!	The colours of the gradient for count pixels from (x, y) on, as
	kR5GradientSkSL gives them (bytes B, G, R, A).
*/
void r5_raster_gradient_span(const r5_raster_gradient& gradient, int32 x,
	int32 y, int32 count, uint32* colors);


#endif	// SKIA_RASTER_BLEND_H
