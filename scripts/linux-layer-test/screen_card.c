/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * R5's part of a screen (r5_drm_screen.c) on Linux's own DRM, unchanged, with a
 * made-up card: two pipes, a panel, two sockets for a cable, and a thread that is
 * the beam. What a real card does with a mode is not seen here.
 */


#include <drm/drm_atomic.h>
#include <drm/drm_atomic_helper.h>
#include <drm/drm_connector.h>
#include <drm/drm_crtc.h>
#include <drm/drm_drv.h>
#include <drm/drm_dumb_buffers.h>
#include <drm/drm_edid.h>
#include <drm/drm_encoder.h>
#include <drm/drm_file.h>
#include <drm/drm_fourcc.h>
#include <drm/drm_framebuffer.h>
#include <drm/drm_gem.h>
#include <drm/drm_gem_atomic_helper.h>
#include <drm/drm_gem_framebuffer_helper.h>
#include <drm/drm_ioctl.h>
#include <drm/drm_managed.h>
#include <drm/drm_mode_config.h>
#include <drm/drm_modes.h>
#include <drm/drm_modeset_helper.h>
#include <drm/drm_modeset_helper_vtables.h>
#include <drm/drm_plane.h>
#include <drm/drm_probe_helper.h>
#include <drm/drm_vblank.h>
#include <linux/delay.h>
#include <linux/iosys-map.h>
#include <linux/kthread.h>

#include <r5_layer_haiku.h>

#include "r5_drm_core.h"
#include "r5_drm_screen.h"
#include "test.h"

#define PIPES		2
#define SOCKETS		3

int lx_module_drm_core_init(void);
void lx_module_drm_core_exit(void);

struct memory {
	struct drm_gem_object object;
	unsigned long count;
	struct page* pages[];
};

struct pipe {
	struct drm_crtc crtc;
	struct drm_plane picture;
	spinlock_t lock;
	struct drm_pending_vblank_event* event;
	/* the pointer: its picture is one of its own for each image */
	struct drm_plane pointer;
	bool hasPointer;
	int pointerX, pointerY, pointerWidth;
	u32 pointerMemory;			/* the first pixel */
	/* The first pixel of what the beam shows: make_buffer() puts the number there. 1:
	   nobody drew in it, 0: no picture. */
	u32 shows;
	u32 showsWidth, showsBytesPerRow;
	/* how often a mode was set */
	bool on;
	int modesets;
};

struct socket {
	struct drm_connector connector;
	struct drm_encoder encoder;
	bool isPlugged;
	bool isTelevision;		/* it says many sizes and rates */
	bool isHdr;				/* it says PQ */
	bool isDeep;			/* it says 10 bits */
	int width, height;
	/* only the panel has one */
	struct backlight_device* light;
	int lightLevel;
};

struct card {
	struct drm_device* drm;
	struct pipe pipes[PIPES];
	struct socket sockets[SOCKETS];
	struct task_struct* beam;
	/* the clocks of the card do for so many pixels of all screens */
	u32 pixels;
};

static struct card* sCard;
static atomic_t sMemories;
static bool sRefusesMemory;


/* #pragma mark - memory */


static void
memory_free(struct drm_gem_object* object)
{
	struct memory* memory = container_of(object, struct memory, object);
	unsigned long i;

	drm_gem_object_release(object);
	for (i = 0; i < memory->count; i++)
		__free_page(memory->pages[i]);
	kfree(memory);
	atomic_dec(&sMemories);
}


static vm_fault_t
memory_fault(struct vm_fault* fault)
{
	struct memory* memory = fault->vma->vm_private_data;
	unsigned long page = (fault->address - fault->vma->vm_start) >> PAGE_SHIFT;

	return vmf_insert_pfn(fault->vma, fault->address,
		page_to_pfn(memory->pages[page]));
}


static const struct vm_operations_struct kMemoryPages = {
	.fault = memory_fault,
	.open = drm_gem_vm_open,
	.close = drm_gem_vm_close,
};


static int
memory_mmap(struct drm_gem_object* object, struct vm_area_struct* area)
{
	area->vm_private_data = container_of(object, struct memory, object);
	vm_flags_set(area, VM_PFNMAP | VM_IO | VM_DONTEXPAND | VM_DONTDUMP);
	return 0;
}


static int
memory_vmap(struct drm_gem_object* object, struct iosys_map* map)
{
	struct memory* memory = container_of(object, struct memory, object);
	void* address = vmap(memory->pages, memory->count, VM_MAP, PAGE_KERNEL);

	if (address == NULL)
		return -ENOMEM;
	iosys_map_set_vaddr(map, address);
	return 0;
}


static void
memory_vunmap(struct drm_gem_object* object, struct iosys_map* map)
{
	vunmap(map->vaddr);
}


static const struct drm_gem_object_funcs kMemory = {
	.free = memory_free,
	.mmap = memory_mmap,
	.vmap = memory_vmap,
	.vunmap = memory_vunmap,
	.vm_ops = &kMemoryPages,
};


static int
make_dumb(struct drm_file* file, struct drm_device* device,
	struct drm_mode_create_dumb* wanted)
{
	struct memory* memory;
	unsigned long count;
	int status;

	/* as amdgpu: rows in steps of 64 pixels */
	wanted->pitch = ALIGN(wanted->width, 64) * 4;
	wanted->size = PAGE_ALIGN((u64)wanted->pitch * wanted->height);
	count = wanted->size >> PAGE_SHIFT;
	memory = sRefusesMemory ? NULL
		: kzalloc(struct_size(memory, pages, count), GFP_KERNEL);
	if (memory == NULL)
		return -ENOMEM;
	memory->object.funcs = &kMemory;
	drm_gem_private_object_init(device, &memory->object, wanted->size);
	atomic_inc(&sMemories);
	for (; memory->count < count; memory->count++) {
		memory->pages[memory->count] = alloc_page(GFP_KERNEL | __GFP_ZERO);
		BUG_ON(memory->pages[memory->count] == NULL);
	}
	status = drm_gem_handle_create(file, &memory->object, &wanted->handle);
	drm_gem_object_put(&memory->object);
	return status;
}


/* #pragma mark - pipes */


static struct pipe*
to_pipe(struct drm_crtc* crtc)
{
	return container_of(crtc, struct pipe, crtc);
}


static int
vblank_on(struct drm_crtc* crtc)
{
	return 0;
}


static void
vblank_off(struct drm_crtc* crtc)
{
}


static void
pipe_enable(struct drm_crtc* crtc, struct drm_atomic_commit* state)
{
	struct pipe* pipe = to_pipe(crtc);

	drm_crtc_vblank_on(crtc);
	spin_lock_irq(&pipe->lock);
	WRITE_ONCE(pipe->on, true);
	pipe->modesets++;
	spin_unlock_irq(&pipe->lock);
}


static void
pipe_disable(struct drm_crtc* crtc, struct drm_atomic_commit* state)
{
	struct pipe* pipe = to_pipe(crtc);

	spin_lock_irq(&pipe->lock);
	WRITE_ONCE(pipe->on, false);
	spin_unlock_irq(&pipe->lock);
	drm_crtc_vblank_off(crtc);
}


static void
pipe_flush(struct drm_crtc* crtc, struct drm_atomic_commit* state)
{
	struct pipe* pipe = to_pipe(crtc);
	struct drm_pending_vblank_event* event = crtc->state->event;

	if (event == NULL)
		return;
	crtc->state->event = NULL;
	spin_lock_irq(&crtc->dev->event_lock);
	if (crtc->state->active && drm_crtc_vblank_get(crtc) == 0)
		pipe->event = event;
	else
		drm_crtc_send_vblank_event(crtc, event);
	spin_unlock_irq(&crtc->dev->event_lock);
}


static void
picture_update(struct drm_plane* plane, struct drm_atomic_commit* state)
{
	struct pipe* pipe = container_of(plane, struct pipe, picture);
	const struct drm_framebuffer* picture = plane->state->fb;
	u32 pixel = 0;

	if (picture != NULL) {
		pixel = *(u32*)page_address(container_of(picture->obj[0],
			struct memory, object)->pages[0]);
		if (pixel == 0)
			pixel = 1;
		pipe->showsWidth = picture->width;
		pipe->showsBytesPerRow = picture->pitches[0];
	}
	WRITE_ONCE(pipe->shows, pixel);
}


static void
pointer_update(struct drm_plane* plane, struct drm_atomic_commit* state)
{
	struct pipe* pipe = container_of(plane, struct pipe, pointer);
	const struct drm_plane_state* now = plane->state;

	WRITE_ONCE(pipe->hasPointer, now->fb != NULL && now->crtc != NULL);
	if (now->fb == NULL)
		return;
	pipe->pointerX = now->crtc_x;
	pipe->pointerY = now->crtc_y;
	pipe->pointerWidth = now->fb->width;
	pipe->pointerMemory = *(u32*)page_address(container_of(now->fb->obj[0],
		struct memory, object)->pages[0]);
}


static int
pointer_check(struct drm_plane* plane, struct drm_atomic_commit* state)
{
	struct drm_plane_state* next = drm_atomic_get_new_plane_state(state, plane);

	/* as amdgpu: a pointer of only these sizes */
	if (next->fb != NULL && next->fb->width != 64 && next->fb->width != 128)
		return -EINVAL;
	return 0;
}


static int
picture_check(struct drm_plane* plane, struct drm_atomic_commit* state)
{
	struct drm_plane_state* next = drm_atomic_get_new_plane_state(state, plane);
	struct drm_crtc_state* pipe;

	if (next->crtc == NULL)
		return 0;
	pipe = drm_atomic_get_new_crtc_state(state, next->crtc);
	return drm_atomic_helper_check_plane_state(next, pipe, DRM_PLANE_NO_SCALING,
		DRM_PLANE_NO_SCALING, false, true);
}


static const struct drm_crtc_funcs kPipe = {
	.reset = drm_atomic_helper_crtc_reset,
	.destroy = drm_crtc_cleanup,
	.set_config = drm_atomic_helper_set_config,
	.page_flip = drm_atomic_helper_page_flip,
	.atomic_duplicate_state = drm_atomic_helper_crtc_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_crtc_destroy_state,
	.enable_vblank = vblank_on,
	.disable_vblank = vblank_off,
};

static const struct drm_crtc_helper_funcs kPipeHelp = {
	.atomic_enable = pipe_enable,
	.atomic_disable = pipe_disable,
	.atomic_flush = pipe_flush,
};

static const struct drm_plane_funcs kPicture = {
	.update_plane = drm_atomic_helper_update_plane,
	.disable_plane = drm_atomic_helper_disable_plane,
	.destroy = drm_plane_cleanup,
	.reset = drm_atomic_helper_plane_reset,
	.atomic_duplicate_state = drm_atomic_helper_plane_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_plane_destroy_state,
};

static const struct drm_plane_helper_funcs kPictureHelp = {
	.atomic_check = picture_check,
	.atomic_update = picture_update,
};

static const struct drm_plane_helper_funcs kPointerHelp = {
	.atomic_check = pointer_check,
	.atomic_update = pointer_update,
	.atomic_disable = pointer_update,
};


/* the end of each picture, 200 times in a second */
static int
beam(void* _card)
{
	struct card* card = _card;
	int i;

	while (!kthread_should_stop()) {
		usleep_range(5000, 5500);
		for (i = 0; i < PIPES; i++) {
			struct pipe* pipe = &card->pipes[i];

			if (!READ_ONCE(pipe->on))
				continue;
			drm_crtc_handle_vblank(&pipe->crtc);
			spin_lock_irq(&card->drm->event_lock);
			if (pipe->event != NULL) {
				drm_crtc_send_vblank_event(&pipe->crtc, pipe->event);
				drm_crtc_vblank_put(&pipe->crtc);
				pipe->event = NULL;
			}
			spin_unlock_irq(&card->drm->event_lock);
		}
	}
	return 0;
}


/* #pragma mark - sockets */


static struct socket*
to_socket(struct drm_connector* connector)
{
	return container_of(connector, struct socket, connector);
}


static enum drm_connector_status
socket_detect(struct drm_connector* connector, bool force)
{
	return to_socket(connector)->isPlugged ? connector_status_connected
		: connector_status_disconnected;
}


/* a screen that says one size and nothing else */
static void
make_edid(const struct socket* socket, u8* edid)
{
	static const u8 kHeader[] = { 0, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0 };
	const int blankX = 160, blankY = 35;
	const int clock = (socket->width + blankX) * (socket->height + blankY) * 60
		/ 10000;
	u8* timing = edid + 54;
	u8 sum = 0;
	int i;

	memset(edid, 0, EDID_LENGTH);
	memcpy(edid, kHeader, sizeof(kHeader));
	edid[8] = 0x4a;
	edid[9] = 0x8b;
	edid[17] = 36;
	edid[18] = 1;
	edid[19] = 4;
	edid[20] = 0xa5;
	edid[24] = 0x02;
	for (i = 38; i < 54; i++)
		edid[i] = 1;
	timing[0] = clock & 0xff;
	timing[1] = clock >> 8;
	timing[2] = socket->width & 0xff;
	timing[3] = blankX;
	timing[4] = (socket->width >> 8) << 4;
	timing[5] = socket->height & 0xff;
	timing[6] = blankY;
	timing[7] = (socket->height >> 8) << 4;
	timing[8] = 48;
	timing[9] = 32;
	timing[10] = 3 << 4 | 6;
	timing[17] = 0x1a;
	/* not another timing */
	for (i = 72; i < 126; i += 18)
		edid[i + 3] = 0x10;
	for (i = 0; i < 127; i++)
		sum += edid[i];
	edid[127] = -sum;
}


/* the same, and the usual sizes of old and new screens: as an ordinary HDMI screen */
static void
make_television(const struct socket* socket, u8* edid)
{
	/* width / 8 - 31, then the shape and the rate - 60 */
	static const u8 kSizes[] = { 0xb3, 0x00, 0xa9, 0xc0, 0x95, 0x00, 0x81, 0x80,
		0x81, 0xc0, 0xd1, 0xc0, 0x81, 0x00, 0x81, 0x8f };
	/* the numbers that CTA-861 has for them; 5 and 20 are interlaced */
	static const u8 kVideo[] = { 16, 31, 32, 33, 34, 63, 64, 4, 19, 5, 20, 2, 3, 17,
		18, 1 };
	u8* more = edid + EDID_LENGTH;
	u8 sum = 0;
	int i;

	make_edid(socket, edid);
	memset(edid + 35, 0xff, 2);
	memcpy(edid + 38, kSizes, sizeof(kSizes));
	edid[126] = 1;
	for (i = 0; i < 127; i++)
		sum += edid[i];
	edid[127] = -sum;

	memset(more, 0, EDID_LENGTH);
	more[0] = 2;
	more[1] = 3;
	more[2] = 5 + sizeof(kVideo);
	more[4] = 2 << 5 | sizeof(kVideo);
	memcpy(more + 5, kVideo, sizeof(kVideo));
	for (i = 0, sum = 0; i < 127; i++)
		sum += more[i];
	more[127] = -sum;
}


static int
television_modes(struct drm_connector* connector)
{
	u8 raw[2 * EDID_LENGTH];
	const struct drm_edid* edid;
	int count;

	make_television(to_socket(connector), raw);
	edid = drm_edid_alloc(raw, sizeof(raw));
	CHECK(drm_edid_connector_update(connector, edid) == 0);
	count = drm_edid_connector_add_modes(connector);
	drm_edid_free(edid);
	return count;
}


/* the one size again, with the block of CTA-861 that says PQ */
static int
hdr_modes(struct drm_connector* connector)
{
	const struct socket* socket = to_socket(connector);
	u8 raw[2 * EDID_LENGTH];
	u8* more = raw + EDID_LENGTH;
	const struct drm_edid* edid;
	u8 sum = 0;
	int count, i;

	make_edid(socket, raw);
	raw[20] = socket->isDeep ? 0xb5 : 0xa5;
	raw[126] = 1;
	for (i = 0; i < 127; i++)
		sum += raw[i];
	raw[127] = -sum;
	memset(more, 0, EDID_LENGTH);
	more[0] = 2;
	more[1] = 3;
	more[2] = 8;
	more[4] = 7 << 5 | 3;
	more[5] = 6;
	more[6] = socket->isHdr ? BIT(0) | BIT(2) : BIT(0);
	more[7] = 1;
	for (i = 0, sum = 0; i < 127; i++)
		sum += more[i];
	more[127] = -sum;
	edid = drm_edid_alloc(raw, sizeof(raw));
	CHECK(drm_edid_connector_update(connector, edid) == 0);
	count = drm_edid_connector_add_modes(connector);
	drm_edid_free(edid);
	return count;
}


static int
socket_modes(struct drm_connector* connector)
{
	u8 raw[EDID_LENGTH];
	const struct drm_edid* edid;
	struct drm_display_mode* odd;
	int count;

	if (to_socket(connector)->isTelevision)
		return television_modes(connector);
	if (to_socket(connector)->isHdr || to_socket(connector)->isDeep)
		return hdr_modes(connector);
	make_edid(to_socket(connector), raw);
	edid = drm_edid_alloc(raw, sizeof(raw));
	CHECK(drm_edid_connector_update(connector, edid) == 0);
	count = drm_edid_connector_add_modes(connector);
	drm_edid_free(edid);
	CHECK(count == 1);
	count += drm_add_modes_noedid(connector, 1024, 768);

	/* one that app_server cannot use */
	odd = drm_cvt_mode(connector->dev, 800, 600, 60, false, true, false);
	odd->flags |= DRM_MODE_FLAG_INTERLACE;
	drm_mode_probed_add(connector, odd);
	return count + 1;
}


static int
light_update(struct backlight_device* light)
{
	struct socket* socket = bl_get_data(light);

	socket->lightLevel = backlight_get_brightness(light);
	return 0;
}


static int
light_level(struct backlight_device* light)
{
	return ((struct socket*)bl_get_data(light))->lightLevel;
}


static const struct backlight_ops kLight = {
	.update_status = light_update,
	.get_brightness = light_level
};


static int
socket_shown(struct drm_connector* connector)
{
	struct socket* socket = to_socket(connector);
	const struct backlight_properties props = {
		.brightness = 100, .max_brightness = 255, .type = BACKLIGHT_RAW
	};

	if (connector->connector_type != DRM_MODE_CONNECTOR_eDP)
		return 0;
	/* what the firmware left */
	socket->lightLevel = 51;
	socket->light = backlight_device_register("light", connector->kdev, socket,
		&kLight, &props);
	return PTR_ERR_OR_ZERO(socket->light);
}


static void
socket_hidden(struct drm_connector* connector)
{
	backlight_device_unregister(to_socket(connector)->light);
	to_socket(connector)->light = NULL;
}


static const struct drm_connector_funcs kSocket = {
	.late_register = socket_shown,
	.early_unregister = socket_hidden,
	.detect = socket_detect,
	.fill_modes = drm_helper_probe_single_connector_modes,
	.destroy = drm_connector_cleanup,
	.reset = drm_atomic_helper_connector_reset,
	.atomic_duplicate_state = drm_atomic_helper_connector_duplicate_state,
	.atomic_destroy_state = drm_atomic_helper_connector_destroy_state,
};

static const struct drm_connector_helper_funcs kSocketHelp = {
	.get_modes = socket_modes,
};

static const struct drm_encoder_funcs kEncoder = {
	.destroy = drm_encoder_cleanup,
};


/* #pragma mark - the card */


static int
card_check(struct drm_device* device, struct drm_atomic_commit* state)
{
	struct drm_crtc* crtc;
	struct drm_crtc_state* next;
	u32 pixels = 0;
	int status = drm_atomic_helper_check(device, state);
	int i;

	if (status != 0)
		return status;
	for_each_new_crtc_in_state(state, crtc, next, i) {
		if (next->active)
			pixels += next->mode.hdisplay * next->mode.vdisplay;
	}
	return pixels > sCard->pixels ? -EINVAL : 0;
}


static const struct drm_framebuffer_funcs kShown = {
	.destroy = drm_gem_fb_destroy,
};


static struct drm_framebuffer*
make_picture(struct drm_device* device, struct drm_file* file,
	const struct drm_format_info* info, const struct drm_mode_fb_cmd2* wanted)
{
	struct drm_framebuffer* picture = kzalloc_obj(*picture);
	int status;

	if (picture == NULL)
		return ERR_PTR(-ENOMEM);
	drm_helper_mode_fill_fb_struct(device, picture, info, wanted);
	picture->obj[0] = drm_gem_object_lookup(file, wanted->handles[0]);
	status = picture->obj[0] == NULL ? -ENOENT
		: drm_framebuffer_init(device, picture, &kShown);
	if (status != 0) {
		if (picture->obj[0] != NULL)
			drm_gem_object_put(picture->obj[0]);
		kfree(picture);
		return ERR_PTR(status);
	}
	return picture;
}


static const struct drm_mode_config_funcs kConfig = {
	.fb_create = make_picture,
	.atomic_check = card_check,
	.atomic_commit = drm_atomic_helper_commit,
};


/*	The end of a change, in the order of amdgpu. DRM's own function for it waits for a
	blank instead of the flip, and reads a state that a move of the pointer may have
	freed by then. */
static void
card_commit(struct drm_atomic_commit* state)
{
	struct drm_device* device = state->dev;

	drm_atomic_helper_commit_modeset_disables(device, state);
	drm_atomic_helper_commit_planes(device, state, 0);
	drm_atomic_helper_commit_modeset_enables(device, state);
	drm_atomic_helper_commit_hw_done(state);
	drm_atomic_helper_wait_for_flip_done(device, state);
	drm_atomic_helper_cleanup_planes(device, state);
}


static const struct drm_mode_config_helper_funcs kConfigHelp = {
	.atomic_commit_tail = card_commit,
};

static const struct file_operations kFile = {
	.open = drm_open,
	.release = drm_release,
	.unlocked_ioctl = drm_ioctl,
	.mmap = drm_gem_mmap,
	.fop_flags = FOP_UNSIGNED_OFFSET,
};

static const struct drm_driver kDriver = {
	.driver_features = DRIVER_GEM | DRIVER_RENDER | DRIVER_MODESET
		| DRIVER_ATOMIC,
	.dumb_create = make_dumb,
	.fops = &kFile,
	.name = "r5screen",
	.desc = "a card with screens that is not there",
};

static const u32 kFormats[] = { DRM_FORMAT_XRGB8888, DRM_FORMAT_XBGR2101010 };
static const u32 kPointerFormats[] = { DRM_FORMAT_ARGB8888 };


static void
parent_gone(struct device* device)
{
	kfree(device);
}


static void
add_socket(struct card* card, int index, int type, int width, int height)
{
	struct socket* socket = &card->sockets[index];

	socket->width = width;
	socket->height = height;
	CHECK(drm_connector_init(card->drm, &socket->connector, &kSocket, type)
		== 0);
	drm_connector_helper_add(&socket->connector, &kSocketHelp);
	CHECK(drm_encoder_init(card->drm, &socket->encoder, &kEncoder,
		DRM_MODE_ENCODER_TMDS, NULL) == 0);
	socket->encoder.possible_crtcs = GENMASK(PIPES - 1, 0);
	CHECK(drm_connector_attach_encoder(&socket->connector, &socket->encoder)
		== 0);
}


/* as amdgpu does for HDMI, DisplayPort and a panel */
static void
let_hdr(struct drm_connector* connector)
{
	CHECK(drm_mode_create_hdmi_colorspace_property(connector,
		BIT(DRM_MODE_COLORIMETRY_BT2020_RGB)) == 0);
	drm_connector_attach_colorspace_property(connector);
	CHECK(drm_connector_attach_max_bpc_property(connector, 8, 16) == 0);
	drm_connector_attach_hdr_output_metadata_property(connector);
}


static struct card*
card_plug(void)
{
	struct device* parent = kzalloc_obj(*parent);
	struct card* card = kzalloc_obj(*card);
	int i;

	BUG_ON(parent == NULL || card == NULL);
	sCard = card;
	device_initialize(parent);
	parent->release = parent_gone;
	CHECK(dev_set_name(parent, "0000:00:09.0") == 0);
	card->drm = drm_dev_alloc(&kDriver, parent);
	BUG_ON(IS_ERR(card->drm));
	/* the card keeps what it hangs on */
	put_device(parent);
	card->pixels = ~0u;
	CHECK(drmm_mode_config_init(card->drm) == 0);
	card->drm->mode_config.max_width = 8192;
	card->drm->mode_config.max_height = 8192;
	card->drm->mode_config.cursor_width = 128;
	card->drm->mode_config.cursor_height = 128;
	card->drm->mode_config.funcs = &kConfig;
	card->drm->mode_config.helper_private = &kConfigHelp;
	for (i = 0; i < PIPES; i++) {
		struct pipe* pipe = &card->pipes[i];

		spin_lock_init(&pipe->lock);
		CHECK(drm_universal_plane_init(card->drm, &pipe->picture, BIT(i),
			&kPicture, kFormats, ARRAY_SIZE(kFormats), NULL,
			DRM_PLANE_TYPE_PRIMARY, NULL) == 0);
		drm_plane_helper_add(&pipe->picture, &kPictureHelp);
		CHECK(drm_universal_plane_init(card->drm, &pipe->pointer, BIT(i),
			&kPicture, kPointerFormats, ARRAY_SIZE(kPointerFormats), NULL,
			DRM_PLANE_TYPE_CURSOR, NULL) == 0);
		drm_plane_helper_add(&pipe->pointer, &kPointerHelp);
		CHECK(drm_crtc_init_with_planes(card->drm, &pipe->crtc, &pipe->picture,
			&pipe->pointer, &kPipe, NULL) == 0);
		drm_crtc_helper_add(&pipe->crtc, &kPipeHelp);
	}
	add_socket(card, 0, DRM_MODE_CONNECTOR_HDMIA, 1920, 1080);
	add_socket(card, 1, DRM_MODE_CONNECTOR_eDP, 1920, 1200);
	add_socket(card, 2, DRM_MODE_CONNECTOR_DisplayPort, 2560, 1440);
	card->sockets[1].isPlugged = true;
	CHECK(drm_vblank_init(card->drm, PIPES) == 0);
	drm_mode_config_reset(card->drm);
	/* the third one cannot, as DisplayPort through a hub */
	let_hdr(&card->sockets[0].connector);
	let_hdr(&card->sockets[1].connector);
	CHECK(drm_dev_register(card->drm, 0) == 0);
	card->beam = kthread_run(beam, card, "beam");
	return card;
}


static void
card_unplug(struct card* card)
{
	kthread_stop(card->beam);
	drm_dev_unregister(card->drm);
	drm_atomic_helper_shutdown(card->drm);
	drm_dev_put(card->drm);
	kfree(card);
}


/* #pragma mark - the tests */


static struct r5_screen_connector sConnector;


static struct r5_screen_mode
detect(struct r5_drm_screen* screen, u32 index)
{
	memset(&sConnector, 0xee, sizeof(sConnector));
	sConnector.index = index;
	CHECK(r5_drm_screen_detect(screen, &sConnector) == R5_CORE_OK);
	CHECK(sConnector.index == index);
	return sConnector.modes[0];
}


static struct r5_screen_buffer
make_buffer(struct r5_drm_screen* screen, u32 width, u32 height)
{
	struct r5_screen_buffer buffer = { .width = width, .height = height };
	u32 bytesPerRow;
	u32* pixels;

	CHECK(r5_drm_screen_buffer_create(screen, &buffer) == R5_CORE_OK);
	CHECK(buffer.number != 0 && buffer.number % 256 == 0);
	CHECK(buffer.address != 0);
	CHECK(host_program(PROGRAM_CHECK_ZERO, (void*)(unsigned long)buffer.address,
		buffer.bytes, 0) == 0);
	pixels = r5_drm_screen_kernel_address(screen, buffer.number, &bytesPerRow);
	CHECK(pixels != NULL);
	if (pixels != NULL)
		*pixels = buffer.number;
	CHECK(buffer.bytes_per_row >= width * 4);
	CHECK(buffer.bytes >= (u64)buffer.bytes_per_row * height);
	return buffer;
}


static void
drop_buffer(struct r5_drm_screen* screen, const struct r5_screen_buffer* buffer)
{
	CHECK(r5_drm_screen_buffer_delete(screen, buffer->number) == R5_CORE_OK);
	host_area_gone((void*)(unsigned long)buffer->address);
}


static void
test_what_is_there(struct r5_drm_screen* screen)
{
	struct r5_screen_info info;
	struct r5_screen_mode best;
	u32 i;

	r5_drm_screen_info(screen, &info);
	CHECK(info.version == R5_SCREEN_VERSION && info.connector_count == SOCKETS);
	CHECK(info.max_width == 8192 && strcmp(info.core, "r5screen") == 0);

	detect(screen, 0);
	CHECK(sConnector.type == 1 && !sConnector.connected);
	CHECK(sConnector.mode_count == 0 && sConnector.edid_size == 0);
	CHECK(strcmp(sConnector.name, "HDMI-A-1") == 0);
	best = detect(screen, 1);
	CHECK(sConnector.type == 3 && sConnector.connected);
	CHECK(sConnector.edid_size == 128 && sConnector.edid[8] == 0x4a);
	CHECK(best.h_active == 1920 && best.v_active == 1200);
	CHECK(best.h_sync_start == 1968 && best.h_sync_end == 2000
		&& best.h_total == 2080);
	CHECK(best.v_sync_start == 1203 && best.v_sync_end == 1209
		&& best.v_total == 1235);
	CHECK(best.clock == 154120 || best.clock == 154128);
	CHECK(best.flags == R5_SCREEN_MODE_HSYNC_POSITIVE);
	CHECK(sConnector.mode_count > 1);
	for (i = 0; i < sConnector.mode_count; i++)
		CHECK(sConnector.modes[i].h_total > sConnector.modes[i].h_active);

	sConnector.index = SOCKETS;
	CHECK(r5_drm_screen_detect(screen, &sConnector) == R5_CORE_BAD_VALUE);
	sConnector.index = ~0u;
	CHECK(r5_drm_screen_detect(screen, &sConnector) == R5_CORE_BAD_VALUE);
}


/* how many modes of the last answer have this size */
static int
modes_of_size(int width, int height)
{
	int count = 0;
	u32 i;

	for (i = 0; i < sConnector.mode_count; i++) {
		count += sConnector.modes[i].h_active == width
			&& sConnector.modes[i].v_active == height;
	}
	return count;
}


/* DRM has the largest first, so the first few are all of one size */
static void
test_many_sizes(struct card* card, struct r5_drm_screen* screen)
{
	struct socket* socket = &card->sockets[0];
	u32 i;

	socket->isPlugged = socket->isTelevision = true;
	detect(screen, 0);
	printk("a screen with %u modes\n", sConnector.mode_count);
	CHECK(sConnector.edid_size == 256 && sConnector.mode_count > 30
		&& sConnector.mode_count < R5_SCREEN_MAX_MODES);
	for (i = 0; i < 8; i++) {
		CHECK(sConnector.modes[i].h_active == 1920
			&& sConnector.modes[i].v_active == 1080);
	}
	CHECK(modes_of_size(1680, 1050) == 1 && modes_of_size(1600, 900) == 1);
	CHECK(modes_of_size(1280, 720) >= 2 && modes_of_size(800, 600) >= 2);
	/* only a built-in panel gets sizes that it does not say itself */
	CHECK(modes_of_size(1366, 768) == 0);
	socket->isPlugged = socket->isTelevision = false;
	detect(screen, 0);
}


/* a panel says one size, and the card makes smaller ones as large as the panel */
static void
test_small_sizes(struct card* card, struct r5_drm_screen* screen)
{
	const struct r5_screen_mode own = detect(screen, 1);
	struct r5_screen_buffer buffer = make_buffer(screen, 1920, 1200);
	struct r5_screen_commit commit = { .count = 1 };
	struct r5_screen_mode wrong;
	u32 i, small = 0;

	CHECK(own.h_active == 1920 && own.v_active == 1200);
	CHECK(modes_of_size(1920, 1200) == 1);
	CHECK(modes_of_size(1920, 1080) == 1 && modes_of_size(1600, 900) == 1);
	CHECK(modes_of_size(1366, 768) == 1 && modes_of_size(1280, 720) == 1);
	CHECK(modes_of_size(2560, 1440) == 0 && modes_of_size(2560, 1600) == 0);
	commit.outputs[0].connector = 1;
	commit.outputs[0].buffer = buffer.number;
	for (i = 0; i < sConnector.mode_count; i++) {
		const struct r5_screen_mode* mode = &sConnector.modes[i];

		CHECK(mode->h_active <= 1920 && mode->v_active <= 1200);
		commit.outputs[0].mode = *mode;
		CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
		CHECK(card->pipes[0].on && card->pipes[0].shows == buffer.number);
		CHECK(card->pipes[0].crtc.state->mode.hdisplay == mode->h_active
			&& card->pipes[0].crtc.state->mode.vdisplay == mode->v_active);
		/* what the panel gets stays the same */
		small += mode->h_active < 1920 && mode->clock == own.clock
			&& mode->h_total == own.h_total && mode->v_total == own.v_total;
	}
	CHECK(small >= 8);
	/* not a size that it did not say */
	wrong = own;
	wrong.h_active = 1000;
	commit.outputs[0].mode = wrong;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	commit.count = 0;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	drop_buffer(screen, &buffer);
	card->pipes[0].modesets = 0;
}


static void
test_one_picture(struct card* card, struct r5_drm_screen* screen)
{
	struct r5_screen_mode best = detect(screen, 1);
	struct r5_screen_buffer first = make_buffer(screen, 1920, 1200);
	struct r5_screen_buffer second = make_buffer(screen, 1920, 1200);
	struct r5_screen_buffer low = make_buffer(screen, 1920, 1199);
	struct r5_screen_commit commit = { .count = 1 };
	u32 bytesPerRow = 0;
	u32* seen;

	/* the program writes, and the kernel sees it */
	CHECK(host_program(PROGRAM_FILL, (void*)(unsigned long)first.address,
		first.bytes, 77) == 0);
	seen = r5_drm_screen_kernel_address(screen, first.number, &bytesPerRow);
	CHECK(seen != NULL && bytesPerRow == first.bytes_per_row);
	CHECK(seen[0] == 77 && seen[1000] == 1077);
	CHECK(r5_drm_screen_kernel_address(screen, first.number, &bytesPerRow)
		== seen);
	CHECK(r5_drm_screen_kernel_address(screen, 9999, &bytesPerRow) == NULL);
	seen[0] = first.number;

	CHECK(r5_drm_screen_frames(screen) == 0);
	commit.outputs[0].connector = 1;
	commit.outputs[0].buffer = first.number;
	commit.outputs[0].mode = best;
	/* the question changes nothing */
	CHECK(r5_drm_screen_commit(screen, &commit, 1) == R5_CORE_OK);
	CHECK(!card->pipes[0].on && !card->pipes[1].on);
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(card->pipes[0].on && card->pipes[0].shows == first.number);
	CHECK(r5_drm_screen_frames(screen) > 5);

	/* another picture in the same mode leaves the mode alone */
	commit.outputs[0].buffer = second.number;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(card->pipes[0].shows == second.number
		&& card->pipes[0].modesets == 1);
	drop_buffer(screen, &first);

	/* what cannot be leaves the picture */
	commit.outputs[0].buffer = low.number;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	commit.outputs[0].buffer = first.number;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	commit.outputs[0].buffer = second.number;
	commit.outputs[0].mode.clock++;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	commit.outputs[0].mode.clock--;
	commit.outputs[0].connector = SOCKETS;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	/* nothing is plugged in there */
	commit.outputs[0].connector = 0;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	commit.outputs[0].connector = 1;
	commit.count = 2;
	commit.outputs[1] = commit.outputs[0];
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	commit.count = R5_SCREEN_MAX_OUTPUTS + 1;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	CHECK(card->pipes[0].on && card->pipes[0].shows == second.number
		&& card->pipes[0].modesets == 1 && !card->pipes[1].on);

	/* a picture that goes leaves the screen black */
	drop_buffer(screen, &second);
	CHECK(card->pipes[0].shows == 0);
	commit.count = 0;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(!card->pipes[0].on);
	drop_buffer(screen, &low);
	CHECK(r5_drm_screen_buffer_delete(screen, low.number)
		== R5_CORE_BAD_VALUE);
}


static void
test_more_screens(struct card* card, struct r5_drm_screen* screen)
{
	struct r5_screen_buffer panel = make_buffer(screen, 1920, 1200);
	struct r5_screen_buffer hdmi = make_buffer(screen, 1920, 1080);
	struct r5_screen_commit commit = { .count = 1 };
	struct r5_screen_output swap;

	commit.outputs[0].mode = detect(screen, 1);
	commit.outputs[0].connector = 1;
	commit.outputs[0].buffer = panel.number;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(card->pipes[0].shows == panel.number);

	card->sockets[0].isPlugged = true;
	commit.outputs[1].mode = detect(screen, 0);
	CHECK(sConnector.connected && sConnector.mode_count > 1);
	commit.outputs[1].connector = 0;
	commit.outputs[1].buffer = hdmi.number;
	commit.count = 2;
	/* the panel stays in its pipe, also when it is not the first */
	swap = commit.outputs[0];
	commit.outputs[0] = commit.outputs[1];
	commit.outputs[1] = swap;
	card->pipes[0].modesets = 0;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(card->pipes[0].modesets == 0 && card->pipes[0].shows == panel.number);
	CHECK(card->pipes[1].on && card->pipes[1].shows == hdmi.number);
	CHECK(r5_drm_screen_frames(screen) > 5);

	/* there is no third pipe, and the card can refuse two */
	card->sockets[2].isPlugged = true;
	commit.outputs[2].mode = detect(screen, 2);
	commit.outputs[2].connector = 2;
	commit.outputs[2].buffer = hdmi.number;
	commit.count = 3;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) != R5_CORE_OK);
	CHECK(card->pipes[0].on && card->pipes[1].on);
	/* one goes and another comes in its pipe */
	commit.count = 2;
	commit.outputs[0] = commit.outputs[2];
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	{
		struct r5_screen_buffer large = make_buffer(screen, 2560, 1440);

		commit.outputs[0].buffer = large.number;
		card->pixels = 1920 * 1200;
		CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
		CHECK(card->pipes[1].shows == hdmi.number);
		card->pixels = ~0u;
		CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
		CHECK(card->pipes[1].on && card->pipes[1].shows == large.number);
		CHECK(card->pipes[0].shows == panel.number
			&& card->pipes[0].modesets == 0);
		drop_buffer(screen, &large);
	}

	commit.count = 0;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(!card->pipes[0].on && !card->pipes[1].on);
	CHECK(r5_drm_screen_frames(screen) == 0);
	drop_buffer(screen, &hdmi);
	drop_buffer(screen, &panel);
	card->sockets[0].isPlugged = card->sockets[2].isPlugged = false;
}


static void
wait_for_flip(struct r5_drm_screen* screen, u32 connector)
{
	int i;

	for (i = 0; i < 2000 && r5_drm_screen_flip_pending(screen, connector) == 1; i++)
		usleep_range(500, 600);
	CHECK(r5_drm_screen_flip_pending(screen, connector) == 0);
}


/* what app_server waits for before it makes the next picture */
static void
test_blank(struct r5_drm_screen* screen)
{
	const ktime_t start = ktime_get();
	int i;

	for (i = 0; i < 20; i++)
		CHECK(r5_drm_screen_wait_blank(screen, 1) == R5_CORE_OK);
	/* one every 5 ms, and not all at once */
	CHECK(ktime_ms_delta(ktime_get(), start) >= 80);
	CHECK(r5_drm_screen_wait_blank(screen, 0) == R5_CORE_BAD_VALUE);
	CHECK(r5_drm_screen_wait_blank(screen, ~0u) == R5_CORE_BAD_VALUE);
}


static void
test_flips(struct card* card, struct r5_drm_screen* screen)
{
	const int before = atomic_read(&sMemories);
	struct r5_screen_buffer own = make_buffer(screen, 1920, 1200);
	struct r5_screen_buffer low = make_buffer(screen, 1920, 1080);
	struct r5_screen_commit commit = { .count = 1 };
	struct r5_core_picture picture = {};
	struct r5_core_picture drawn = { .width = 1920, .height = 1200 };
	struct drm_mode_create_dumb wanted = { .width = 1920, .height = 1200 };
	struct r5_drm_file drawer;
	struct drm_gem_object* memory;
	ktime_t started;
	int i;

	commit.main_buffer = own.number;
	CHECK(r5_drm_screen_own(card->drm, &picture) == NULL);
	CHECK(r5_drm_screen_flip(screen, 1, own.number) == R5_CORE_BAD_VALUE);
	CHECK(r5_drm_screen_flip_pending(screen, 1) == -1);
	commit.outputs[0].mode = detect(screen, 1);
	commit.outputs[0].connector = 1;
	commit.outputs[0].buffer = own.number;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(r5_drm_screen_flip_pending(screen, 1) == 0);
	CHECK(r5_drm_screen_flip_pending(screen, 0) == -1);
	CHECK(r5_drm_screen_flip_pending(screen, ~0u) == -1);
	test_blank(screen);

	/* the part that draws gets what is shown */
	memory = r5_drm_screen_own(card->drm, &picture);
	CHECK(memory != NULL && picture.number == own.number);
	CHECK(picture.width == 1920 && picture.height == 1200
		&& picture.bytes_per_row == own.bytes_per_row
		&& picture.bytes == memory->size);
	drm_gem_object_put(memory);

	/* a buffer that the part that draws has made, in its own file */
	CHECK(r5_drm_file_open(card->drm, &drawer) == 0);
	CHECK(make_dumb(drawer.drm, card->drm, &wanted) == 0);
	memory = drm_gem_object_lookup(drawer.drm, wanted.handle);
	drawn.bytes_per_row = wanted.pitch;
	CHECK(r5_drm_screen_offer(memory, &drawn) == R5_CORE_OK);
	CHECK(drawn.number != 0 && drawn.number != own.number);

	card->pipes[0].modesets = 0;
	started = ktime_get();
	for (i = 0; i < 40; i++) {
		CHECK(r5_drm_screen_flip(screen, 1,
			i % 2 == 0 ? drawn.number : own.number) == R5_CORE_OK);
		if (i % 4 == 0) {
			wait_for_flip(screen, 1);
			CHECK(card->pipes[0].shows != own.number);
		}
	}
	wait_for_flip(screen, 1);
	CHECK(card->pipes[0].shows == own.number);
	/* one for each picture of the beam, and the mode stays */
	CHECK(ktime_ms_delta(ktime_get(), started) >= 39 * 4);
	CHECK(card->pipes[0].modesets == 0 && card->pipes[0].on);

	CHECK(r5_drm_screen_flip(screen, 1, low.number) == R5_CORE_BAD_VALUE);
	CHECK(r5_drm_screen_flip(screen, 1, 0) == R5_CORE_BAD_VALUE);
	CHECK(r5_drm_screen_flip(screen, 1, drawn.number + 1) == R5_CORE_BAD_VALUE);
	CHECK(r5_drm_screen_flip(screen, 0, own.number) == R5_CORE_BAD_VALUE);
	CHECK(r5_drm_screen_flip(screen, ~0u, own.number) == R5_CORE_BAD_VALUE);
	CHECK(card->pipes[0].shows == own.number);

	/* a second screen comes and flips; the first keeps what it was flipped to */
	{
		struct r5_screen_commit both = commit;
		struct r5_core_picture still = {};
		struct drm_gem_object* kept;
		u32 flipped;

		CHECK(r5_drm_screen_flip(screen, 1, drawn.number) == R5_CORE_OK);
		wait_for_flip(screen, 1);
		flipped = card->pipes[0].shows;
		card->sockets[0].isPlugged = true;
		both.count = 2;
		both.outputs[0].buffer = drawn.number;
		both.outputs[1].mode = detect(screen, 0);
		both.outputs[1].connector = 0;
		both.outputs[1].buffer = low.number;
		CHECK(r5_drm_screen_commit(screen, &both, 0) == R5_CORE_OK);
		CHECK(card->pipes[0].shows == flipped && card->pipes[0].modesets == 0);
		CHECK(card->pipes[1].shows == low.number);
		kept = r5_drm_screen_own(card->drm, &still);
		CHECK(kept != NULL && still.number == own.number);
		drm_gem_object_put(kept);
		CHECK(r5_drm_screen_flip(screen, 0, low.number) == R5_CORE_OK);
		CHECK(r5_drm_screen_flip(screen, 1, own.number) == R5_CORE_OK);
		wait_for_flip(screen, 0);
		wait_for_flip(screen, 1);
		CHECK(card->pipes[0].shows == own.number);
		/* its cable goes: the other one does not notice */
		card->sockets[0].isPlugged = false;
		CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
		CHECK(!card->pipes[1].on && card->pipes[0].modesets == 0);
		CHECK(r5_drm_screen_flip_pending(screen, 0) == -1);
	}

	/* the program that draws goes while its picture is shown */
	CHECK(r5_drm_screen_flip(screen, 1, drawn.number) == R5_CORE_OK);
	r5_drm_screen_withdraw(memory);
	drm_gem_object_put(memory);
	fput(drawer.file);
	wait_for_flip(screen, 1);
	CHECK(card->pipes[0].shows != 0 && card->pipes[0].shows != own.number);
	CHECK(r5_drm_screen_flip(screen, 1, drawn.number) == R5_CORE_BAD_VALUE);
	CHECK(r5_drm_screen_flip(screen, 1, own.number) == R5_CORE_OK);
	wait_for_flip(screen, 1);

	/* and what is shown can go while the one that draws has it */
	memory = r5_drm_screen_own(card->drm, &picture);
	drop_buffer(screen, &own);
	CHECK(r5_drm_screen_own(card->drm, &picture) == NULL);
	CHECK(r5_drm_screen_flip(screen, 1, low.number) == R5_CORE_BAD_VALUE);
	drm_gem_object_put(memory);
	commit.count = 0;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(r5_drm_screen_flip_pending(screen, 1) == -1);
	drop_buffer(screen, &low);
	flush_delayed_fput();
	/* the picture that a flip took off goes a little later */
	for (i = 0; i < 1000 && atomic_read(&sMemories) != before; i++)
		usleep_range(500, 600);
	CHECK(atomic_read(&sMemories) == before);
}


static void
test_cable(struct card* card, struct r5_drm_screen* screen)
{
	u32 changes = r5_drm_screen_changes();

	detect(screen, 1);
	CHECK(r5_drm_screen_changes() == changes);
	card->sockets[0].isPlugged = true;
	drm_kms_helper_hotplug_event(card->drm);
	CHECK(r5_drm_screen_changes() != changes);
	detect(screen, 0);
	CHECK(sConnector.connected && sConnector.edid_size >= 128);
	changes = r5_drm_screen_changes();
	card->sockets[0].isPlugged = false;
	drm_kms_helper_connector_hotplug_event(&card->sockets[0].connector);
	CHECK(r5_drm_screen_changes() != changes);
	sConnector.index = 0;
	CHECK(r5_drm_screen_detect(screen, &sConnector) == R5_CORE_OK);
	CHECK(!sConnector.connected && sConnector.mode_count == 0
		&& sConnector.edid_size == 0);
}


static void
test_light(struct card* card, struct r5_drm_screen* screen)
{
	struct r5_screen_brightness asked = { .connector = 1 };
	struct socket* panel = &card->sockets[1];

	CHECK(r5_drm_screen_brightness(screen, &asked, 0) == R5_CORE_OK);
	CHECK(asked.max == 255 && asked.level == 51);
	asked.level = 200;
	CHECK(r5_drm_screen_brightness(screen, &asked, 1) == R5_CORE_OK);
	CHECK(panel->lightLevel == 200);
	/* on its way there the card says something else */
	panel->lightLevel = 130;
	asked.level = 0;
	CHECK(r5_drm_screen_brightness(screen, &asked, 0) == R5_CORE_OK);
	CHECK(asked.level == 200);
	asked.level = 256;
	CHECK(r5_drm_screen_brightness(screen, &asked, 1) == R5_CORE_BAD_VALUE);
	CHECK(panel->lightLevel == 130);
	asked.connector = 0;
	CHECK(r5_drm_screen_brightness(screen, &asked, 0)
		== R5_CORE_NOT_SUPPORTED);
	CHECK(r5_drm_screen_brightness(screen, &asked, 1)
		== R5_CORE_NOT_SUPPORTED);
	asked.connector = ~0u;
	CHECK(r5_drm_screen_brightness(screen, &asked, 1) == R5_CORE_BAD_VALUE);
}


static int sPins;
static bool sPinFails;

static int
pin(struct drm_gem_object* memory)
{
	if (sPinFails)
		return -ENOMEM;
	sPins++;
	return 0;
}


static void
unpin(struct drm_gem_object* memory)
{
	sPins--;
}


/* memory that can move stays in its place as long as the debugger has its address */
static void
test_debugger(struct card* card, struct r5_drm_screen* screen)
{
	struct r5_screen_buffer main = make_buffer(screen, 1920, 1200);
	struct r5_screen_buffer other = make_buffer(screen, 1920, 1200);
	struct r5_screen_commit commit = { .count = 1, .main_buffer = main.number };
	u32 bytesPerRow = 0;
	void* address;

	/* make_buffer() looked at them */
	r5_drm_screen_kernel_forget(screen, main.number);
	r5_drm_screen_kernel_forget(screen, other.number);
	r5_drm_screen_set_pin(pin, unpin);
	commit.outputs[0].mode = detect(screen, 1);
	commit.outputs[0].connector = 1;
	commit.outputs[0].buffer = main.number;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	sPinFails = true;
	CHECK(r5_drm_screen_kernel_address(screen, main.number, &bytesPerRow)
		== NULL && sPins == 0);
	sPinFails = false;
	address = r5_drm_screen_kernel_address(screen, main.number, &bytesPerRow);
	CHECK(address != NULL && sPins == 1);
	/* also after a flip to another one, and while all are off */
	CHECK(r5_drm_screen_flip(screen, 1, other.number) == R5_CORE_OK);
	wait_for_flip(screen, 1);
	CHECK(sPins == 1);
	commit.count = 0;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(sPins == 1 && r5_drm_screen_kernel_address(screen, main.number,
		&bytesPerRow) == address && sPins == 1);
	r5_drm_screen_kernel_forget(screen, main.number);
	CHECK(sPins == 0);
	r5_drm_screen_kernel_forget(screen, main.number);
	r5_drm_screen_kernel_forget(screen, other.number + 1);
	CHECK(sPins == 0);
	CHECK(r5_drm_screen_kernel_address(screen, other.number, &bytesPerRow)
		!= NULL && sPins == 1);
	drop_buffer(screen, &other);
	CHECK(sPins == 0);
	drop_buffer(screen, &main);
	r5_drm_screen_set_pin(NULL, NULL);
}


/*	A commit that the card refuses, or that only asks, leaves a buffer as it was: for a
	flip, for the kernel's debugger, for the part that draws and when it goes. */
static void
test_refused(struct card* card, struct r5_drm_screen* screen)
{
	struct r5_screen_buffer main = make_buffer(screen, 2048, 1200);
	struct r5_screen_buffer other = make_buffer(screen, 1920, 1200);
	struct r5_screen_commit commit = { .count = 1, .main_buffer = main.number };
	struct r5_screen_commit asked;
	struct r5_core_picture picture = {};
	struct drm_gem_object* memory;
	u32 bytesPerRow = 0;
	int i;

	commit.outputs[0].mode = detect(screen, 1);
	commit.outputs[0].connector = 1;
	commit.outputs[0].buffer = main.number;
	commit.outputs[0].width = 1920;
	commit.outputs[0].height = 1200;
	commit.outputs[0].bytes_per_row = 7680;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);

	asked = commit;
	asked.outputs[0].width = 2048;
	asked.outputs[0].bytes_per_row = 8192;
	for (i = 0; i < 3; i++) {
		/* a question, a question with "no" for an answer, and a refused mode */
		card->pixels = i == 0 ? ~0u : 1;
		CHECK(r5_drm_screen_commit(screen, &asked, i < 2)
			== (i == 0 ? R5_CORE_OK : R5_CORE_BAD_VALUE));
		card->pixels = ~0u;
		CHECK(r5_drm_screen_kernel_address(screen, main.number, &bytesPerRow)
			!= NULL && bytesPerRow == 7680);
		memory = r5_drm_screen_own(card->drm, &picture);
		CHECK(memory != NULL && picture.width == 1920
			&& picture.bytes_per_row == 7680);
		drm_gem_object_put(memory);
		CHECK(r5_drm_screen_flip(screen, 1, other.number) == R5_CORE_OK);
		wait_for_flip(screen, 1);
		CHECK(r5_drm_screen_flip(screen, 1, main.number) == R5_CORE_OK);
		wait_for_flip(screen, 1);
		CHECK(card->pipes[0].shows == main.number
			&& card->pipes[0].showsBytesPerRow == 7680);
	}
	/* once more without a flip after it: what is on the screen goes */
	card->pixels = 1;
	CHECK(r5_drm_screen_commit(screen, &asked, 0) == R5_CORE_BAD_VALUE);
	card->pixels = ~0u;
	drop_buffer(screen, &main);
	CHECK(card->pipes[0].shows == 0);

	/* one buffer on two screens, in the same size and in two */
	card->sockets[0].isPlugged = true;
	for (i = 0; i < 2; i++) {
		main = make_buffer(screen, 2048, 1200);
		commit.count = 2;
		commit.main_buffer = main.number;
		commit.outputs[0].buffer = main.number;
		commit.outputs[1] = commit.outputs[0];
		commit.outputs[1].connector = 0;
		commit.outputs[1].mode = detect(screen, 0);
		if (i == 1) {
			commit.outputs[1].width = 2048;
			commit.outputs[1].bytes_per_row = 8192;
		}
		CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
		CHECK(card->pipes[0].shows == main.number
			&& card->pipes[1].shows == main.number);
		memory = r5_drm_screen_own(card->drm, &picture);
		CHECK(memory != NULL && picture.bytes_per_row == 7680);
		drm_gem_object_put(memory);
		drop_buffer(screen, &main);
		CHECK(card->pipes[0].shows == 0 && card->pipes[1].shows == 0);
	}
	commit.count = 0;
	commit.main_buffer = 0;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	drop_buffer(screen, &other);
	card->sockets[0].isPlugged = false;
}


/*	app_server asks for memory by its size, and says at each commit how a picture lies
	in it. It may give up a buffer of the part that draws while a screen shows it. */
static void
test_kept(struct card* card, struct r5_drm_screen* screen)
{
	struct r5_screen_buffer main = make_buffer(screen, 4096, 700);
	struct r5_screen_commit commit = { .count = 1, .main_buffer = main.number };
	struct r5_screen_commit nothing = { .main_buffer = main.number };
	struct r5_core_picture drawn = { .width = 1920, .height = 1200 };
	struct drm_mode_create_dumb wanted = { .width = 1920, .height = 1200 };
	struct r5_screen_output* output = &commit.outputs[0];
	struct r5_core_picture picture = {};
	struct r5_drm_file drawer;
	struct drm_gem_object* memory;
	int i;

	output->mode = detect(screen, 1);
	output->connector = 1;
	output->buffer = main.number;
	/* as it was made it is not high enough */
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	output->width = 1920;
	output->height = 1200;
	for (i = 0; i < 3; i++) {
		output->bytes_per_row = 7680 + i * 256;
		CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
		CHECK(card->pipes[0].shows == main.number
			&& card->pipes[0].showsWidth == 1920
			&& card->pipes[0].showsBytesPerRow == output->bytes_per_row);
		memory = r5_drm_screen_own(card->drm, &picture);
		CHECK(memory != NULL && picture.width == 1920
			&& picture.height == 1200
			&& picture.bytes_per_row == output->bytes_per_row);
		drm_gem_object_put(memory);
	}
	/* outside the memory, and rows that are too short */
	output->bytes_per_row = 16384;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	output->bytes_per_row = 7676;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	output->bytes_per_row = ~0u;
	output->height = ~0u;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	CHECK(card->pipes[0].shows == main.number);

	CHECK(r5_drm_file_open(card->drm, &drawer) == 0);
	CHECK(make_dumb(drawer.drm, card->drm, &wanted) == 0);
	memory = drm_gem_object_lookup(drawer.drm, wanted.handle);
	drawn.bytes_per_row = wanted.pitch;
	CHECK(r5_drm_screen_offer(memory, &drawn) == R5_CORE_OK);
	CHECK(drawn.number % 256 == 0);
	CHECK(r5_drm_screen_flip(screen, 1, drawn.number) == R5_CORE_OK);
	wait_for_flip(screen, 1);
	r5_drm_screen_withdraw(memory);
	drm_gem_object_put(memory);
	fput(drawer.file);

	/* the screen keeps it, also when it was off */
	output->buffer = drawn.number;
	output->height = 1200;
	output->bytes_per_row = 7680;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(card->pipes[0].shows == 1);
	CHECK(r5_drm_screen_commit(screen, &nothing, 0) == R5_CORE_OK);
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(card->pipes[0].on && card->pipes[0].shows == 1);
	/* one that nobody has any more: the main picture */
	output->buffer = main.number;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	output->buffer = drawn.number;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(card->pipes[0].shows == main.number);
	commit.main_buffer = 0;
	output->buffer += 256;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_BAD_VALUE);
	CHECK(r5_drm_screen_commit(screen, &nothing, 0) == R5_CORE_OK);
	drop_buffer(screen, &main);
	flush_delayed_fput();
}


/* the screens go off for a while and come back with what they had */
static void
test_dark(struct card* card, struct r5_drm_screen* screen)
{
	struct r5_screen_buffer panel = make_buffer(screen, 1920, 1200);
	struct r5_screen_buffer hdmi = make_buffer(screen, 1920, 1080);
	struct r5_screen_commit commit = { .count = 2 };
	struct r5_screen_commit nothing = {};
	struct r5_core_picture picture = {};
	struct drm_gem_object* memory;
	int i;

	card->sockets[0].isPlugged = true;
	commit.main_buffer = nothing.main_buffer = panel.number;
	commit.outputs[0].mode = detect(screen, 1);
	commit.outputs[0].connector = 1;
	commit.outputs[0].buffer = panel.number;
	commit.outputs[1].mode = detect(screen, 0);
	commit.outputs[1].buffer = hdmi.number;
	for (i = 0; i < 3; i++) {
		CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
		CHECK(card->pipes[0].shows == panel.number
			&& card->pipes[1].shows == hdmi.number);
		CHECK(r5_drm_screen_flip(screen, 1, panel.number) == R5_CORE_OK);
		CHECK(r5_drm_screen_commit(screen, &nothing, 0) == R5_CORE_OK);
		CHECK(!card->pipes[0].on && !card->pipes[1].on);
		CHECK(r5_drm_screen_flip(screen, 1, panel.number)
			== R5_CORE_BAD_VALUE);
		/* the part that draws still has the main picture */
		memory = r5_drm_screen_own(card->drm, &picture);
		CHECK(memory != NULL && picture.number == panel.number);
		drm_gem_object_put(memory);
	}
	card->sockets[0].isPlugged = false;
	drop_buffer(screen, &panel);
	drop_buffer(screen, &hdmi);
	CHECK(r5_drm_screen_own(card->drm, &picture) == NULL);
}


static void
test_pointer(struct card* card, struct r5_drm_screen* screen)
{
	struct pipe* pipe = &card->pipes[0];
	struct r5_screen_buffer picture = make_buffer(screen, 1920, 1200);
	struct r5_screen_buffer image = make_buffer(screen, 256, 256);
	struct r5_screen_buffer other = make_buffer(screen, 256, 256);
	struct r5_screen_commit commit = { .count = 1 };
	struct r5_screen_cursor cursor = {
		.connector = 1, .buffer = image.number, .width = 64, .height = 64,
		.x = 100, .y = 200
	};
	int i;

	CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_BAD_VALUE);
	commit.outputs[0].mode = detect(screen, 1);
	commit.outputs[0].connector = 1;
	commit.outputs[0].buffer = picture.number;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(!pipe->hasPointer);
	CHECK(host_program(PROGRAM_FILL, (void*)(unsigned long)image.address,
		4096, 50) == 0);
	CHECK(host_program(PROGRAM_FILL, (void*)(unsigned long)other.address,
		4096, 60) == 0);

	CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_OK);
	CHECK(pipe->hasPointer && pipe->pointerMemory == 50);
	CHECK(pipe->pointerX == 100 && pipe->pointerY == 200
		&& pipe->pointerWidth == 64);
	/* past the edges, and while pictures flip */
	for (i = 0; i < 50; i++) {
		cursor.x = i * 40 - 60;
		cursor.y = -i;
		CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_OK);
		CHECK(pipe->hasPointer && pipe->pointerX == cursor.x
			&& pipe->pointerY == cursor.y);
		if (i % 10 == 0)
			CHECK(r5_drm_screen_flip(screen, 1, picture.number) == R5_CORE_OK);
	}
	cursor.buffer = other.number;
	cursor.width = cursor.height = 128;
	CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_OK);
	CHECK(pipe->pointerMemory == 60 && pipe->pointerWidth == 128);

	/* what cannot be leaves the one that is there */
	cursor.width = cursor.height = 256;
	cursor.buffer = image.number;
	CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_BAD_VALUE);
	cursor.width = 32;
	CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_BAD_VALUE);
	cursor.width = cursor.height = 64;
	cursor.buffer = 9999;
	CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_BAD_VALUE);
	cursor.connector = 0;
	cursor.buffer = image.number;
	CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_BAD_VALUE);
	cursor.connector = ~0u;
	CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_BAD_VALUE);
	CHECK(pipe->hasPointer && pipe->pointerMemory == 60);
	cursor.connector = 1;

	/* off, and back without a new image */
	cursor.buffer = 0;
	CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_OK);
	CHECK(!pipe->hasPointer);
	cursor.buffer = image.number;
	CHECK(r5_drm_screen_cursor(screen, &cursor) == R5_CORE_OK);
	CHECK(pipe->hasPointer && pipe->pointerMemory == 50);

	/* it stays without its image, until the screen goes */
	drop_buffer(screen, &image);
	drop_buffer(screen, &other);
	commit.count = 0;
	CHECK(pipe->hasPointer);
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(!pipe->hasPointer);
	drop_buffer(screen, &picture);
	flush_delayed_fput();
}


static void
test_no_memory(struct r5_drm_screen* screen)
{
	struct r5_screen_buffer buffer = { .width = 640, .height = 480 };
	int i;

	/* what a flip of the test before took off goes a little later */
	for (i = 0; i < 10000 && atomic_read(&sMemories) != 0; i++)
		usleep_range(500, 600);
	CHECK(atomic_read(&sMemories) == 0);

	sRefusesMemory = true;
	CHECK(r5_drm_screen_buffer_create(screen, &buffer) == R5_CORE_NO_MEMORY);
	sRefusesMemory = false;
	/* wherever it runs out, nothing is left behind */
	for (i = 1; i < 40; i++) {
		int status;

		buffer = (struct r5_screen_buffer) { .width = 640, .height = 480 };
		host_refuse_me(i);
		status = r5_drm_screen_buffer_create(screen, &buffer);
		host_refuse_me(0);
		if (status == R5_CORE_OK)
			drop_buffer(screen, &buffer);
	}
	flush_delayed_fput();
	CHECK(atomic_read(&sMemories) == 0);

	buffer.width = 0;
	CHECK(r5_drm_screen_buffer_create(screen, &buffer) == R5_CORE_BAD_VALUE);
	buffer.width = ~0u;
	CHECK(r5_drm_screen_buffer_create(screen, &buffer) != R5_CORE_OK);
	CHECK(atomic_read(&sMemories) == 0);
}


/* the program ends while its picture is shown */
static void
test_program_gone(struct card* card)
{
	struct r5_drm_screen* screen;
	struct r5_screen_commit commit = { .count = 1 };
	struct r5_screen_buffer buffer;
	u32 bytesPerRow;

	CHECK(r5_drm_screen_open(card->drm, &screen) == R5_CORE_OK);
	commit.outputs[0].mode = detect(screen, 1);
	commit.outputs[0].connector = 1;
	buffer = make_buffer(screen, 1920, 1200);
	commit.outputs[0].buffer = buffer.number;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	CHECK(r5_drm_screen_kernel_address(screen, buffer.number, &bytesPerRow)
		!= NULL);
	host_area_gone((void*)(unsigned long)buffer.address);
	CHECK(card->pipes[0].on);
	r5_drm_screen_close(screen);
	CHECK(!card->pipes[0].on && !card->pipes[1].on);
	CHECK(atomic_read(&sMemories) == 0);
}


static int
depth_of(const struct drm_crtc_state* pipe)
{
	/* fewer than were asked for, as when they do not fit */
	return pipe->active ? 8 : 0;
}


static bool
is_ordinary(const struct card* card, int index)
{
	const struct drm_connector_state* now = card->sockets[index].connector.state;

	return now->colorspace == DRM_MODE_COLORIMETRY_DEFAULT
		&& now->max_requested_bpc == (index == 2 ? 0 : 16)
		&& now->hdr_output_metadata == NULL;
}


/*	HDR for a while on the second screen, which is larger than the main one and shows a
	picture that the part that draws has given back. */
static void
test_hdr_beside(struct card* card, struct r5_drm_screen* screen,
	const struct r5_screen_commit* hdr)
{
	struct r5_screen_buffer main = make_buffer(screen, 1920, 1080);
	struct r5_screen_commit desktop = { .count = 2, .main_buffer = main.number };
	struct r5_screen_commit test;
	struct r5_core_picture drawn = { .width = 1920, .height = 1200 };
	struct drm_mode_create_dumb wanted = { .width = 1920, .height = 1200 };
	const struct drm_connector* panel = &card->sockets[1].connector;
	struct r5_drm_file drawer;
	struct drm_gem_object* memory;
	int kept;

	card->sockets[0].isPlugged = true;
	desktop.outputs[0].connector = 0;
	desktop.outputs[0].buffer = main.number;
	desktop.outputs[0].mode = detect(screen, 0);
	for (kept = 0; kept < 2; kept++) {
		struct r5_screen_buffer first = make_buffer(screen, 1920, 1200);

		desktop.outputs[1] = hdr->outputs[0];
		memset(&desktop.outputs[1].colors, 0, sizeof(desktop.outputs[1].colors));
		desktop.outputs[1].buffer = first.number;
		CHECK(r5_drm_screen_commit(screen, &desktop, 0) == R5_CORE_OK);
		CHECK(r5_drm_file_open(card->drm, &drawer) == 0);
		CHECK(make_dumb(drawer.drm, card->drm, &wanted) == 0);
		memory = drm_gem_object_lookup(drawer.drm, wanted.handle);
		drawn.bytes_per_row = wanted.pitch;
		CHECK(r5_drm_screen_offer(memory, &drawn) == R5_CORE_OK);
		CHECK(r5_drm_screen_flip(screen, 1, drawn.number) == R5_CORE_OK);
		wait_for_flip(screen, 1);
		r5_drm_screen_withdraw(memory);
		drm_gem_object_put(memory);
		fput(drawer.file);
		desktop.outputs[1].buffer = drawn.number;

		r5_drm_screen_keep(screen, kept);
		test = desktop;
		test.outputs[1] = hdr->outputs[0];
		CHECK(r5_drm_screen_commit(screen, &test, 0) == R5_CORE_OK);
		CHECK(!is_ordinary(card, 1) && is_ordinary(card, 0));
		CHECK(r5_drm_screen_commit(screen, &desktop, 0)
			== (kept ? R5_CORE_OK : R5_CORE_BAD_VALUE));
		CHECK(is_ordinary(card, 1) == (kept != 0));
		if (kept)
			CHECK(to_pipe(panel->state->crtc)->shows == 1);
		r5_drm_screen_keep(screen, 0);
		drop_buffer(screen, &first);
	}
	/* the main picture is too small for the second screen; the main one alone goes */
	desktop.outputs[1].buffer = main.number;
	CHECK(r5_drm_screen_commit(screen, &desktop, 0) == R5_CORE_BAD_VALUE);
	desktop.count = 1;
	CHECK(r5_drm_screen_commit(screen, &desktop, 0) == R5_CORE_OK);
	CHECK(is_ordinary(card, 1) && panel->state->crtc == NULL);
	card->sockets[0].isPlugged = false;
	desktop.count = 0;
	desktop.main_buffer = 0;
	CHECK(r5_drm_screen_commit(screen, &desktop, 0) == R5_CORE_OK);
	drop_buffer(screen, &main);
}


/*	The desktop in HDR: two pictures of the part that draws take turns, and the kernel's
	debugger sees them, also after that part gave them back. */
static void
test_hdr_offered(struct card* card, struct r5_drm_screen* screen,
	const struct r5_screen_commit* hdr)
{
	struct r5_screen_commit desktop = *hdr;
	struct r5_core_picture pictures[2] = {
		{ .width = 1920, .height = 1200, .format = R5_SCREEN_FORMAT_10 },
		{ .width = 1920, .height = 1200, .format = R5_SCREEN_FORMAT_10 }
	};
	struct r5_core_picture plain = { .width = 1920, .height = 1200 };
	struct drm_mode_create_dumb wanted = { .width = 1920, .height = 1200 };
	struct drm_gem_object* memory[3];
	struct r5_drm_file drawer;
	u32* address[2];
	u32 bytesPerRow;
	int i;

	CHECK(r5_drm_file_open(card->drm, &drawer) == 0);
	for (i = 0; i < 3; i++) {
		struct r5_core_picture* picture = i < 2 ? &pictures[i] : &plain;

		CHECK(make_dumb(drawer.drm, card->drm, &wanted) == 0);
		memory[i] = drm_gem_object_lookup(drawer.drm, wanted.handle);
		picture->bytes_per_row = wanted.pitch;
		CHECK(r5_drm_screen_offer(memory[i], picture) == R5_CORE_OK);
	}
	desktop.outputs[0].buffer = plain.number;
	CHECK(r5_drm_screen_commit(screen, &desktop, 0) == R5_CORE_BAD_VALUE);
	desktop.outputs[0].buffer = pictures[0].number;
	CHECK(r5_drm_screen_commit(screen, &desktop, 0) == R5_CORE_OK);
	CHECK(!is_ordinary(card, 1));
	CHECK(r5_drm_screen_flip(screen, 1, plain.number) == R5_CORE_BAD_VALUE);
	CHECK(r5_drm_screen_flip(screen, 1, pictures[1].number) == R5_CORE_OK);
	wait_for_flip(screen, 1);

	CHECK(r5_drm_screen_kernel_address(screen, plain.number, &bytesPerRow)
		== NULL);
	for (i = 0; i < 2; i++) {
		address[i] = r5_drm_screen_kernel_address(screen, pictures[i].number,
			&bytesPerRow);
		CHECK(address[i] != NULL && bytesPerRow == pictures[i].bytes_per_row);
		CHECK(r5_drm_screen_kernel_address(screen, pictures[i].number,
			&bytesPerRow) == address[i]);
	}
	for (i = 0; i < 3; i++) {
		r5_drm_screen_withdraw(memory[i]);
		drm_gem_object_put(memory[i]);
	}
	fput(drawer.file);
	flush_delayed_fput();
	for (i = 0; i < 2 && address[i] != NULL; i++)
		address[i][1920 * 1200 - 1] = 0x25294a52;
	r5_drm_screen_kernel_forget(screen, pictures[0].number);
	CHECK(r5_drm_screen_kernel_address(screen, pictures[0].number, &bytesPerRow)
		== NULL);
	/* the other one goes with the screen, or here */
	CHECK(r5_drm_screen_kernel_address(screen, pictures[1].number, &bytesPerRow)
		== address[1]);
	r5_drm_screen_kernel_forget(screen, pictures[1].number);
}


/*	The four settings of HDR, and that nothing of them is left behind, on whatever way
	it ends. */
static void
test_hdr(struct card* card)
{
	struct r5_drm_screen* screen;
	struct r5_screen_buffer deep[2] = {
		{ .width = 1920, .height = 1200, .format = R5_SCREEN_FORMAT_10 },
		{ .width = 1920, .height = 1200, .format = R5_SCREEN_FORMAT_10 }
	};
	struct r5_screen_buffer odd = { .width = 64, .height = 64, .format = 2 };
	struct r5_screen_buffer plain;
	struct r5_screen_commit hdr = { .count = 1 };
	struct r5_screen_commit ordinary = { .count = 1 };
	struct r5_screen_commit other = { .count = 1 };
	const struct drm_connector* panel = &card->sockets[1].connector;
	const struct hdr_metadata_infoframe* light;
	u32 bytesPerRow;
	int i;

	CHECK(r5_drm_screen_open(card->drm, &screen) == R5_CORE_OK);

	/* the screen has to say PQ and 10 bits, and the core has to give all it takes */
	detect(screen, 1);
	CHECK(sConnector.hdr == 0 && r5_drm_screen_can_hdr(screen, 1) == 0);
	card->sockets[1].isDeep = true;
	detect(screen, 1);
	CHECK(sConnector.hdr == 0);
	card->sockets[1].isHdr = true;
	card->sockets[1].isDeep = false;
	detect(screen, 1);
	CHECK(sConnector.hdr == 0);
	card->sockets[1].isDeep = true;
	ordinary.outputs[0].mode = detect(screen, 1);
	CHECK(sConnector.hdr == 1 && r5_drm_screen_can_hdr(screen, 1) == 1);
	card->sockets[2].isPlugged = card->sockets[2].isHdr
		= card->sockets[2].isDeep = true;
	detect(screen, 2);
	CHECK(sConnector.hdr == 0);
	CHECK(r5_drm_screen_can_hdr(screen, SOCKETS) == 0);
	card->sockets[2].isPlugged = card->sockets[2].isHdr
		= card->sockets[2].isDeep = false;
	detect(screen, 2);
	CHECK(sConnector.hdr == 0);

	CHECK(r5_drm_screen_buffer_create(screen, &odd) == R5_CORE_BAD_VALUE);
	plain = make_buffer(screen, 1920, 1200);
	for (i = 0; i < 2; i++) {
		u32* pixels;

		CHECK(r5_drm_screen_buffer_create_kernel(screen, &deep[i])
			== R5_CORE_OK);
		/* no program sees it */
		CHECK(deep[i].number != 0 && deep[i].address == 0);
		pixels = r5_drm_screen_kernel_address(screen, deep[i].number,
			&bytesPerRow);
		CHECK(pixels != NULL);
		if (pixels != NULL)
			*pixels = deep[i].number;
	}
	ordinary.outputs[0].connector = 1;
	ordinary.outputs[0].buffer = plain.number;
	hdr = ordinary;
	hdr.outputs[0].buffer = deep[0].number;
	hdr.outputs[0].colors.hdr = 1;
	hdr.outputs[0].colors.brightest = 1000;
	hdr.outputs[0].colors.brightest_average = 203;
	hdr.outputs[0].colors.darkest = 50;

	/* a core that does not tell its depth */
	ordinary.outputs[0].colors.depth = 99;
	CHECK(r5_drm_screen_commit(screen, &ordinary, 0) == R5_CORE_OK);
	CHECK(ordinary.outputs[0].colors.depth == 0 && is_ordinary(card, 1));
	r5_drm_screen_set_depth(depth_of);

	/* the picture and the colours have to be of one kind */
	hdr.outputs[0].buffer = plain.number;
	CHECK(r5_drm_screen_commit(screen, &hdr, 0) == R5_CORE_BAD_VALUE);
	ordinary.outputs[0].buffer = deep[0].number;
	CHECK(r5_drm_screen_commit(screen, &ordinary, 0) == R5_CORE_BAD_VALUE);
	hdr.outputs[0].buffer = deep[0].number;
	ordinary.outputs[0].buffer = plain.number;
	/* a flip cannot change it */
	CHECK(r5_drm_screen_flip(screen, 1, deep[0].number) == R5_CORE_BAD_VALUE);

	/* only asked */
	CHECK(r5_drm_screen_commit(screen, &hdr, 1) == R5_CORE_OK);
	CHECK(hdr.outputs[0].colors.depth == 8 && is_ordinary(card, 1));
	CHECK(card->pipes[0].shows == plain.number);

	CHECK(r5_drm_screen_commit(screen, &hdr, 0) == R5_CORE_OK);
	CHECK(hdr.outputs[0].colors.depth == 8);
	CHECK(card->pipes[0].shows == deep[0].number);
	CHECK(panel->state->colorspace == DRM_MODE_COLORIMETRY_BT2020_RGB);
	CHECK(panel->state->max_requested_bpc == 10);
	CHECK(panel->state->hdr_output_metadata != NULL);
	if (panel->state->hdr_output_metadata != NULL) {
		light = &((const struct hdr_output_metadata*)
			panel->state->hdr_output_metadata->data)->hdmi_metadata_type1;
		CHECK(light->eotf == HDMI_EOTF_SMPTE_ST2084);
		CHECK(light->max_cll == 1000 && light->max_fall == 203);
		CHECK(light->max_display_mastering_luminance == 1000
			&& light->min_display_mastering_luminance == 50);
	}
	CHECK(r5_drm_screen_flip(screen, 1, plain.number) == R5_CORE_BAD_VALUE);
	CHECK(r5_drm_screen_flip(screen, 1, deep[1].number) == R5_CORE_OK);
	wait_for_flip(screen, 1);
	CHECK(card->pipes[0].shows == deep[1].number);

	/* an ordinary commit, all off, another screen: each takes it away */
	CHECK(r5_drm_screen_commit(screen, &ordinary, 0) == R5_CORE_OK);
	CHECK(is_ordinary(card, 1) && card->pipes[0].shows == plain.number);
	CHECK(r5_drm_screen_commit(screen, &hdr, 0) == R5_CORE_OK);
	CHECK(!is_ordinary(card, 1));
	other.count = 0;
	CHECK(r5_drm_screen_commit(screen, &other, 0) == R5_CORE_OK);
	CHECK(is_ordinary(card, 1));
	CHECK(r5_drm_screen_commit(screen, &hdr, 0) == R5_CORE_OK);
	card->sockets[0].isPlugged = true;
	other.count = 1;
	other.outputs[0].connector = 0;
	other.outputs[0].buffer = plain.number;
	other.outputs[0].mode = detect(screen, 0);
	CHECK(r5_drm_screen_commit(screen, &other, 0) == R5_CORE_OK);
	CHECK(is_ordinary(card, 0) && is_ordinary(card, 1));
	/* this screen does not say PQ */
	other.outputs[0].buffer = deep[0].number;
	other.outputs[0].colors.hdr = 1;
	CHECK(r5_drm_screen_commit(screen, &other, 0) == R5_CORE_NOT_SUPPORTED);
	card->sockets[0].isPlugged = false;

	test_hdr_beside(card, screen, &hdr);
	test_hdr_offered(card, screen, &hdr);

	/* and the end of app_server */
	CHECK(r5_drm_screen_commit(screen, &hdr, 0) == R5_CORE_OK);
	CHECK(!is_ordinary(card, 1));
	host_area_gone((void*)(unsigned long)plain.address);
	r5_drm_screen_close(screen);
	CHECK(is_ordinary(card, 0) && is_ordinary(card, 1) && is_ordinary(card, 2));
	CHECK(atomic_read(&sMemories) == 0);
	r5_drm_screen_set_depth(NULL);
	card->sockets[1].isHdr = card->sockets[1].isDeep = false;
}


/* one asks what is there all the time, the other changes what is shown */
static struct r5_drm_screen* sScreen;

static int
ask(void* _rounds)
{
	struct r5_screen_connector* connector = kzalloc_obj(*connector);
	long i;

	for (i = 0; i < (long)_rounds; i++) {
		connector->index = i % SOCKETS;
		CHECK(r5_drm_screen_detect(sScreen, connector) == R5_CORE_OK);
		CHECK(r5_drm_screen_flip_pending(sScreen, 0) == -1);
		CHECK(r5_drm_screen_flip_pending(sScreen, 1) <= 1);
		/* also while the screen goes off */
		r5_drm_screen_wait_blank(sScreen, 1);
	}
	kfree(connector);
	return 0;
}


static void
test_at_once(struct r5_drm_screen* screen, int rounds)
{
	struct r5_screen_buffer buffers[2];
	struct r5_screen_commit commit = { .count = 1 };
	struct r5_screen_buffer image = make_buffer(screen, 256, 256);
	struct r5_screen_cursor cursor = {
		.connector = 1, .buffer = image.number, .width = 64, .height = 64
	};
	struct task_struct* asks;
	int i;

	commit.outputs[0].mode = detect(screen, 1);
	commit.outputs[0].connector = 1;
	for (i = 0; i < 2; i++)
		buffers[i] = make_buffer(screen, 1920, 1200);
	sScreen = screen;
	asks = kthread_run(ask, (void*)(long)(rounds * 4), "asks");
	get_task_struct(asks);
	for (i = 0; i < rounds; i++) {
		commit.outputs[0].buffer = buffers[i % 2].number;
		commit.count = i % 8 != 7;
		CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
		cursor.x = i;
		CHECK((r5_drm_screen_cursor(screen, &cursor) == R5_CORE_OK)
			== (commit.count != 0));
		CHECK((r5_drm_screen_flip(screen, 1, buffers[(i + 1) % 2].number)
			== R5_CORE_OK) == (commit.count != 0));
	}
	kthread_stop(asks);
	put_task_struct(asks);
	for (i = 0; i < 2; i++)
		drop_buffer(screen, &buffers[i]);
	drop_buffer(screen, &image);
}


/* what the panel answers, and how often it was asked */
static int sPanelAnswer;
static int sPanelAsked;


static int
ask_panel(struct drm_connector* connector)
{
	CHECK(connector->connector_type == DRM_MODE_CONNECTOR_eDP);
	sPanelAsked++;
	return sPanelAnswer;
}


static void
set_link_status(struct drm_connector* connector, int status)
{
	drm_modeset_lock(&connector->dev->mode_config.connection_mutex, NULL);
	connector->state->link_status = status;
	drm_modeset_unlock(&connector->dev->mode_config.connection_mutex);
}


static void
test_link(struct card* card, struct r5_drm_screen* screen)
{
	struct drm_connector* panel = &card->sockets[1].connector;
	struct r5_screen_buffer buffer = make_buffer(screen, 1920, 1200);
	struct r5_screen_buffer hdmi = make_buffer(screen, 1920, 1080);
	struct r5_screen_commit commit = { .count = 1 };

	/* no picture on it: nobody asks */
	r5_drm_screen_set_link(ask_panel);
	CHECK(r5_drm_screen_link(screen) == -1 && sPanelAsked == 0);
	commit.outputs[0].connector = 1;
	commit.outputs[0].buffer = buffer.number;
	commit.outputs[0].mode = detect(screen, 1);
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	sPanelAnswer = 1;
	CHECK(r5_drm_screen_link(screen) == 1);
	sPanelAnswer = 0;
	CHECK(r5_drm_screen_link(screen) == 0);
	sPanelAnswer = -1;
	CHECK(r5_drm_screen_link(screen) == -1 && sPanelAsked == 3);

	/* a core that tells DRM needs no question */
	set_link_status(panel, DRM_LINK_STATUS_BAD);
	CHECK(r5_drm_screen_link(screen) == 0 && sPanelAsked == 3);
	r5_drm_screen_set_link(NULL);
	CHECK(r5_drm_screen_link(screen) == 0);
	set_link_status(panel, DRM_LINK_STATUS_GOOD);
	CHECK(r5_drm_screen_link(screen) == -1);

	/* a bad cable of another screen is no fault of the card */
	card->sockets[0].isPlugged = true;
	commit.outputs[0].connector = 0;
	commit.outputs[0].buffer = hdmi.number;
	commit.outputs[0].mode = detect(screen, 0);
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	set_link_status(&card->sockets[0].connector, DRM_LINK_STATUS_BAD);
	CHECK(r5_drm_screen_link(screen) == -1);
	set_link_status(&card->sockets[0].connector, DRM_LINK_STATUS_GOOD);
	commit.count = 0;
	CHECK(r5_drm_screen_commit(screen, &commit, 0) == R5_CORE_OK);
	card->sockets[0].isPlugged = false;
	drop_buffer(screen, &hdmi);
	drop_buffer(screen, &buffer);
}


void
layer_test(int seconds, int rounds, int repeats)
{
	struct card* card;
	struct r5_drm_screen* screen;

	CHECK(lx_layer_start() == 0);
	CHECK(lx_module_drm_core_init() == 0);
	card = card_plug();
	CHECK(r5_drm_screen_open(card->drm, &screen) == R5_CORE_OK);
	test_what_is_there(screen);
	test_many_sizes(card, screen);
	test_small_sizes(card, screen);
	test_one_picture(card, screen);
	test_more_screens(card, screen);
	test_flips(card, screen);
	test_refused(card, screen);
	test_debugger(card, screen);
	test_kept(card, screen);
	test_cable(card, screen);
	test_light(card, screen);
	test_dark(card, screen);
	test_pointer(card, screen);
	test_link(card, screen);
	test_no_memory(screen);
	test_at_once(screen, seconds * 20);
	r5_drm_screen_close(screen);
	CHECK(atomic_read(&sMemories) == 0);
	test_program_gone(card);
	test_hdr(card);
	card_unplug(card);
	rcu_barrier();
	lx_module_drm_core_exit();
	lx_layer_stop();
}
