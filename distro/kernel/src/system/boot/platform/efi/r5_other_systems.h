/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_OTHER_SYSTEMS_H
#define R5_OTHER_SYSTEMS_H


#include <SupportDefs.h>


class Menu;


// Looks for Windows on the EFI system partitions and returns the boot options
// to add: BOOT_OPTION_MENU when Windows is on the disk R5 started from and
// the menu was not asked for already (row 22 of docs/design/INSTALLER.md:
// "With Windows on the disk it shows for 5 seconds"). Call once, after
// console_init().
uint32 r5_other_systems_boot_options(uint32 bootOptions);

// Adds one line per other operating system to the main menu (B4, B8),
// selects the default (B7), and starts the countdown (B3) when the menu
// opened by itself.
void r5_add_other_systems(Menu* menu);

// In the R5 copy of console.cpp: reads one keystroke without waiting.
// Returns -1 when none is ready, 0 for a key the menu does not know, else
// the key as console_wait_for_key() returns it.
int console_read_key(void);


#endif	// R5_OTHER_SYSTEMS_H
