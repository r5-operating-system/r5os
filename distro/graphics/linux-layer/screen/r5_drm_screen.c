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
#include <drm/drm_property.h>
#include <drm/drm_vblank.h>
#include <linux/file.h>
#include <linux/hdmi.h>
#include <linux/iosys-map.h>
#include <linux/pci.h>

#include <uapi/drm/drm_mode.h>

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
	u32 number;
	u32 handle;						/* of its memory */
	struct drm_framebuffer* picture;	/* as it was shown last */
	struct iosys_map kernel;		/* set while "isMapped" */
	bool isMapped;
};

/* a picture of the part that draws, for the debugger of the kernel */
struct seen {
	struct drm_gem_object* memory;	/* NULL: none here */
	u32 number;
	u32 bytesPerRow;
	struct iosys_map kernel;
};

struct r5_drm_screen {
	struct drm_device* device;
	struct r5_drm_file file;
	struct mutex lock;
	u32 connectorCount;
	struct drm_connector* connectors[R5_SCREEN_MAX_CONNECTORS];
	/* the depth that the core asks for by itself */
	u8 depths[R5_SCREEN_MAX_CONNECTORS];
	struct list_head buffers;
	/* by the number of the connector, since the last commit */
	struct drm_crtc* pipes[R5_SCREEN_MAX_CONNECTORS];
	struct drm_crtc_commit* flips[R5_SCREEN_MAX_CONNECTORS];
	u32 cursors[R5_SCREEN_MAX_CONNECTORS];	/* the buffer, 0: not known */
	/* What each showed last, also while all are off. The part that draws may give a
	 * buffer back while a screen shows it. */
	struct drm_framebuffer* shown[R5_SCREEN_MAX_CONNECTORS];
	u32 shownNumbers[R5_SCREEN_MAX_CONNECTORS];
	/* the same, for r5_drm_screen_keep() */
	struct drm_framebuffer* kept[R5_SCREEN_MAX_CONNECTORS];
	u32 keptNumbers[R5_SCREEN_MAX_CONNECTORS];
	struct drm_crtc* first;			/* of the last commit, or NULL */
	/* two take turns on a screen in HDR, and one more while they change */
	struct seen seen[3];
	/* smaller sizes in the commit that is described now (small_mode()) */
	struct drm_display_mode small[R5_SCREEN_MAX_OUTPUTS];
};

/* a buffer of the part that draws */
struct offered {
	struct list_head ofAll;
	struct drm_gem_object* memory;
	u32 number;
	u32 width, height, bytesPerRow;
	u32 format;						/* of DRM */
	struct drm_framebuffer* picture;	/* once it was shown */
};

/* Numbers go up by 256: app_server's flips take them for addresses in the memory of
 * the card, which have to be a multiple of that. */
#define NUMBER_STEP	256u
#define OFFERED		0x80000000u

/* What both parts know. Whoever has "sLock" may take a lock of the driver, not
 * the lock of a screen. */
static DEFINE_MUTEX(sLock);
static LIST_HEAD(sOffered);
static u32 sLastNumber;
static struct {
	struct drm_gem_object* memory;
	u32 number;
	u32 width, height, bytesPerRow;
} sOwn;
/* of a core whose memory can move, or NULL */
static int (*sPin)(struct drm_gem_object* memory);
static void (*sUnpin)(struct drm_gem_object* memory);
/* of a core that does not tell DRM about a bad link, or NULL */
static int (*sLink)(struct drm_connector* connector);
/* of a core that tells how many bits it sends, or NULL */
static int (*sDepth)(const struct drm_crtc_state* pipe);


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
		/* nobody shows anything now, so nobody changed it: set_colors() */
		screen->depths[screen->connectorCount]
			= connector->state->max_requested_bpc;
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


/*	Whether HDR can go over this connector to the screen that is there now. The core
	says what it can by the properties that it gave the connector. Whether it fits is
	for a commit. */
static bool
can_hdr(struct drm_connector* connector)
{
	const struct drm_display_info* info = &connector->display_info;
	const struct drm_property* colors = connector->colorspace_property;
	const struct drm_property* light
		= connector->dev->mode_config.hdr_output_metadata_property;
	const struct drm_property_enum* one;

	if ((info->hdr_sink_metadata.hdmi_type1.eotf
				& BIT(HDMI_EOTF_SMPTE_ST2084)) == 0
			|| info->bpc < 10
			|| connector->max_bpc_property == NULL
			|| light == NULL || colors == NULL
			|| drm_mode_obj_find_prop_id(&connector->base, light->base.id) == NULL
			|| drm_mode_obj_find_prop_id(&connector->base, colors->base.id) == NULL)
		return false;
	list_for_each_entry(one, &colors->enum_list, head) {
		if (one->value == DRM_MODE_COLORIMETRY_BT2020_RGB)
			return true;
	}
	return false;
}


/* the usual ones, the largest first */
static const struct {
	u16 width, height;
} kSmallSizes[] = {
	{ 2560, 1600 }, { 2560, 1440 }, { 1920, 1200 }, { 1920, 1080 }, { 1680, 1050 },
	{ 1600, 1200 }, { 1600, 900 }, { 1440, 900 }, { 1280, 1024 }, { 1366, 768 },
	{ 1280, 800 }, { 1280, 720 }, { 1024, 768 }, { 800, 600 }
};


/*	The mode for size "which" of kSmallSizes on a built-in panel. The panel has one
	size, and i915 lists only that one; its panel fitter makes a smaller picture as
	large as the panel, when a program asks for a size of its own at the panel's rate.
	amdgpu does the same, and lists some itself. So this is the mode that the panel
	prefers with another size in it, as amdgpu makes them. False: not on this screen, or
	it has that size already. The caller has the lock of the connector's modes. */
static bool
small_mode(struct drm_connector* connector, u32 which,
	struct drm_display_mode* mode)
{
	const struct drm_display_mode* own = list_first_entry_or_null(
		&connector->modes, struct drm_display_mode, head);
	const u16 width = kSmallSizes[which].width;
	const u16 height = kSmallSizes[which].height;
	const struct drm_display_mode* other;
	struct r5_screen_mode usable;

	if (type_of(connector) != TYPE_BUILT_IN || own == NULL
			|| !to_r5_mode(own, &usable)
			|| width > own->hdisplay || height > own->vdisplay)
		return false;
	list_for_each_entry(other, &connector->modes, head) {
		if (other->hdisplay == width && other->vdisplay == height
				&& to_r5_mode(other, &usable))
			return false;
	}
	drm_mode_init(mode, own);
	mode->type &= ~DRM_MODE_TYPE_PREFERRED;
	mode->hdisplay = width;
	mode->vdisplay = height;
	drm_mode_set_name(mode);
	drm_mode_set_crtcinfo(mode, 0);
	return true;
}


int
r5_drm_screen_detect(struct r5_drm_screen* screen,
	struct r5_screen_connector* about)
{
	struct drm_device* device = screen->device;
	struct drm_connector* connector;
	const struct drm_display_mode* mode;
	struct drm_display_mode small;
	const u32 index = about->index;
	u32 i;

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

		about->hdr = can_hdr(connector);
		/* DRM has them in order, with the preferred one first */
		list_for_each_entry(mode, &connector->modes, head) {
			if (about->mode_count == R5_SCREEN_MAX_MODES)
				break;
			if (to_r5_mode(mode, &about->modes[about->mode_count]))
				about->mode_count++;
		}
		for (i = 0; i < ARRAY_SIZE(kSmallSizes)
				&& about->mode_count < R5_SCREEN_MAX_MODES; i++) {
			if (small_mode(connector, i, &small)
					&& to_r5_mode(&small, &about->modes[about->mode_count]))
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


int
r5_drm_screen_can_hdr(struct r5_drm_screen* screen, uint32_t connector)
{
	struct drm_device* device = screen->device;
	bool can;

	if (connector >= screen->connectorCount)
		return 0;
	mutex_lock(&device->mode_config.mutex);
	can = can_hdr(screen->connectors[connector]);
	mutex_unlock(&device->mode_config.mutex);
	return can;
}


int
r5_drm_screen_brightness(struct r5_drm_screen* screen,
	struct r5_screen_brightness* asked, int sets)
{
	if (asked->connector >= screen->connectorCount)
		return R5_CORE_BAD_VALUE;
	return r5_drm_light(screen->connectors[asked->connector], asked, sets);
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


static u32
next_number(void)
{
	u32 number;

	mutex_lock(&sLock);
	sLastNumber = (sLastNumber + NUMBER_STEP) & ~OFFERED;
	if (sLastNumber == 0)
		sLastNumber = NUMBER_STEP;
	number = sLastNumber;
	mutex_unlock(&sLock);
	return number;
}


/* a picture in memory that "file" has a handle for; the size is checked */
static struct drm_framebuffer*
make_picture(struct drm_device* device, struct drm_file* file, u32 handle,
	u64 bytes, u32 width, u32 height, u32 bytesPerRow, u32 format)
{
	struct drm_mode_fb_cmd2 wanted = {
		.width = width,
		.height = height,
		.pixel_format = format,
		.handles[0] = handle,
		.pitches[0] = bytesPerRow
	};

	if (width == 0 || height == 0 || bytesPerRow / 4 < width
			|| (u64)bytesPerRow * height > bytes)
		return ERR_PTR(-EINVAL);
	return drm_internal_framebuffer_create(device, &wanted, file);
}


static bool
has_shape(const struct drm_framebuffer* picture,
	const struct r5_screen_output* output)
{
	return (output->width == 0 && output->height == 0
			&& output->bytes_per_row == 0)
		|| (picture->width == output->width && picture->height == output->height
			&& picture->pitches[0] == output->bytes_per_row);
}


/* the picture with this number, with a reference, or NULL */
static struct drm_framebuffer*
picture_of(struct r5_drm_screen* screen, u32 number)
{
	struct drm_file* file = screen->file.drm;
	struct drm_framebuffer* picture = NULL;
	struct buffer* buffer = buffer_of(screen, number);
	struct offered* offered;

	if (buffer != NULL) {
		drm_framebuffer_get(buffer->picture);
		return buffer->picture;
	}
	mutex_lock(&sLock);
	list_for_each_entry(offered, &sOffered, ofAll) {
		u32 handle;

		if (offered->number != number
				|| offered->memory->dev != screen->device)
			continue;
		if (offered->picture == NULL && drm_gem_handle_create(file,
				offered->memory, &handle) == 0) {
			picture = make_picture(screen->device, file, handle,
				offered->memory->size, offered->width, offered->height,
				offered->bytesPerRow, offered->format);
			/* the picture itself keeps the memory */
			drm_gem_handle_delete(file, handle);
			if (!IS_ERR(picture))
				offered->picture = picture;
		}
		picture = offered->picture;
		if (picture != NULL)
			drm_framebuffer_get(picture);
		break;
	}
	mutex_unlock(&sLock);
	return picture;
}


/*	What a commit shows on an output, with a reference, or NULL. A buffer keeps the
	picture that it has until keep_pictures(): the commit may be refused, or a test. */
static struct drm_framebuffer*
picture_for(struct r5_drm_screen* screen, const struct r5_screen_commit* commit,
	const struct drm_mode_set* sets, u32 which)
{
	const struct r5_screen_output* output = &commit->outputs[which];
	struct buffer* buffer = buffer_of(screen, output->buffer);
	struct drm_framebuffer* picture;
	u32 i;

	if (buffer != NULL && !has_shape(buffer->picture, output)) {
		/* two screens that show the same have one picture */
		for (i = 0; i < commit->count; i++) {
			if (sets[i].fb != NULL
					&& commit->outputs[i].buffer == output->buffer
					&& has_shape(sets[i].fb, output)) {
				drm_framebuffer_get(sets[i].fb);
				return sets[i].fb;
			}
		}
		picture = make_picture(screen->device, screen->file.drm, buffer->handle,
			buffer->picture->obj[0]->size, output->width, output->height,
			output->bytes_per_row, buffer->picture->format->format);
		return IS_ERR(picture) ? NULL : picture;
	}
	picture = picture_of(screen, output->buffer);
	if (picture != NULL || output->buffer < OFFERED)
		return picture;
	/* The part that draws gave it back after a flip. The screen still has it. */
	if (screen->shownNumbers[output->connector] == output->buffer)
		picture = screen->shown[output->connector];
	else if (screen->keptNumbers[output->connector] == output->buffer)
		picture = screen->kept[output->connector];
	if (picture != NULL)
		drm_framebuffer_get(picture);
	else if (which == 0 && commit->main_buffer != 0)
		picture = picture_of(screen, commit->main_buffer);
	return picture;
}


/* after a commit: the buffers have the pictures that the screens show now */
static void
keep_pictures(struct r5_drm_screen* screen, const struct r5_screen_commit* commit,
	const struct drm_mode_set* sets)
{
	u32 i;

	/* the main screen last: with two sizes of one buffer, its size stays */
	for (i = commit->count; i-- > 0;) {
		struct buffer* buffer = buffer_of(screen, commit->outputs[i].buffer);
		struct drm_framebuffer* before;

		if (buffer == NULL || buffer->picture == sets[i].fb)
			continue;
		before = buffer->picture;
		drm_framebuffer_get(sets[i].fb);
		buffer->picture = sets[i].fb;
		drm_framebuffer_put(before);
	}
}


/* "picture" may be NULL */
static void
note_shown(struct r5_drm_screen* screen, u32 connector, u32 number,
	struct drm_framebuffer* picture)
{
	struct drm_framebuffer* before = screen->shown[connector];

	if (picture != NULL)
		drm_framebuffer_get(picture);
	screen->shown[connector] = picture;
	screen->shownNumbers[connector] = number;
	if (before != NULL)
		drm_framebuffer_put(before);
}


void
r5_drm_screen_keep(struct r5_drm_screen* screen, int keep)
{
	u32 i;

	mutex_lock(&screen->lock);
	for (i = 0; i < R5_SCREEN_MAX_CONNECTORS; i++) {
		struct drm_framebuffer* before = screen->kept[i];

		screen->kept[i] = keep != 0 ? screen->shown[i] : NULL;
		screen->keptNumbers[i] = keep != 0 ? screen->shownNumbers[i] : 0;
		if (screen->kept[i] != NULL)
			drm_framebuffer_get(screen->kept[i]);
		if (before != NULL)
			drm_framebuffer_put(before);
	}
	mutex_unlock(&screen->lock);
}


static atomic_t sChanges;
static DEFINE_MUTEX(sChangeLock);
static void (*sChangeHook)(void);


static void
screens_changed(struct drm_device* device)
{
	atomic_inc(&sChanges);
	mutex_lock(&sChangeLock);
	if (sChangeHook != NULL)
		sChangeHook();
	mutex_unlock(&sChangeLock);
}


void
r5_drm_screen_tell(void (*hook)(void))
{
	lx_task_enter_wait();
	mutex_lock(&sChangeLock);
	sChangeHook = hook;
	mutex_unlock(&sChangeLock);
}


uint32_t
r5_drm_screen_changes(void)
{
	return atomic_read(&sChanges);
}


/* what app_server draws into on its main screen: "buffer", or NULL */
static void
set_own(const struct buffer* buffer)
{
	struct drm_gem_object* before;

	mutex_lock(&sLock);
	before = sOwn.memory;
	memset(&sOwn, 0, sizeof(sOwn));
	if (buffer != NULL) {
		sOwn.memory = buffer->picture->obj[0];
		drm_gem_object_get(sOwn.memory);
		sOwn.number = buffer->number;
		sOwn.width = buffer->picture->width;
		sOwn.height = buffer->picture->height;
		sOwn.bytesPerRow = buffer->picture->pitches[0];
	}
	mutex_unlock(&sLock);
	if (before != NULL)
		drm_gem_object_put(before);
}


static void
unmap(struct buffer* buffer)
{
	struct drm_gem_object* memory = buffer->picture->obj[0];

	if (!buffer->isMapped)
		return;
	drm_gem_vunmap(memory, &buffer->kernel);
	if (sUnpin != NULL)
		sUnpin(memory);
	buffer->isMapped = false;
}


/* after this DRM still has the picture, which goes by its number or with the
 * file */
static void
forget_buffer(struct buffer* buffer)
{
	unmap(buffer);
	drm_framebuffer_put(buffer->picture);
	list_del(&buffer->ofScreen);
	kfree(buffer);
}


static int
make_buffer(struct r5_drm_screen* screen, struct r5_screen_buffer* about,
	bool forProgram)
{
	struct drm_device* device = screen->device;
	struct drm_file* file = screen->file.drm;
	struct drm_mode_create_dumb memory = {
		.width = about->width,
		.height = about->height,
		.bpp = 32
	};
	struct drm_framebuffer* picture;
	struct buffer* buffer;
	void* address = NULL;
	int area = -1;
	u64 offset;
	int status;

	if (about->format != R5_SCREEN_FORMAT_8
			&& about->format != R5_SCREEN_FORMAT_10)
		return R5_CORE_BAD_VALUE;
	buffer = kzalloc_obj(*buffer);
	if (buffer == NULL)
		return R5_CORE_NO_MEMORY;

	/* memory as the core wants it for a screen: where, and how long a row is */
	status = drm_mode_create_dumb(device, &memory, file);
	if (status != 0)
		goto noMemory;
	picture = make_picture(device, file, memory.handle, memory.size,
		about->width, about->height, memory.pitch,
		about->format == R5_SCREEN_FORMAT_10 ? DRM_FORMAT_XBGR2101010
			: DRM_FORMAT_XRGB8888);
	status = PTR_ERR_OR_ZERO(picture);
	if (status != 0)
		goto noPicture;

	if (!forProgram)
		offset = 0;
	else if (device->driver->dumb_map_offset != NULL) {
		status = device->driver->dumb_map_offset(file, device, memory.handle,
			&offset);
	} else {
		status = drm_gem_dumb_map_offset(file, device, memory.handle,
			&offset);
	}
	if (status == 0 && forProgram) {
		status = lx_haiku_mmap(screen->file.file, offset, memory.size, 1,
			&address, &area);
	}
	if (status != 0)
		goto noMapping;

	buffer->number = next_number();
	buffer->handle = memory.handle;
	buffer->picture = picture;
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
	drm_framebuffer_put(picture);
noPicture:
	drm_gem_handle_delete(file, memory.handle);
noMemory:
	kfree(buffer);
	return r5_drm_answer(status);
}


int
r5_drm_screen_buffer_create(struct r5_drm_screen* screen,
	struct r5_screen_buffer* about)
{
	return make_buffer(screen, about, true);
}


int
r5_drm_screen_buffer_create_kernel(struct r5_drm_screen* screen,
	struct r5_screen_buffer* about)
{
	return make_buffer(screen, about, false);
}


int
r5_drm_screen_buffer_delete(struct r5_drm_screen* screen, uint32_t number)
{
	struct buffer* buffer;
	u32 handle;
	u32 i;

	mutex_lock(&screen->lock);
	buffer = buffer_of(screen, number);
	if (buffer == NULL) {
		mutex_unlock(&screen->lock);
		return R5_CORE_BAD_VALUE;
	}
	handle = buffer->handle;
	if (sOwn.number == number)
		set_own(NULL);
	/* A screen that shows it goes off; each removal takes one reference. Two screens
	 * may show it in different sizes. */
	for (i = 0; i < R5_SCREEN_MAX_CONNECTORS; i++) {
		if (screen->shownNumbers[i] != number)
			continue;
		if (screen->shown[i] != NULL) {
			drm_framebuffer_get(screen->shown[i]);
			drm_framebuffer_remove(screen->shown[i]);
		}
		note_shown(screen, i, 0, NULL);
	}
	drm_framebuffer_get(buffer->picture);
	drm_framebuffer_remove(buffer->picture);
	forget_buffer(buffer);
	mutex_unlock(&screen->lock);
	/* what a program still sees keeps the memory */
	drm_gem_handle_delete(screen->file.drm, handle);
	return R5_CORE_OK;
}


/*	Where the kernel sees a picture with 10 bits of the part that draws. That part may
	give it back; the memory stays until forget_seen(). */
static const struct seen*
see_offered(struct r5_drm_screen* screen, u32 number)
{
	struct seen* seen = NULL;
	struct offered* offered;
	int i;

	for (i = 0; i < ARRAY_SIZE(screen->seen); i++) {
		if (screen->seen[i].memory == NULL)
			seen = &screen->seen[i];
		else if (screen->seen[i].number == number)
			return screen->seen + i;
	}
	if (seen == NULL)
		return NULL;
	mutex_lock(&sLock);
	list_for_each_entry(offered, &sOffered, ofAll) {
		if (offered->number != number
				|| offered->memory->dev != screen->device
				|| offered->format != DRM_FORMAT_XBGR2101010)
			continue;
		seen->memory = offered->memory;
		drm_gem_object_get(seen->memory);
		seen->number = number;
		seen->bytesPerRow = offered->bytesPerRow;
		break;
	}
	mutex_unlock(&sLock);
	if (seen->memory == NULL)
		return NULL;
	if (sPin == NULL || sPin(seen->memory) == 0) {
		if (drm_gem_vmap(seen->memory, &seen->kernel) == 0)
			return seen;
		if (sUnpin != NULL)
			sUnpin(seen->memory);
	}
	drm_gem_object_put(seen->memory);
	memset(seen, 0, sizeof(*seen));
	return NULL;
}


static void
forget_seen(struct seen* seen)
{
	if (seen->memory == NULL)
		return;
	drm_gem_vunmap(seen->memory, &seen->kernel);
	if (sUnpin != NULL)
		sUnpin(seen->memory);
	drm_gem_object_put(seen->memory);
	memset(seen, 0, sizeof(*seen));
}


void*
r5_drm_screen_kernel_address(struct r5_drm_screen* screen, uint32_t number,
	uint32_t* _bytesPerRow)
{
	struct buffer* buffer;
	const struct seen* seen = NULL;
	void* address = NULL;

	mutex_lock(&screen->lock);
	if (number >= OFFERED)
		seen = see_offered(screen, number);
	if (seen != NULL) {
		address = seen->kernel.is_iomem
			? (void __force*)seen->kernel.vaddr_iomem : seen->kernel.vaddr;
		*_bytesPerRow = seen->bytesPerRow;
	}
	buffer = buffer_of(screen, number);
	if (buffer != NULL && !buffer->isMapped) {
		struct drm_gem_object* memory = buffer->picture->obj[0];

		/* drm_gem_vmap() does not keep the memory in its place (ttm_bo_vmap()), and
		 * a screen does that only while it shows the buffer */
		if (sPin == NULL || sPin(memory) == 0) {
			buffer->isMapped = drm_gem_vmap(memory, &buffer->kernel) == 0;
			if (!buffer->isMapped && sUnpin != NULL)
				sUnpin(memory);
		}
	}
	if (buffer != NULL && buffer->isMapped) {
		address = buffer->kernel.is_iomem
			? (void __force*)buffer->kernel.vaddr_iomem : buffer->kernel.vaddr;
		*_bytesPerRow = buffer->picture->pitches[0];
	}
	mutex_unlock(&screen->lock);
	return address;
}


void
r5_drm_screen_kernel_forget(struct r5_drm_screen* screen, uint32_t number)
{
	struct buffer* buffer;
	int i;

	mutex_lock(&screen->lock);
	buffer = buffer_of(screen, number);
	if (buffer != NULL)
		unmap(buffer);
	for (i = 0; i < ARRAY_SIZE(screen->seen); i++) {
		if (screen->seen[i].number == number)
			forget_seen(&screen->seen[i]);
	}
	mutex_unlock(&screen->lock);
}


/* #pragma mark - showing */


/*	The mode of the connector itself, because it has more than R5 knows of it. A smaller
	size of a panel is made again, in "small". */
static struct drm_display_mode*
mode_of(struct drm_connector* connector, const struct r5_screen_mode* wanted,
	struct drm_display_mode* small)
{
	struct drm_display_mode* mode;
	struct r5_screen_mode is;
	u32 i;

	list_for_each_entry(mode, &connector->modes, head) {
		if (to_r5_mode(mode, &is) && memcmp(&is, wanted, sizeof(is)) == 0)
			return mode;
	}
	for (i = 0; i < ARRAY_SIZE(kSmallSizes); i++) {
		if (small_mode(connector, i, small) && to_r5_mode(small, &is)
				&& memcmp(&is, wanted, sizeof(is)) == 0)
			return small;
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


/* the last flips are shown, or do not matter any more */
static void
forget_flips(struct r5_drm_screen* screen)
{
	u32 i;

	for (i = 0; i < R5_SCREEN_MAX_CONNECTORS; i++) {
		if (screen->flips[i] != NULL)
			drm_crtc_commit_put(screen->flips[i]);
		screen->flips[i] = NULL;
	}
}


/* DRM leaves the pointer of a pipe that goes off where it is */
static int
take_pointer_off(struct drm_atomic_commit* state, struct drm_crtc* pipe)
{
	struct drm_plane_state* pointer;

	if (pipe->cursor == NULL || pipe->cursor->state->fb == NULL)
		return 0;
	pointer = drm_atomic_get_plane_state(state, pipe->cursor);
	if (IS_ERR(pointer))
		return PTR_ERR(pointer);
	drm_atomic_set_fb_for_plane(pointer, NULL);
	return drm_atomic_set_crtc_for_plane(pointer, NULL);
}


/* What HDR10 says about the picture: made for a screen with the colours of BT.2020
 * (in 0.00002) and the white of daylight, D65. */
static void
describe_light(const struct r5_screen_colors* colors,
	struct hdr_output_metadata* light)
{
	struct hdr_metadata_infoframe* to = &light->hdmi_metadata_type1;

	memset(light, 0, sizeof(*light));
	light->metadata_type = HDMI_STATIC_METADATA_TYPE1;
	to->metadata_type = HDMI_STATIC_METADATA_TYPE1;
	to->eotf = HDMI_EOTF_SMPTE_ST2084;
	to->display_primaries[0].x = 35400;		/* red */
	to->display_primaries[0].y = 14600;
	to->display_primaries[1].x = 8500;		/* green */
	to->display_primaries[1].y = 39850;
	to->display_primaries[2].x = 6550;		/* blue */
	to->display_primaries[2].y = 2300;
	to->white_point.x = 15635;
	to->white_point.y = 16450;
	to->max_display_mastering_luminance = min(colors->brightest, 65535u);
	to->min_display_mastering_luminance = min(colors->darkest, 65535u);
	to->max_cll = min(colors->brightest, 65535u);
	to->max_fall = min(colors->brightest_average, 65535u);
}


/*	The colours, the depth and the light of a connector. DRM keeps all three until
	somebody writes them, also while the screen is off. "colors" NULL: ordinary, for a
	screen that this commit turns off. */
static int
set_colors(struct r5_drm_screen* screen, struct drm_atomic_commit* state,
	u32 which, const struct r5_screen_colors* colors)
{
	struct drm_connector* connector = screen->connectors[which];
	const bool hdr = colors != NULL && colors->hdr != 0;
	const struct drm_connector_state* now = connector->state;
	struct drm_property_blob* light = NULL;
	struct drm_connector_state* next;

	if (hdr && !can_hdr(connector))
		return -EOPNOTSUPP;
	if (!hdr && now->hdr_output_metadata == NULL
			&& now->colorspace == DRM_MODE_COLORIMETRY_DEFAULT
			&& now->max_requested_bpc == screen->depths[which])
		return 0;
	next = drm_atomic_get_connector_state(state, connector);
	if (IS_ERR(next))
		return PTR_ERR(next);
	if (hdr) {
		struct hdr_output_metadata about;

		describe_light(colors, &about);
		light = drm_property_create_blob(screen->device, sizeof(about), &about);
		if (IS_ERR(light))
			return PTR_ERR(light);
	}
	next->colorspace = hdr ? DRM_MODE_COLORIMETRY_BT2020_RGB
		: DRM_MODE_COLORIMETRY_DEFAULT;
	next->max_requested_bpc = hdr ? 10 : screen->depths[which];
	drm_property_replace_blob(&next->hdr_output_metadata, light);
	drm_property_blob_put(light);
	return 0;
}


/* ordinary again, on every connector that the commit does not name */
static int
clear_colors(struct r5_drm_screen* screen, const struct r5_screen_commit* commit,
	struct drm_atomic_commit* state)
{
	u32 i, j;
	int status = 0;

	for (i = 0; i < screen->connectorCount && status == 0; i++) {
		for (j = 0; j < commit->count; j++) {
			if (commit->outputs[j].connector == i)
				break;
		}
		if (j == commit->count)
			status = set_colors(screen, state, i, NULL);
	}
	return status;
}


/*	Describes the whole of it to DRM: a mode, a connector, a picture and its colours for
	each pipe in use, and nothing for the others. All locks are held. */
static int
describe(struct r5_drm_screen* screen, const struct r5_screen_commit* commit,
	struct drm_atomic_commit* state, struct drm_mode_set* sets)
{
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
		struct drm_mode_set* set = &sets[which];

		if (output->connector >= screen->connectorCount)
			return -EINVAL;
		connector = screen->connectors[output->connector];
		if ((connector->state->crtc != NULL) != (i < commit->count))
			continue;
		connectors[which] = connector;
		set->fb = picture_for(screen, commit, sets, which);
		set->mode = mode_of(connector, &output->mode, &screen->small[which]);
		if (set->mode == NULL || set->fb == NULL
				|| set->fb->width < set->mode->hdisplay
				|| set->fb->height < set->mode->vdisplay)
			return -EINVAL;
		/* the wrong way round, one is far too bright and the other grey */
		if ((set->fb->format->format == DRM_FORMAT_XBGR2101010)
				!= (output->colors.hdr != 0))
			return -EINVAL;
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
		if (status == 0)
			status = take_pointer_off(state, pipe);
		if (status != 0)
			return status;
	}
	for (i = 0; i < commit->count; i++) {
		status = __drm_atomic_helper_set_config(&sets[i], state);
		if (status == 0 && connectors[i]->state->crtc != sets[i].crtc)
			status = take_pointer_off(state, sets[i].crtc);
		if (status == 0) {
			status = set_colors(screen, state, commit->outputs[i].connector,
				&commit->outputs[i].colors);
		}
		if (status != 0)
			return status;
	}
	return clear_colors(screen, commit, state);
}


int
r5_drm_screen_commit(struct r5_drm_screen* screen,
	struct r5_screen_commit* commit, int test)
{
	struct drm_device* device = screen->device;
	struct drm_modeset_acquire_ctx locks;
	struct drm_mode_set sets[R5_SCREEN_MAX_OUTPUTS] = {};
	int status = 0;
	u32 i, j;

	if (commit->count > R5_SCREEN_MAX_OUTPUTS)
		return R5_CORE_BAD_VALUE;
	for (i = 0; i < commit->count; i++) {
		if (commit->outputs[i].connector >= screen->connectorCount)
			return R5_CORE_BAD_VALUE;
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
		memset(sets, 0, sizeof(sets));
		if (state != NULL) {
			state->acquire_ctx = &locks;
			status = describe(screen, commit, state, sets);
			if (status == 0) {
				status = test != 0 ? drm_atomic_check_only(state)
					: drm_atomic_commit(state);
			}
			for (i = 0; i < commit->count; i++) {
				const struct drm_crtc_state* pipe = status == 0
					? drm_atomic_get_new_crtc_state(state, sets[i].crtc) : NULL;

				commit->outputs[i].colors.depth = pipe != NULL && sDepth != NULL
					? sDepth(pipe) : 0;
			}
			drm_atomic_commit_put(state);
		}
		if (status == 0 && test == 0)
			keep_pictures(screen, commit, sets);
		/* all off: they show the same again later */
		for (i = 0; status == 0 && test == 0 && commit->count > 0
				&& i < screen->connectorCount; i++) {
			for (j = 0; j < commit->count; j++) {
				if (commit->outputs[j].connector == i)
					break;
			}
			if (j < commit->count)
				note_shown(screen, i, commit->outputs[j].buffer, sets[j].fb);
			else
				note_shown(screen, i, 0, NULL);
		}
		for (i = 0; i < R5_SCREEN_MAX_OUTPUTS; i++) {
			if (sets[i].fb != NULL)
				drm_framebuffer_put(sets[i].fb);
		}
	}
	DRM_MODESET_LOCK_ALL_END(device, locks, status);
	mutex_unlock(&device->mode_config.mutex);
	if (status == 0 && test == 0) {
		forget_flips(screen);
		memset(screen->pipes, 0, sizeof(screen->pipes));
		memset(screen->cursors, 0, sizeof(screen->cursors));
		for (i = 0; i < commit->count; i++)
			screen->pipes[commit->outputs[i].connector] = sets[i].crtc;
		screen->first = sets[0].crtc;
		set_own(buffer_of(screen, commit->main_buffer));
	}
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


int
r5_drm_screen_moves(struct r5_drm_screen* screen)
{
	u64 before[ARRAY_SIZE(screen->pipes)];
	bool counts[ARRAY_SIZE(screen->pipes)];
	int moves = 0;
	int i;

	mutex_lock(&screen->lock);
	for (i = 0; i < ARRAY_SIZE(screen->pipes); i++) {
		counts[i] = screen->pipes[i] != NULL
			&& drm_crtc_vblank_get(screen->pipes[i]) == 0;
		if (counts[i])
			before[i] = drm_crtc_vblank_count(screen->pipes[i]);
	}
	msleep(100);
	for (i = 0; i < ARRAY_SIZE(screen->pipes); i++) {
		if (!counts[i])
			continue;
		if (drm_crtc_vblank_count(screen->pipes[i]) != before[i])
			moves = 1;
		drm_crtc_vblank_put(screen->pipes[i]);
	}
	mutex_unlock(&screen->lock);
	return moves;
}


int
r5_drm_screen_link(struct r5_drm_screen* screen)
{
	struct drm_device* device = screen->device;
	int works = -1;
	u32 i;

	mutex_lock(&screen->lock);
	for (i = 0; i < screen->connectorCount && works != 0; i++) {
		struct drm_connector* connector = screen->connectors[i];
		bool bad;

		if (screen->pipes[i] == NULL || type_of(connector) != TYPE_BUILT_IN)
			continue;
		drm_modeset_lock(&device->mode_config.connection_mutex, NULL);
		bad = connector->state->link_status == DRM_LINK_STATUS_BAD;
		drm_modeset_unlock(&device->mode_config.connection_mutex);
		if (bad)
			works = 0;
		else if (sLink != NULL)
			works = sLink(connector);
	}
	mutex_unlock(&screen->lock);
	return works;
}


void
r5_drm_screen_set_link(int (*link)(struct drm_connector* connector))
{
	sLink = link;
}


void
r5_drm_screen_set_depth(int (*depth)(const struct drm_crtc_state* pipe))
{
	sDepth = depth;
}


/* #pragma mark - flips and the pointer */


/*	DRM refuses a flip while the change before it is not on the screen, also when that
	was a new mode. The caller has the lock of the pipe; nothing that has to happen
	first needs it. app_server gives up flips after a refusal, so on a busy computer
	a late flip is better. */
static int
wait_for_change(const struct drm_crtc* pipe)
{
	struct drm_crtc_commit* before = pipe->state->commit;

	return before == NULL || wait_for_completion_timeout(&before->flip_done,
		msecs_to_jiffies(1000)) != 0 ? 0 : -EBUSY;
}


int
r5_drm_screen_flip(struct r5_drm_screen* screen, uint32_t connector,
	uint32_t number)
{
	struct drm_modeset_acquire_ctx locks;
	struct drm_framebuffer* picture = NULL;
	struct drm_crtc* pipe;
	int status = -EINVAL;

	if (connector >= R5_SCREEN_MAX_CONNECTORS)
		return R5_CORE_BAD_VALUE;
	mutex_lock(&screen->lock);
	pipe = screen->pipes[connector];
	if (pipe != NULL)
		picture = picture_of(screen, number);
	if (picture == NULL)
		goto out;

	drm_modeset_acquire_init(&locks, 0);
	for (;;) {
		status = drm_modeset_lock(&pipe->mutex, &locks);
		if (status == 0)
			status = drm_modeset_lock(&pipe->primary->mutex, &locks);
		if (status == 0) {
			const struct drm_framebuffer* now = pipe->primary->state->fb;

			if (now == NULL || picture->width != now->width
					|| picture->height != now->height
					|| picture->format->format != now->format->format)
				status = -EINVAL;
			else
				status = wait_for_change(pipe);
			if (status == 0)
				status = pipe->funcs->page_flip(pipe, picture, NULL, 0, &locks);
		}
		if (status != -EDEADLK)
			break;
		drm_modeset_backoff(&locks);
	}
	if (status == 0) {
		note_shown(screen, connector, number, picture);
		if (screen->flips[connector] != NULL)
			drm_crtc_commit_put(screen->flips[connector]);
		screen->flips[connector] = drm_crtc_commit_get(pipe->state->commit);
	}
	drm_modeset_drop_locks(&locks);
	drm_modeset_acquire_fini(&locks);

out:
	if (picture != NULL)
		drm_framebuffer_put(picture);
	mutex_unlock(&screen->lock);
	return r5_drm_answer(status);
}


int
r5_drm_screen_flip_pending(struct r5_drm_screen* screen, uint32_t connector)
{
	int pending = -1;

	if (connector >= R5_SCREEN_MAX_CONNECTORS)
		return -1;
	mutex_lock(&screen->lock);
	if (screen->pipes[connector] != NULL) {
		pending = screen->flips[connector] != NULL
			&& !completion_done(&screen->flips[connector]->flip_done);
	}
	mutex_unlock(&screen->lock);
	return pending;
}


/*	As drm_crtc_wait_one_vblank(), which writes a warning when a screen stands still.
	The pipes stay for as long as the card. */
int
r5_drm_screen_wait_blank(struct r5_drm_screen* screen, uint32_t connector)
{
	struct drm_vblank_crtc* blank;
	struct drm_crtc* pipe;
	bool came;
	u64 before;

	if (connector >= R5_SCREEN_MAX_CONNECTORS)
		return R5_CORE_BAD_VALUE;
	mutex_lock(&screen->lock);
	pipe = screen->pipes[connector];
	mutex_unlock(&screen->lock);
	if (pipe == NULL || drm_crtc_vblank_get(pipe) != 0)
		return R5_CORE_BAD_VALUE;

	blank = drm_crtc_vblank_crtc(pipe);
	before = drm_crtc_vblank_count(pipe);
	wait_event_timeout(blank->queue, drm_crtc_vblank_count(pipe) != before
		|| !READ_ONCE(blank->enabled), msecs_to_jiffies(100));
	came = drm_crtc_vblank_count(pipe) != before;
	drm_crtc_vblank_put(pipe);
	return came ? R5_CORE_OK : R5_CORE_BAD_VALUE;
}


#ifdef R5_SCREEN_TEST
int
r5_drm_screen_look(struct r5_drm_screen* screen, uint32_t connector,
	uint32_t number, struct drm_crtc** _pipe, struct drm_framebuffer** _picture)
{
	struct drm_framebuffer* picture = NULL;
	struct drm_crtc* pipe;

	if (connector >= R5_SCREEN_MAX_CONNECTORS)
		return R5_CORE_BAD_VALUE;
	mutex_lock(&screen->lock);
	pipe = screen->pipes[connector];
	if (pipe != NULL && number != 0)
		picture = picture_of(screen, number);
	else if (pipe != NULL) {
		drm_modeset_lock(&pipe->primary->mutex, NULL);
		picture = pipe->primary->state->fb;
		if (picture != NULL)
			drm_framebuffer_get(picture);
		drm_modeset_unlock(&pipe->primary->mutex);
	}
	mutex_unlock(&screen->lock);
	*_pipe = pipe;
	*_picture = picture;
	return picture != NULL ? R5_CORE_OK : R5_CORE_BAD_VALUE;
}


#endif


int
r5_drm_screen_cursor(struct r5_drm_screen* screen,
	const struct r5_screen_cursor* cursor)
{
	struct drm_mode_cursor2 to = {
		.flags = DRM_MODE_CURSOR_MOVE,
		.x = cursor->x,
		.y = cursor->y,
		.width = cursor->width,
		.height = cursor->height
	};
	const struct buffer* buffer = NULL;
	struct drm_crtc* pipe;
	int status = -EINVAL;

	if (cursor->connector >= R5_SCREEN_MAX_CONNECTORS)
		return R5_CORE_BAD_VALUE;
	mutex_lock(&screen->lock);
	pipe = screen->pipes[cursor->connector];
	if (cursor->buffer != 0)
		buffer = buffer_of(screen, cursor->buffer);
	if (pipe == NULL || (cursor->buffer != 0 && (buffer == NULL
			|| cursor->width > screen->device->mode_config.cursor_width
			|| cursor->height > screen->device->mode_config.cursor_height
			|| (u64)cursor->width * 4 * cursor->height
				> buffer->picture->obj[0]->size)))
		goto out;
	if (pipe->cursor == NULL) {
		status = -EOPNOTSUPP;
		goto out;
	}
	to.crtc_id = pipe->base.id;
	if (buffer == NULL || screen->cursors[cursor->connector] != cursor->buffer) {
		to.flags |= DRM_MODE_CURSOR_BO;
		to.handle = buffer != NULL ? buffer->handle : 0;
	}
	status = drm_mode_cursor2_ioctl(screen->device, &to, screen->file.drm);
	screen->cursors[cursor->connector] = status == 0 ? cursor->buffer : 0;
out:
	mutex_unlock(&screen->lock);
	return r5_drm_answer(status);
}


/* #pragma mark - with the part that draws */


void
r5_drm_screen_set_pin(int (*pin)(struct drm_gem_object* memory),
	void (*unpin)(struct drm_gem_object* memory))
{
	sPin = pin;
	sUnpin = unpin;
}


int
r5_drm_screen_offer(struct drm_gem_object* memory,
	struct r5_core_picture* picture)
{
	struct offered* offered = kzalloc_obj(*offered);

	if (offered == NULL)
		return R5_CORE_NO_MEMORY;
	offered->memory = memory;
	offered->width = picture->width;
	offered->height = picture->height;
	offered->bytesPerRow = picture->bytes_per_row;
	offered->format = picture->format == R5_SCREEN_FORMAT_10
		? DRM_FORMAT_XBGR2101010 : DRM_FORMAT_XRGB8888;
	offered->number = OFFERED | next_number();
	mutex_lock(&sLock);
	list_add(&offered->ofAll, &sOffered);
	mutex_unlock(&sLock);
	picture->number = offered->number;
	return R5_CORE_OK;
}


void
r5_drm_screen_withdraw(struct drm_gem_object* memory)
{
	struct offered* offered;
	struct offered* next;

	mutex_lock(&sLock);
	list_for_each_entry_safe(offered, next, &sOffered, ofAll) {
		if (offered->memory != memory)
			continue;
		list_del(&offered->ofAll);
		if (offered->picture != NULL)
			drm_framebuffer_put(offered->picture);
		kfree(offered);
	}
	mutex_unlock(&sLock);
}


struct drm_gem_object*
r5_drm_screen_own(struct drm_device* device, struct r5_core_picture* picture)
{
	struct drm_gem_object* memory;

	mutex_lock(&sLock);
	memory = sOwn.memory;
	if (memory != NULL && memory->dev == device) {
		drm_gem_object_get(memory);
		picture->width = sOwn.width;
		picture->height = sOwn.height;
		picture->bytes_per_row = sOwn.bytesPerRow;
		picture->number = sOwn.number;
		picture->bytes = memory->size;
	} else
		memory = NULL;
	mutex_unlock(&sLock);
	return memory;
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
	info->max_cursor = min(device->mode_config.cursor_width,
		device->mode_config.cursor_height);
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
	/* it stays: it only counts */
	WRITE_ONCE(device->lx_screens_changed, screens_changed);
	*_screen = screen;
	return R5_CORE_OK;
}


void
r5_drm_screen_close(struct r5_drm_screen* screen)
{
	struct buffer* buffer;
	struct buffer* next;
	struct offered* offered;
	struct r5_screen_commit nothing = {};
	u32 i;

	/* DRM itself would leave them on, without a picture */
	if (r5_drm_screen_commit(screen, &nothing, 0) != R5_CORE_OK)
		drm_err(screen->device, "the screens do not go off\n");
	forget_flips(screen);
	for (i = 0; i < R5_SCREEN_MAX_CONNECTORS; i++)
		note_shown(screen, i, 0, NULL);
	r5_drm_screen_keep(screen, 0);
	set_own(NULL);
	/* the part that draws may stay */
	mutex_lock(&sLock);
	list_for_each_entry(offered, &sOffered, ofAll) {
		if (offered->picture != NULL
				&& offered->picture->dev == screen->device) {
			drm_framebuffer_put(offered->picture);
			offered->picture = NULL;
		}
	}
	mutex_unlock(&sLock);
	list_for_each_entry_safe(buffer, next, &screen->buffers, ofScreen)
		forget_buffer(buffer);
	for (i = 0; i < ARRAY_SIZE(screen->seen); i++)
		forget_seen(&screen->seen[i]);
	fput(screen->file.file);
	flush_delayed_fput();
	for (i = 0; i < screen->connectorCount; i++)
		drm_connector_put(screen->connectors[i]);
	kfree(screen);
}
