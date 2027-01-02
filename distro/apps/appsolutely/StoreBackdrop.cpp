/*
 * SPDX-FileCopyrightText: 2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "StoreBackdrop.h"

#include <math.h>

#include <algorithm>
#include <new>


// The steps and numbers are those of the mockup the owner chose
// (docs/design/appsolutely/banner-mockup.png, 2 Jan 2027).

static const int32 kGrid = 170;
	// the work square, in cells: the middle square of the piece
static const int32 kSamples = 3;
	// samples per cell in each direction
static const float kTurn = 14.0f * M_PI / 180.0f;
static const int32 kPatchBlur = 5;
static const int32 kSoftBlur = 2;
	// the radius of a box blur done three times, close to a Gaussian blur
static const float kGrayWeight = 0.00008f;
	// gray and white count this little beside colour, so a pale app gets
	// the colours of its few coloured parts
static const float kSaturation = 1.35f;
// How much of the face lies over the colours, at the left and at the right.
static const float kLightVeil[2] = { 0.80f, 0.25f };
static const float kDarkVeil[2] = { 0.82f, 0.40f };


/*!	One box blur of \a count lines; the ends count on with their last value. */
static void
blur_lines(const float* from, float* to, int32 count, int32 lineStep, int32 step,
	int32 radius)
{
	float share = 1.0f / (2 * radius + 1);
	for (int32 line = 0; line < count; line++) {
		const float* source = from + line * lineStep;
		float* target = to + line * lineStep;
		float sum = source[0] * radius;
		for (int32 i = 0; i <= radius; i++)
			sum += source[i * step];
		for (int32 i = 0; i < kGrid; i++) {
			target[i * step] = sum * share;
			sum += source[std::min(i + radius + 1, kGrid - 1) * step]
				- source[std::max(i - radius, static_cast<int32>(0)) * step];
		}
	}
}


static void
blur(float* plane, float* scratch, int32 radius)
{
	for (int32 pass = 0; pass < 3; pass++) {
		blur_lines(plane, scratch, kGrid, kGrid, 1, radius);
		blur_lines(scratch, plane, kGrid, 1, kGrid, radius);
	}
}


bool
store_make_backdrop(const uint8* bits, int32 bytesPerRow, int32 left, int32 top,
	int32 width, int32 height, const uint8 face[3], bool dark, uint8* out,
	int32 outBytesPerRow)
{
	const int32 kCells = kGrid * kGrid;
	// blue, green, red, each times its weight; the weight; a scratch plane
	float* planes = new(std::nothrow) float[5 * kCells];
	if (planes == NULL)
		return false;
	float* weights = planes + 3 * kCells;
	float* scratch = planes + 4 * kCells;

	// the middle square of the piece, turned
	float step = static_cast<float>(std::min(width, height)) / kGrid;
	float centerX = left + width / 2.0f;
	float centerY = top + height / 2.0f;
	float cosine = cosf(kTurn);
	float sine = sinf(kTurn);
	for (int32 cell = 0; cell < kCells; cell++) {
		float color[3] = { 0, 0, 0 };
		for (int32 sample = 0; sample < kSamples * kSamples; sample++) {
			float x = (cell % kGrid - kGrid / 2
				+ (sample % kSamples + 0.5f) / kSamples) * step;
			float y = (cell / kGrid - kGrid / 2
				+ (sample / kSamples + 0.5f) / kSamples) * step;
			int32 pixelX = static_cast<int32>(floorf(centerX + cosine * x - sine * y));
			int32 pixelY = static_cast<int32>(floorf(centerY + sine * x + cosine * y));
			pixelX = std::max(left, std::min(left + width - 1, pixelX));
			pixelY = std::max(top, std::min(top + height - 1, pixelY));
			const uint8* pixel = bits + pixelY * bytesPerRow + pixelX * 4;
			for (int32 i = 0; i < 3; i++)
				color[i] += pixel[i];
		}
		for (int32 i = 0; i < 3; i++)
			color[i] /= kSamples * kSamples;
		float chroma = (std::max(color[0], std::max(color[1], color[2]))
			- std::min(color[0], std::min(color[1], color[2]))) / 255.0f;
		float weight = chroma * chroma + kGrayWeight;
		for (int32 i = 0; i < 3; i++)
			planes[i * kCells + cell] = color[i] * weight;
		weights[cell] = weight;
	}

	for (int32 i = 0; i < 4; i++)
		blur(planes + i * kCells, scratch, kPatchBlur);
	for (int32 i = 0; i < 3; i++) {
		float* plane = planes + i * kCells;
		for (int32 cell = 0; cell < kCells; cell++) {
			// the running sum of the blur can end a little under the least
			// weight, or under zero
			plane[cell] /= std::max(weights[cell], kGrayWeight);
			plane[cell] = std::max(0.0f, std::min(255.0f, plane[cell]));
		}
		blur(plane, scratch, kSoftBlur);
	}

	const float* veil = dark ? kDarkVeil : kLightVeil;
	const int32 edge = (kGrid - kBackdropSide) / 2;
	for (int32 y = 0; y < kBackdropSide; y++) {
		uint8* target = out + y * outBytesPerRow;
		for (int32 x = 0; x < kBackdropSide; x++) {
			int32 cell = (y + edge) * kGrid + x + edge;
			float gray = 0.114f * planes[cell] + 0.587f * planes[kCells + cell]
				+ 0.299f * planes[2 * kCells + cell];
			// the face gives way from a quarter to three quarters
			float way = ((x + 0.5f) / kBackdropSide - 0.25f) / 0.5f;
			way = std::max(0.0f, std::min(1.0f, way));
			way = way * way * (3 - 2 * way);
			float cover = veil[0] + (veil[1] - veil[0]) * way;
			for (int32 i = 0; i < 3; i++) {
				float value = gray + (planes[i * kCells + cell] - gray) * kSaturation;
				value = std::max(0.0f, std::min(255.0f, value));
				*target++ = static_cast<uint8>(value + (face[i] - value) * cover + 0.5f);
			}
			*target++ = 255;
		}
	}
	delete[] planes;
	return true;
}
