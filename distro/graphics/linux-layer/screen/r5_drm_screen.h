/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The screens of a card, for a driver of R5 whose core runs them. It works for
 * every core on Linux's DRM. Only plain types. The answers are R5_CORE_*.
 */
#ifndef R5_DRM_SCREEN_H
#define R5_DRM_SCREEN_H


#include "r5_core.h"
#include "r5_screen_calls.h"


#ifdef __cplusplus
extern "C" {
#endif


struct drm_device;
struct r5_drm_screen;


/*	One user of the screens at a time, app_server. All of these may wait, and need
	much of the stack: call them in a thread of the kernel that has nothing else on
	it. The exception is buffer_create(), which must run in the program that gets
	the buffer. */
int r5_drm_screen_open(struct drm_device* device,
	struct r5_drm_screen** _screen);
/* Turns off the screens that show something, and gives back every buffer. */
void r5_drm_screen_close(struct r5_drm_screen* screen);

void r5_drm_screen_info(struct r5_drm_screen* screen,
	struct r5_screen_info* info);
int r5_drm_screen_detect(struct r5_drm_screen* screen,
	struct r5_screen_connector* connector);
int r5_drm_screen_buffer_create(struct r5_drm_screen* screen,
	struct r5_screen_buffer* buffer);
/*	As "hdr" of the last detect(), without another look at the screen. */
int r5_drm_screen_can_hdr(struct r5_drm_screen* screen, uint32_t connector);
/*	The same for the kernel alone, in any thread: no program sees it. */
int r5_drm_screen_buffer_create_kernel(struct r5_drm_screen* screen,
	struct r5_screen_buffer* buffer);
/* The light behind a panel. NOT_SUPPORTED: this screen has none. */
int r5_drm_screen_brightness(struct r5_drm_screen* screen,
	struct r5_screen_brightness* asked, int sets);
/* Another number after each change: a cable went in or out. Any thread. */
uint32_t r5_drm_screen_changes(void);
/* Called after each change, in a thread of the core that can hold its locks. After
 * NULL nobody is in it. */
void r5_drm_screen_tell(void (*hook)(void));
/* a screen that shows it goes black */
int r5_drm_screen_buffer_delete(struct r5_drm_screen* screen, uint32_t number);

/*	With "test" the core only says whether it could, and nothing changes. Both fill in
	the depth of each output. */
int r5_drm_screen_commit(struct r5_drm_screen* screen,
	struct r5_screen_commit* commit, int test);
/*	Keeps the pictures that the screens show now, for a commit later that shows them
	again. The part that draws may have given them back, and then only the screen has
	them. With 0 they may go. */
void r5_drm_screen_keep(struct r5_drm_screen* screen, int keep);
/*	How a core tells the depth that it chose for a pipe. Before the first screen
	opens. */
struct drm_crtc_state;
void r5_drm_screen_set_depth(int (*depth)(const struct drm_crtc_state* pipe));
/*	How many pictures the first screen of the last commit has drawn in about 100
	ms, counted by the card's interrupts: 0 when it stands still. */
int r5_drm_screen_frames(struct r5_drm_screen* screen);
/*	Whether any screen that is on draws pictures; takes about 100 ms. */
int r5_drm_screen_moves(struct r5_drm_screen* screen);
/*	Whether the built-in panel that shows a picture receives the signal: 1 or 0. -1:
	there is none, or nobody knows. */
int r5_drm_screen_link(struct r5_drm_screen* screen);
/*	For a core that does not tell DRM about a bad link: asks the panel, with the same
	answers. Before the first screen opens. */
struct drm_connector;
void r5_drm_screen_set_link(int (*link)(struct drm_connector* connector));
/*	Where the kernel sees a buffer, for its debugger. NULL when it cannot. The memory
	does not move and the address stays right, also while no screen shows the buffer,
	until kernel_forget() or until the buffer goes. Of the part that draws only a
	picture with 10 bits has an address, three at a time, and it stays when that part
	gives the picture back. */
void* r5_drm_screen_kernel_address(struct r5_drm_screen* screen,
	uint32_t number, uint32_t* _bytesPerRow);
void r5_drm_screen_kernel_forget(struct r5_drm_screen* screen, uint32_t number);

/*	Shows another picture of the same size in the same mode, from the next blank on.
	It waits only when the flip before is not done yet. */
int r5_drm_screen_flip(struct r5_drm_screen* screen, uint32_t connector,
	uint32_t number);
/*	1 while the last flip is not shown yet, 0 when it is, -1: no picture there. Any
	thread. */
int r5_drm_screen_flip_pending(struct r5_drm_screen* screen,
	uint32_t connector);
/*	Waits until the card says that the next blank of this screen begins. BAD_VALUE: it
	is off or goes off, or nothing came in 100 ms. Any thread; it holds no lock. */
int r5_drm_screen_wait_blank(struct r5_drm_screen* screen, uint32_t connector);
#ifdef R5_SCREEN_TEST
/*	For a test stick: the pipe of a connector, and the picture with this number, with a
	reference; 0: the one that is shown. */
struct drm_crtc;
struct drm_framebuffer;
int r5_drm_screen_look(struct r5_drm_screen* screen, uint32_t connector,
	uint32_t number, struct drm_crtc** _pipe, struct drm_framebuffer** _picture);
#endif
/* R5_CORE_NOT_SUPPORTED: the pipe has no pointer of its own */
int r5_drm_screen_cursor(struct r5_drm_screen* screen,
	const struct r5_screen_cursor* cursor);


/*	For the core that draws on the same card (r5_core.h, scanout()). Its buffers are
	known to the screens by a number. None of these needs an open screen. */
struct drm_gem_object;

/*	For a core whose memory can move while the kernel has an address of it. The first
	answers 0 or an error of Linux. Before the first screen opens. */
void r5_drm_screen_set_pin(int (*pin)(struct drm_gem_object* memory),
	void (*unpin)(struct drm_gem_object* memory));

/*	The number goes in the picture. The core takes the buffer back before it gives it
	away; a screen that still shows it keeps the memory. */
int r5_drm_screen_offer(struct drm_gem_object* memory,
	struct r5_core_picture* picture);
void r5_drm_screen_withdraw(struct drm_gem_object* memory);
/*	The main buffer of the last commit, whether it is shown or not, with
	a reference for the caller. NULL: there is none. */
struct drm_gem_object* r5_drm_screen_own(struct drm_device* device,
	struct r5_core_picture* picture);


/* r5_drm_light.c, for r5_drm_screen_brightness() */
int r5_drm_light(struct drm_connector* connector,
	struct r5_screen_brightness* asked, int sets);


#ifdef __cplusplus
}
#endif


#endif	/* R5_DRM_SCREEN_H */
