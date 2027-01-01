/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef IMAGE_RUNS_HOST_TEXT_VIEW_H
#define IMAGE_RUNS_HOST_TEXT_VIEW_H


// What distro/ui/ImageRuns.h uses of <TextView.h>, for
// scripts/test-image-runs.cpp on the host.


#include <stddef.h>
#include <stdint.h>


typedef int32_t int32;
typedef uint32_t uint32;
typedef uint16_t uint16;
typedef uint8_t uint8;


struct rgb_color {
	uint8	red;
	uint8	green;
	uint8	blue;
	uint8	alpha;
};


inline rgb_color
make_color(uint8 red, uint8 green, uint8 blue, uint8 alpha = 255)
{
	rgb_color color = { red, green, blue, alpha };
	return color;
}


class BFont {
public:
	float Size() const { return fSize; }
	void SetSize(float size) { fSize = size; }

private:
	float fSize = 12;
};


struct text_run {
	int32		offset;
	BFont		font;
	rgb_color	color;
};


struct text_run_array {
	int32		count;
	text_run	runs[8];
};


#endif	// IMAGE_RUNS_HOST_TEXT_VIEW_H
