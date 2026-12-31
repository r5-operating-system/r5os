/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Intel's driver i915 as a core under R5's shell (r5_core.h), for the driver of
 * R5 that has the card. It is built in two ways. Without screens R5's driver keeps
 * the screen, the interrupt and the settings on the bus. With R5_I915_SCREEN all of
 * the card is i915's. Only plain types.
 */
#ifndef R5_I915_H
#define R5_I915_H


#include "r5_core.h"


#ifdef __cplusplus
extern "C" {
#endif


struct drm_device;

struct r5_i915_host {
	void*		cookie;
	/* where the card is on the bus */
	int			bus, device, function;

	/* The rest but "video" is only for i915 without the screens. */

	/*	The part of the card's table of addresses that the screen uses: whole
		pages. i915 leaves it as it is. */
	uint64_t	screen_start;
	uint64_t	screen_bytes;
	/*	Also the engines for video, with the firmware that they need, and the
		cards that came with that. 0: only the engine for 3D. */
	int			video;
	/*	On: from now on r5_i915_interrupt() may be called. Off: it is not, and no
		call of it runs any more when this returns. */
	void		(*take_interrupts)(void* cookie, int on);
	/*	i915 has seen the last interrupt; the card may send the next one. Called
		once after each r5_i915_interrupt(), from a thread. */
	void		(*interrupts_on)(void* cookie);
};

extern const struct r5_core_ops kI915Core;

/*	Starts i915 on that card. The layer must run already. One card at a time;
	"host" must stay where it is until r5_i915_stop(). R5_CORE_NOT_SUPPORTED: not
	a card for this driver, or one that this connection does not know. */
int r5_i915_start(const struct r5_i915_host* host, struct r5_core_card** _card);
/*	Whether its engines run. Without the screens a card whose engines do not start
	is refused, so then it is always so just after the start. */
int r5_i915_draws(struct r5_core_card* card);
/*	For shutdown and restart: gives the card no more jobs, waits a moment for those
	that run, and stops the engines, as Linux does. With the screens it turns those
	off too. Nothing starts again after it, and only r5_i915_stop() may follow. */
void r5_i915_rest(struct r5_core_card* card);
/* every file, buffer and fence is given back already */
void r5_i915_stop(struct r5_core_card* card);
/*	Around sleep, when no job runs; R5_CORE_*. "off": the card loses its power. i915
	masks its interrupts and gives the table of addresses back to nobody. After an
	error it goes on, or kI915Core.lost says that it cannot. */
int r5_i915_suspend(struct r5_core_card* card, int off);
/* the card has power again; the same for an error */
int r5_i915_resume(struct r5_core_card* card);

/* #pragma mark - only with the screens */

/* its screens, for r5_drm_screen.h */
struct drm_device* r5_i915_screen_device(struct r5_core_card* card);

#ifdef R5_SCREEN_TEST
struct r5_drm_screen;
struct r5_screen_test;
/*	One call of r5_screen_test.h, but not those that hold or show: for a test stick.
	In the thread of the screens. */
int r5_i915_measure(struct r5_drm_screen* screen, uint32_t connector, uint32_t op,
	struct r5_screen_test* test);
#endif

/* #pragma mark - only without the screens */

/*	In the interrupt, and after the master interrupt was switched off; "master" is
	what that register said. */
void r5_i915_interrupt(uint32_t master);


#ifdef __cplusplus
}
#endif


#endif	/* R5_I915_H */
