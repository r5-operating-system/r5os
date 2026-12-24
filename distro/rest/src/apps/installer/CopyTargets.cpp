/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CopyTargets.h"

#include <new>
#include <string.h>

#include <Directory.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Entry.h>
#include <Partition.h>
#include <Path.h>
#include <Volume.h>
#include <VolumeRoster.h>

#include <R5Storage.h>


int32
external_copy_targets(CopyTargetList& targets)
{
	targets.MakeEmpty();
	BVolumeRoster roster;
	BVolume bootVolume;
	roster.GetBootVolume(&bootVolume);

	BDiskDeviceRoster diskRoster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (volume == bootVolume || !volume.IsPersistent()
			|| volume.IsReadOnly()) {
			continue;
		}
		// A USB stick, a memory card, and also a USB hard disk or SSD that
		// says its media is fixed (audit A6): the rule of the mount_server
		// (r5_is_external_disk(), libr5storage). Never an internal disk.
		BDiskDevice device;
		BPartition* partition = NULL;
		if (diskRoster.FindPartitionByVolume(volume, &device, &partition)
				!= B_OK
			|| !r5_is_external_disk(&device)) {
			continue;
		}
		BDirectory rootDirectory;
		BEntry rootEntry;
		BPath rootPath;
		if (volume.GetRootDirectory(&rootDirectory) != B_OK
			|| rootDirectory.GetEntry(&rootEntry) != B_OK
			|| rootEntry.GetPath(&rootPath) != B_OK) {
			continue;
		}
		char name[B_FILE_NAME_LENGTH];
		if (volume.GetName(name) != B_OK)
			strlcpy(name, rootPath.Leaf(), sizeof(name));

		CopyTarget* target = new(std::nothrow) CopyTarget;
		if (target == NULL)
			break;
		target->disk = device.ID();
		target->name = name;
		target->path = rootPath.Path();
		target->capacity = volume.Capacity();
		target->free = volume.FreeBytes();
		targets.AddItem(target);
	}
	return targets.CountItems();
}
