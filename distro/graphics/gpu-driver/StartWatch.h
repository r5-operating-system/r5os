/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * StartCheck.h in the kernel: who tells it what, and when.
 */
#ifndef START_WATCH_H
#define START_WATCH_H


#include <SupportDefs.h>

struct gpu_driver_card;
struct r5_drm_screen;
struct r5_screen_connector;


/*	All of these may write a file. They run in a thread of the kernel, except those
	marked with "any thread", which start one. */

/*	Before the core starts. False: this start must leave the card alone. "screen": the
	core has the screens. "once": only in this start, whatever comes of it. */
bool start_watch_begin(const gpu_driver_card& card, bool screen, bool once);
/*	the core did not get as far as the card */
void start_watch_nothing_touched();
/*	The driver works, and the three minutes begin. After the shutdown hook of the
	card, so that this one's comes first. Any thread. */
void start_watch_ready();
/*	The driver goes. "inOrder": it had started. Any thread. */
void start_watch_end(bool inOrder);
/*	A person turned the core off. Any thread. */
void start_watch_forget();

/*	After a new mode, with how many pictures the card counted, and what says how the
	link to the built-in panel is (r5_drm_screen_link()). */
void start_watch_screen(int frames, int (*link)(r5_drm_screen* screen),
	r5_drm_screen* screen);
/*	After looking at a connector, and when app_server gives the screens back. */
void start_watch_connector(const r5_screen_connector& connector);
void start_watch_screens_closed();
/*	Whether this start has passed, so that nothing later counts against the driver. */
bool start_watch_has_passed();

/*	R5_START_TELL, from a program. Any thread. */
status_t start_watch_tell(void* buffer, size_t length);
/*	The answer to R5_GPU_GET_INFO, in the memory of the program: a card that failed is
	a lost one for every program. Any thread. */
status_t start_watch_info(void* buffer, size_t length);


#endif	// START_WATCH_H
