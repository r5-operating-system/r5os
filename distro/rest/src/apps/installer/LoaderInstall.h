/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef LOADER_INSTALL_H
#define LOADER_INSTALL_H


#include <DiskDeviceDefs.h>

class BString;


/*!	R5's start files on the EFI partition and its entry in the firmware's
	start menu. The only code of the installer that writes start files.
*/
status_t	r5_write_fallback_loader(partition_id efiID, BString& entryPath,
				bool& ownFolder);
status_t	r5_add_boot_entry(partition_id efiID, const BString& entryPath,
				int32& _number);


#endif	// LOADER_INSTALL_H
