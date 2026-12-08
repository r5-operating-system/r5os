/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The EFI loader on the EFI system partition (docs/design/X1-TEST-UPDATER.md,
 * "What travels and how it is applied", point 5; step 3).
 */
#ifndef LOADER_H
#define LOADER_H


#include <String.h>
#include <SupportDefs.h>


#define PREVIOUS_LOADER_DESCRIPTION "R5 Operating System, previous loader"


// Puts the build's EFI loader on the EFI system partition of the disk R5
// started from, when the one there differs. /boot/system/haiku_loader.efi
// must have "expectedSha256" (from the signed list): otherwise the new
// build is not the active one yet and nothing is written
// (B_MISMATCHED_VALUES). The loader that was there is kept as
// EFI/BOOT/BOOTX64_prev.EFI, and the firmware gets the entry "R5 Operating
// System, previous loader" for it, after its other entries. Every file is
// written under another name, read back and checked before it is renamed
// into place. "_changed" says whether the loader was replaced.
status_t	update_efi_loader(const uint8* expectedSha256, bool* _changed,
				BString& error);


#endif	// LOADER_H
