/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * In the place of AMD's dc/dce/dmub_abm_cacp.h, which has no licence text in
 * Linux 7.3 and was not opened, like the .c file that goes with it. CACP saves
 * power in some built-in OLED and mini LED panels, by changing their brightness
 * with the picture. The names and arguments are those of the calls in
 * dmub_abm.c. r5_amdgpu_absent.c answers.
 */
#ifndef R5_DMUB_ABM_CACP_H
#define R5_DMUB_ABM_CACP_H


#include "abm.h"


void dmub_cacp_init(struct abm* abm, const char* source, unsigned int bytes,
	unsigned int panel);
void dmub_cacp_enable_fractional_pwm(struct abm* abm, uint8_t panels);
bool dmub_cacp_set_level(struct abm* abm, uint32_t level, uint8_t panels);
bool dmub_cacp_set_pause(struct abm* abm, bool pause, unsigned int panel,
	unsigned int stream);
bool dmub_cacp_set_pipe(struct abm* abm, uint32_t generator, uint32_t option,
	uint32_t panel, uint32_t powerSequencer);
bool dmub_cacp_set_event(struct abm* abm, unsigned int fullScreen,
	unsigned int transition, unsigned int hdr, unsigned int scaling,
	unsigned int panel);
bool dmub_cacp_set_backlight_level(struct abm* abm, unsigned int backlight,
	unsigned int ramp, unsigned int panel);


#endif	/* R5_DMUB_ABM_CACP_H */
