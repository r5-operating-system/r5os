/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The EFI loader on the EFI system partition (docs/design/X1-TEST-UPDATER.md,
 * "What travels and how it is applied", point 5; step 3).
 */
#ifndef LOADER_H
#define LOADER_H


#include <DiskDeviceDefs.h>
#include <String.h>
#include <SupportDefs.h>


#define PREVIOUS_LOADER_DESCRIPTION "R5 Operating System, previous loader"


// Puts the build's EFI loader on the EFI system partition of the disk R5
// started from, when the one there differs. /boot/system/haiku_loader.efi
// must have "expectedSha256" (from the signed list): otherwise the new
// build is not the active one yet and nothing is written
// (B_MISMATCHED_VALUES). R5's loader is EFI/R5/R5X64.EFI next to another
// system, else the fallback EFI/BOOT/BOOTX64.EFI when that is of Haiku's
// family; another system's fallback loader is never replaced
// (B_NOT_ALLOWED). The loader that was there is kept as R5X64_prev.EFI or
// BOOTX64_prev.EFI in the same folder, and the firmware gets the entry "R5
// Operating System, previous loader" for it, after its other entries. Every file is
// written under another name, read back and checked before it is renamed
// into place. "_changed" says whether the loader was replaced.
status_t	update_efi_loader(const uint8* expectedSha256, bool* _changed,
				BString& error);

// The partitions of type "type" (BPartition::Type()) on the disk /boot is
// on: their number in "count", the first "max" of them in "ids". Since 13
// Dec 2026; the EFI loader and the recovery copy (Recovery.h) use it.
status_t	find_boot_disk_partitions(const char* type, partition_id* ids,
				int32 max, int32& count, BString& error);


#endif	// LOADER_H
