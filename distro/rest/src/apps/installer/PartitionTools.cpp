/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "PartitionTools.h"

#include <string.h>

#include <Directory.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceTypes.h>
#include <DiskDeviceVisitor.h>
#include <fs_volume.h>
#include <Path.h>
#include <String.h>
#include <Volume.h>

#include "DiskList.h"
#include "InstallLog.h"


const char* const kR5VolumeName = "R5";

static const char* kBootPath = "/boot";


const char*
r5_bfs_parameters(const BDiskDevice& device)
{
	// 4096 also when the sector size is not known: it always works.
	uint32 sectorSize;
	return install_sector_size(device, sectorSize) == B_OK
			&& sectorSize <= 2048
		? "block_size 2048;\n" : "block_size 4096;\n";
}


/*!	Parameters on one log line: a disk system's parameters end in "\n".
*/
static BString
r5_log_parameters(const char* parameters)
{
	BString line(parameters != NULL ? parameters : "");
	line.ReplaceAll("\n", " ");
	line.Trim();
	return line;
}


/*!	Deletes the children of \a partition, their own children first, in the
	modification session that is open on its disk.
*/
status_t
r5_delete_children(BPartition* partition)
{
	for (int32 i = partition->CountChildren() - 1; i >= 0; i--) {
		BPartition* child = partition->ChildAt(i);
		if (child == NULL)
			continue;
		status_t status = r5_delete_children(child);
		if (status != B_OK)
			return status;
		// The child is gone after DeleteChild(): what the log names is
		// read first.
		partition_id id = child->ID();
		BString name(child->ContentName() != NULL ? child->ContentName()
			: "");
		status = partition->DeleteChild(child->Index());
		install_log("Erase: delete partition %" B_PRId32 " (%s): %s", id,
			name.String(), strerror(status));
		if (status != B_OK)
			return status;
	}
	return B_OK;
}


/*!	A new partition as DriveSetup creates one (MainWindow::_Create()): in
	a modification session of its own, after ValidateCreateChild(), with
	empty parameters, committed before its file system is made. \a offset
	and \a size come back as the partition map placed them; a partition
	smaller than \a minimum is refused before anything is written.
	\a changed becomes true once the partition map is written.
*/
status_t
r5_create_partition(BDiskDevice& device, const char* step, off_t& offset,
	off_t& size, off_t minimum, const char* type, const char* name,
	partition_id& id, bool& changed)
{
	id = -1;
	R5ModificationScope scope(device);
	status_t status = scope.InitCheck();
	if (status != B_OK) {
		install_log("%s: PrepareModifications: %s", step, strerror(status));
		return status;
	}

	off_t validatedOffset = offset;
	off_t validatedSize = size;
	BString validatedName(name);
	status = device.ValidateCreateChild(&validatedOffset, &validatedSize,
		type, &validatedName, "");
	install_log("%s: ValidateCreateChild(\"%s\", \"%s\", %" B_PRIdOFF
		", %" B_PRIdOFF ") gives %" B_PRIdOFF ", %" B_PRIdOFF ": %s", step,
		type, name, offset, size, validatedOffset, validatedSize,
		strerror(status));
	if (status != B_OK)
		return status;
	if (validatedSize < minimum) {
		install_log("%s: refused, %" B_PRIdOFF " bytes is too small", step,
			validatedSize);
		return B_DEVICE_FULL;
	}

	status = device.CreateChild(validatedOffset, validatedSize, type,
		validatedName.String(), "");
	if (status != B_OK) {
		install_log("%s: CreateChild: %s", step, strerror(status));
		return status;
	}
	// The commit can write part of the map before it fails.
	changed = true;
	status = scope.Commit();
	install_log("%s: commit create: %s", step, strerror(status));
	if (status != B_OK)
		return status;

	device.Update();
	for (int32 i = 0; i < device.CountChildren(); i++) {
		if (device.ChildAt(i)->Offset() == validatedOffset)
			id = device.ChildAt(i)->ID();
	}
	offset = validatedOffset;
	size = validatedSize;
	install_log("%s: partition %" B_PRId32, step, id);
	return id >= 0 ? B_OK : B_ENTRY_NOT_FOUND;
}


/*!	A file system as DriveSetup makes one (MainWindow::_Initialize()): in
	a modification session of its own, after ValidateInitialize(), with the
	name that check gives back.
*/
status_t
r5_initialize_partition(BDiskDevice& device, const char* step,
	partition_id id, const char* diskSystem, const char* name,
	const char* parameters)
{
	R5ModificationScope scope(device);
	status_t status = scope.InitCheck();
	if (status != B_OK) {
		install_log("%s: PrepareModifications: %s", step, strerror(status));
		return status;
	}
	BPartition* partition = device.FindDescendant(id);
	if (partition == NULL) {
		install_log("%s: partition %" B_PRId32 " not found", step, id);
		return B_ENTRY_NOT_FOUND;
	}

	BString validatedName(name);
	status = partition->ValidateInitialize(diskSystem, &validatedName,
		parameters);
	install_log("%s: ValidateInitialize(\"%s\", \"%s\", \"%s\") gives "
		"\"%s\": %s", step, diskSystem, name,
		r5_log_parameters(parameters).String(), validatedName.String(),
		strerror(status));
	if (status != B_OK)
		return status;

	status = partition->Initialize(diskSystem, validatedName.String(),
		parameters);
	if (status != B_OK) {
		install_log("%s: Initialize: %s", step, strerror(status));
		return status;
	}
	status = scope.Commit();
	install_log("%s: commit initialize: %s", step, strerror(status));
	if (status != B_OK)
		return status;
	device.Update();
	return B_OK;
}


/*!	True for the disk R5 runs from: the installation medium is never
	written (docs/design/INSTALLER.md, answer 5).
*/
bool
r5_is_installation_medium(partition_id deviceID)
{
	BDiskDeviceRoster roster;
	BDiskDevice bootDevice;
	BPartition* bootPartition;
	if (roster.FindPartitionByMountPoint(kBootPath, &bootDevice,
			&bootPartition) != B_OK) {
		// Without knowing the medium, refuse every disk.
		return true;
	}
	return bootDevice.ID() == deviceID;
}


class R5MountedVisitor : public BDiskDeviceVisitor {
public:
	R5MountedVisitor()
		:
		fStatus(B_OK)
	{
	}

	virtual bool Visit(BDiskDevice* device)
	{
		return Visit(device, 0);
	}

	virtual bool Visit(BPartition* partition, int32 level)
	{
		if (!partition->IsMounted())
			return false;
		BPath mountPoint;
		partition->GetMountPoint(&mountPoint);
		status_t status = partition->Unmount();
		if (status != B_OK) {
			// The person chose to erase this disk; nothing on it is kept.
			status = partition->Unmount(B_FORCE_UNMOUNT);
		}
		install_log("Unmount %s: %s", mountPoint.Path(), strerror(status));
		if (status != B_OK)
			fStatus = status;
		return false;
	}

	status_t		fStatus;
};


status_t
r5_unmount_all(BDiskDevice& device)
{
	R5MountedVisitor visitor;
	device.VisitEachDescendant(&visitor);
	return visitor.fStatus;
}


partition_id
r5_find_efi_partition(partition_id deviceID)
{
	BDiskDeviceRoster roster;
	BDiskDevice device;
	if (roster.GetDeviceWithID(deviceID, &device) != B_OK
		|| device.ContentType() == NULL
		|| strcmp(device.ContentType(), kPartitionTypeEFI) != 0)
		return -1;
	for (int32 i = 0; i < device.CountChildren(); i++) {
		BPartition* child = device.ChildAt(i);
		if (child->Type() != NULL && strcmp(child->Type(), kInstallEFIType) == 0
			&& child->ContentType() != NULL
			&& strcmp(child->ContentType(), kPartitionTypeFAT32) == 0
			&& !child->IsReadOnly())
			return child->ID();
	}
	return -1;
}


status_t
r5_mount_partition(partition_id id, BPath& mountPoint,
	bool* mountedHere, bool readOnly)
{
	BDiskDeviceRoster roster;
	if (mountedHere != NULL)
		*mountedHere = false;
	BDiskDevice device;
	BPartition* partition;
	status_t status = roster.GetPartitionWithID(id, &device, &partition);
	if (status != B_OK)
		return status;
	// BPartition::Mount() returns a status, not the volume: on success it
	// returns what BDiskDevice::Update() gives (B_OK), and the partition
	// objects of the device may be made again by that update. So the
	// partition is read again by its ID, and the mount point is asked of
	// the mounted volume itself. Asking the old object made up a free name
	// ("/R51") on the boot file system, and taking B_OK as the volume
	// gave volume 0 (QEMU, 7 Dec 2026).
	bool here = false;
	// On the medium the mount_server mounts Windows' start partition only
	// read-only (installer audit M4). To write R5's loader there the
	// installer mounts it read-write itself, and unmounts it afterwards.
	BVolume current;
	if (!readOnly && partition->IsMounted()
		&& partition->GetVolume(&current) == B_OK && current.IsReadOnly()) {
		status = partition->Unmount();
		install_log("Mount %" B_PRId32 ": read-only, unmounted to write: %s",
			id, strerror(status));
		if (status != B_OK)
			return status;
		status = roster.GetPartitionWithID(id, &device, &partition);
		if (status != B_OK)
			return status;
	}
	if (!partition->IsMounted()) {
		// Read-only to only look (SystemCheck does the same): a read-write
		// FAT mount may already write the dirty flag or the FSInfo sector.
		status = partition->Mount(NULL, readOnly ? B_MOUNT_READ_ONLY : 0);
		if (status != B_OK) {
			install_log("Mount %" B_PRId32 ": %s", id, strerror(status));
			return status;
		}
		here = true;
		if (mountedHere != NULL)
			*mountedHere = true;
		status = roster.GetPartitionWithID(id, &device, &partition);
		if (status != B_OK) {
			install_log("Mount %" B_PRId32 ": read again: %s", id,
				strerror(status));
			r5_unmount_partition(id);
			if (mountedHere != NULL)
				*mountedHere = false;
			return status;
		}
	}
	BVolume mounted;
	status = partition->GetVolume(&mounted);
	if (status != B_OK) {
		install_log("Mount %" B_PRId32 ": no volume: %s", id,
			strerror(status));
		// What this call mounted does not stay mounted when it fails.
		if (here) {
			r5_unmount_partition(id);
			if (mountedHere != NULL)
				*mountedHere = false;
		}
		return status;
	}
	dev_t volume = mounted.Device();

	BVolume target(volume);
	BDirectory root;
	status = target.InitCheck();
	if (status == B_OK)
		status = target.GetRootDirectory(&root);
	if (status == B_OK)
		status = mountPoint.SetTo(&root, NULL);
	install_log("Mount %" B_PRId32 ": %s, volume %" B_PRIdDEV "%s%s: %s", id,
		status == B_OK ? mountPoint.Path() : "?", volume,
		here ? "" : " (already mounted)",
		here && readOnly ? " (read-only)" : "", strerror(status));
	if (status != B_OK && here) {
		r5_unmount_partition(id);
		if (mountedHere != NULL)
			*mountedHere = false;
	}
	return status;
}


/*!	Unmounts a volume the installer mounted, on success and on failure, so
	the new EFI and R5 volumes do not stay mounted on the live desktop.
*/
void
r5_unmount_partition(partition_id id)
{
	BDiskDeviceRoster roster;
	BDiskDevice device;
	BPartition* partition;
	if (id < 0 || roster.GetPartitionWithID(id, &device, &partition) != B_OK
		|| !partition->IsMounted()) {
		return;
	}
	status_t status = partition->Unmount();
	if (status == B_BUSY) {
		// A file left open by a run that stopped must not keep the volume
		// mounted: Try again formats or mounts it again.
		status = partition->Unmount(B_FORCE_UNMOUNT);
		install_log("Unmount %" B_PRId32 ": busy, forced: %s", id,
			strerror(status));
		return;
	}
	install_log("Unmount %" B_PRId32 ": %s", id, strerror(status));
}
