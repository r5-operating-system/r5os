/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The colors of an HDR film for an ordinary screen. All of it is in one table,
 * so the processor and any graphics card show the same picture
 * (docs/FFMPEG.md, "HDR films"). There is nothing of FFmpeg or Haiku in here:
 * scripts/test-hdr-colors.cpp runs it on the host.
 */
#ifndef HDR_COLORS_H
#define HDR_COLORS_H


#include <stddef.h>
#include <stdint.h>


enum {
	// The table has a color for each of 65 x 65 x 65 places, with Y next to
	// each other, then Cb, then Cr. Place 64 is one more than the largest
	// number of a sample. No color and black are at a place, for the limited
	// range, so greys stay grey.
	kHDRTableBits	= 6,
	kHDRTableSize	= (1 << kHDRTableBits) + 1,
	kHDRTableCount	= kHDRTableSize * kHDRTableSize * kHDRTableSize * 4,
		// numbers in it: blue, green, red and alpha
	kHDRTableOne	= 255 * 64
		// This is 1. There is room below 0 and above 1, because the place
		// next to a color can be outside of what a screen has.
};

// What the brightness of the film is for, in cd/m2.
static const float kHDRDefaultPeak = 1000;
static const float kHDRMaxPeak = 10000;
// ITU-R BT.2408: white of an ordinary film next to an HDR one.
static const float kHDRWhite = 203;


struct hdr_source {
	bool	hlg;
		// hybrid log-gamma, or else the perceptual quantizer (PQ)
	float	peak;
		// see hdr_peak(); HLG does not use it
	float	toColors[3][4];
		// from Y, Cb and Cr, as a part of the place of the table with the
		// highest number, to the red, green and blue of the film. The last
		// column is added.
	float	primaries[4][2];
		// x and y of red, green, blue and white
};

struct hdr_planes {
	const uint8_t*	data[3];
		// Without colors the last two are NULL.
	int				bytesPerRow[3];
	int				chromaStep;
		// numbers from one Cb to the next: 1, or 2 when Cr is in between
	int				chromaShiftX;
	int				chromaShiftY;
	int				depth;
		// bits of a number, 8 to 16. More than 8 are in two bytes.
	int				shift;
		// how far these bits are to the left
};


// The brightest that the film can have, from what is known of it: the screen it
// was made on and its brightest pixel. 0 is unknown.
float hdr_peak(float screenPeak, float brightestPixel);

void hdr_make_table(const hdr_source& source, int16_t* table);

// Rows from "first" to before "end" of a picture, to B_RGB32.
void hdr_convert(const int16_t* table, const hdr_planes& planes, int width,
	int first, int end, uint8_t* target, int bytesPerRow);
// The same without special instructions of the processor.
void hdr_convert_plain(const int16_t* table, const hdr_planes& planes,
	int width, int first, int end, uint8_t* target, int bytesPerRow);


#endif	// HDR_COLORS_H
