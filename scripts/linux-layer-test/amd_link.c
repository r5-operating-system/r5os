/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The question to the built-in panel whether it receives the signal: the real
 * r5_amdgpu_link() on a link and a panel that are made up. It looks inside amdgpu, so
 * it is compiled as a file of amdgpu.
 */


#include <drm/display/drm_dp_helper.h>

#include "amdgpu.h"
#include "amdgpu_dm.h"
#include "dc.h"

#include "r5_amdgpu_card.h"

#include "amd_program.h"
#include "test.h"


/* what the panel says about its lanes, two in each byte; -1: it says nothing */
static int sLanes;
/* whether they are in step */
static bool sAligned;


static ssize_t
panel_answers(struct drm_dp_aux* aux, struct drm_dp_aux_msg* message)
{
	u8* bytes = message->buffer;
	size_t i;

	if (sLanes < 0)
		return -EIO;
	for (i = 0; i < message->size; i++) {
		switch (message->address + i) {
			case DP_LANE0_1_STATUS:
			case DP_LANE2_3_STATUS:
				bytes[i] = sLanes;
				break;
			case DP_LANE_ALIGN_STATUS_UPDATED:
				bytes[i] = sAligned ? DP_INTERLANE_ALIGN_DONE : 0;
				break;
			default:
				bytes[i] = 0;
				break;
		}
	}
	message->reply = DP_AUX_NATIVE_REPLY_ACK;
	return message->size;
}


/* how many bits go to the screen, from what amdgpu chose for the pipe */
static void
amd_depth(void)
{
	struct dm_crtc_state* pipe = kzalloc_obj(*pipe);
	struct dc_stream_state* stream = kzalloc_obj(*stream);

	CHECK(pipe != NULL && stream != NULL);
	CHECK(r5_amdgpu_depth(&pipe->base) == 0);
	pipe->stream = stream;
	stream->timing.display_color_depth = COLOR_DEPTH_888;
	CHECK(r5_amdgpu_depth(&pipe->base) == 8);
	stream->timing.display_color_depth = COLOR_DEPTH_101010;
	CHECK(r5_amdgpu_depth(&pipe->base) == 10);
	kfree(stream);
	kfree(pipe);
}


void
amd_link(void)
{
	const int good = DP_CHANNEL_EQ_BITS | DP_CHANNEL_EQ_BITS << 4;
	const int onlyClock = DP_LANE_CR_DONE | DP_LANE_CR_DONE << 4;
	struct amdgpu_dm_connector* panel = kzalloc_obj(*panel);
	struct dc_link* link = kzalloc_obj(*link);

	CHECK(panel != NULL && link != NULL);
	drm_dp_aux_init(&panel->dm_dp_aux.aux);
	panel->dm_dp_aux.aux.name = "made-up panel";
	panel->dm_dp_aux.aux.transfer = panel_answers;

	/* nothing to ask */
	CHECK(r5_amdgpu_link(&panel->base) == -1);
	panel->dc_link = link;
	link->connector_signal = SIGNAL_TYPE_HDMI_TYPE_A;
	link->cur_link_settings.lane_count = LANE_COUNT_FOUR;
	link->cur_link_settings.link_rate = LINK_RATE_HIGH2;
	CHECK(r5_amdgpu_link(&panel->base) == -1);
	link->connector_signal = SIGNAL_TYPE_EDP;

	/* the training went well */
	link->link_status.link_active = true;
	sLanes = good;
	sAligned = true;
	CHECK(r5_amdgpu_link(&panel->base) == 1);
	/* and the panel lost the signal later */
	sLanes = 0;
	CHECK(r5_amdgpu_link(&panel->base) == 0);

	/* The training failed: enable_link() leaves the link as not active, and the last
	 * try leaves its settings, because the signal stays on. */
	link->link_status.link_active = false;
	CHECK(r5_amdgpu_link(&panel->base) == 0);
	sLanes = onlyClock;
	CHECK(r5_amdgpu_link(&panel->base) == 0);
	sLanes = good;
	sAligned = false;
	CHECK(r5_amdgpu_link(&panel->base) == 0);
	/* the panel found the signal all the same */
	sAligned = true;
	CHECK(r5_amdgpu_link(&panel->base) == 1);

	/* no proof: a panel that does not answer, one that sleeps, a link that is off */
	sLanes = -1;
	CHECK(r5_amdgpu_link(&panel->base) == -1);
	sLanes = 0;
	link->psr_settings.psr_allow_active = true;
	CHECK(r5_amdgpu_link(&panel->base) == -1);
	link->psr_settings.psr_allow_active = false;
	memset(&link->cur_link_settings, 0, sizeof(link->cur_link_settings));
	CHECK(r5_amdgpu_link(&panel->base) == -1);
	printk("amdgpu: the question to the panel is right\n");

	kfree(link);
	kfree(panel);
	amd_depth();
}
