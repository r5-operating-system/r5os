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
/* a screen that shows it goes black */
int r5_drm_screen_buffer_delete(struct r5_drm_screen* screen, uint32_t number);

/*	With "test" the core only says whether it could, and nothing changes. */
int r5_drm_screen_commit(struct r5_drm_screen* screen,
	const struct r5_screen_commit* commit, int test);
/*	How many pictures the first screen of the last commit has drawn in about 100
	ms, counted by the card's interrupts: 0 when it stands still. */
int r5_drm_screen_frames(struct r5_drm_screen* screen);
/*	Where the kernel sees a buffer, for its debugger. NULL when it cannot. It stays
	until the buffer goes, and is only right while a screen shows the buffer. */
void* r5_drm_screen_kernel_address(struct r5_drm_screen* screen,
	uint32_t number, uint32_t* _bytesPerRow);


#ifdef __cplusplus
}
#endif


#endif	/* R5_DRM_SCREEN_H */
