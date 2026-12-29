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
	/* what the beam shows, and how often a mode was set */
	u32 shows;
	bool on;
	int modesets;
};

struct socket {
	struct drm_connector connector;
	struct drm_encoder encoder;
	bool isPlugged;
	int width, height;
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

	WRITE_ONCE(pipe->shows,
		plane->state->fb != NULL ? plane->state->fb->base.id : 0);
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


static int
socket_modes(struct drm_connector* connector)
{
	u8 raw[EDID_LENGTH];
	const struct drm_edid* edid;
	struct drm_display_mode* odd;
	int count;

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


static const struct drm_connector_funcs kSocket = {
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

static const u32 kFormats[] = { DRM_FORMAT_XRGB8888 };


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
	card->drm->mode_config.funcs = &kConfig;
	for (i = 0; i < PIPES; i++) {
		struct pipe* pipe = &card->pipes[i];

		spin_lock_init(&pipe->lock);
		CHECK(drm_universal_plane_init(card->drm, &pipe->picture, BIT(i),
			&kPicture, kFormats, ARRAY_SIZE(kFormats), NULL,
			DRM_PLANE_TYPE_PRIMARY, NULL) == 0);
		drm_plane_helper_add(&pipe->picture, &kPictureHelp);
		CHECK(drm_crtc_init_with_planes(card->drm, &pipe->crtc, &pipe->picture,
			NULL, &kPipe, NULL) == 0);
		drm_crtc_helper_add(&pipe->crtc, &kPipeHelp);
	}
	add_socket(card, 0, DRM_MODE_CONNECTOR_HDMIA, 1920, 1080);
	add_socket(card, 1, DRM_MODE_CONNECTOR_eDP, 1920, 1200);
	add_socket(card, 2, DRM_MODE_CONNECTOR_DisplayPort, 2560, 1440);
	card->sockets[1].isPlugged = true;
	CHECK(drm_vblank_init(card->drm, PIPES) == 0);
	drm_mode_config_reset(card->drm);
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

	CHECK(r5_drm_screen_buffer_create(screen, &buffer) == R5_CORE_OK);
	CHECK(buffer.number != 0 && buffer.address != 0);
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
	CHECK(host_program(PROGRAM_CHECK_ZERO, (void*)(unsigned long)first.address,
		first.bytes, 0) == 0);
	CHECK(host_program(PROGRAM_FILL, (void*)(unsigned long)first.address,
		first.bytes, 77) == 0);
	seen = r5_drm_screen_kernel_address(screen, first.number, &bytesPerRow);
	CHECK(seen != NULL && bytesPerRow == first.bytes_per_row);
	CHECK(seen[0] == 77 && seen[1000] == 1077);
	CHECK(r5_drm_screen_kernel_address(screen, first.number, &bytesPerRow)
		== seen);
	CHECK(r5_drm_screen_kernel_address(screen, 9999, &bytesPerRow) == NULL);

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
test_no_memory(struct r5_drm_screen* screen)
{
	struct r5_screen_buffer buffer = { .width = 640, .height = 480 };
	const int before = atomic_read(&sMemories);
	int i;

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
	CHECK(atomic_read(&sMemories) == before);

	buffer.width = 0;
	CHECK(r5_drm_screen_buffer_create(screen, &buffer) == R5_CORE_BAD_VALUE);
	buffer.width = ~0u;
	CHECK(r5_drm_screen_buffer_create(screen, &buffer) != R5_CORE_OK);
	CHECK(atomic_read(&sMemories) == before);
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
	}
	kfree(connector);
	return 0;
}


static void
test_at_once(struct r5_drm_screen* screen, int rounds)
{
	struct r5_screen_buffer buffers[2];
	struct r5_screen_commit commit = { .count = 1 };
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
	}
	kthread_stop(asks);
	put_task_struct(asks);
	for (i = 0; i < 2; i++)
		drop_buffer(screen, &buffers[i]);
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
	test_one_picture(card, screen);
	test_more_screens(card, screen);
	test_no_memory(screen);
	test_at_once(screen, seconds * 20);
	r5_drm_screen_close(screen);
	CHECK(atomic_read(&sMemories) == 0);
	test_program_gone(card);
	card_unplug(card);
	rcu_barrier();
	lx_module_drm_core_exit();
	lx_layer_stop();
}
