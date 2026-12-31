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
/*	SLEEP in the environment: the computer sleeps, a few times. 1: S3, where the card
	loses its power, 2: S0ix, where it does not. */
int amd_card_sleeps(void);
/* whether amdgpu can do that with this kind */
bool amd_card_can_sleep(bool idle);
/*	Its registers are as after the start of the computer: it had a reset, or, with
	"memory", no power, and then its own memory is gone too. */
void amd_card_forgets(bool memory);
/* true: amdgpu gives such a card a reset before every sleep */
bool amd_card_is_reset(void);
/* BROKEN=1: the video engine does not answer, so the start fails near its end */
int amd_card_is_broken(void);
/*	NO_COPIES=1: the ring that copies answers, but does no job. Linux only writes
	that down, and says that the card works. */
int amd_card_has_no_copies(void);
/*	VIDEO in the environment. 1: programs get the engine that decodes video. The
	others: they would, but this card has no such engine, or its firmware is not
	there. */
#define AMD_CARD_NO_ENGINE	2
#define AMD_CARD_NO_FILE	3
int amd_card_video(void);
/* a message with this word keeps that engine until another word is there */
#define AMD_CARD_WAITS	0x3a175000
/* how many jobs of programs that engine did */
int amd_card_films(void);
/* the end of the program, with what went wrong */
void host_goes_off(void);
/* blocks of the driver that this kind of card does not start, as bits */
unsigned int amd_card_leaves_out(void);
/* how many warnings the driver gives at a start of this kind */
int amd_card_warnings(void);
/* how many blocks of memory the driver never frees for it */
int amd_card_leaves(void);
/* false: the test has no table of clocks and voltages for this kind */
int amd_card_sets_clocks(void);
/* how much of a card's own memory the computer sees; 0 when it has none */
unsigned long long amd_card_window(void);
/* Mesa reads its registers through the driver: the cards before Vega */
int amd_card_asks_registers(void);
/* what the card was asked to do, one line */
void amd_card_show(void);


#endif /* AMD_CARD_H */
