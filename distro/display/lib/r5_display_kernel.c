/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

#include "R5DisplayKernel.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <r5_screen_calls.h>


struct engine {
	int node;
	struct r5_screen_info info;
	/* as the driver found them */
	struct r5_screen_connector connectors[R5_SCREEN_MAX_CONNECTORS];
	uint32_t seen[R5_SCREEN_MAX_CONNECTORS];	/* CHANGES, before that */
	bool isAnother[R5_SCREEN_MAX_CONNECTORS];
	/* what the last commit shows there; 0: nothing */
	uint16_t widths[R5_SCREEN_MAX_CONNECTORS];
	uint16_t heights[R5_SCREEN_MAX_CONNECTORS];
	uint8_t depths[R5_SCREEN_MAX_CONNECTORS];
	/* the pointer that the driver took last, since the last commit */
	struct r5_display_cursor_state cursors[R5_SCREEN_MAX_CONNECTORS];
	bool hasNoCursor[R5_SCREEN_MAX_CONNECTORS];
	uint32_t mainBuffer;
};

/* the one that is open; a program has one node of a driver */
static struct engine* sEngine;


/* --- between the words of both sides -------------------------------------- */

static void
to_mode(const struct r5_screen_mode* from, struct r5_display_mode* to)
{
	memset(to, 0, sizeof(*to));
	to->pixelClockKHz = from->clock;
	to->hActive = from->h_active;
	to->hFrontPorch = from->h_sync_start - from->h_active;
	to->hSync = from->h_sync_end - from->h_sync_start;
	to->hTotal = from->h_total;
	to->vActive = from->v_active;
	to->vFrontPorch = from->v_sync_start - from->v_active;
	to->vSync = from->v_sync_end - from->v_sync_start;
	to->vTotal = from->v_total;
	if ((from->flags & R5_SCREEN_MODE_HSYNC_POSITIVE) != 0)
		to->flags |= R5_DISPLAY_MODE_HSYNC_POSITIVE;
	if ((from->flags & R5_SCREEN_MODE_VSYNC_POSITIVE) != 0)
		to->flags |= R5_DISPLAY_MODE_VSYNC_POSITIVE;
}


static void
from_mode(const struct r5_display_mode* from, struct r5_screen_mode* to)
{
	memset(to, 0, sizeof(*to));
	to->clock = from->pixelClockKHz;
	to->h_active = from->hActive;
	to->h_sync_start = from->hActive + from->hFrontPorch;
	to->h_sync_end = to->h_sync_start + from->hSync;
	to->h_total = from->hTotal;
	to->v_active = from->vActive;
	to->v_sync_start = from->vActive + from->vFrontPorch;
	to->v_sync_end = to->v_sync_start + from->vSync;
	to->v_total = from->vTotal;
	if ((from->flags & R5_DISPLAY_MODE_HSYNC_POSITIVE) != 0)
		to->flags |= R5_SCREEN_MODE_HSYNC_POSITIVE;
	if ((from->flags & R5_DISPLAY_MODE_VSYNC_POSITIVE) != 0)
		to->flags |= R5_SCREEN_MODE_VSYNC_POSITIVE;
}


/* --- the engine ------------------------------------------------------------ */

static bool
kernel_probe(const struct r5_display_device* device)
{
	struct r5_screen_info info = {};

	/* accelerant and driver are of the same build */
	return ioctl(device->kernelNode, R5_SCREEN_GET_INFO, &info, sizeof(info))
			== 0
		&& info.version == R5_SCREEN_VERSION;
}


static void*
kernel_open(const struct r5_display_host* host,
	const struct r5_display_device* device)
{
	(void)host;
	struct engine* engine = calloc(1, sizeof(*engine));
	if (engine == NULL)
		return NULL;
	engine->node = device->kernelNode;
	if (ioctl(engine->node, R5_SCREEN_GET_INFO, &engine->info,
			sizeof(engine->info)) != 0) {
		free(engine);
		return NULL;
	}
	sEngine = engine;
	return engine;
}


static int
kernel_start(void* _engine)
{
	(void)_engine;
	/* the driver did it before there was a node */
	return 0;
}


static uint32_t
kernel_connector_count(void* _engine)
{
	return ((struct engine*)_engine)->info.connector_count;
}


static uint32_t
changes_of(const struct engine* engine)
{
	uint32_t changes = 0;
	ioctl(engine->node, R5_SCREEN_CHANGES, &changes, sizeof(changes));
	return changes;
}


static int
kernel_detect(void* _engine, uint32_t index,
	struct r5_display_connector_info* info)
{
	struct engine* engine = _engine;
	if (index >= engine->info.connector_count
		|| index >= R5_SCREEN_MAX_CONNECTORS)
		return -1;
	struct r5_screen_connector* connector = &engine->connectors[index];
	engine->seen[index] = changes_of(engine);
	memset(connector, 0, sizeof(*connector));
	connector->index = index;
	if (ioctl(engine->node, R5_SCREEN_DETECT, connector, sizeof(*connector))
			!= 0) {
		memset(connector, 0, sizeof(*connector));
		return -1;
	}
	memset(info, 0, sizeof(*info));
	info->index = index;
	info->type = connector->type;
	info->connected = connector->connected != 0;
	if (engine->isAnother[index]) {
		/* the one before is gone: say that first, and look again */
		engine->isAnother[index] = false;
		engine->seen[index]--;
		connector->connected = 0;
		info->connected = false;
	}
	info->edidSize = connector->edid_size <= sizeof(info->edid)
		? connector->edid_size : sizeof(info->edid);
	memcpy(info->edid, connector->edid, info->edidSize);
	return 0;
}


/* The core reads the screen only when something changed, because that takes long.
 * When another screen came in the place of one, that one goes first. */
static int
kernel_hpd(void* _engine, uint32_t index)
{
	struct engine* engine = _engine;
	if (index >= engine->info.connector_count
		|| index >= R5_SCREEN_MAX_CONNECTORS)
		return -1;
	const struct r5_screen_connector* before = &engine->connectors[index];
	/* an output needs an EDID, r5_screens.cpp */
	const bool was = before->connected != 0 && before->edid_size >= 128;
	const uint32_t changes = changes_of(engine);
	if (changes == engine->seen[index])
		return was;
	struct r5_screen_connector* now = calloc(1, sizeof(*now));
	if (now == NULL)
		return -1;
	now->index = index;
	int answer = -1;
	if (ioctl(engine->node, R5_SCREEN_DETECT, now, sizeof(*now)) == 0) {
		answer = now->connected != 0 && now->edid_size >= 128;
		if (was && answer == 1 && (now->edid_size != before->edid_size
				|| memcmp(now->edid, before->edid, now->edid_size) != 0)) {
			engine->isAnother[index] = true;
			answer = 0;
		}
		if (answer == was)
			engine->seen[index] = changes;
	}
	free(now);
	return answer;
}


static int
kernel_commit(void* _engine, const struct r5_display_output* outputs,
	uint32_t count)
{
	struct engine* engine = _engine;
	struct r5_screen_commit commit = {};
	if (count > R5_SCREEN_MAX_OUTPUTS)
		return -1;
	commit.count = count;
	for (uint32_t i = 0; i < count; i++) {
		commit.outputs[i].connector = outputs[i].connector;
		commit.outputs[i].buffer = (uint32_t)outputs[i].buffer.gpuAddress;
		commit.outputs[i].width = outputs[i].buffer.width;
		commit.outputs[i].height = outputs[i].buffer.height;
		commit.outputs[i].bytes_per_row = outputs[i].buffer.bytesPerRow;
		from_mode(&outputs[i].mode, &commit.outputs[i].mode);
		if (!outputs[i].colors.hdr)
			continue;
		commit.outputs[i].colors.hdr = 1;
		commit.outputs[i].colors.brightest = outputs[i].colors.brightest;
		commit.outputs[i].colors.brightest_average = outputs[i].colors.brightestFull;
		commit.outputs[i].colors.darkest = outputs[i].colors.darkest;
	}
	commit.main_buffer = engine->mainBuffer;
	memset(engine->cursors, 0, sizeof(engine->cursors));
	memset(engine->hasNoCursor, 0, sizeof(engine->hasNoCursor));
	if (ioctl(engine->node, R5_SCREEN_COMMIT, &commit, sizeof(commit)) != 0)
		return -1;
	memset(engine->widths, 0, sizeof(engine->widths));
	for (uint32_t i = 0; i < count; i++) {
		if (outputs[i].connector >= R5_SCREEN_MAX_CONNECTORS)
			continue;
		engine->widths[outputs[i].connector] = outputs[i].mode.hActive;
		engine->heights[outputs[i].connector] = outputs[i].mode.vActive;
		engine->depths[outputs[i].connector] = commit.outputs[i].colors.depth;
	}
	return 0;
}


static int
kernel_flip(void* _engine, uint32_t connector,
	const struct r5_display_buffer* buffer)
{
	struct r5_screen_flip flip = {
		.connector = connector,
		.buffer = (uint32_t)buffer->gpuAddress
	};
	return ioctl(((struct engine*)_engine)->node, R5_SCREEN_FLIP, &flip,
		sizeof(flip)) == 0 ? 0 : -1;
}


static int
kernel_flip_pending(void* _engine, uint32_t connector)
{
	struct r5_screen_flip flip = { .connector = connector };
	if (ioctl(((struct engine*)_engine)->node, R5_SCREEN_FLIP_PENDING, &flip,
			sizeof(flip)) != 0)
		return -1;
	return flip.pending != 0;
}


/* The driver says of a new image whether it takes it. After that only the place
 * changes, and nobody waits for that. */
static int
kernel_cursor(void* _engine, uint32_t connector,
	const struct r5_display_cursor_state* cursor)
{
	struct engine* engine = _engine;
	if (connector >= R5_SCREEN_MAX_CONNECTORS)
		return -1;
	struct r5_display_cursor_state* last = &engine->cursors[connector];
	struct r5_screen_cursor to = {
		.connector = connector,
		.flags = R5_SCREEN_CURSOR_LATER
	};
	bool isNew = false;
	/* a pointer beside the screen is on another one */
	const bool isHere = cursor->x > -(int32_t)cursor->width
		&& cursor->y > -(int32_t)cursor->height
		&& cursor->x < engine->widths[connector]
		&& cursor->y < engine->heights[connector];
	if (cursor->visible && cursor->gpuAddress != 0 && isHere) {
		if (cursor->bytesPerRow != cursor->width * 4)
			return -1;
		to.buffer = (uint32_t)cursor->gpuAddress;
		to.width = cursor->width;
		to.height = cursor->height;
		to.x = cursor->x;
		to.y = cursor->y;
		isNew = last->gpuAddress != cursor->gpuAddress
			|| last->width != cursor->width || last->height != cursor->height;
		if (isNew)
			to.flags = 0;
	} else if (engine->hasNoCursor[connector])
		return 0;
	engine->hasNoCursor[connector] = to.buffer == 0;
	if (ioctl(engine->node, R5_SCREEN_CURSOR, &to, sizeof(to)) != 0) {
		memset(last, 0, sizeof(*last));
		engine->hasNoCursor[connector] = false;
		return -1;
	}
	if (isNew)
		*last = *cursor;
	return 0;
}


static uint32_t
kernel_cursor_max(void* _engine)
{
	return ((struct engine*)_engine)->info.max_cursor;
}


static void
kernel_close(void* _engine)
{
	/* the driver clears up when the node closes */
	if (sEngine == _engine)
		sEngine = NULL;
	free(_engine);
}


static const char*
kernel_name(void* _engine)
{
	return ((struct engine*)_engine)->info.core;
}


const struct r5_display_engine r5_display_engine_kernel = {
	.name = "kernel",
	.probe = kernel_probe,
	.open = kernel_open,
	.start = kernel_start,
	.connector_count = kernel_connector_count,
	.detect = kernel_detect,
	.hpd = kernel_hpd,
	.commit = kernel_commit,
	.flip = kernel_flip,
	.close = kernel_close,
	.engine_name = kernel_name,
	.flip_pending = kernel_flip_pending,
	.cursor = kernel_cursor,
	.cursor_max = kernel_cursor_max
};


/* --- pictures and modes ---------------------------------------------------- */

status_t
r5_display_kernel_buffer_create(int node, uint32_t width, uint32_t height,
	struct r5_display_buffer* buffer, void** _address, area_id* _area)
{
	struct r5_screen_buffer about = {
		.width = width,
		.height = height
	};
	if (ioctl(node, R5_SCREEN_BUFFER_CREATE, &about, sizeof(about)) != 0)
		return errno;
	memset(buffer, 0, sizeof(*buffer));
	buffer->gpuAddress = about.number;
	buffer->width = width;
	buffer->height = height;
	buffer->bytesPerRow = about.bytes_per_row;
	buffer->format = R5_DISPLAY_FORMAT_XRGB8888;
	*_address = (void*)(addr_t)about.address;
	*_area = about.area;
	return B_OK;
}


void
r5_display_kernel_buffer_delete(int node,
	const struct r5_display_buffer* buffer)
{
	struct r5_screen_buffer about = { .number = (uint32_t)buffer->gpuAddress };
	ioctl(node, R5_SCREEN_BUFFER_DELETE, &about, sizeof(about));
}


uint32_t
r5_display_kernel_modes(struct r5_display* display, uint32_t connector,
	struct r5_display_mode* modes, uint32_t max)
{
	uint32_t count = 0;
	if (display == NULL || sEngine == NULL
		|| connector >= R5_SCREEN_MAX_CONNECTORS)
		return 0;
	const struct r5_screen_connector* from = &sEngine->connectors[connector];
	for (; count < max && count < from->mode_count
			&& count < R5_SCREEN_MAX_MODES; count++)
		to_mode(&from->modes[count], &modes[count]);
	return count;
}


const char*
r5_display_kernel_name(struct r5_display* display, uint32_t connector)
{
	return display == NULL || sEngine == NULL
			|| connector >= R5_SCREEN_MAX_CONNECTORS
		? "" : sEngine->connectors[connector].name;
}


bool
r5_display_kernel_can_hdr(struct r5_display* display, uint32_t connector)
{
	return display != NULL && sEngine != NULL
		&& connector < R5_SCREEN_MAX_CONNECTORS
		&& sEngine->connectors[connector].hdr != 0;
}


uint32_t
r5_display_kernel_depth(struct r5_display* display, uint32_t connector)
{
	return display != NULL && sEngine != NULL
			&& connector < R5_SCREEN_MAX_CONNECTORS
		? sEngine->depths[connector] : 0;
}


void
r5_display_kernel_set_main(struct r5_display* display, uint32_t number)
{
	if (display != NULL && sEngine != NULL)
		sEngine->mainBuffer = number;
}


int
r5_display_kernel_wait_blank(int node, uint32_t connector)
{
	return ioctl(node, R5_SCREEN_WAIT_BLANK, &connector, sizeof(connector)) == 0
		? 0 : -1;
}


int
r5_display_kernel_get_brightness(int node, uint32_t connector, float* brightness)
{
	struct r5_screen_brightness asked = { .connector = connector };
	if (ioctl(node, R5_SCREEN_GET_BRIGHTNESS, &asked, sizeof(asked)) != 0
		|| asked.max == 0)
		return -1;
	*brightness = (float)asked.level / asked.max;
	return 0;
}


int
r5_display_kernel_set_brightness(int node, uint32_t connector, float brightness)
{
	struct r5_screen_brightness asked = { .connector = connector };
	if (ioctl(node, R5_SCREEN_GET_BRIGHTNESS, &asked, sizeof(asked)) != 0)
		return -1;
	asked.level = (uint32_t)(brightness * asked.max + 0.5f);
	if (asked.level > asked.max)
		asked.level = asked.max;
	return ioctl(node, R5_SCREEN_SET_BRIGHTNESS, &asked, sizeof(asked)) == 0
		? 0 : -1;
}


void
r5_display_kernel_card(struct r5_display* display, uint16_t* _vendor,
	uint16_t* _device)
{
	bool isOpen = display != NULL && sEngine != NULL;
	*_vendor = isOpen ? sEngine->info.vendor : 0;
	*_device = isOpen ? sEngine->info.device : 0;
}
