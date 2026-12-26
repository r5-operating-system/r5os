/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host test of the modes that libr5display takes from an EDID: the video codes
 * of CTA-861, which decide the range of the colours on HDMI (#6164).
 *
 * cc -Wall -Wextra -Idistro/display/lib scripts/test-display-edid.c \
 *	distro/display/lib/r5_display.c -o /tmp/test-display-edid && \
 *	/tmp/test-display-edid
 */
#include <stdio.h>
#include <string.h>

#include "R5Display.h"


struct test {
	const char* name;
	uint32_t clockKHz;
	uint32_t hActive, hTotal, vActive, vTotal;
	uint32_t widthMM, heightMM;
	int interlaced;
	int code;
};

static const struct test kTests[] = {
	{ "1080p60", 148500, 1920, 2200, 1080, 1125, 600, 340, 0, 16 },
	{ "1080p59.94", 148350, 1920, 2200, 1080, 1125, 600, 340, 0, 16 },
	{ "1080p50", 148500, 1920, 2640, 1080, 1125, 600, 340, 0, 31 },
	{ "1080p24", 74250, 1920, 2750, 1080, 1125, 600, 340, 0, 32 },
	{ "1080i60", 74250, 1920, 2200, 540, 562, 600, 340, 1, 5 },
	{ "720p60", 74250, 1280, 1650, 720, 750, 600, 340, 0, 4 },
	{ "720p50", 74250, 1280, 1980, 720, 750, 600, 340, 0, 19 },
	{ "480p, 16:9", 27000, 720, 858, 480, 525, 600, 340, 0, 3 },
	{ "480p, 4:3", 27000, 720, 858, 480, 525, 400, 300, 0, 2 },
	{ "576p, 16:9", 27000, 720, 864, 576, 625, 600, 340, 0, 18 },
	{ "640x480", 25170, 640, 800, 480, 525, 400, 300, 0, 1 },
	{ "2160p30", 297000, 3840, 4400, 2160, 2250, 600, 340, 0, 95 },
	{ "2160p60", 594000, 3840, 4400, 2160, 2250, 600, 340, 0, 97 },
	{ "1080p60, short blanking", 138500, 1920, 2080, 1080, 1111, 600, 340, 0,
		0 },
	{ "1080p70", 174500, 1920, 2200, 1080, 1133, 600, 340, 0, 0 },
	{ "1080p60, another clock", 148000, 1920, 2200, 1080, 1125, 600, 340, 0,
		0 },
	{ "1080 lines, interlaced bit", 148500, 1920, 2200, 1080, 1125, 600, 340,
		1, 0 },
	{ "2560x1440", 241500, 2560, 2720, 1440, 1481, 600, 340, 0, 0 }
};


int
main(void)
{
	int failed = 0;
	for (size_t i = 0; i < sizeof(kTests) / sizeof(kTests[0]); i++) {
		const struct test* t = &kTests[i];
		uint8_t edid[128] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
		uint8_t* d = edid + 54;
		uint32_t clock = t->clockKHz / 10;
		uint32_t hBlank = t->hTotal - t->hActive;
		uint32_t vBlank = t->vTotal - t->vActive;
		d[0] = clock & 0xff;
		d[1] = clock >> 8;
		d[2] = t->hActive & 0xff;
		d[3] = hBlank & 0xff;
		d[4] = (uint8_t)(((t->hActive >> 8) << 4) | (hBlank >> 8));
		d[5] = t->vActive & 0xff;
		d[6] = vBlank & 0xff;
		d[7] = (uint8_t)(((t->vActive >> 8) << 4) | (vBlank >> 8));
		d[12] = t->widthMM & 0xff;
		d[13] = t->heightMM & 0xff;
		d[14] = (uint8_t)(((t->widthMM >> 8) << 4) | (t->heightMM >> 8));
		d[17] = t->interlaced ? 0x98 : 0x18;

		struct r5_display_mode mode;
		int code = -1;
		if (r5_display_edid_preferred_mode(edid, sizeof(edid), &mode))
			code = mode.hdmiVic;
		int ok = code == t->code;
		printf("%s %s: %d\n", ok ? "PASS" : "FAIL", t->name, code);
		if (!ok)
			failed = 1;
	}
	return failed;
}
