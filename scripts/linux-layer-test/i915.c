/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Intel's own driver, unchanged, on the made-up card of intel_card.c. This side
 * starts and stops it, as R5's driver of the screen would; i915_shell.cpp has
 * the programs.
 */


#include <linux/kernel.h>
#include <linux/delay.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>

#include "intel_card.h"
#include "r5_drm_screen.h"
#include "r5_i915.h"
#include "test.h"

/* i915_shell.cpp */
void i915_programs(int seconds);
void i915_one_by_one(void);
int i915_teams_gone(void);

/* i915_look.c */
int i915_keeps_screen(unsigned long long start, unsigned long long bytes);
void i915_show(void);

struct r5_core_card* shell_card_start(void);
void shell_card_lose(void);
void shell_card_rest(void);
int shell_card_end(void);
int shell_card_sleep(int lost);
int shell_card_wake(int lost);

/* where the screen is in the card's table: 8 MB, not at the start */
#ifdef R5_I915_SCREEN
/* nobody else shows a picture */
#define SCREEN		0ull
#define SCREEN_SIZE	0ull
#else
#define SCREEN		0x400000ull
#define SCREEN_SIZE	0x800000ull
#endif

static struct r5_core_card* sCard;
static bool sLoses;
static unsigned short sDevice;
static bool sNoFiles;

/* host_user.c */
extern int (*gHostReadFile)(const char* path, void** data, unsigned long* size);
void i915_video(int seconds);


#ifdef R5_I915_SCREEN
/* #pragma mark - the panel */

static struct r5_drm_screen* sScreen;
static struct r5_screen_buffer sPictures[2];
static struct r5_screen_commit sCommit;


static int
find_panel(struct r5_screen_connector* connector)
{
	struct r5_screen_info info;
	int panel = -1;
	int i;

	r5_drm_screen_info(sScreen, &info);
	CHECK(info.version == R5_SCREEN_VERSION && info.connector_count > 0);
	CHECK(strcmp(info.core, "i915") == 0);
	for (i = 0; i < info.connector_count; i++) {
		memset(connector, 0, sizeof(*connector));
		connector->index = i;
		CHECK(r5_drm_screen_detect(sScreen, connector) == R5_CORE_OK);
		printk("i915: %s, %s\n", connector->name,
			connector->connected ? "connected" : "empty");
		if (connector->connected) {
			CHECK(panel < 0 && strncmp(connector->name, "eDP", 3) == 0);
			panel = i;
		}
	}
	CHECK(panel >= 0);
	connector->index = panel;
	CHECK(r5_drm_screen_detect(sScreen, connector) == R5_CORE_OK);
	CHECK(connector->mode_count > 0 && connector->edid_size == 128);
	return panel;
}


/* the program writes, and the beam shows it: the corners and the middle */
static void
see(const struct r5_screen_buffer* picture, unsigned int first)
{
	static const unsigned int kPlaces[][2] = { { 0, 0 },
		{ INTEL_PANEL_WIDTH - 1, 0 }, { 0, INTEL_PANEL_HEIGHT - 1 },
		{ INTEL_PANEL_WIDTH - 1, INTEL_PANEL_HEIGHT - 1 }, { 961, 603 } };
	int i;

	for (i = 0; i < ARRAY_SIZE(kPlaces); i++) {
		const unsigned int x = kPlaces[i][0], y = kPlaces[i][1];
		const unsigned int want = first + y * (picture->bytes_per_row / 4) + x;
		const unsigned int is = intel_card_pixel(x, y);

		if (is != want) {
			printk("i915: %u, %u is %x and not %x\n", x, y, is, want);
			CHECK(is == want);
		}
	}
}


/*	i915 lists only the panel's own size. It has to take the smaller ones too, and make
	them as large as fits without another shape. */
static void
show_small_sizes(const struct r5_screen_connector* panel)
{
	struct r5_screen_commit commit = sCommit;
	int sizes = 0;
	int i;

	commit.outputs[0].buffer = sPictures[0].number;
	for (i = 1; i < panel->mode_count; i++) {
		const struct r5_screen_mode* mode = &panel->modes[i];
		const int width = mode->h_active, height = mode->v_active;
		unsigned int size;

		if (width == INTEL_PANEL_WIDTH && height == INTEL_PANEL_HEIGHT)
			continue;
		commit.outputs[0].mode = *mode;
		if (r5_drm_screen_commit(sScreen, &commit, 1) != R5_CORE_OK
				|| r5_drm_screen_commit(sScreen, &commit, 0) != R5_CORE_OK) {
			printk("i915: %d x %d is refused\n", width, height);
			host_fail("i915 refuses a smaller size");
		}
		lx_haiku_snooze(40000);
		CHECK(intel_card_pixel(width - 1, height - 1) == 1000
			+ (height - 1) * (sPictures[0].bytes_per_row / 4) + width - 1);
		CHECK(intel_card_pixel(0, height) == 0xdead0004);
		size = intel_card_scales();
		printk("i915: %d x %d as %u x %u\n", width, height, size >> 16,
			size & 0xffff);
		CHECK(size >> 16 == INTEL_PANEL_WIDTH
			|| (size & 0xffff) == INTEL_PANEL_HEIGHT);
		CHECK(abs((int)(size >> 16) * height - (int)(size & 0xffff) * width)
			<= 2 * width);
		sizes++;
	}
	CHECK(sizes >= 8);
}


static void
show_a_picture(void)
{
	struct r5_screen_connector* panel = kzalloc(sizeof(*panel), GFP_KERNEL);
	int light, i;

	CHECK(panel != NULL);
	CHECK(r5_drm_screen_open(r5_i915_screen_device(sCard), &sScreen)
		== R5_CORE_OK);
	memset(&sCommit, 0, sizeof(sCommit));
	sCommit.count = 1;
	sCommit.outputs[0].connector = find_panel(panel);
	sCommit.outputs[0].mode = panel->modes[0];
	CHECK(panel->modes[0].h_active == INTEL_PANEL_WIDTH
		&& panel->modes[0].v_active == INTEL_PANEL_HEIGHT);

	for (i = 0; i < 2; i++) {
		sPictures[i] = (struct r5_screen_buffer){ .width = INTEL_PANEL_WIDTH,
			.height = INTEL_PANEL_HEIGHT };
		CHECK(r5_drm_screen_buffer_create(sScreen, &sPictures[i])
			== R5_CORE_OK);
		CHECK(host_program(PROGRAM_FILL,
			(void*)(unsigned long)sPictures[i].address, sPictures[i].bytes,
			1000 + i) == 0);
	}
	/* what app_server draws into */
	sCommit.main_buffer = sPictures[1].number;
	show_small_sizes(panel);
	kfree(panel);
	for (i = 0; i < 4; i++) {
		sCommit.outputs[0].buffer = sPictures[i % 2].number;
		CHECK(r5_drm_screen_commit(sScreen, &sCommit, 1) == R5_CORE_OK);
		CHECK(r5_drm_screen_commit(sScreen, &sCommit, 0) == R5_CORE_OK);
		/* the next frame has it */
		lx_haiku_snooze(40000);
		see(&sPictures[i % 2], 1000 + i % 2);
	}
	CHECK(intel_card_scales() == 0);
	CHECK(intel_card_panel(&light));
	printk("i915: the panel is on, its light at %d of 1000\n", light);
	CHECK(light > 0);
	/* a busy PC is late with the frames of the made-up panel */
	for (i = 0; i < 100 && r5_drm_screen_frames(sScreen) < 4; i++)
		lx_haiku_snooze(20000);
	CHECK(r5_drm_screen_frames(sScreen) >= 4);
}


/* what app_server's accelerant does: show another picture, and wait for it */
int
i915_flip(unsigned int number)
{
	printk("FLIP %lld\n", ktime_get_ns() / 1000000);
	const u32 panel = sCommit.outputs[0].connector;
	const int status = r5_drm_screen_flip(sScreen, panel,
		number != 0 ? number : sPictures[1].number);
	int i;

	for (i = 0; i < 1000 && r5_drm_screen_flip_pending(sScreen, panel) == 1; i++)
		lx_haiku_snooze(1000);
	CHECK(r5_drm_screen_flip_pending(sScreen, panel) == 0);
	return status;
}


/* the card draws the pointer over the picture, also while that flips */
void
i915_pointer(void)
{
	struct r5_screen_cursor pointer = {
		.connector = sCommit.outputs[0].connector, .width = 64, .height = 64
	};
	struct r5_screen_buffer images[2];
	struct r5_screen_info info;
	unsigned int is;
	int x, y, side, i;

	r5_drm_screen_info(sScreen, &info);
	CHECK(info.max_cursor == 256);
	for (i = 0; i < 2; i++) {
		images[i] = (struct r5_screen_buffer){ .width = 64, .height = 64 };
		CHECK(r5_drm_screen_buffer_create(sScreen, &images[i]) == R5_CORE_OK);
		CHECK(host_program(PROGRAM_FILL, (void*)(unsigned long)images[i].address,
			images[i].bytes, 5000 + i) == 0);
	}
	for (i = 0; i < 40; i++) {
		pointer.buffer = images[i / 5 % 2].number;
		pointer.x = i * 45 - 20;
		pointer.y = i * 30 - 10;
		CHECK(r5_drm_screen_cursor(sScreen, &pointer) == R5_CORE_OK);
		is = intel_card_pointer(&x, &y, &side);
		if (is != 5000 + i / 5 % 2 || x != pointer.x || y != pointer.y
				|| side != 64) {
			printk("i915: pointer %d is %u at %d, %d, side %d\n", i, is, x, y,
				side);
			host_fail("the pointer is not right");
		}
		if (i % 3 == 0) {
			CHECK(i915_flip(sPictures[i / 3 % 2].number) == R5_CORE_OK);
			see(&sPictures[i / 3 % 2], 1000 + i / 3 % 2);
		}
	}
	pointer.buffer = 0;
	CHECK(r5_drm_screen_cursor(sScreen, &pointer) == R5_CORE_OK);
	CHECK(intel_card_pointer(&x, &y, &side) == 0 && side == 0);
	CHECK(i915_flip(0) == R5_CORE_OK);
	for (i = 0; i < 2; i++) {
		CHECK(r5_drm_screen_buffer_delete(sScreen, images[i].number)
			== R5_CORE_OK);
		host_area_gone((void*)(unsigned long)images[i].address);
	}
}


static void
hide_the_picture(void)
{
	int light;

	see(&sPictures[1], 1001);
	r5_drm_screen_close(sScreen);
	host_area_gone((void*)(unsigned long)sPictures[0].address);
	host_area_gone((void*)(unsigned long)sPictures[1].address);
	CHECK(intel_card_pixel(0, 0) == 0xdead0001);
	intel_card_panel(&light);
	CHECK(light == 0);
}


static struct r5_i915_host sHost = {
	.bus = 0,
	.device = 2,
	.function = 0,
};
#else
static void
take_interrupts(void* cookie, int on)
{
	CHECK(cookie == (void*)&kI915Core);
	intel_card_owner(on ? r5_i915_interrupt : NULL);
}


static void
interrupts_on(void* cookie)
{
	intel_card_interrupts_on();
}


static struct r5_i915_host sHost = {
	.cookie = (void*)&kI915Core,
	.bus = 0,
	.device = 2,
	.function = 0,
	.screen_start = SCREEN,
	.screen_bytes = SCREEN_SIZE,
	.take_interrupts = take_interrupts,
	.interrupts_on = interrupts_on,
};
#endif


#ifdef R5_I915_SCREEN
static void ask_for_sound(void);
#endif


struct r5_core_card*
shell_card_start(void)
{
	int status;

	CHECK(lx_layer_start() == 0);
	intel_card_plug(SCREEN, SCREEN_SIZE);
	if (sDevice != 0)
		intel_card_set_device(sDevice);
	status = r5_i915_start(&sHost, &sCard);
	if (status != R5_CORE_OK) {
		printk("i915 does not start: %d\n", status);
		host_fail("i915 does not start");
		intel_card_show();
		BUG();
	}
#ifdef R5_I915_SCREEN
	show_a_picture();
	ask_for_sound();
#else
	CHECK(i915_keeps_screen(SCREEN, SCREEN_SIZE));
#endif
	CHECK(r5_i915_draws(sCard));
	return sCard;
}


#ifdef R5_I915_SCREEN
/* the engines do not start, and the panel shows its picture all the same */
static void
only_a_picture(void)
{
	CHECK(r5_i915_start(&sHost, &sCard) == R5_CORE_OK);
	CHECK(!r5_i915_draws(sCard));
	show_a_picture();
	hide_the_picture();
	r5_i915_stop(sCard);
	sCard = NULL;
}
#endif


/*	With a firmware that does not start nothing draws, and one try is all: the
	made-up card keeps the place of it as a real one does. */
void
shell_card_refuses_firmware(void)
{
	struct r5_core_card* card = NULL;
	const int threads = host_threads_left();
	int read;

	CHECK(lx_layer_start() == 0);
	intel_card_plug(SCREEN, SCREEN_SIZE);
#ifdef R5_I915_SCREEN
	only_a_picture();
#else
	CHECK(r5_i915_start(&sHost, &card) != R5_CORE_OK);
#endif
	CHECK(card == NULL);
	read = intel_card_files_read();
	CHECK(read > 0 || sNoFiles);
	sHost.video = 0;
#ifdef R5_I915_SCREEN
	only_a_picture();
#else
	CHECK(r5_i915_start(&sHost, &card) != R5_CORE_OK);
#endif
	/* without the small processor's files nothing is asked for a second time */
	CHECK(intel_card_kind()->hasSmall || intel_card_files_read() == read);
	intel_card_unplug();
	lx_layer_stop();
	CHECK(host_threads_left() == threads);
}


#ifndef R5_I915_SCREEN
/*	A start that ends before i915 has its interrupts: the place of the screen is not
	in whole pages. Nothing of it stays, and the next start is good. */
static void
fail_early(void)
{
	struct r5_core_card* card = NULL;
	const int threads = host_threads_left();

	CHECK(lx_layer_start() == 0);
	intel_card_plug(SCREEN, SCREEN_SIZE);
	sHost.screen_bytes++;
	CHECK(r5_i915_start(&sHost, &card) != R5_CORE_OK);
	CHECK(card == NULL);
	sHost.screen_bytes--;
	intel_card_unplug();
	lx_layer_stop();
	printk("i915: %d threads stay after a start that failed\n",
		host_threads_left() - threads);
	CHECK(host_threads_left() == threads);
}
#endif


/* for the next starts; device 0: the usual one */
void
shell_card_video(int video, unsigned short device, int files)
{
	sHost.video = video;
	sDevice = device;
	sNoFiles = files == INTEL_FILES_NONE;
	intel_card_files(files);
	gHostReadFile = intel_card_read_file;
}


#ifdef R5_I915_SCREEN
static int sLight;


/* the screen is on again by itself, as it was, and shows the next picture too */
static void
same_picture(void)
{
	int light, i;

	for (i = 0; i < 100 && r5_drm_screen_frames(sScreen) < 2; i++)
		lx_haiku_snooze(20000);
	see(&sPictures[0], 1000);
	CHECK(intel_card_panel(&light));
	printk("i915: the light is %d, and was %d\n", light, sLight);
	CHECK(light == sLight);
	CHECK(i915_flip(0) == R5_CORE_OK);
	see(&sPictures[1], 1001);
}




static void
sound_changed(void* cookie)
{
	(*(int*)cookie)++;
}


/*	i915's part for sound, as IntelSound.cpp uses it. The panel is at port 0 and takes no
	sound, and nothing is plugged into the others. */
static void
ask_for_sound(void)
{
	struct r5_i915_sound sound;
	int changes = 0;
	int i;

	CHECK(r5_i915_sound_outputs() == 9);
	r5_i915_sound_power(1);
	r5_i915_sound_power(1);
	r5_i915_sound_wake_codec(1);
	r5_i915_sound_wake_codec(0);
	r5_i915_sound_power(0);
	r5_i915_sound_power(0);
	for (i = 0; i < 10; i++) {
		r5_i915_sound_get(i, &sound);
		CHECK(sound.connected == (i == 0) && !sound.on && sound.bytes == 0);
	}
	CHECK(r5_i915_sound_set_rate(1, 48000) != R5_CORE_OK);
	r5_i915_sound_tell(sound_changed, &changes);
	r5_i915_sound_look();
	CHECK(changes == 1);
	r5_i915_sound_tell(NULL, NULL);
	r5_i915_sound_look();
	CHECK(changes == 1);
	printk("i915: its part for sound answers\n");
}


#endif


/*	The core around sleep, in the order of gpu-driver/Driver.cpp; between them the
	card is away. "lost": without power. */
int
shell_card_sleep(int lost)
{
	int status;

#ifdef R5_I915_SCREEN
	CHECK(i915_flip(sPictures[0].number) == R5_CORE_OK);
	see(&sPictures[0], 1000);
	CHECK(intel_card_panel(&sLight) && sLight > 0);
#endif
	status = r5_i915_suspend(sCard, lost);
	if (status == R5_CORE_OK)
		intel_card_away();
#ifdef R5_I915_SCREEN
	else
		same_picture();
#endif
	return status;
}


int
shell_card_wake(int lost)
{
	int status;

	intel_card_back(lost);
	status = r5_i915_resume(sCard);
#ifdef R5_I915_SCREEN
	same_picture();
#endif
	return status;
}


/* from now on the card does not come back from a hang */
void
shell_card_lose(void)
{
	sLoses = true;
	intel_card_ignore_resets(1);
}


/* what R5 does with the card before the computer goes off */
void
shell_card_rest(void)
{
	r5_i915_rest(sCard);
	CHECK(intel_card_idle());
	sLoses = true;
}


int
shell_card_end(void)
{
	struct intel_card_counts counts;

	/* a job hung, and the card did not come back from it */
	CHECK((kI915Core.lost(sCard) != 0) == sLoses);
	sLoses = false;
#ifdef R5_I915_SCREEN
	hide_the_picture();
#endif
	r5_i915_stop(sCard);
	intel_card_count(&counts);
	printk("i915: %d batches, %d switches, %d interrupts, %d resets of an "
		"engine, %d of all\n", counts.batches, counts.switches,
		counts.interrupts, counts.resets, counts.fullResets);
	intel_card_unplug();
	lx_layer_stop();
	return i915_teams_gone();
}


/*	With LOOK in the environment: what the card does, all the time, and what i915
	thinks when nothing happens for longer than a lost card takes. */
static int
look(void* unused)
{
	struct intel_card_counts now;
	int before = -1;
	int same = 0;

	for (;;) {
		lx_haiku_snooze(1500000);
		intel_card_show();
		intel_card_count(&now);
		same = now.batches == before ? same + 1 : 0;
		before = now.batches;
		if (same == 10)
			i915_show();
	}
	return 0;
}


/*	Cards that i915 knows and that cannot be used here: Cherryview (no cache in
	common with the processor), Haswell (graphics version 7) and DG2 (memory of
	its own), with video and without. i915 must not start on them, so nothing touches
	the card. */
static void
refuse_by_id(void)
{
	static const unsigned short kDevices[] = { 0x22b0, 0x0412, 0x56a0 };
	struct r5_core_card* card = NULL;
	int i;

	CHECK(lx_layer_start() == 0);
	for (i = 0; i < 2 * ARRAY_SIZE(kDevices); i++) {
		intel_card_plug(SCREEN, SCREEN_SIZE);
		intel_card_set_device(kDevices[i / 2]);
		sHost.video = i % 2;
		CHECK(r5_i915_start(&sHost, &card) == R5_CORE_NOT_SUPPORTED);
		CHECK(card == NULL && intel_card_mapped() == 0);
		intel_card_unplug();
	}
	sHost.video = 0;
	lx_layer_stop();
}


#ifdef R5_I915_SCREEN
/* the computer goes off with the picture on the panel */
static void
power_off(void)
{
	int light;

	shell_card_start();
	see(&sPictures[1], 1001);
	r5_i915_rest(sCard);
	CHECK(intel_card_pixel(0, 0) == 0xdead0001);
	intel_card_panel(&light);
	CHECK(light == 0);
}
#endif


void
layer_test(int seconds, int rounds, int repeats)
{
	int i;

	if (host_looks())
		lx_haiku_resume(lx_haiku_spawn(look, "look", 10, NULL));
	/* only the programs, so often: for a fault that is rare */
	if (repeats > 0) {
		while (repeats-- > 0)
			i915_programs(seconds);
		return;
	}
	refuse_by_id();
	shell_card_video(0, 0, INTEL_FILES_GOOD);
	for (i = 0; i < 2; i++) {
		const int threads = host_threads_left();

		shell_card_start();
		shell_card_end();
		CHECK(host_threads_left() == threads);
#ifndef R5_I915_SCREEN
		/* with the screens there is no place that another driver has */
		fail_early();
#endif
	}
#ifdef R5_I915_SCREEN
	gHostPowerOff = power_off;
#endif
	i915_one_by_one();
	i915_programs(seconds);
	i915_video(seconds);
}
