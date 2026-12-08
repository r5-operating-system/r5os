/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * sudo_server's side of the boot counter calls of <R5Update.h>
 * (r5_update_get_boot_try(), r5_update_arm_boot_try(),
 * r5_update_confirm_boot_try(); docs/BOOT-TRY.md). Runs as uid 0 and
 * reads and writes R5BootTry through /dev/misc/efi_vars (<r5_efi_vars.h>,
 * <r5_boot_try.h>).
 */
#ifndef _R5_SUDO_BOOT_TRY_H
#define _R5_SUDO_BOOT_TRY_H


#include <SupportDefs.h>

#include <r5_boot_try.h>


// B_ENTRY_NOT_FOUND when there is no variable, B_BAD_DATA when there is one
// that r5_boot_try_valid() refuses, B_NOT_SUPPORTED without the device.
status_t	boot_try_read(r5_boot_try& bootTry);

// A new trial: start the newest package state once, then "fallbackState".
// Written whole and read back.
status_t	boot_try_arm(const char* fallbackState);

// A start reached Sign in. "newestStarted": the newest package state is the
// one running. Then the variable goes; otherwise (an older state runs) a
// "fell back" variable keeps its state and its failed starts go to 0, and
// a "try" variable stays as it is. B_OK when there is no variable.
status_t	boot_try_confirm(bool newestStarted);


#endif	// _R5_SUDO_BOOT_TRY_H
