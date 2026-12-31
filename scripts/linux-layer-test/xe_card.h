/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A made-up card of Intel's newer kinds for the program on a PC
 * (test-linux-xe.sh).
 */
#ifndef XE_CARD_H
#define XE_CARD_H


/* what does not answer (BROKEN in the environment) */
enum {
	XE_CARD_WHOLE,
	XE_CARD_NO_START,		/* its own processor never says that it runs */
	XE_CARD_NO_ANSWER,		/* it runs, and answers no letter */
	XE_CARD_NO_ENGINE,		/* the engines take work and do nothing */
	XE_CARD_KINDS
};

struct xe_card_counts {
	unsigned int interrupts;
	unsigned int letters;		/* to the card's own processor */
	unsigned int batches;
	unsigned int contexts;		/* that it knew at one time */
	unsigned int faults;		/* addresses that a program did not have */
	unsigned int resets;
	unsigned int full_resets;	/* of those, all of a half; not only its processor */
	unsigned int own;			/* words of jobs in the card's own memory */
	unsigned int hidden;		/* and of those, where the processor cannot look */
};

/* FIRMWARE of the environment is the folder with Intel's files; CARD=a and CARD=b are
   those with memory of their own */
void xe_card_plug(void);
void xe_card_unplug(void);
int xe_card_has_memory(void);
/* its number on the bus */
unsigned int xe_card_device(void);
/* graphics 12.55, whose own memory goes in pieces of 64 KB */
int xe_card_is_arc_a(void);
/* graphics 20.x: R5 goes the safe way around its faults */
int xe_card_is_safe_way(void);
int xe_card_broken(void);
/* REST=1: the driver only brings the card to rest, as when the computer goes off */
int xe_card_only_rests(void);
/* PROGRAMS=1: R5's shell with many programs at the same time; 2: and the card is
   lost in the middle of it; 3: one program with R5's library for Mesa; 4: the
   processor sees only a quarter of the card's memory, and that gets full */
int xe_card_only_programs(void);
/* the end of the program, with what went wrong */
void host_goes_off(void);
/* where the computer's firmware left its picture */
unsigned long long xe_card_picture(unsigned long* _bytes);
/* from now on its own processor answers no letter, also after a reset */
void xe_card_lose(void);
/* a program is going to use addresses that it does not have */
void xe_card_expect_faults(int yes);
/*	from now on a batch that never ends keeps its engine: no other context has a turn
	there, until the engine or all of it is reset */
void xe_card_keep_engines(int yes);
void xe_card_count(struct xe_card_counts* counts);
/* what the card was asked to do, one line */
void xe_card_show(void);


#endif /* XE_CARD_H */
