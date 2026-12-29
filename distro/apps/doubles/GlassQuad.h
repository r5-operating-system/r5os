/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The quads a glass board is made of (GlassTiles.h), and the step from the
 * units of a scene to the pixels of the screen. A scene and its hit tests
 * count in the units of the view at every scale; GlassBoardView scales the
 * finished quads once, for Vulkan and for the BView fallback
 * (docs/design/SCALING.md). Only the C++ standard library, so the host
 * tests of the games build it.
 */
#ifndef GLASS_QUAD_H
#define GLASS_QUAD_H


#include <stdint.h>

#include <vector>


enum QuadKind {
	kQuadFill = 0,
		// a rounded rectangle in one colour
	kQuadGlass = 1,
		// a tile of tinted glass: highlight over the upper half and a thin
		// light edge; param is the strength of the edge, uv[0] its width
		// in pixels (0 is 1)
	kQuadShadow = 2,
		// a soft shadow; param is the blur in pixels
	kQuadRing = 3,
		// a ring with a glow outside it; param is the width
	kQuadGlow = 4,
		// a soft glow that fades outside the rectangle; param is the spread
	kQuadStreak = 5,
		// a band of light across the rectangle; uv: position 0 to 1, 0
		// along x or 1 along y, the band's width as a share
	kQuadImage = 6
		// a picture of the atlas; uv: its rectangle, 0 to 1
};


// As the shaders read it: four vec4 per instance.
struct Quad {
	float				rect[4];
		// left, top, width, height: units in a scene, pixels of the screen
		// after scale_quads()
	float				color[4];
		// red, green, blue, alpha, 0 to 1, not premultiplied
	float				shape[4];
		// corner radius, kind, turn in radians, param
	float				uv[4];
};


// The scale of a board of `width` by `height` units on a surface of
// `pixelWidth` by `pixelHeight` pixels: the step of R5's display scale that
// fits, or `current` when none does (the surface still has the size from
// before a resize, or none yet).
float					board_scale(uint32_t pixelWidth,
							uint32_t pixelHeight, float width, float height,
							float current);

// From units to pixels. A picture of the atlas (`atlasSize` pixels square)
// that is shown upright at its own size goes on whole pixels, so it stays
// sharp. Nothing changes at a scale of 1.
void					scale_quads(std::vector<Quad>& quads, float scale,
							int32_t atlasSize);


#endif	// GLASS_QUAD_H
