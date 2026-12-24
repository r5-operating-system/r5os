/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_BOCHS_SLEEP_H
#define R5_BOCHS_SLEEP_H


// The display of QEMU and Bochs (1234:1111) after a sleep. For the drivers
// that only use the frame buffer the firmware set up.
void r5_bochs_sleep_init();
void r5_bochs_sleep_uninit();


#endif	// R5_BOCHS_SLEEP_H
