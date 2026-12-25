/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the picture the game draws.
 */


#include "Canvas.h"

#include <algorithm>


namespace TinRocket {


Canvas::Canvas()
	:
	fPixels(kWidth * kHeight, kBlack)
{
}


void
Canvas::Fill(uint8_t color)
{
	std::fill(fPixels.begin(), fPixels.end(), color);
}


void
Canvas::Draw(const Picture* picture, int32_t x, int32_t y)
{
	if (picture == NULL)
		return;
	int32_t firstColumn = std::max((int32_t)0, -x);
	int32_t lastColumn = std::min(picture->width, kWidth - x);
	int32_t firstRow = std::max((int32_t)0, -y);
	int32_t lastRow = std::min(picture->height, kHeight - y);
	for (int32_t row = firstRow; row < lastRow; row++) {
		const uint8_t* source = &picture->pixels[row * picture->width];
		uint8_t* target = &fPixels[(y + row) * kWidth];
		for (int32_t column = firstColumn; column < lastColumn; column++) {
			if (source[column] != kClearPixel)
				target[x + column] = source[column];
		}
	}
}


int32_t
Canvas::ViewStart(int32_t middle, int32_t size, int32_t tiles)
{
	const int32_t edge = 2 * 16;
	int32_t last = tiles * 16 - edge - size;
	return std::max(edge, std::min(middle - size / 2, last));
}


}	// namespace TinRocket
