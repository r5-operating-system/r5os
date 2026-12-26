/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 *
 * libr5display: picks the engine for a device and passes the calls on.
 */
#include "R5Display.h"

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
	/* 1920x1080 at 148.5 MHz is CEA VIC 16 */
	if (hActive == 1920 && vActive == 1080 && mode->hTotal == 2200
		&& mode->vTotal == 1125 && mode->pixelClockKHz == 148500)
		mode->hdmiVic = 16;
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
