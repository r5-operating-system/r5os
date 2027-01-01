/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "Counter.h"

#include <algorithm>
#include <math.h>
#include <string.h>


namespace {

// The glyphs are our own, and only what the counter needs: the digits, the
// letters of DRAWN and FPS, a dash and a space. Five rows of three pixels,
// the same table as the mockup's GLYPHS.
struct Glyph {
	char		character;
	const char*	rows[5];
};

const Glyph kGlyphs[] = {
	{'0', {"111", "101", "101", "101", "111"}},
	{'1', {"010", "110", "010", "010", "111"}},
	{'2', {"111", "001", "111", "100", "111"}},
	{'3', {"111", "001", "111", "001", "111"}},
	{'4', {"101", "101", "111", "001", "001"}},
	{'5', {"111", "100", "111", "001", "111"}},
	{'6', {"111", "100", "111", "101", "111"}},
	{'7', {"111", "001", "001", "001", "001"}},
	{'8', {"111", "101", "111", "101", "111"}},
	{'9', {"111", "101", "111", "001", "111"}},
	{'F', {"111", "100", "110", "100", "100"}},
	{'P', {"111", "101", "111", "100", "100"}},
	{'S', {"111", "100", "111", "001", "111"}},
	{'D', {"110", "101", "101", "101", "110"}},
	{'R', {"110", "101", "110", "101", "101"}},
	{'A', {"010", "101", "111", "101", "101"}},
	{'W', {"101", "101", "101", "111", "101"}},
	{'N', {"110", "101", "101", "101", "101"}},
	{'-', {"000", "000", "111", "000", "000"}},
	{' ', {"000", "000", "000", "000", "000"}},
};

const float kPixelUnits = 3;	// one font pixel, in units
const float kMarginUnits = 12;	// from the right and the bottom edge
const float kYellow[4] = {1.0f, 0xcb / 255.0f, 0.0f, 1.0f};	// the window tab, #ffcb00
const float kShadow[4] = {0.0f, 0.0f, 0.0f, 1.0f};


const Glyph*
find_glyph(char character)
{
	for (const Glyph& glyph : kGlyphs) {
		if (glyph.character == character)
			return &glyph;
	}
	return NULL;
}

}	// namespace


int32
counter_layout(const char* const* lines, int32 lineCount, uint32 width,
	uint32 height, float scale, PixelRect* out, int32 maximum)
{
	// Whole pixels of the screen, so the squares stay sharp.
	const float kPixel = std::max(kPixelUnits, roundf(kPixelUnits * scale));
	const float kMargin = std::max(kMarginUnits, roundf(kMarginUnits * scale));

	int32 widest = 0;
	for (int32 l = 0; l < lineCount; l++) {
		int32 length = (int32)strlen(lines[l]);
		if (length > widest)
			widest = length;
	}
	// 3 columns and 1 gap per glyph, 5 rows and 1 gap per line; the gaps
	// leave room for the shadow.
	float right = (float)width - kMargin;
	float bottom = (float)height - kMargin;
	float left = right - widest * 4 * kPixel;
	float top = bottom - lineCount * 6 * kPixel;

	int32 count = 0;
	for (int pass = 0; pass < 2; pass++) {
		// The shadow first, one font pixel down and to the right.
		float shift = pass == 0 ? kPixel : 0;
		const float* color = pass == 0 ? kShadow : kYellow;
		for (int32 l = 0; l < lineCount; l++) {
			int32 length = (int32)strlen(lines[l]);
			int32 offset = widest - length;
			for (int32 i = 0; i < length; i++) {
				const Glyph* glyph = find_glyph(lines[l][i]);
				if (glyph == NULL)
					continue;
				for (int y = 0; y < 5; y++) {
					for (int x = 0; x < 3; x++) {
						if (glyph->rows[y][x] != '1' || count >= maximum)
							continue;
						PixelRect& square = out[count++];
						square.rect[0] = left + ((offset + i) * 4 + x) * kPixel + shift;
						square.rect[1] = top + (l * 6 + y) * kPixel + shift;
						square.rect[2] = kPixel;
						square.rect[3] = kPixel;
						memcpy(square.color, color, sizeof(square.color));
					}
				}
			}
		}
	}
	return count;
}
