/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A made-up AMD card for the program on a PC (test-linux-amdgpu.sh).
 */
#ifndef AMD_CARD_H
#define AMD_CARD_H


/* VFCT and FIRMWARE of the environment are the video BIOS and the firmware */
void amd_card_plug(void);
void amd_card_unplug(void);
/* SCREEN=0 in the environment: the driver leaves the screen alone */
int amd_card_has_screen(void);
/* REST=1: the driver only brings the card to rest, as when the computer goes off */
int amd_card_only_rests(void);
/* BROKEN=1: the video engine does not answer, so the start fails near its end */
int amd_card_is_broken(void);
/* the end of the program, with what went wrong */
void host_goes_off(void);
/* what the card was asked to do, one line */
void amd_card_show(void);


#endif /* AMD_CARD_H */
