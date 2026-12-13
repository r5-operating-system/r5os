/*
 * Copyright 2005, Jérôme Duval. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Inspired by SoundCapture from Be newsletter (Media Kit Basics: Consumers and Producers)
 */
 
#ifndef __DRAWING_TIBITS__
#define __DRAWING_TIBITS__

#include <GraphicsDefs.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Rect.h>
// SPDX-SnippetEnd

rgb_color ShiftColor(rgb_color , float );

bool operator==(const rgb_color &, const rgb_color &);
bool operator!=(const rgb_color &, const rgb_color &);

inline uchar
ShiftComponent(uchar component, float percent)
{
	// change the color by <percent>, make sure we aren't rounding
	// off significant bits
	if (percent >= 1)
		return (uchar)(component * (2 - percent));
	else
		return (uchar)(255 - percent * (255 - component));
}

inline rgb_color
Color(int32 r, int32 g, int32 b, int32 alpha = 255)
{
	rgb_color result;
	result.red = r;
	result.green = g;
	result.blue = b;
	result.alpha = alpha;

	return result;
}

const rgb_color kWhite = { 255, 255, 255, 255};
const rgb_color kBlack = { 0, 0, 0, 255};

const float kDarkness = 1.06;
const float kDimLevel = 0.6;

void ReplaceColor(BBitmap *bitmap, rgb_color from, rgb_color to);
void ReplaceTransparentColor(BBitmap *bitmap, rgb_color with);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

// The groove of the track and volume sliders: the original values in the
// light colours, tints of the panel colour in the dark mode, so no white
// line stays.
void GrooveColors(rgb_color& shadow, rgb_color& darkShadow, rgb_color& light,
	rgb_color& lightShadow);

// A thumb of the track or volume slider, a B_CMAP8 picture. In the light
// colours Draw() draws the original picture, as before. In the dark mode it
// draws a B_RGBA32 copy whose grays are tints of the panel colour, made again
// when the panel colour changes, so the thumb follows the groove.
class BBitmap;
class BView;
class ThemedBitmap {
public:
						ThemedBitmap(const BBitmap& original);
						~ThemedBitmap();

			void		Draw(BView* view, BRect source, BRect destination);

private:
			const BBitmap&	fOriginal;
			BBitmap*	fDark;
			rgb_color	fDarkPanel;
};
// SPDX-SnippetEnd

#endif

