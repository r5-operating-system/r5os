/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of the modes that app_server gets of a screen (r5_mode_list.h). The list is
 * that of an ordinary HDMI screen, 38 modes in Linux's order: the preferred one, then
 * the largest first, and of one size the fastest first.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../distro/graphics/src/add-ons/accelerants/common/r5_mode_list.h"


#define CHECK(what) \
	do { \
		if (!(what)) { \
			fprintf(stderr, "fail line %d: %s\n", __LINE__, #what); \
			exit(1); \
		} \
	} while (false)


struct listed {
	uint32 clock;
	uint16 width, hTotal, height, vTotal;
};


// width, height and totals of CTA-861 and of VESA's DMT
static const listed kScreen[] = {
	{ 148500, 1920, 2200, 1080, 1125 },
	{ 297000, 1920, 2200, 1080, 1125 }, { 297000, 1920, 2640, 1080, 1125 },
	{ 148500, 1920, 2200, 1080, 1125 }, { 148352, 1920, 2200, 1080, 1125 },
	{ 148500, 1920, 2640, 1080, 1125 }, { 74250, 1920, 2200, 1080, 1125 },
	{ 74176, 1920, 2200, 1080, 1125 }, { 74250, 1920, 2640, 1080, 1125 },
	{ 74250, 1920, 2750, 1080, 1125 }, { 74176, 1920, 2750, 1080, 1125 },
	{ 146250, 1680, 2240, 1050, 1089 }, { 108000, 1600, 1800, 900, 1000 },
	{ 135000, 1280, 1688, 1024, 1066 }, { 108000, 1280, 1688, 1024, 1066 },
	{ 106500, 1440, 1904, 900, 934 }, { 83500, 1280, 1680, 800, 831 },
	{ 108000, 1152, 1600, 864, 900 }, { 74250, 1280, 1650, 720, 750 },
	{ 74176, 1280, 1650, 720, 750 }, { 74250, 1280, 1980, 720, 750 },
	{ 78750, 1024, 1312, 768, 800 }, { 75000, 1024, 1328, 768, 806 },
	{ 65000, 1024, 1344, 768, 806 }, { 57284, 832, 1152, 624, 667 },
	{ 50000, 800, 1040, 600, 666 }, { 49500, 800, 1056, 600, 625 },
	{ 40000, 800, 1056, 600, 628 }, { 36000, 800, 1024, 600, 625 },
	{ 27000, 720, 864, 576, 625 }, { 27000, 720, 864, 576, 625 },
	{ 27027, 720, 858, 480, 525 }, { 27000, 720, 858, 480, 525 },
	{ 31500, 640, 840, 480, 500 }, { 31500, 640, 832, 480, 520 },
	{ 30240, 640, 864, 480, 525 }, { 25200, 640, 800, 480, 525 },
	{ 25175, 640, 800, 480, 525 }
};
static const uint32 kCount = sizeof(kScreen) / sizeof(kScreen[0]);


static r5_display_mode
make(const listed& from)
{
	r5_display_mode mode;
	memset(&mode, 0, sizeof(mode));
	mode.pixelClockKHz = from.clock;
	mode.hActive = from.width;
	mode.hTotal = from.hTotal;
	mode.vActive = from.height;
	mode.vTotal = from.vTotal;
	return mode;
}


static bool
has(const r5_display_mode* modes, uint32 count, uint32 width, uint32 height,
	uint32 rate)
{
	uint32 found = 0;
	for (uint32 i = 0; i < count; i++) {
		if (modes[i].hActive == width && modes[i].vActive == height
			&& r5_mode_rate(modes[i]) == rate)
			found++;
	}
	CHECK(found <= 1);
	return found == 1;
}


static uint32
sizes(const r5_display_mode* modes, uint32 count)
{
	uint32 different = 0;
	for (uint32 i = 0; i < count; i++) {
		uint32 j = 0;
		while (modes[j].hActive != modes[i].hActive
			|| modes[j].vActive != modes[i].vActive)
			j++;
		different += j == i;
	}
	return different;
}


static void
test_many()
{
	r5_display_mode modes[kCount + 1];
	for (uint32 i = 0; i < kCount; i++)
		modes[i] = make(kScreen[i]);
	CHECK(kCount == 38);
	// why Display had one size: there was room for eight
	CHECK(sizes(modes, 8) == 1 && sizes(modes, kCount) == 14);
	// one that is interlaced has its size and rate only once
	modes[kCount] = modes[0];
	modes[kCount].flags = R5_DISPLAY_MODE_INTERLACED;
	modes[kCount].vActive = 1081;

	const r5_display_mode first = modes[0];
	uint32 count = r5_mode_list_tidy(modes, kCount + 1);
	CHECK(memcmp(&modes[0], &first, sizeof(first)) == 0);
	CHECK(sizes(modes, count) == 14);
	// 60 twice, 30 and 29.97, 24 and 23.976, and 576 lines twice
	CHECK(count == kCount - 4);
	CHECK(has(modes, count, 1920, 1080, 600) && has(modes, count, 1920, 1080, 599)
		&& has(modes, count, 1920, 1080, 1200)
		&& has(modes, count, 1920, 1080, 240));
	CHECK(has(modes, count, 1280, 720, 600) && has(modes, count, 1280, 720, 599)
		&& has(modes, count, 1280, 720, 500));
	CHECK(has(modes, count, 720, 576, 500) && has(modes, count, 640, 480, 599));
	CHECK(r5_mode_list_tidy(modes, count) == count);

	// every one of them is found, also 50 and 60 Hz with the same clock
	for (uint32 i = 0; i < count; i++)
		CHECK(r5_mode_list_find(modes, count, modes[i]) == &modes[i]);
	const r5_display_mode* slow = r5_mode_list_find(modes, count,
		make({ 148500, 1920, 2640, 1080, 1125 }));
	CHECK(slow != NULL && r5_mode_rate(*slow) == 500);
	// one that is not there: the nearest rate of that size, or nothing
	const r5_display_mode* near = r5_mode_list_find(modes, count,
		make({ 85500, 1680, 1800, 1050, 1070 }));
	CHECK(near != NULL && near->hActive == 1680);
	CHECK(r5_mode_list_find(modes, count, make({ 9999, 1000, 1100, 700, 720 }))
		== NULL);
}


//!	A built-in panel: its own size at two rates.
static void
test_panel()
{
	r5_display_mode modes[] = { make({ 143940, 1920, 2142, 1080, 1120 }),
		make({ 115150, 1920, 2142, 1080, 1120 }) };
	CHECK(r5_mode_list_tidy(modes, 2) == 2);
	CHECK(r5_mode_rate(modes[0]) == 600 && r5_mode_rate(modes[1]) == 480);
	modes[1] = modes[0];
	CHECK(r5_mode_list_tidy(modes, 2) == 1);
	CHECK(r5_mode_list_tidy(modes, 0) == 0);
	memset(&modes[0], 0, sizeof(modes[0]));
	CHECK(r5_mode_rate(modes[0]) == 0);
}


int
main()
{
	test_many();
	test_panel();
	printf("mode list ok\n");
	return 0;
}
