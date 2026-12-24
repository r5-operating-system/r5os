/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * "Roll back updates" and "Restore R5 Operating System" of the recovery app
 * (docs/design/INSTALLER.md, section 16): both put system packages on the
 * R5 volume with r5_update_install_offline() (libr5update). That is the only
 * time recovery mounts this volume read-write besides Erase.
 */
#ifndef SYSTEM_RESTORE_H
#define SYSTEM_RESTORE_H


#include <DiskDeviceDefs.h>
#include <SupportDefs.h>


// Both take the partition of the R5 volume (MainVolume::PartitionID()). It
// is unmounted, mounted read-write at a folder of root's own, and unmounted
// again: the caller mounts it read-only again (MainVolume::FindAndMount()).
// Only packages the volume has now are replaced, so what the person
// installed or removed stays; what is replaced is kept as an earlier state.
// "replaced" gets the number of packages, 0 when they were the same
// already. An error means that nothing was changed.

// Makes the packages of the earlier state "state" ("state_<date>", a folder
// in system/packages/administrative) the ones R5 starts with.
status_t	recovery_roll_back(partition_id partition, const char* state,
				int32& replaced);

// Puts the packages recovery itself runs on the R5 volume.
status_t	recovery_restore(partition_id partition, int32& replaced);


#endif	// SYSTEM_RESTORE_H
