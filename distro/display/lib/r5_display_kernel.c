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


static int
kernel_detect(void* _engine, uint32_t index,
	struct r5_display_connector_info* info)
{
	struct engine* engine = _engine;
	if (index >= engine->info.connector_count
		|| index >= R5_SCREEN_MAX_CONNECTORS)
		return -1;
	struct r5_screen_connector* connector = &engine->connectors[index];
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
	info->edidSize = connector->edid_size <= sizeof(info->edid)
		? connector->edid_size : sizeof(info->edid);
	memcpy(info->edid, connector->edid, info->edidSize);
	return 0;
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
		from_mode(&outputs[i].mode, &commit.outputs[i].mode);
	}
	return ioctl(engine->node, R5_SCREEN_COMMIT, &commit, sizeof(commit)) == 0
		? 0 : -1;
}


static int
kernel_flip(void* _engine, uint32_t connector,
	const struct r5_display_buffer* buffer)
{
	(void)_engine;
	(void)connector;
	(void)buffer;
	return -1;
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
	.commit = kernel_commit,
	.flip = kernel_flip,
	.close = kernel_close,
	.engine_name = kernel_name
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


void
r5_display_kernel_card(struct r5_display* display, uint16_t* _vendor,
	uint16_t* _device)
{
	bool isOpen = display != NULL && sEngine != NULL;
	*_vendor = isOpen ? sEngine->info.vendor : 0;
	*_device = isOpen ? sEngine->info.device : 0;
}
