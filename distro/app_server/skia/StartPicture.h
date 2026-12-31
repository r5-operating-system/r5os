/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The small picture that the card renders at each start, and how it is judged
 * (docs/design/gpu-linux-core/START-CHECKS.md). Without Skia, for the test on a PC
 * (scripts/test-start-picture.cpp).
 */
#ifndef START_PICTURE_H
#define START_PICTURE_H


#include <stdint.h>
#include <string.h>

// a file in C
extern "C" {
#include "r5_pixels.h"
}


static const int kStartPictureSide = 64;
static const int kStartImageSide = 32;
// where the image is in the picture
static const int kStartImageLeft = 24;
static const int kStartImageTop = 20;
// A blend may round another way.
static const int kStartPictureLimit = 4;
static const int kStartPictureTries = 3;

struct start_picture_rect {
	int			left, top, width, height;
	uint32_t	color;		// ARGB, straight alpha
};

static const uint32_t kStartPictureBack = 0xff20406f;

/*	In this order, on whole pixels, so that every card has the same edges. The last
	one goes over the image. */
static const start_picture_rect kStartPictureRects[] = {
	{ 0, 0, 16, 16, 0xffff0000 },
	{ 48, 0, 16, 16, 0xff00ff00 },
	{ 0, 48, 16, 16, 0xff0000ff },
	{ 45, 41, 19, 23, 0xfff0f0e0 },
};
static const start_picture_rect kStartPictureGlass = { 8, 8, 40, 24, 0x80ffb000 };


/*!	The image: every pixel has another color. Bytes B, G, R, A. */
static inline void
start_picture_image(uint8_t* bits)
{
	for (int y = 0; y < kStartImageSide; y++) {
		for (int x = 0; x < kStartImageSide; x++, bits += 4) {
			bits[0] = x * 8;
			bits[1] = y * 8;
			bits[2] = 255 - (x * 5 + y * 3) % 256;
			bits[3] = 255;
		}
	}
}


/*!	A color without alpha does not read what is below it: the first one goes into
	memory that nothing was written to yet.
*/
static inline void
start_picture_fill(uint8_t* bits, const start_picture_rect& rect)
{
	const int alpha = rect.color >> 24;
	for (int y = rect.top; y < rect.top + rect.height; y++) {
		uint8_t* pixel = bits + (y * kStartPictureSide + rect.left) * 4;
		for (int x = 0; x < rect.width; x++, pixel += 4) {
			for (int c = 0; c < 3; c++) {
				const int color = (rect.color >> (c * 8)) & 0xff;
				pixel[c] = alpha == 255 ? color
					: (color * alpha + pixel[c] * (255 - alpha) + 127) / 255;
			}
			pixel[3] = 255;
		}
	}
}


/*!	The picture as it has to be: kStartPictureSide squared, bytes B, G, R, A. */
static inline void
start_picture_expected(uint8_t* bits)
{
	start_picture_fill(bits, { 0, 0, kStartPictureSide, kStartPictureSide,
		kStartPictureBack });
	for (size_t i = 0; i < sizeof(kStartPictureRects)
			/ sizeof(kStartPictureRects[0]); i++)
		start_picture_fill(bits, kStartPictureRects[i]);

	uint8_t image[kStartImageSide * kStartImageSide * 4];
	start_picture_image(image);
	for (int y = 0; y < kStartImageSide; y++) {
		memcpy(bits + ((y + kStartImageTop) * kStartPictureSide
				+ kStartImageLeft) * 4,
			image + y * kStartImageSide * 4, kStartImageSide * 4);
	}
	start_picture_fill(bits, kStartPictureGlass);
}


enum start_picture_answer {
	START_PICTURE_RENDERED,		// "bits" has it
	START_PICTURE_HANGS,
	START_PICTURE_NOT_MADE
};

enum start_picture_verdict {
	START_CARD_RENDERS,
	START_CARD_WRONG,
	START_CARD_HANGS,
	START_CARD_NOT_CHECKED
};

/*	Has the card render the picture into "bits", all 0 before. */
typedef start_picture_answer (*start_picture_render)(void* cookie, uint8_t* bits);


/*!	A picture has to be wrong each time before the card is. "_share": of the last
	picture, the wrong pixels in tenths of a percent.
*/
static inline start_picture_verdict
start_picture_judge(start_picture_render render, void* cookie, int* _share)
{
	static const uint32_t kPixels = kStartPictureSide * kStartPictureSide;
	uint8_t expected[kPixels * 4];
	uint8_t bits[kPixels * 4];
	start_picture_expected(expected);
	*_share = 0;
	for (int i = 0; i < kStartPictureTries; i++) {
		memset(bits, 0, sizeof(bits));
		switch (render(cookie, bits)) {
			case START_PICTURE_HANGS:
				return START_CARD_HANGS;
			case START_PICTURE_NOT_MADE:
				return START_CARD_NOT_CHECKED;
			case START_PICTURE_RENDERED:
				break;
		}
		if (r5_pixels_compare(expected, bits, kPixels, kStartPictureLimit, _share,
				NULL) == 0)
			return START_CARD_RENDERS;
	}
	return START_CARD_WRONG;
}


#endif	// START_PICTURE_H
