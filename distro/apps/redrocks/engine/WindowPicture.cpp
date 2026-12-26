/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A picture of the game on the panel of a window.
 */


#include "WindowPicture.h"

#include <stdlib.h>

#include <algorithm>

#include "Canvas.h"


namespace {


const uint32_t kOpaque = 0xff000000;

// How much ink a faint picture has, of 255: its weakest and strongest pixel.
const int kFaintLeast = 100;
const int kFaintMost = 160;
const int kFullLeast = 160;
const int kFullMost = 255;

// Two colours closer than this, of 255, are hard to tell apart.
const int kTooClose = 60;


int
brightness(uint32_t colour)
{
	return ((colour >> 16 & 0xff) * 299 + (colour >> 8 & 0xff) * 587
		+ (colour & 0xff) * 114) / 1000;
}


uint32_t
mix(uint32_t from, uint32_t to, int amount)
{
	uint32_t result = 0;
	for (int shift = 0; shift < 24; shift += 8) {
		const int a = from >> shift & 0xff;
		const int b = to >> shift & 0xff;
		result |= (uint32_t)(a + (b - a) * amount / 255) << shift;
	}
	return result;
}


}	// namespace


Picture
cut_out(const Picture& picture, uint8_t& background)
{
	background = kClear;
	Picture result = picture;
	std::vector<uint8_t>& pixels = result.pixels;
	if (pixels.empty()
		|| std::find(pixels.begin(), pixels.end(), kClear) != pixels.end())
		return result;

	std::vector<int> edge;
	for (int i = 0; i < (int)pixels.size(); i++) {
		const int x = i % picture.width;
		const int y = i / picture.width;
		if (x == 0 || y == 0 || x == picture.width - 1
			|| y == picture.height - 1)
			edge.push_back(i);
	}
	int counts[kColourCount] = {};
	for (const int i : edge)
		counts[pixels[i] % kColourCount]++;
	background = (uint8_t)(std::max_element(counts, counts + kColourCount)
		- counts);

	while (!edge.empty()) {
		const int i = edge.back();
		edge.pop_back();
		if (pixels[i] != background)
			continue;
		pixels[i] = kClear;
		if (i % picture.width > 0)
			edge.push_back(i - 1);
		if (i % picture.width < picture.width - 1)
			edge.push_back(i + 1);
		if (i >= picture.width)
			edge.push_back(i - picture.width);
		if (i + picture.width < (int)pixels.size())
			edge.push_back(i + picture.width);
	}
	return result;
}


std::vector<uint32_t>
window_pixels(const Picture& picture, const PanelColours& colours, bool faint)
{
	uint8_t background;
	const Picture cut = cut_out(picture, background);
	std::vector<uint32_t> result(cut.pixels.size(), 0);

	int drawn = 0;
	int lost = 0;
	int farthest = 1;
	const int panel = brightness(colours.panel);
	const int own = background == kClear ? 0
		: brightness(kColours[background]);
	for (size_t i = 0; i < cut.pixels.size(); i++) {
		if (cut.pixels[i] == kClear)
			continue;
		const uint32_t colour = kColours[cut.pixels[i] % kColourCount];
		result[i] = kOpaque | colour;
		if (cut.pixels[i] == background)
			continue;
		drawn++;
		lost += abs(brightness(colour) - panel) < kTooClose;
		farthest = std::max(farthest, abs(brightness(colour) - own));
	}
	// A sprite has its own colours everywhere, as in the game.
	if (background == kClear || (!faint && lost * 2 <= drawn))
		return result;

	const int least = faint ? kFaintLeast : kFullLeast;
	const int most = faint ? kFaintMost : kFullMost;
	for (size_t i = 0; i < cut.pixels.size(); i++) {
		if (cut.pixels[i] == kClear)
			continue;
		if (cut.pixels[i] == background) {
			// Closed in by lines: the panel is seen there too.
			result[i] = 0;
			continue;
		}
		const int distance = abs(brightness(result[i]) - own);
		result[i] = kOpaque | mix(colours.panel, colours.ink,
			least + (most - least) * distance / farthest);
	}
	return result;
}
