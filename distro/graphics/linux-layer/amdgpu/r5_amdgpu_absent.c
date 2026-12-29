/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The brightness of CACP, which AMD's screen code asks for and R5 leaves out,
 * because Linux's file for it has no licence text (dmub_abm_cacp.h). See
 * docs/design/gpu-linux-core/AMD-START.md.
 */


#include "dm_services.h"
#include "dc.h"
#include "dce/dmub_abm_cacp.h"


/* #pragma mark - CACP: "not done" */


void
dmub_cacp_init(struct abm* abm, const char* source, unsigned int bytes,
	unsigned int panel)
{
}


/* called for every card at the start, with or without such a panel */
void
dmub_cacp_enable_fractional_pwm(struct abm* abm, uint8_t panels)
{
}


bool
dmub_cacp_set_level(struct abm* abm, uint32_t level, uint8_t panels)
{
	return false;
}


bool
dmub_cacp_set_pause(struct abm* abm, bool pause, unsigned int panel,
	unsigned int stream)
{
	return false;
}


bool
dmub_cacp_set_pipe(struct abm* abm, uint32_t generator, uint32_t option,
	uint32_t panel, uint32_t powerSequencer)
{
	return false;
}


bool
dmub_cacp_set_event(struct abm* abm, unsigned int fullScreen,
	unsigned int transition, unsigned int hdr, unsigned int scaling,
	unsigned int panel)
{
	return false;
}


bool
dmub_cacp_set_backlight_level(struct abm* abm, unsigned int backlight,
	unsigned int ramp, unsigned int panel)
{
	return false;
}
