/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Asks a panel whether it receives the signal, and amdgpu how many bits it sends.
 * amdgpu trains the link and goes on when that fails, without telling DRM; and it
 * takes fewer bits when those that were asked for do not fit.
 */


#include <drm/display/drm_dp_helper.h>

#include "amdgpu.h"
#include "amdgpu_dm.h"
#include "amdgpu_dm_connector.h"
#include "dc.h"

#include "r5_amdgpu_card.h"


/* As sLink of r5_drm_screen.c. Only DisplayPort has an answer. */
int
r5_amdgpu_link(struct drm_connector* connector)
{
	struct amdgpu_dm_connector* ours = to_amdgpu_dm_connector(connector);
	struct dc_link* link = ours->dc_link;
	u8 status[DP_LINK_STATUS_SIZE];
	int lanes;

	if (link == NULL || !dc_is_dp_signal(link->connector_signal))
		return -1;
	/* 0 lanes: the link is off. link_status.link_active says something else: it is
	 * also false when the training failed, and amdgpu sends the picture all the same,
	 * with the settings of the last try. */
	lanes = link->cur_link_settings.lane_count;
	/* the panel's words for the faster links of DisplayPort 2 are others */
	if (lanes == 0 || link->cur_link_settings.link_rate >= LINK_RATE_UHBR10)
		return -1;
	/* a panel that sleeps on purpose is not one without a signal */
	if (link->psr_settings.psr_allow_active
			|| link->replay_settings.replay_allow_active)
		return -1;
	/* no answer at all is no proof */
	if (drm_dp_dpcd_read_link_status(&ours->dm_dp_aux.aux, status) < 0)
		return -1;
	return drm_dp_channel_eq_ok(status, lanes) ? 1 : 0;
}


/* As sDepth of r5_drm_screen.c. amdgpu tries every depth that the screen takes, and
 * goes on with the first that fits. */
int
r5_amdgpu_depth(const struct drm_crtc_state* pipe)
{
	const struct dc_stream_state* stream
		= container_of_const(pipe, struct dm_crtc_state, base)->stream;

	return stream == NULL ? 0 : amdgpu_dm_convert_dc_color_depth_into_bpc(
		stream->timing.display_color_depth);
}
