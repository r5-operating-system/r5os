/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Intel's driver xe, for Lunar Lake and the Arc A and B cards, as a core under R5's
 * shell (r5_core.h), for the driver of R5 that has the card. Only plain types.
 */
#ifndef R5_XE_H
#define R5_XE_H


#include "r5_core.h"


#ifdef __cplusplus
extern "C" {
#endif


struct r5_xe_host {
	/* where the card is on the bus */
	int			bus, device, function;
	/*	The picture that the computer's firmware left, as the processor sees it. It
		stays on the screen; when xe cannot leave it alone, it does not start. 0
		bytes: there is none. */
	uint64_t	picture_start, picture_bytes;
};

extern const struct r5_core_ops kXeCore;

/*	Between R5's files beside xe, in the flags of a drm_exec: it does not wait for a
	job. Linux counts its own flags from 0. */
#define R5_XE_EXEC_NO_WAIT	(1u << 31)

/* whether R5 gives cards with this number (of Intel) to xe */
int r5_xe_has_card(uint32_t device);
/*	Starts xe on that card, without its screens. The layer must run already. One
	card at a time. R5_CORE_NOT_SUPPORTED: not a card for this driver, or a file of
	its firmware is missing. */
int r5_xe_start(const struct r5_xe_host* host, struct r5_core_card** _card);
/* every file, buffer and fence is given back already */
void r5_xe_stop(struct r5_core_card* card);
/*	The computer is going to restart or go off. The card comes to rest; nothing is
	given back, and only r5_xe_stop() may be called after it. */
void r5_xe_rest(struct r5_core_card* card);


#ifdef __cplusplus
}
#endif


#endif	/* R5_XE_H */
