/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a test of i915 may do with a made-up card: that of intel_card.c, or one with
 * a small processor of xe_card_i915.c.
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

/* which card it is; CARD in the environment chooses between those of xe_card_i915.c */
struct intel_card_kind {
	const char* name;
	unsigned short device;
	unsigned int clock;	/* of the engines, in a second */
	int rings;			/* for 3D, and each for video */
	int hasSmall;		/* a small processor gives the engines their work */
	int hasCache;		/* it is a part of the processor's */
};
const struct intel_card_kind* intel_card_kind(void);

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
/*	Around sleep. While the card is away nobody may touch it. With "lost" it had no
	power: its registers are as after a start, and nothing is in its table but the
	screen's part, when another driver has the screen and puts it there. */
void intel_card_away(void);
void intel_card_back(int lost);
/* from now on, or no longer, a reset is asked for and never done */
void intel_card_ignore_resets(int ignore);
/* no engine has anything to do any more, or was told to stop */
int intel_card_idle(void);
void intel_card_count(struct intel_card_counts* counts);
/* prints what every engine is doing */
void intel_card_show(void);
unsigned int intel_card_register(unsigned int offset);

/* only for i915 with the screens (intel_card_screen.c): a panel of 1920 by 1200 */
#define INTEL_PANEL_WIDTH	1920
#define INTEL_PANEL_HEIGHT	1200
/* what the panel shows there; 0xdead0001 and so on when it shows nothing */
unsigned int intel_card_pixel(unsigned int x, unsigned int y);
/*	The pointer that the card draws over it: the first pixel of its image, or 0 when
	there is none. Its image is a square of "side". */
unsigned int intel_card_pointer(int* _x, int* _y, int* _side);
/*	From now on, or no longer: what a program draws into the picture that is shown
	must go past the caches, because the beam does not look in them. */
void intel_card_picture_uncached(int checks);
/* whether it has power, and its light in 1/1000 */
int intel_card_panel(int* _light);
/* the size that the card makes of the picture, or 0 when it leaves it as it is */
unsigned int intel_card_scales(void);

/* the firmware that the system has, from before the card is plugged in */
enum {
	INTEL_FILES_NONE, INTEL_FILES_GOOD,
	INTEL_FILES_VIDEO_BAD,		/* the processor for video does not start */
	INTEL_FILES_CHECKER_BAD,	/* nor the one that has to check it */
	/* not the bytes that R5's list has; the card never sees them */
	INTEL_FILES_VIDEO_DAMAGED, INTEL_FILES_ALL_DAMAGED
};
void intel_card_files(int files);
int intel_card_files_read(void);
int intel_card_read_file(const char* path, void** data, unsigned long* size);

#ifdef __cplusplus
}
#endif


#endif	/* INTEL_CARD_H */
