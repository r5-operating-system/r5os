/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a test may do with the made-up card of intel_card.c.
 */
#ifndef INTEL_CARD_H
#define INTEL_CARD_H


#ifdef __cplusplus
extern "C" {
#endif

enum { INTEL_RENDER, INTEL_COPY, INTEL_VIDEO, INTEL_ENHANCE, INTEL_ENGINES };

/* what is counted since the card was plugged in */
struct intel_card_counts {
	int batches;		/* that ended */
	int switches;		/* from one context to another that was not done */
	int resets;			/* of one engine */
	int fullResets;		/* of all of them at once */
	int interrupts;
};

/*	Where the screen of R5 is, in the card's own table: "bytes" from "start" on.
	The test fails when that part of the table changes. */
void intel_card_plug(unsigned long start, unsigned long bytes);
void intel_card_unplug(void);
/* another device number, for a card that must be refused */
void intel_card_set_device(unsigned short device);
/* how often a driver asked for the registers */
int intel_card_mapped(void);
/*	The driver that has the card's interrupt: called with what the master register
	said, after it was switched off. */
void intel_card_owner(void (*hook)(unsigned int master));
/* the same driver lets the next interrupt come */
void intel_card_interrupts_on(void);
/* from now on, or no longer, a reset is asked for and never done */
void intel_card_ignore_resets(int ignore);
void intel_card_count(struct intel_card_counts* counts);
/* prints what every engine is doing */
void intel_card_show(void);
unsigned int intel_card_register(unsigned int offset);

#ifdef __cplusplus
}
#endif


#endif	/* INTEL_CARD_H */
