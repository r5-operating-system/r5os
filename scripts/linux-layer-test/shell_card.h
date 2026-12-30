/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Between the two halves of the test of R5's shell: the made-up card
 * (shell_card.c, on the layer) and its programs (shell.cpp).
 */
#ifndef SHELL_CARD_H
#define SHELL_CARD_H


#include "r5_core.h"

#define CARD_VA		0x100000000ull
#define CARD_PAGES	16

/* What an indirect buffer holds. */
#define CARD_COUNT	1	/* the word at "target" times 3, and the number added */
#define CARD_HANG	2
struct card_command {
	uint32_t	what;
	uint32_t	number;
	uint64_t	target;
	uint32_t	sleep;		/* in microseconds */
	uint32_t	_pad;
};


#ifdef __cplusplus
extern "C" {
#endif

/* shell_card.c */
extern const struct r5_core_ops kShellCard;
/* its own memory in bytes, before a start; 0: it has none */
extern uint64_t gShellCardVram;
struct r5_core_card* shell_card_start(void);
void shell_card_refuse(void);
void shell_card_lose(void);
/* "rests": from now on a call is a fault */
void shell_card_rest(bool rests);
/* checks that nothing is left; the answer is how many programs ended */
int shell_card_end(void);

/* shell.cpp: the program that calls */
int shell_team(void);
/* memory that is an area, and a program that sees it */
int shell_new_memory(uint64_t bytes, void** _memory);
int shell_show_memory(int area);
void shell_free_memory(int area);
void test_shell(void);

#ifdef __cplusplus
}
#endif


#endif	/* SHELL_CARD_H */
