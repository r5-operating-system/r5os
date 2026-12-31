/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Only for a test stick (R5_SCREEN_TEST, issue #5649): the calls between
 * r5-screen-test and intel_gpu_screen. A driver of an image does not have them.
 *
 * HOLD takes the screen from app_server: its pictures and its pointer are kept for
 * later, and the pointer goes off. GIVE_BACK, the end of the program, a new mode, or
 * twenty seconds without a call give app_server its last picture back.
 */
#ifndef R5_SCREEN_TEST_H
#define R5_SCREEN_TEST_H


#include <stdint.h>


#define R5_SCREEN_TEST_NODE			"misc/r5_screen_test"

enum {
	R5_SCREEN_TEST_HOLD = 34831,	/* out: width, height, bytes_per_row */
	R5_SCREEN_TEST_GIVE_BACK,
	R5_SCREEN_TEST_CRC,				/* source, buffer: shown first, or 0;
									 * out: first, crc, frames, is_steady */
	R5_SCREEN_TEST_WRITE_BACK,		/* buffer, out of the processor's caches */
	R5_SCREEN_TEST_BLIT,			/* from "from" to "buffer", by the blitter */
	R5_SCREEN_TEST_MOCS,			/* index, control, l3; on top of the ones before.
									 * B_ERROR: the card has another table, see text */
	R5_SCREEN_TEST_MOCS_BACK,		/* all as they were before MOCS */
	R5_SCREEN_TEST_LOOK,			/* buffer, or 0: what is shown; out: text */
	R5_SCREEN_TEST_SLEEP			/* index: seconds, source: OF_IDLE or OF_S3; only the
									 * card sleeps, and the test loses the screen;
									 * out: first, crc: milliseconds down and up */
};

/* what the CRC is taken of: all that the pipe sends, or only the picture */
#define R5_SCREEN_TEST_OF_PIPE		0
#define R5_SCREEN_TEST_OF_PLANE		1
/* the steps for a sleep in which the card loses its power (it does not, here), and for
 * one in which it does not */
#define R5_SCREEN_TEST_OF_S3		0
#define R5_SCREEN_TEST_OF_IDLE		1

/* A buffer is its display_offset of R5_GPU_SCANOUT_BO. */
struct r5_screen_test {
	uint32_t	buffer;
	uint32_t	from;
	uint32_t	source;
	uint32_t	index;				/* of a MOCS entry: 0, 1 or 63 */
	uint32_t	control;			/* as in the register GFX_MOCS */
	uint32_t	l3;					/* as in LNCFCMOCS, 16 bits */
	uint32_t	width;
	uint32_t	height;
	uint32_t	bytes_per_row;
	uint32_t	first;				/* of the first frame of that picture */
	uint32_t	crc;				/* of the last one */
	uint32_t	frames;				/* that it took */
	uint32_t	is_steady;			/* three frames in a row gave this one */
	char		text[8192];
};


#endif	/* R5_SCREEN_TEST_H */
