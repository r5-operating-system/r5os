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
	/*	1: programs get the engine that decodes video, where the card has one and
		R5 can check its jobs (r5_amdgpu_video.c). */
	int			video;
};

extern const struct r5_core_ops kAmdgpuCore;

/*	Starts amdgpu on that card. The layer must run already. One card at a time.
	R5_CORE_NOT_SUPPORTED: not a card for this driver, and nothing touched it. */
int r5_amdgpu_start(const struct r5_amdgpu_host* host,
	struct r5_core_card** _card);
/* every file, buffer and fence is given back already */
void r5_amdgpu_stop(struct r5_core_card* card);
/*	The computer is going to restart or go off. The card comes to rest; nothing is
	given back, and only r5_amdgpu_stop() may be called after it. */
void r5_amdgpu_rest(struct r5_core_card* card);
/*	Around the sleep of the computer, when no job runs and nobody calls the core.
	"idle": the power stays on, S0ix; else S3. After an error of suspend() the card
	works again. After one of resume() it is lost, and maybe the screens too. */
int r5_amdgpu_suspend(struct r5_core_card* card, int idle);
int r5_amdgpu_resume(struct r5_core_card* card);
/*	Why the card cannot sleep like that, to go behind "has no driver that can sleep",
	or NULL. */
const char* r5_amdgpu_stays_awake(struct r5_core_card* card, int idle);
/* 0: a card of its own */
int r5_amdgpu_is_in_processor(struct r5_core_card* card);
/* its screens, for r5_drm_screen.h; only when it was started with "screen" */
struct drm_device* r5_amdgpu_screen_device(struct r5_core_card* card);


#ifdef __cplusplus
}
#endif


#endif	/* R5_AMDGPU_H */
