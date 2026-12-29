/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Runs the screens through DRM, for r5_drm_screen.h. DRM and the core of the card
 * do the work: they read what a screen can do, choose clocks and pipes, and keep a
 * buffer in place while it is shown. This turns R5's words into theirs.
 *
 * A user of the screens is a file of DRM, as a program of Linux would have. It
 * owns the pictures, so that DRM clears up when the user goes.
 */


#include <drm/drm_atomic.h>
#include <drm/drm_atomic_uapi.h>
#include <drm/drm_connector.h>
#include <drm/drm_crtc.h>
#include <drm/drm_drv.h>
#include <drm/drm_edid.h>
#include <drm/drm_encoder.h>
#include <drm/drm_file.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem.h>
#include <drm/drm_modes.h>
#include <drm/drm_modeset_lock.h>
#include <drm/drm_print.h>
#include <drm/drm_vblank.h>
#include <linux/file.h>
#include <linux/iosys-map.h>
#include <linux/pci.h>

#include "drm_crtc_internal.h"

#include <r5_layer_haiku.h>

#include "r5_drm_core.h"
#include "r5_drm_screen.h"


/* enum r5_display_connector_type of R5Display.h, which is for programs */
#define TYPE_UNKNOWN	0
#define TYPE_HDMI		1
#define TYPE_DP			2
#define TYPE_BUILT_IN	3
#define TYPE_DVI		4
#define TYPE_VGA		5

struct buffer {
	struct list_head ofScreen;
	u32 number;						/* of the picture */
	u32 handle;						/* of its memory */
	u32 width, height;
	struct drm_framebuffer* picture;
	struct iosys_map kernel;		/* set while "isMapped" */
	bool isMapped;
};

struct r5_drm_screen {
	struct drm_device* device;
	struct r5_drm_file file;
	struct mutex lock;
	u32 connectorCount;
	struct drm_connector* connectors[R5_SCREEN_MAX_CONNECTORS];
	struct list_head buffers;
	struct drm_crtc* first;			/* of the last commit, or NULL */
};


/* #pragma mark - connectors */


static u32
type_of(const struct drm_connector* connector)
{
	switch (connector->connector_type) {
		case DRM_MODE_CONNECTOR_HDMIA:
		case DRM_MODE_CONNECTOR_HDMIB:
			return TYPE_HDMI;
		case DRM_MODE_CONNECTOR_DisplayPort:
			return TYPE_DP;
		case DRM_MODE_CONNECTOR_eDP:
		case DRM_MODE_CONNECTOR_LVDS:
		case DRM_MODE_CONNECTOR_DSI:
			return TYPE_BUILT_IN;
		case DRM_MODE_CONNECTOR_DVII:
		case DRM_MODE_CONNECTOR_DVID:
		case DRM_MODE_CONNECTOR_DVIA:
			return TYPE_DVI;
		case DRM_MODE_CONNECTOR_VGA:
			return TYPE_VGA;
		default:
			return TYPE_UNKNOWN;
	}
}


static void
find_connectors(struct r5_drm_screen* screen)
{
	struct drm_connector_list_iter all;
	struct drm_connector* connector;

	drm_connector_list_iter_begin(screen->device, &all);
	drm_for_each_connector_iter(connector, &all) {
		/* a screen that is only memory */
		if (connector->connector_type == DRM_MODE_CONNECTOR_WRITEBACK)
			continue;
		if (screen->connectorCount == R5_SCREEN_MAX_CONNECTORS)
			break;
		drm_connector_get(connector);
		screen->connectors[screen->connectorCount++] = connector;
	}
	drm_connector_list_iter_end(&all);
}


/* False for a mode that app_server cannot use. */
static bool
to_r5_mode(const struct drm_display_mode* mode, struct r5_screen_mode* to)
{
	if ((mode->flags & (DRM_MODE_FLAG_INTERLACE | DRM_MODE_FLAG_DBLSCAN
			| DRM_MODE_FLAG_3D_MASK)) != 0)
		return false;
	memset(to, 0, sizeof(*to));
	to->clock = mode->clock;
	to->h_active = mode->hdisplay;
	to->h_sync_start = mode->hsync_start;
	to->h_sync_end = mode->hsync_end;
	to->h_total = mode->htotal;
	to->v_active = mode->vdisplay;
	to->v_sync_start = mode->vsync_start;
	to->v_sync_end = mode->vsync_end;
	to->v_total = mode->vtotal;
	if ((mode->flags & DRM_MODE_FLAG_PHSYNC) != 0)
		to->flags |= R5_SCREEN_MODE_HSYNC_POSITIVE;
	if ((mode->flags & DRM_MODE_FLAG_PVSYNC) != 0)
		to->flags |= R5_SCREEN_MODE_VSYNC_POSITIVE;
	return true;
}


int
r5_drm_screen_detect(struct r5_drm_screen* screen,
	struct r5_screen_connector* about)
{
	struct drm_device* device = screen->device;
	struct drm_connector* connector;
	const struct drm_display_mode* mode;
	const u32 index = about->index;

	memset(about, 0, sizeof(*about));
	about->index = index;
	if (index >= screen->connectorCount)
		return R5_CORE_BAD_VALUE;
	connector = screen->connectors[index];
	about->type = type_of(connector);
	strscpy(about->name, connector->name, sizeof(about->name));

	mutex_lock(&device->mode_config.mutex);
	connector->funcs->fill_modes(connector, device->mode_config.max_width,
		device->mode_config.max_height);
	about->connected = connector->status == connector_status_connected;
	if (about->connected) {
		const struct drm_property_blob* edid = connector->edid_blob_ptr;

		/* DRM has them in order, with the preferred one first */
		list_for_each_entry(mode, &connector->modes, head) {
			if (about->mode_count == R5_SCREEN_MAX_MODES)
				break;
			if (to_r5_mode(mode, &about->modes[about->mode_count]))
				about->mode_count++;
		}
		if (edid != NULL) {
			/* whole blocks */
			about->edid_size = min_t(size_t, edid->length, R5_SCREEN_MAX_EDID)
				/ EDID_LENGTH * EDID_LENGTH;
			memcpy(about->edid, edid->data, about->edid_size);
		}
	}
	mutex_unlock(&device->mode_config.mutex);
	return R5_CORE_OK;
}


/* #pragma mark - buffers */


static struct buffer*
buffer_of(struct r5_drm_screen* screen, u32 number)
{
	struct buffer* buffer;

	list_for_each_entry(buffer, &screen->buffers, ofScreen) {
		if (buffer->number == number)
			return buffer;
	}
	return NULL;
}


/* after this DRM still has the picture, which goes by its number or with the
 * file */
static void
forget_buffer(struct buffer* buffer)
{
	if (buffer->isMapped)
		drm_gem_vunmap(buffer->picture->obj[0], &buffer->kernel);
	drm_framebuffer_put(buffer->picture);
	list_del(&buffer->ofScreen);
	kfree(buffer);
}


int
r5_drm_screen_buffer_create(struct r5_drm_screen* screen,
	struct r5_screen_buffer* about)
{
	struct drm_device* device = screen->device;
	struct drm_file* file = screen->file.drm;
	struct drm_mode_create_dumb memory = {
		.width = about->width,
		.height = about->height,
		.bpp = 32
	};
	struct drm_mode_fb_cmd2 picture = {
		.width = about->width,
		.height = about->height,
		.pixel_format = DRM_FORMAT_XRGB8888
	};
	struct buffer* buffer;
	void* address = NULL;
	int area = -1;
	u64 offset;
	int status;

	buffer = kzalloc_obj(*buffer);
	if (buffer == NULL)
		return R5_CORE_NO_MEMORY;

	/* memory as the core wants it for a screen: where, and how long a row is */
	status = drm_mode_create_dumb(device, &memory, file);
	if (status != 0)
		goto noMemory;
	picture.handles[0] = memory.handle;
	picture.pitches[0] = memory.pitch;
	status = drm_mode_addfb2(device, &picture, file);
	if (status != 0)
		goto noPicture;

	if (device->driver->dumb_map_offset != NULL) {
		status = device->driver->dumb_map_offset(file, device, memory.handle,
			&offset);
	} else {
		status = drm_gem_dumb_map_offset(file, device, memory.handle,
			&offset);
	}
	if (status == 0) {
		status = lx_haiku_mmap(screen->file.file, offset, memory.size, 1,
			&address, &area);
	}
	if (status != 0)
		goto noMapping;

	buffer->number = picture.fb_id;
	buffer->handle = memory.handle;
	buffer->width = about->width;
	buffer->height = about->height;
	buffer->picture = drm_framebuffer_lookup(device, file, picture.fb_id);
	mutex_lock(&screen->lock);
	list_add(&buffer->ofScreen, &screen->buffers);
	mutex_unlock(&screen->lock);

	about->number = buffer->number;
	about->bytes_per_row = memory.pitch;
	about->bytes = memory.size;
	about->address = (unsigned long)address;
	about->area = area;
	return R5_CORE_OK;

noMapping:
	drm_mode_rmfb(device, picture.fb_id, file);
noPicture:
	drm_gem_handle_delete(file, memory.handle);
noMemory:
	kfree(buffer);
	return r5_drm_answer(status);
}


int
r5_drm_screen_buffer_delete(struct r5_drm_screen* screen, uint32_t number)
{
	struct buffer* buffer;
	u32 handle;

	mutex_lock(&screen->lock);
	buffer = buffer_of(screen, number);
	if (buffer == NULL) {
		mutex_unlock(&screen->lock);
		return R5_CORE_BAD_VALUE;
	}
	handle = buffer->handle;
	forget_buffer(buffer);
	drm_mode_rmfb(screen->device, number, screen->file.drm);
	mutex_unlock(&screen->lock);
	/* what a program still sees keeps the memory */
	drm_gem_handle_delete(screen->file.drm, handle);
	return R5_CORE_OK;
}


void*
r5_drm_screen_kernel_address(struct r5_drm_screen* screen, uint32_t number,
	uint32_t* _bytesPerRow)
{
	struct buffer* buffer;
	void* address = NULL;

	mutex_lock(&screen->lock);
	buffer = buffer_of(screen, number);
	if (buffer != NULL && !buffer->isMapped)
		buffer->isMapped = drm_gem_vmap(buffer->picture->obj[0],
			&buffer->kernel) == 0;
	if (buffer != NULL && buffer->isMapped) {
		address = buffer->kernel.is_iomem
			? (void __force*)buffer->kernel.vaddr_iomem : buffer->kernel.vaddr;
		*_bytesPerRow = buffer->picture->pitches[0];
	}
	mutex_unlock(&screen->lock);
	return address;
}


/* #pragma mark - showing */


/*	The mode of the connector itself, because it has more than R5 knows of it. */
static struct drm_display_mode*
mode_of(struct drm_connector* connector, const struct r5_screen_mode* wanted)
{
	struct drm_display_mode* mode;
	struct r5_screen_mode is;

	list_for_each_entry(mode, &connector->modes, head) {
		if (to_r5_mode(mode, &is) && memcmp(&is, wanted, sizeof(is)) == 0)
			return mode;
	}
	return NULL;
}


/*	A pipe for the connector that is not in "taken": the one it has, if it can stay
	there, so that a screen that does not change is left alone. */
static struct drm_crtc*
pipe_for(struct drm_connector* connector, u32 taken)
{
	struct drm_crtc* now = connector->state->crtc;
	struct drm_encoder* encoder;
	u32 possible = 0;
	struct drm_crtc* pipe;

	if (now != NULL && (taken & drm_crtc_mask(now)) == 0)
		return now;
	drm_connector_for_each_possible_encoder(connector, encoder)
		possible |= encoder->possible_crtcs;
	/* one that is dark, before one that another screen may keep */
	drm_for_each_crtc(pipe, connector->dev) {
		if ((possible & ~taken & drm_crtc_mask(pipe)) != 0
				&& !pipe->state->enable)
			return pipe;
	}
	drm_for_each_crtc(pipe, connector->dev) {
		if ((possible & ~taken & drm_crtc_mask(pipe)) != 0)
			return pipe;
	}
	return NULL;
}


/*	Describes the whole of it to DRM: a mode, a connector and a picture for each
	pipe in use, and nothing for the others. All locks are held. */
static int
describe(struct r5_drm_screen* screen, const struct r5_screen_commit* commit,
	struct drm_atomic_commit* state, struct drm_crtc** _first)
{
	struct drm_mode_set sets[R5_SCREEN_MAX_OUTPUTS] = {};
	struct drm_connector* connectors[R5_SCREEN_MAX_OUTPUTS];
	struct drm_crtc* pipe;
	u32 taken = 0;
	u32 i;
	int status;

	/* first those that show something, so that nobody takes their pipe */
	for (i = 0; i < 2 * commit->count; i++) {
		const u32 which = i % commit->count;
		const struct r5_screen_output* output = &commit->outputs[which];
		struct drm_connector* connector;
		struct buffer* buffer;
		struct drm_mode_set* set = &sets[which];

		if (output->connector >= screen->connectorCount)
			return -EINVAL;
		connector = screen->connectors[output->connector];
		if ((connector->state->crtc != NULL) != (i < commit->count))
			continue;
		connectors[which] = connector;
		buffer = buffer_of(screen, output->buffer);
		set->mode = mode_of(connector, &output->mode);
		if (set->mode == NULL || buffer == NULL
				|| buffer->width < set->mode->hdisplay
				|| buffer->height < set->mode->vdisplay)
			return -EINVAL;
		set->fb = buffer->picture;
		set->connectors = &connectors[which];
		set->num_connectors = 1;
		set->crtc = pipe_for(connector, taken);
		if (set->crtc == NULL)
			return -ENOSPC;
		taken |= drm_crtc_mask(set->crtc);
	}

	/* what goes off, before what takes its connector */
	drm_for_each_crtc(pipe, screen->device) {
		struct drm_mode_set off = { .crtc = pipe };

		if ((taken & drm_crtc_mask(pipe)) != 0)
			continue;
		status = __drm_atomic_helper_set_config(&off, state);
		if (status != 0)
			return status;
	}
	for (i = 0; i < commit->count; i++) {
		status = __drm_atomic_helper_set_config(&sets[i], state);
		if (status != 0)
			return status;
	}
	*_first = commit->count > 0 ? sets[0].crtc : NULL;
	return 0;
}


int
r5_drm_screen_commit(struct r5_drm_screen* screen,
	const struct r5_screen_commit* commit, int test)
{
	struct drm_device* device = screen->device;
	struct drm_modeset_acquire_ctx locks;
	struct drm_crtc* first = NULL;
	int status = 0;
	u32 i, j;

	if (commit->count > R5_SCREEN_MAX_OUTPUTS)
		return R5_CORE_BAD_VALUE;
	for (i = 0; i < commit->count; i++) {
		for (j = 0; j < i; j++) {
			if (commit->outputs[i].connector == commit->outputs[j].connector)
				return R5_CORE_BAD_VALUE;
		}
	}

	mutex_lock(&screen->lock);
	/* for the modes of the connectors */
	mutex_lock(&device->mode_config.mutex);
	DRM_MODESET_LOCK_ALL_BEGIN(device, locks, 0, status);
	{
		struct drm_atomic_commit* state = drm_atomic_commit_alloc(device);

		status = -ENOMEM;
		if (state != NULL) {
			state->acquire_ctx = &locks;
			status = describe(screen, commit, state, &first);
			if (status == 0) {
				status = test != 0 ? drm_atomic_check_only(state)
					: drm_atomic_commit(state);
			}
			drm_atomic_commit_put(state);
		}
	}
	DRM_MODESET_LOCK_ALL_END(device, locks, status);
	mutex_unlock(&device->mode_config.mutex);
	if (status == 0 && test == 0)
		screen->first = first;
	mutex_unlock(&screen->lock);
	return r5_drm_answer(status);
}


int
r5_drm_screen_frames(struct r5_drm_screen* screen)
{
	struct drm_crtc* pipe;
	u64 before;
	int frames = 0;

	mutex_lock(&screen->lock);
	pipe = screen->first;
	if (pipe != NULL && drm_crtc_vblank_get(pipe) == 0) {
		before = drm_crtc_vblank_count(pipe);
		msleep(100);
		frames = drm_crtc_vblank_count(pipe) - before;
		drm_crtc_vblank_put(pipe);
	}
	mutex_unlock(&screen->lock);
	return frames;
}


/* #pragma mark - the user */


void
r5_drm_screen_info(struct r5_drm_screen* screen, struct r5_screen_info* info)
{
	const struct drm_device* device = screen->device;

	memset(info, 0, sizeof(*info));
	info->version = R5_SCREEN_VERSION;
	info->connector_count = screen->connectorCount;
	info->max_width = device->mode_config.max_width;
	info->max_height = device->mode_config.max_height;
	strscpy(info->core, device->driver->name, sizeof(info->core));
}


int
r5_drm_screen_open(struct drm_device* device, struct r5_drm_screen** _screen)
{
	struct r5_drm_screen* screen;
	int status;

	if (!drm_core_check_feature(device, DRIVER_ATOMIC))
		return R5_CORE_NOT_SUPPORTED;
	screen = kzalloc_obj(*screen);
	if (screen == NULL)
		return R5_CORE_NO_MEMORY;
	screen->device = device;
	mutex_init(&screen->lock);
	INIT_LIST_HEAD(&screen->buffers);
	status = r5_drm_file_open(device, &screen->file);
	if (status != 0) {
		kfree(screen);
		return r5_drm_answer(status);
	}
	find_connectors(screen);
	*_screen = screen;
	return R5_CORE_OK;
}


void
r5_drm_screen_close(struct r5_drm_screen* screen)
{
	struct buffer* buffer;
	struct buffer* next;
	static const struct r5_screen_commit kNothing = {};
	u32 i;

	/* DRM itself would leave them on, without a picture */
	if (r5_drm_screen_commit(screen, &kNothing, 0) != R5_CORE_OK)
		drm_err(screen->device, "the screens do not go off\n");
	list_for_each_entry_safe(buffer, next, &screen->buffers, ofScreen)
		forget_buffer(buffer);
	fput(screen->file.file);
	flush_delayed_fput();
	for (i = 0; i < screen->connectorCount; i++)
		drm_connector_put(screen->connectors[i]);
	kfree(screen);
}
