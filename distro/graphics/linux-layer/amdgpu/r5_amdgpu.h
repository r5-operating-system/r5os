/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * AMD's driver amdgpu as a core under R5's shell (r5_core.h), for the driver of
 * R5 that has the card. Only plain types.
 */
#ifndef R5_AMDGPU_H
#define R5_AMDGPU_H


#include "r5_core.h"


#ifdef __cplusplus
extern "C" {
#endif


struct drm_device;

struct r5_amdgpu_host {
	/* where the card is on the bus */
	int			bus, device, function;
	/*	0: amdgpu leaves the screen as the firmware of the computer lit it. */
	int			screen;
	/*	1: programs get the engine that decodes video, where the card has one. Its
		jobs are lists of writes to registers, and nothing of R5 checks them yet
		(docs/design/VIDEO-DECODE.md, section 3). */
	int			video;
};

extern const struct r5_core_ops kAmdgpuCore;

/*	Starts amdgpu on that card. The layer must run already. One card at a time.
	R5_CORE_NOT_SUPPORTED: not a card for this driver, or a file of its firmware is
	missing. */
int r5_amdgpu_start(const struct r5_amdgpu_host* host,
	struct r5_core_card** _card);
/* every file, buffer and fence is given back already */
void r5_amdgpu_stop(struct r5_core_card* card);
/*	The computer is going to restart or go off. The card comes to rest; nothing is
	given back, and only r5_amdgpu_stop() may be called after it. */
void r5_amdgpu_rest(struct r5_core_card* card);
/* its screens, for r5_drm_screen.h; only when it was started with "screen" */
struct drm_device* r5_amdgpu_screen_device(struct r5_core_card* card);


#ifdef __cplusplus
}
#endif


#endif	/* R5_AMDGPU_H */
