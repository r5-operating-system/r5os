/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * From the units of a scene to the pixels of the screen.
 */


#include "GlassQuad.h"

#include <math.h>


namespace {

// The steps of R5's display scale (R5Scale.h in app_server) are quarters:
// 1, 1.25, 1.5, 1.75, 2, 2.5 and 3.
const float kStepsPerUnit = 4;
// app_server puts both edges of a view on whole pixels, so a view can be
// one pixel larger or smaller than its units times the scale.
const float kEdgeRounding = 1;
// A picture is at its own size when it differs less than this in pixels.
const float kSamePixels = 0.01f;


bool
fits(uint32_t pixels, float units, float scale)
{
	return fabsf(pixels - units * scale) <= kEdgeRounding;
}


}	// namespace


float
board_scale(uint32_t pixelWidth, uint32_t pixelHeight, float width,
	float height, float current)
{
	if (pixelWidth == 0 || pixelHeight == 0 || width < 1 || height < 1)
		return current;
	float scale = roundf(pixelWidth / width * kStepsPerUnit) / kStepsPerUnit;
	if (scale < 1 || !fits(pixelWidth, width, scale)
		|| !fits(pixelHeight, height, scale))
		return current;
	return scale;
}


void
scale_quads(std::vector<Quad>& quads, float scale, int32_t atlasSize)
{
	if (scale == 1)
		return;
	for (size_t i = 0; i < quads.size(); i++) {
		Quad& quad = quads[i];
		for (int j = 0; j < 4; j++)
			quad.rect[j] *= scale;
		quad.shape[0] *= scale;
		switch ((int)(quad.shape[1] + 0.5f)) {
			case kQuadShadow:
			case kQuadRing:
			case kQuadGlow:
				// a length
				quad.shape[3] *= scale;
				break;
			case kQuadGlass:
				quad.uv[0] = scale;
				break;
			case kQuadImage:
			{
				float width = (quad.uv[2] - quad.uv[0]) * atlasSize;
				float height = (quad.uv[3] - quad.uv[1]) * atlasSize;
				if (quad.shape[2] != 0
					|| fabsf(quad.rect[2] - width) > kSamePixels
					|| fabsf(quad.rect[3] - height) > kSamePixels)
					break;
				quad.rect[0] = roundf(quad.rect[0]);
				quad.rect[1] = roundf(quad.rect[1]);
				quad.rect[2] = roundf(width);
				quad.rect[3] = roundf(height);
				break;
			}
			default:
				break;
		}
	}
}
