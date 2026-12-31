/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef LINUX_LAYER_TEST_AMD_CLOCKS_H
#define LINUX_LAYER_TEST_AMD_CLOCKS_H


/* amd_clocks.c: a real calculation of AMD's screen code */

/* how much memory it needs */
unsigned long amd_clocks_size(void);
/* one number for all that comes out. Each bit counts */
unsigned long long amd_clocks(void* memory);
/* the clock of the screen in kHz that the last calculation in there gave */
unsigned int amd_clocks_khz(const void* memory);


#endif	/* LINUX_LAYER_TEST_AMD_CLOCKS_H */
