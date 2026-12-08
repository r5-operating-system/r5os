/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * sudo_server's side of r5_efi_add_boot_entry() and r5_efi_set_boot_next()
 * (<R5Admin.h>, docs/LIBR5.md "Firmware boot entry"). Runs as uid 0 and
 * writes through /dev/misc/efi_vars (<r5_efi_vars.h>).
 */
#ifndef _R5_EFI_BOOT_ENTRY_H
#define _R5_EFI_BOOT_ENTRY_H


#include <SupportDefs.h>


// Adds (or finds) the load option "R5 Operating System" for the loader
// "loaderPath" (\EFI\BOOT\BOOTX64.EFI) on the EFI system partition
// "partitionPath" (/dev/disk/.../N), and puts it first in BootOrder,
// keeping every other entry in its order. On an error every variable is
// as it was.
status_t	efi_add_boot_entry(const char* partitionPath,
				const char* loaderPath, uint16* _number);

// Sets BootNext to "number" when Boot#### of that number exists.
status_t	efi_set_boot_next(uint16 number);

// Added 8 Dec 2026 (update service, step 3): like efi_add_boot_entry() with
// the menu line "description", but BootOrder keeps its first entry: an
// entry already in the order keeps its place, a new one goes to the end.
status_t	efi_add_extra_boot_entry(const char* partitionPath,
				const char* loaderPath, const char* description,
				uint16* _number);


#endif	// _R5_EFI_BOOT_ENTRY_H
