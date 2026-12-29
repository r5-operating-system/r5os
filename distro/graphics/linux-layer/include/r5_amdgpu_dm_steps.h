/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * As r5_amdgpu_steps.h, for amdgpu_dm.c: what AMD's driver does with the screens.
 */
#ifndef R5_AMDGPU_DM_STEPS_H
#define R5_AMDGPU_DM_STEPS_H


#include <r5_layer_haiku.h>

/* what declares a function of these comes first */
#include "dm_services_types.h"
#include "dc.h"
#include "dmub/dmub_srv.h"
#include <drm/drm_vblank.h>


#define r5_step(what)		lx_layer_step("screen: " what "\n")

#define dc_create(data)		dc_create((r5_step("look at the parts"), (data)))
#define dmub_srv_hw_init(service, parameters) \
	dmub_srv_hw_init((r5_step("start the screen's own firmware"), (service)), \
		(parameters))
#define dc_hardware_init(dc) \
	dc_hardware_init((r5_step("take over, the first picture goes"), (dc)))
#define dc_link_detect(link, reason) \
	dc_link_detect((lx_layer_step("screen: look at socket %u\n", \
		(link)->link_index), (link)), (reason))
#define drm_vblank_init(device, count) \
	drm_vblank_init((r5_step("interrupts"), (device)), (count))
#define dc_commit_streams(dc, parameters) \
	dc_commit_streams((r5_step("a new mode"), (dc)), (parameters))


#endif	/* R5_AMDGPU_DM_STEPS_H */
