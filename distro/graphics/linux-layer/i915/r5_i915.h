/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Intel's driver i915 as a core under R5's shell (r5_core.h), for the driver of
 * R5 that has the card: it keeps the screen, the interrupt and the settings on
 * the bus. Only plain types.
 */
#ifndef R5_I915_H
#define R5_I915_H


#include "r5_core.h"


#ifdef __cplusplus
extern "C" {
#endif


struct r5_i915_host {
	void*		cookie;
	/* where the card is on the bus */
	int			bus, device, function;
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
/* every file, buffer and fence is given back already */
void r5_i915_stop(struct r5_core_card* card);
/*	Around sleep, when no job runs; R5_CORE_*. "off": the card loses its power. i915
	masks its interrupts and gives the table of addresses back to nobody. After an
	error it goes on, or kI915Core.lost says that it cannot. */
int r5_i915_suspend(struct r5_core_card* card, int off);
/* the card has power again; the same for an error */
int r5_i915_resume(struct r5_core_card* card);
/*	In the interrupt, and after the master interrupt was switched off; "master" is
	what that register said. */
void r5_i915_interrupt(uint32_t master);


#ifdef __cplusplus
}
#endif


#endif	/* R5_I915_H */
