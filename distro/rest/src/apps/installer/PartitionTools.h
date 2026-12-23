/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef PARTITION_TOOLS_H
#define PARTITION_TOOLS_H


#include <DiskDevice.h>
#include <Partition.h>

class BPath;


/*!	The steps on a partition map that an install and Erase from recovery
	share: make, format, delete, mount and unmount a partition. Nothing here
	knows the window; every result goes to the installer log.
*/


// R5's volume, and how its BFS is made.
extern const char* const kR5VolumeName;
extern const char* const kR5BFSParameters;


/*!	Cancels the modifications of a disk unless they were committed, as
	DriveSetup's ModificationPreparer.
*/
class R5ModificationScope {
public:
	R5ModificationScope(BDiskDevice& disk)
		:
		fDisk(disk),
		fStatus(disk.PrepareModifications())
	{
	}

	~R5ModificationScope()
	{
		if (fStatus == B_OK)
			fDisk.CancelModifications();
	}

	status_t InitCheck() const
	{
		return fStatus;
	}

	status_t Commit()
	{
		status_t status = fDisk.CommitModifications();
		if (status == B_OK)
			fStatus = B_ERROR;
		return status;
	}

private:
	BDiskDevice&	fDisk;
	status_t		fStatus;
};


status_t	r5_delete_children(BPartition* partition);
status_t	r5_create_partition(BDiskDevice& device, const char* step,
				off_t& offset, off_t& size, off_t minimum, const char* type,
				const char* name, partition_id& id, bool& changed);
status_t	r5_initialize_partition(BDiskDevice& device, const char* step,
				partition_id id, const char* diskSystem, const char* name,
				const char* parameters);

bool		r5_is_installation_medium(partition_id deviceID);
partition_id r5_find_efi_partition(partition_id deviceID);

status_t	r5_unmount_all(BDiskDevice& device);
status_t	r5_mount_partition(partition_id id, BPath& mountPoint,
				bool* mountedHere = NULL, bool readOnly = false);
void		r5_unmount_partition(partition_id id);


#endif	// PARTITION_TOOLS_H
