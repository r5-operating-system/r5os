/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * libr5display: picks the engine for a device and passes the calls on.
 */
#include "R5Display.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The engines the program registered (r5_display_register_engine) */
#define R5_DISPLAY_MAX_ENGINES 8
static const struct r5_display_engine *sEngines[R5_DISPLAY_MAX_ENGINES];
static size_t sEngineCount;

struct r5_display {
	const struct r5_display_engine *engine;
	void *state;
};


int
r5_display_register_engine(const struct r5_display_engine *engine)
{
	for (size_t i = 0; i < sEngineCount; i++) {
		if (sEngines[i] == engine)
			return 0;
	}
	if (engine == NULL || sEngineCount >= R5_DISPLAY_MAX_ENGINES)
		return -1;
	sEngines[sEngineCount++] = engine;
	return 0;
}


static const struct r5_display_engine *
find_engine(const struct r5_display_device *device)
{
	for (size_t i = 0; i < sEngineCount; i++) {
		if (sEngines[i]->probe(device))
			return sEngines[i];
	}
	return NULL;
}


static void
host_log(const struct r5_display_host *host, int level, const char *line)
{
	if (host != NULL && host->log != NULL)
		host->log(host->cookie, level, line);
}


struct r5_display *
r5_display_open(const struct r5_display_host *host,
	const struct r5_display_device *device)
{
	if (host == NULL || device == NULL
		|| host->size < sizeof(struct r5_display_host))
		return NULL;

	const struct r5_display_engine *engine = find_engine(device);
	if (engine == NULL) {
		char line[96];
		snprintf(line, sizeof(line), "r5_display: no engine for %04x:%04x",
			device->vendor, device->device);
		host_log(host, R5_DISPLAY_LOG_ERROR, line);
		return NULL;
	}

	struct r5_display *display = calloc(1, sizeof(*display));
	if (display == NULL)
		return NULL;
	display->engine = engine;
	display->state = engine->open(host, device);
	if (display->state == NULL) {
		free(display);
		return NULL;
	}
	return display;
}


int
r5_display_start(struct r5_display *display)
{
	return display->engine->start(display->state);
}


uint32_t
r5_display_connector_count(struct r5_display *display)
{
	return display->engine->connector_count(display->state);
}


int
r5_display_detect(struct r5_display *display, uint32_t connector,
	struct r5_display_connector_info *info)
{
	return display->engine->detect(display->state, connector, info);
}


int
r5_display_commit(struct r5_display *display,
	const struct r5_display_output *outputs, uint32_t count)
{
	return display->engine->commit(display->state, outputs, count);
}


int
r5_display_flip(struct r5_display *display, uint32_t connector,
	const struct r5_display_buffer *buffer)
{
	return display->engine->flip(display->state, connector, buffer);
}


void
r5_display_close(struct r5_display *display)
{
	if (display == NULL)
		return;
	display->engine->close(display->state);
	free(display);
}


const char *
r5_display_engine_name(struct r5_display *display)
{
	return display->engine->engine_name(display->state);
}


/*
 * One 18-byte detailed timing descriptor (VESA E-EDID, section 3.10.2).
 * edid is the base block, for the colour depth. False when the descriptor
 * is not a timing (pixel clock 0).
 */
/*
 * The video formats of CTA-861 (table "Video Timings") that an EDID can give
 * as a detailed timing on a 16:9 or 17:9 screen. The lines are those of one
 * field for the two interlaced ones, as in the EDID. The clock is that of 24,
 * 30, 60 or 120 Hz; the same formats at 1000/1001 of it have the same code.
 */
static const struct {
	uint8_t code;
	bool interlaced;
	uint16_t hActive, hTotal, vActive, vTotal;
	uint32_t clockKHz;
} kVideoFormats[] = {
	{ 1, false, 640, 800, 480, 525, 25200 },
	{ 2, false, 720, 858, 480, 525, 27027 },
	{ 4, false, 1280, 1650, 720, 750, 74250 },
	{ 5, true, 1920, 2200, 540, 562, 74250 },
	{ 16, false, 1920, 2200, 1080, 1125, 148500 },
	{ 17, false, 720, 864, 576, 625, 27000 },
	{ 19, false, 1280, 1980, 720, 750, 74250 },
	{ 20, true, 1920, 2640, 540, 562, 74250 },
	{ 31, false, 1920, 2640, 1080, 1125, 148500 },
	{ 32, false, 1920, 2750, 1080, 1125, 74250 },
	{ 33, false, 1920, 2640, 1080, 1125, 74250 },
	{ 34, false, 1920, 2200, 1080, 1125, 74250 },
	{ 41, false, 1280, 1980, 720, 750, 148500 },
	{ 47, false, 1280, 1650, 720, 750, 148500 },
	{ 60, false, 1280, 3300, 720, 750, 59400 },
	{ 61, false, 1280, 3960, 720, 750, 74250 },
	{ 62, false, 1280, 3300, 720, 750, 74250 },
	{ 63, false, 1920, 2200, 1080, 1125, 297000 },
	{ 64, false, 1920, 2640, 1080, 1125, 297000 },
	{ 93, false, 3840, 5500, 2160, 2250, 297000 },
	{ 94, false, 3840, 5280, 2160, 2250, 297000 },
	{ 95, false, 3840, 4400, 2160, 2250, 297000 },
	{ 96, false, 3840, 5280, 2160, 2250, 594000 },
	{ 97, false, 3840, 4400, 2160, 2250, 594000 },
	{ 98, false, 4096, 5500, 2160, 2250, 297000 },
	{ 99, false, 4096, 5280, 2160, 2250, 297000 },
	{ 100, false, 4096, 4400, 2160, 2250, 297000 },
	{ 101, false, 4096, 5280, 2160, 2250, 594000 },
	{ 102, false, 4096, 4400, 2160, 2250, 594000 }
};


/* The video code of a mode, 0 when it is not a format of a television. */
static uint8_t
cta_video_code(const struct r5_display_mode* mode, bool wide)
{
	bool interlaced = (mode->flags & R5_DISPLAY_MODE_INTERLACED) != 0;
	for (size_t i = 0; i < sizeof(kVideoFormats) / sizeof(kVideoFormats[0]);
			i++) {
		if (kVideoFormats[i].hActive != mode->hActive
			|| kVideoFormats[i].hTotal != mode->hTotal
			|| kVideoFormats[i].vActive != mode->vActive
			|| kVideoFormats[i].vTotal != mode->vTotal
			|| kVideoFormats[i].interlaced != interlaced)
			continue;
		/* An EDID has the clock in steps of 10 kHz. */
		uint32_t clock = kVideoFormats[i].clockKHz;
		uint32_t slower = (uint32_t)((uint64_t)clock * 1000 / 1001);
		if (mode->pixelClockKHz + 10 < slower
			|| mode->pixelClockKHz > clock + 10
			|| (mode->pixelClockKHz > slower + 10
				&& mode->pixelClockKHz + 10 < clock))
			continue;
		/* 720x480 and 720x576 have a second code for 16:9. */
		uint8_t code = kVideoFormats[i].code;
		return (code == 2 || code == 17) && wide ? code + 1 : code;
	}
	return 0;
}


static bool
parse_detailed_timing(const uint8_t *edid, const uint8_t *d,
	struct r5_display_mode *mode)
{
	uint32_t clock10k = d[0] | (d[1] << 8);
	if (clock10k == 0)
		return false;

	uint32_t hActive = d[2] | ((d[4] & 0xf0) << 4);
	uint32_t hBlank = d[3] | ((d[4] & 0x0f) << 8);
	uint32_t vActive = d[5] | ((d[7] & 0xf0) << 4);
	uint32_t vBlank = d[6] | ((d[7] & 0x0f) << 8);
	uint32_t hFront = d[8] | ((d[11] & 0xc0) << 2);
	uint32_t hSync = d[9] | ((d[11] & 0x30) << 4);
	uint32_t vFront = (d[10] >> 4) | ((d[11] & 0x0c) << 2);
	uint32_t vSync = (d[10] & 0x0f) | ((d[11] & 0x03) << 4);

	memset(mode, 0, sizeof(*mode));
	mode->pixelClockKHz = clock10k * 10;
	mode->hActive = hActive;
	mode->hFrontPorch = hFront;
	mode->hSync = hSync;
	mode->hTotal = hActive + hBlank;
	mode->vActive = vActive;
	mode->vFrontPorch = vFront;
	mode->vSync = vSync;
	mode->vTotal = vActive + vBlank;
	if (d[17] & 0x80)
		mode->flags |= R5_DISPLAY_MODE_INTERLACED;
	/* Digital separate sync: bit 2 vsync, bit 1 hsync polarity */
	if ((d[17] & 0x18) == 0x18) {
		if (d[17] & 0x04)
			mode->flags |= R5_DISPLAY_MODE_VSYNC_POSITIVE;
		if (d[17] & 0x02)
			mode->flags |= R5_DISPLAY_MODE_HSYNC_POSITIVE;
	}
	/* EDID 1.4, digital input: bits 6:4 of byte 20 are the colour depth
	 * (1: 6, 2: 8, 3: 10, 4: 12 bits per colour). Older EDIDs: 8. */
	mode->bitsPerColour = 8;
	if (edid[18] == 1 && edid[19] >= 4 && (edid[20] & 0x80) != 0) {
		switch ((edid[20] >> 4) & 0x7) {
			case 1: mode->bitsPerColour = 6; break;
			case 3: mode->bitsPerColour = 10; break;
			case 4: mode->bitsPerColour = 12; break;
			default: break;
		}
	}
	/* Bytes 12 to 14 are the size of the picture in mm; 3:2 lies between
	 * 4:3 and 16:9. */
	uint32_t width = d[12] | ((d[14] & 0xf0) << 4);
	uint32_t height = d[13] | ((d[14] & 0x0f) << 8);
	mode->hdmiVic = cta_video_code(mode, width * 2 > height * 3);
	return true;
}


static bool
edid_header_valid(const uint8_t *edid, size_t size)
{
	static const uint8_t header[8] = {0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0};
	return edid != NULL && size >= 128 && memcmp(edid, header, 8) == 0;
}


/*
 * EDID 1.3/1.4: the first 18-byte descriptor at byte 54 is the preferred
 * timing when its pixel clock is not zero (VESA E-EDID, section 3.10.2).
 */
bool
r5_display_edid_preferred_mode(const uint8_t *edid, size_t size,
	struct r5_display_mode *mode)
{
	if (!edid_header_valid(edid, size))
		return false;
	return parse_detailed_timing(edid, edid + 54, mode);
}


/*
 * The four descriptors of the base block (bytes 54, 72, 90, 108), then the
 * detailed timings of every CTA-861 extension block (tag 0x02): from the
 * offset in its byte 2 up to byte 127, 18 bytes each (CTA-861, section
 * 7.5). The same timing twice is listed once.
 */
uint32_t
r5_display_edid_modes(const uint8_t *edid, size_t size,
	struct r5_display_mode *modes, uint32_t max)
{
	if (!edid_header_valid(edid, size) || modes == NULL)
		return 0;
	uint32_t count = 0;
	size_t blocks = size / 128;
	for (size_t block = 0; block < blocks && count < max; block++) {
		const uint8_t *b = edid + block * 128;
		size_t first = 54;
		size_t end = 126;
		if (block > 0) {
			if (b[0] != 0x02 || b[2] < 4 || b[2] > 127)
				continue;
			first = b[2];
			end = 127;
		}
		for (size_t at = first; at + 18 <= end && count < max; at += 18) {
			struct r5_display_mode mode;
			if (!parse_detailed_timing(edid, b + at, &mode))
				continue;
			bool seen = false;
			for (uint32_t i = 0; i < count && !seen; i++)
				seen = memcmp(&modes[i], &mode, sizeof(mode)) == 0;
			if (!seen)
				modes[count++] = mode;
		}
	}
	return count;
}


/*
 * CTA-861, "HDR Static Metadata Data Block": the light of the code "value" is
 * 50 * 2^(value / 32) cd/m2. Here in 1/1000 cd/m2, for value / 32 below 1.
 */
static const uint32_t kLight[32] = {
	50000, 51095, 52214, 53357, 54525, 55719, 56939, 58186,
	59460, 60762, 62093, 63453, 64842, 66262, 67713, 69195,
	70711, 72259, 73841, 75458, 77111, 78799, 80525, 82288,
	84090, 85931, 87813, 89735, 91700, 93708, 95760, 97857
};


static uint32_t
light_of(uint8_t value)
{
	return value == 0 ? 0 : kLight[value % 32] << (value / 32);
}


/* The data blocks of CTA-861 from "at" up to "end". */
static void
parse_cta_hdr(const uint8_t* at, const uint8_t* end, struct r5_display_hdr* hdr)
{
	for (; at < end; at += 1 + (at[0] & 0x1f)) {
		uint32_t length = at[0] & 0x1f;
		if (length >= (uint32_t)(end - at))
			return;
		/* 7: the first byte says which block it is */
		if (at[0] >> 5 != 7 || length < 3)
			continue;
		const uint8_t* data = at + 1;
		if (data[0] == 0x05) {
			hdr->bt2020 = (data[1] & 0x80) != 0;
		} else if (data[0] == 0x06) {
			hdr->pq = (data[1] & 0x04) != 0;
			hdr->hlg = (data[1] & 0x08) != 0;
			uint32_t brightest = length >= 4 ? light_of(data[3]) : 0;
			uint32_t full = length >= 5 ? light_of(data[4]) : 0;
			hdr->brightest = (uint16_t)((brightest + 500) / 1000);
			hdr->brightestFull = (uint16_t)((full + 500) / 1000);
			/* brightest * (value / 255)^2 / 100 */
			hdr->darkest = 0;
			if (length >= 6) {
				hdr->darkest = (uint32_t)(((uint64_t)brightest * data[5]
					* data[5] + 325125) / 650250);
			}
		}
	}
}


/*
 * The data blocks are in a CTA-861 extension block (tag 0x02), from byte 4 up
 * to the detailed timings, or in a DisplayID one (tag 0x70), in its data
 * blocks with tag 0x81. A block with a wrong checksum is not used.
 */
bool
r5_display_edid_hdr(const uint8_t* edid, size_t size,
	struct r5_display_hdr* hdr)
{
	memset(hdr, 0, sizeof(*hdr));
	if (!edid_header_valid(edid, size))
		return false;
	for (size_t block = 1; block < size / 128; block++) {
		const uint8_t* b = edid + block * 128;
		uint8_t sum = 0;
		for (size_t i = 0; i < 128; i++)
			sum += b[i];
		if (sum != 0)
			continue;
		if (b[0] == 0x02 && b[1] >= 3 && b[2] >= 4 && b[2] <= 127) {
			parse_cta_hdr(b + 4, b + b[2], hdr);
		} else if (b[0] == 0x70) {
			/* version, length, 2 bytes; then tag, revision, length, data */
			size_t end = 5 + (size_t)b[2];
			if (end > 126)
				end = 126;
			for (size_t at = 5; at + 3 <= end; at += 3 + (size_t)b[at + 2]) {
				size_t last = at + 3 + b[at + 2];
				if (last > end)
					break;
				if (b[at] == 0x81)
					parse_cta_hdr(b + at + 3, b + last, hdr);
			}
		}
	}
	return hdr->pq && hdr->bt2020;
}


/* SMPTE ST 2084: from cd/m2 to a number from 0 to 1 */
static double
light_to_pq(double light)
{
	const double y = pow(light / 10000.0, 2610.0 / 16384.0);
	return pow((3424.0 / 4096.0 + 2413.0 / 128.0 * y)
		/ (1.0 + 2392.0 / 128.0 * y), 2523.0 / 32.0);
}


void
r5_display_hdr_table_make(struct r5_display_hdr_table* table, float white)
{
	table->white = white;
	for (int i = 0; i < 256; i++) {
		const double value = i / 255.0;
		table->light[i] = value <= 0.04045 ? value / 12.92
			: pow((value + 0.055) / 1.055, 2.4);
	}
	/* by the square root of the light, because the curve is steep near black */
	for (int i = 0; i <= R5_DISPLAY_HDR_STEPS; i++) {
		const double root = (double)i / R5_DISPLAY_HDR_STEPS;
		table->curve[i] = light_to_pq(root * root * white) * 255.0;
	}
}


void
r5_display_image_to_hdr(uint32_t* pixels, size_t count,
	const struct r5_display_hdr_table* table)
{
	enum { kSteps = R5_DISPLAY_HDR_STEPS };
	const float* light = table->light;
	const float* curve = table->curve;

	for (size_t i = 0; i < count; i++) {
		/* from BT.709 to BT.2020 (ITU-R BT.2087) */
		static const float kMatrix[3][3] = {
			{ 0.6274039f, 0.3292830f, 0.0433131f },
			{ 0.0690973f, 0.9195404f, 0.0113623f },
			{ 0.0163914f, 0.0880133f, 0.8955953f }
		};
		const uint32_t alpha = pixels[i] >> 24;
		uint32_t out = alpha << 24;
		float rgb[3];
		if (alpha == 0) {
			pixels[i] = 0;
			continue;
		}
		for (int c = 0; c < 3; c++) {
			uint32_t value = (pixels[i] >> (16 - 8 * c)) & 0xff;
			value = (value * 255 + alpha / 2) / alpha;
			rgb[c] = light[value > 255 ? 255 : value];
		}
		for (int c = 0; c < 3; c++) {
			float at = sqrtf(kMatrix[c][0] * rgb[0] + kMatrix[c][1] * rgb[1]
				+ kMatrix[c][2] * rgb[2]) * kSteps;
			int step = (int)at;
			if (step > kSteps - 1)
				step = kSteps - 1;
			const float value = curve[step]
				+ (curve[step + 1] - curve[step]) * (at - step);
			out |= (uint32_t)(value * alpha / 255.0f + 0.5f) << (16 - 8 * c);
		}
		pixels[i] = out;
	}
}


int
r5_display_hpd(struct r5_display *display, uint32_t connector)
{
	if (display == NULL || display->engine->hpd == NULL)
		return -1;
	return display->engine->hpd(display->state, connector);
}


int
r5_display_scanout_position(struct r5_display *display, uint32_t connector,
	struct r5_display_scanout *where)
{
	if (display == NULL || where == NULL
		|| display->engine->scanout_position == NULL)
		return -1;
	return display->engine->scanout_position(display->state, connector, where);
}


int
r5_display_flip_pending(struct r5_display* display, uint32_t connector)
{
	if (display == NULL || display->engine->flip_pending == NULL)
		return -1;
	return display->engine->flip_pending(display->state, connector);
}


int
r5_display_cursor(struct r5_display* display, uint32_t connector,
	const struct r5_display_cursor_state* cursor)
{
	if (display == NULL || cursor == NULL || display->engine->cursor == NULL)
		return -1;
	return display->engine->cursor(display->state, connector, cursor);
}


uint32_t
r5_display_cursor_max(struct r5_display* display)
{
	if (display == NULL || display->engine->cursor_max == NULL
		|| display->engine->cursor == NULL)
		return 0;
	return display->engine->cursor_max(display->state);
}


int
r5_display_power(struct r5_display* display, bool on)
{
	if (display == NULL || display->engine->power == NULL)
		return -1;
	return display->engine->power(display->state, on) == 0 ? 0 : -1;
}
