/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the picture that the card renders at each start: what is judged as
 * right, and what as wrong. No Skia and no card.
 */

#include "../distro/apps/vulkanteapot/r5_pixels.c"

#include <stdio.h>
#include <stdlib.h>

#include "../distro/app_server/skia/StartPicture.h"


#define CHECK(what) \
	do { \
		if (!(what)) { \
			fprintf(stderr, "fail line %d: %s\n", __LINE__, #what); \
			exit(1); \
		} \
	} while (false)

static const int kSide = kStartPictureSide;
static const int kBytes = kSide * kSide * 4;


struct made_up_card {
	void	(*fault)(uint8_t* bits) = NULL;
	// how many pictures have the fault
	int		wrong = 0;
	int		hangsAt = 0;
	int		noneAt = 0;
	int		pictures = 0;
};


static start_picture_answer
render(void* cookie, uint8_t* bits)
{
	made_up_card* card = (made_up_card*)cookie;
	for (int i = 0; i < kBytes; i++)
		CHECK(bits[i] == 0);
	int picture = ++card->pictures;
	if (picture == card->hangsAt)
		return START_PICTURE_HANGS;
	if (picture == card->noneAt)
		return START_PICTURE_NOT_MADE;
	start_picture_expected(bits);
	if (card->fault != NULL && picture <= card->wrong)
		card->fault(bits);
	return START_PICTURE_RENDERED;
}


static start_picture_verdict
judge(made_up_card card, int pictures)
{
	int share = -1;
	start_picture_verdict verdict = start_picture_judge(render, &card, &share);
	CHECK(card.pictures == pictures);
	CHECK(share >= 0 && share <= 1000);
	return verdict;
}


static void
black(uint8_t* bits)
{
	memset(bits, 0, kBytes);
}


static void
swapped_channels(uint8_t* bits)
{
	for (int i = 0; i < kBytes; i += 4) {
		uint8_t blue = bits[i];
		bits[i] = bits[i + 2];
		bits[i + 2] = blue;
	}
}


static void
upside_down(uint8_t* bits)
{
	uint8_t row[kSide * 4];
	for (int y = 0; y < kSide / 2; y++) {
		uint8_t* a = bits + y * sizeof(row);
		uint8_t* b = bits + (kSide - 1 - y) * sizeof(row);
		memcpy(row, a, sizeof(row));
		memcpy(a, b, sizeof(row));
		memcpy(b, row, sizeof(row));
	}
}


static void
one_pixel_aside(uint8_t* bits)
{
	memmove(bits + 4, bits, kBytes - 4);
}


/*!	The memory is read with another tiling. */
static void
wrong_tiles(uint8_t* bits)
{
	uint8_t from[kBytes];
	memcpy(from, bits, kBytes);
	for (int i = 0; i < kSide * kSide; i++) {
		int tile = i / 64;
		int x = tile % 8 * 8 + i % 8;
		int y = tile / 8 * 8 + i / 8 % 8;
		memcpy(bits + (y * kSide + x) * 4, from + i * 4, 4);
	}
}


static void
no_image(uint8_t* bits)
{
	for (int y = 0; y < kStartImageSide; y++) {
		memset(bits + ((y + kStartImageTop) * kSide + kStartImageLeft) * 4, 0,
			kStartImageSide * 4);
	}
}


/*!	One small block of the picture: 64 of the 4096 pixels. */
static void
lost_block(uint8_t* bits)
{
	for (int y = 32; y < 40; y++)
		memset(bits + (y * kSide + 32) * 4, 0xee, 8 * 4);
}


static void
no_blend(uint8_t* bits)
{
	start_picture_rect rect = kStartPictureGlass;
	rect.color |= 0xff000000;
	start_picture_fill(bits, rect);
}


/*!	Another way to round: not a fault. */
static void
rounded(uint8_t* bits)
{
	for (int i = 0; i < kBytes; i++) {
		int value = bits[i] + i % 3 - 1;
		bits[i] = value < 0 ? 0 : value > 255 ? 255 : value;
	}
}


int
main()
{
	// what the picture is: neighbors in the image differ
	uint8_t bits[kBytes];
	start_picture_expected(bits);
	const uint8_t* corner = bits;
	CHECK(corner[0] == 0 && corner[2] == 0xff && corner[3] == 0xff);
	const uint8_t* pixel = bits + (40 * kSide + 30) * 4;
	CHECK(memcmp(pixel, pixel + 4, 4) != 0
		&& memcmp(pixel, pixel + kSide * 4, 4) != 0);

	// a good card, and one with a small bad luck
	CHECK(judge({}, 1) == START_CARD_RENDERS);
	CHECK(judge({ rounded, 9 }, 1) == START_CARD_RENDERS);
	CHECK(judge({ black, 1 }, 2) == START_CARD_RENDERS);
	CHECK(judge({ black, 2 }, 3) == START_CARD_RENDERS);

	void (*const kFaults[])(uint8_t*) = { black, swapped_channels, upside_down,
		one_pixel_aside, wrong_tiles, no_image, lost_block, no_blend };
	for (size_t i = 0; i < sizeof(kFaults) / sizeof(kFaults[0]); i++)
		CHECK(judge({ kFaults[i], 9 }, kStartPictureTries) == START_CARD_WRONG);

	CHECK(judge({ NULL, 0, 1 }, 1) == START_CARD_HANGS);
	CHECK(judge({ black, 9, 2 }, 2) == START_CARD_HANGS);
	CHECK(judge({ NULL, 0, 0, 1 }, 1) == START_CARD_NOT_CHECKED);
	CHECK(judge({ black, 9, 0, 2 }, 2) == START_CARD_NOT_CHECKED);
	puts("start picture ok");
	return 0;
}
