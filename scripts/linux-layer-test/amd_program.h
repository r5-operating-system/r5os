/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef AMD_PROGRAM_H
#define AMD_PROGRAM_H


struct r5_core_card;

/* a program that draws: what it asks of the driver */
void amd_program(struct r5_core_card* card);
/* the picture of the kernel's debugger; only with the screens */
void amd_debugger(struct r5_core_card* card);
/* the question to the built-in panel whether it receives the signal */
void amd_link(void);


/*	A buffer in the card's own memory from before a sleep, which the sleep may take
	somewhere else, and whether the same is in it afterwards. */
void amd_keep(struct r5_core_card* card);
void amd_kept(struct r5_core_card* card);


#endif /* AMD_PROGRAM_H */
