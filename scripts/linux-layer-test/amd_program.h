/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef AMD_PROGRAM_H
#define AMD_PROGRAM_H


struct r5_core_card;

/* a program that draws: what it asks of the driver */
void amd_program(struct r5_core_card* card);


#endif /* AMD_PROGRAM_H */
