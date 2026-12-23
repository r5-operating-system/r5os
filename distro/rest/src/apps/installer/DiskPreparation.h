/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef DISK_PREPARATION_H
#define DISK_PREPARATION_H


#include <DiskDeviceDefs.h>

class BMessage;


/*!	The partitions of an install (docs/design/INSTALLER.md, sections 5 and
	16): a whole disk, or a partition or free space on it. Both look first and
	refuse what the window would not offer, before anything is written.
	"changed" becomes true once the disk may have been written.
*/
status_t	r5_prepare_whole_disk(partition_id deviceID, off_t minimum,
				partition_id& bfsID, partition_id& efiID,
				partition_id& recoveryID, bool& changed);
status_t	r5_prepare_partition(const BMessage& choices, partition_id& bfsID,
				partition_id& efiID, partition_id& recoveryID, bool& changed);


#endif	// DISK_PREPARATION_H
