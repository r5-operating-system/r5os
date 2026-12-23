/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include "DiskPreparation.h"

#include <errno.h>
#include <string.h>
#include <sys/stat.h>

#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceTypes.h>
#include <FindDirectory.h>
#include <fs_volume.h>
#include <Message.h>
#include <PartitioningInfo.h>
#include <Path.h>
#include <R5RecoveryPartition.h>
#include <R5Storage.h>
#include <String.h>
#include <Volume.h>

#include "DiskList.h"
#include "InstallerDefs.h"
#include "InstallLog.h"
#include "PartitionTools.h"


// The largest sector FAT knows.
static const uint32 kMaxSectorSize = 4096;
static const off_t kR5Alignment = 1024 * 1024;
static const char* kR5FATParameters = "fat 32";


/*!	R5's BFS partition from \a offset, and the recovery partition of 6 GB
	after it, at the end of the space of \a size bytes (docs/design/
	INSTALLER.md, section 16). R5 gets at least \a minimum bytes, or nothing
	is made. Both start and end on a 1 MiB boundary. R5's file system is
	made here; the recovery partition's in _SetUpRecovery().
*/
static status_t
r5_create_r5_and_recovery(BDiskDevice& device, const char* step,
	off_t offset, off_t size, off_t minimum, partition_id& bfsID,
	partition_id& recoveryID, bool& changed)
{
	bfsID = -1;
	recoveryID = -1;
	// The same layout the window and the checks before an erase count
	// with (install_room_next_to_recovery()).
	off_t end = install_align_down(offset + size);
	off_t bfsSize = install_room_next_to_recovery(offset, size);
	offset = install_align_up(offset);
	BString r5Step;
	r5Step.SetToFormat("%s: R5 partition", step);
	BString recoveryStep;
	recoveryStep.SetToFormat("%s: recovery partition", step);
	if (bfsSize < minimum || bfsSize <= 0) {
		install_log("%s: refused, %" B_PRIdOFF " bytes left for R5 next to "
			"recovery", step, bfsSize);
		return B_DEVICE_FULL;
	}

	status_t status = r5_create_partition(device, r5Step.String(), offset,
		bfsSize, minimum, kPartitionTypeBFS, kR5VolumeName, bfsID, changed);
	if (status != B_OK)
		return status;
	status = r5_initialize_partition(device, r5Step.String(), bfsID,
		kPartitionTypeBFS, kR5VolumeName, r5_bfs_parameters(device));
	if (status != B_OK)
		return status;

	off_t recoveryOffset = install_align_up(offset + bfsSize);
	off_t recoverySize = end - recoveryOffset;
	return r5_create_partition(device, recoveryStep.String(), recoveryOffset,
		recoverySize, R5_RECOVERY_PARTITION_SIZE - R5_RECOVERY_PARTITION_SLACK,
		R5_RECOVERY_PARTITION_TYPE, R5_RECOVERY_VOLUME_NAME, recoveryID,
		changed);
}


/*!	Erase a disk: a GUID partition map, an EFI partition (FAT32, 300 MiB),
	BFS for R5, and the recovery partition of 6 GB at the end of the disk
	(docs/design/INSTALLER.md, sections 5 and 16). The recovery partition
	gets its file system in _SetUpRecovery().
*/
status_t
r5_prepare_whole_disk(partition_id deviceID, off_t minimum,
	partition_id& bfsID, partition_id& efiID, partition_id& recoveryID,
	bool& changed)
{
	BDiskDeviceRoster roster;
	bfsID = -1;
	efiID = -1;
	recoveryID = -1;
	changed = false;

	BDiskDevice device;
	status_t status = roster.GetDeviceWithID(deviceID, &device);
	if (status != B_OK) {
		install_log("Erase: disk %" B_PRId32 " not found", deviceID);
		return status;
	}
	BPath path;
	if (device.GetPath(&path) != B_OK || path.Path() == NULL) {
		install_log("Erase: the path of disk %" B_PRId32 " is not known",
			deviceID);
		return B_ENTRY_NOT_FOUND;
	}
	install_log("Erase: %s, %" B_PRIdOFF " bytes", path.Path(), device.Size());
	if (r5_is_installation_medium(deviceID)) {
		install_log("Erase: refused, it is the installation medium");
		return B_NOT_ALLOWED;
	}
	if (device.IsReadOnly() || device.IsReadOnlyMedia() || device.IsFile()) {
		install_log("Erase: refused, the disk is read-only or a file");
		return B_READ_ONLY_DEVICE;
	}
	// Nothing is deleted on a disk on which the start partition cannot be made
	// afterwards (installer audit of 23 Dec 2026, finding 5).
	if (device.BlockSize() > kMaxSectorSize) {
		install_log("Erase: refused, sectors of %" B_PRIu32 " bytes",
			device.BlockSize());
		return B_NOT_SUPPORTED;
	}
	if (minimum < install_minimum_floor())
		minimum = install_minimum_floor();
	// The partition map, the EFI partition and the 1 MiB boundaries are
	// counted too, before anything is deleted: a disk at the edge failed
	// only after its partitions were gone (installer and recovery audit
	// A2). The window greys such a disk by the same rule.
	if (!install_erased_disk_fits(device.Size(), minimum)) {
		install_log("Erase: refused, the disk is too small (%" B_PRIdOFF
			" bytes for R5 and its EFI partition, next to recovery)",
			minimum);
		return B_DEVICE_FULL;
	}

	status = r5_unmount_all(device);
	if (status != B_OK)
		return status;
	// Read the disk again after the unmounts: a retry after a failed
	// install must not work on what this object held before.
	status = roster.GetDeviceWithID(deviceID, &device);
	if (status != B_OK) {
		install_log("Erase: disk %" B_PRId32 " not found again: %s", deviceID,
			strerror(status));
		return status;
	}

	// 1. The old partitions go first, as DriveSetup deletes a partition
	// (MainWindow::_Delete()): their own commit. BPartition::Uninitialize()
	// of a whole disk is not used: BMutablePartition::UninitializeContents()
	// reads Parent()->BlockSize(), and a disk has no parent, so a second
	// erase crashed there (QEMU, 7 Dec 2026).
	if (device.CountChildren() > 0) {
		R5ModificationScope scope(device);
		if ((status = scope.InitCheck()) != B_OK) {
			install_log("Erase: PrepareModifications: %s", strerror(status));
			return status;
		}
		status = r5_delete_children(&device);
		if (status != B_OK) {
			install_log("Erase: delete partitions: %s", strerror(status));
			return status;
		}
		// Deleting can remove part of the map before it fails.
		changed = true;
		status = scope.Commit();
		install_log("Erase: commit delete partitions: %s", strerror(status));
		if (status != B_OK)
			return status;
		device.Update();
	}

	// 2. The partition map, as DriveSetup initializes a disk
	// (MainWindow::_Initialize()): ValidateInitialize(), then Initialize()
	// on the disk as it is. The job queue removes an old map or file
	// system first (DiskDeviceJobGenerator::_GenerateCleanupJobs()).
	{
		R5ModificationScope scope(device);
		if ((status = scope.InitCheck()) != B_OK) {
			install_log("Erase: PrepareModifications: %s", strerror(status));
			return status;
		}
		bool hadContents = device.ContentType() != NULL;
		BString before(hadContents ? device.ContentType() : "");
		status = device.ValidateInitialize(kPartitionTypeEFI, NULL, NULL);
		if (status == B_OK)
			status = device.Initialize(kPartitionTypeEFI, NULL, NULL);
		install_log("Erase: initialize GPT (before: \"%s\"): %s",
			before.String(), strerror(status));
		if (status != B_OK)
			return status;
		// Contents that are removed first are changed when the commit fails
		// halfway; an empty disk only once the new map is written.
		if (hadContents)
			changed = true;
		status = scope.Commit();
		install_log("Erase: commit GPT: %s", strerror(status));
		if (status != B_OK)
			return status;
		changed = true;
	}
	device.Update();

	// 2. The EFI partition and BFS on the rest. Each partition and each
	// file system is made and committed on its own, as DriveSetup does;
	// the four together in one commit failed with "Invalid Argument" on
	// an empty disk (QEMU, 7 Dec 2026).
	off_t spaceOffset = 0;
	off_t spaceSize = 0;
	{
		R5ModificationScope scope(device);
		if ((status = scope.InitCheck()) != B_OK) {
			install_log("Erase: PrepareModifications: %s", strerror(status));
			return status;
		}
		BPartitioningInfo info;
		status = device.GetPartitioningInfo(&info);
		if (status == B_OK)
			status = info.GetPartitionableSpaceAt(0, &spaceOffset, &spaceSize);
		install_log("Erase: free space %" B_PRIdOFF ", %" B_PRIdOFF
			" bytes: %s", spaceOffset, spaceSize, strerror(status));
		if (status != B_OK)
			return status;
	}

	// Both partitions start on a 1 MiB boundary, as Windows and Linux
	// align them; Haiku's GPT module only aligns to 4 KiB.
	off_t efiOffset = install_align_up(spaceOffset);
	off_t efiSize = kInstallEFISize;
	// An EFI partition the map makes much smaller is refused, as R5's and
	// recovery's partitions are (audit A2).
	status = r5_create_partition(device, "Erase: EFI partition", efiOffset,
		efiSize, kInstallEFISize - kR5Alignment, kInstallEFIType, "EFI", efiID,
		changed);
	if (status != B_OK)
		return status;
	status = r5_initialize_partition(device, "Erase: EFI partition", efiID,
		kPartitionTypeFAT32, "EFI", kR5FATParameters);
	if (status != B_OK)
		return status;

	off_t bfsOffset = install_align_up(efiOffset + efiSize);
	status = r5_create_r5_and_recovery(device, "Erase", bfsOffset,
		spaceOffset + spaceSize - bfsOffset, minimum - efiSize, bfsID,
		recoveryID, changed);
	if (status != B_OK)
		return status;

	install_log("Erase: done, EFI %" B_PRId32 ", BFS %" B_PRId32
		", recovery %" B_PRId32, efiID, bfsID, recoveryID);
	return B_OK;
}


/*!	True when R5's start file fits on the EFI partition mounted at
	\a mountPoint. An earlier one stays until the new one is written
	(r5_write_fallback_loader()), so its room does not count. A full EFI
	partition was only noticed after everything was copied (installer audit
	of 23 Dec 2026, finding 11).
*/
static bool
loader_fits(const char* mountPoint)
{
	// Two new folders and the rounding up to whole clusters.
	const off_t kMargin = 128 * 1024;
	BPath loader;
	struct stat st;
	status_t status = find_directory(B_SYSTEM_DIRECTORY, &loader);
	if (status == B_OK)
		status = loader.Append("haiku_loader.efi");
	if (status == B_OK && stat(loader.Path(), &st) != 0)
		status = errno;
	if (status != B_OK) {
		install_log("Partition: R5's start file: %s", strerror(status));
		return true;
	}
	BVolume volume(dev_for_path(mountPoint));
	off_t freeBytes = volume.FreeBytes();
	off_t needed = st.st_size + kMargin;
	install_log("Partition: %" B_PRIdOFF " bytes free on the EFI partition, "
		"%" B_PRIdOFF " needed", freeBytes, needed);
	return freeBytes < 0 || freeBytes >= needed;
}


static bool
windows_is_asleep(partition_id disk)
{
	BStorageKit::BSystemCheck check(disk,
		BStorageKit::B_SYSTEM_CHECK_MAY_MOUNT);
	return check.InitCheck() == B_OK && (check.Reasons()
		& (1U << BStorageKit::B_SYSTEM_CHECK_NOT_SHUT_DOWN)) != 0;
}


/*!	"Choose a partition myself": BFS on an existing BFS or empty partition,
	or a new BFS partition in free space. The recovery partition of an
	earlier R5 on this disk is used again; without one, the chosen
	partition or free space must be 6 GB larger, and the recovery
	partition takes its end (owner, 8 Dec 2026, docs/design/INSTALLER.md,
	section 16). \a refusal says more about a refusal that the person can do
	something about (install_refusal).
*/
status_t
r5_prepare_partition(const BMessage& choices, partition_id& bfsID,
	partition_id& efiID, partition_id& recoveryID, bool& changed,
	int32& refusal)
{
	BDiskDeviceRoster roster;
	bfsID = -1;
	efiID = -1;
	recoveryID = -1;
	changed = false;
	refusal = R5_REFUSAL_OTHER;
	int32 mode = choices.GetInt32("mode", -1);
	partition_id deviceID = choices.GetInt32("disk", -1);

	BDiskDevice device;
	status_t status = roster.GetDeviceWithID(deviceID, &device);
	if (status != B_OK)
		return status;
	if (r5_is_installation_medium(deviceID)) {
		install_log("Partition: refused, it is the installation medium");
		return B_NOT_ALLOWED;
	}
	if (device.IsReadOnly() || device.IsReadOnlyMedia() || device.IsFile())
		return B_READ_ONLY_DEVICE;
	// The same rules as the gray cards in the window: only a GPT disk with
	// an EFI partition, and no other system on it except Windows, next to
	// which only free space is used (owner, 14 Dec 2026). The start files
	// of another system are never touched: next to Windows R5's loader goes
	// to EFI/R5 (r5_write_fallback_loader()).
	if (install_find_esp(device) < 0) {
		install_log("Partition: refused, the disk has no EFI partition");
		return B_NOT_SUPPORTED;
	}
	// Next to Windows only free space, or what an earlier or a stopped
	// installation of R5 left there: else trying again was not possible
	// (installer audit of 23 Dec 2026, finding 6).
	bool ownPlace = mode == R5_INSTALL_FREE_SPACE
		|| (mode == R5_INSTALL_PARTITION && install_is_earlier_r5(device,
			device.FindDescendant(choices.GetInt32("partition", -1))));
	if (install_has_other_system(device)) {
		if (install_has_non_windows_system(device)) {
			install_log("Partition: refused, a system other than Windows is "
				"on the disk");
			return B_NOT_ALLOWED;
		}
		if (!ownPlace) {
			install_log("Partition: refused, next to Windows only free space "
				"or an earlier R5 is used");
			return B_NOT_ALLOWED;
		}
		install_log("Partition: next to Windows, in %s",
			mode == R5_INSTALL_FREE_SPACE ? "free space"
				: "the partition of an earlier R5");
	}
	// The window sees the EFI partition's start files only when it is
	// mounted already; here it is mounted read-only to look, before
	// anything is written, so a refused disk is not touched at all. A
	// Windows that is not mounted and has no reserved or recovery
	// partition, or a Linux, leaves its folder there. The read-write
	// mount comes only in r5_write_fallback_loader(), after this one is gone.
	{
		partition_id espID = install_find_esp(device);
		BPath espMount;
		bool mountedHere = false;
		status = r5_mount_partition(espID, espMount, &mountedHere, true);
		bool windows = false;
		bool other = status == B_OK
			&& install_esp_has_other_system(espMount.Path(), &windows);
		bool notWindows = other
			&& install_esp_has_non_windows_system(espMount.Path());
		bool room = status == B_OK && loader_fits(espMount.Path());
		if (mountedHere)
			r5_unmount_partition(espID);
		if (status != B_OK) {
			install_log("Partition: refused, the EFI partition cannot be "
				"read: %s", strerror(status));
			return status;
		}
		if (notWindows) {
			install_log("Partition: refused, the EFI partition holds the "
				"start files of a system other than Windows");
			return B_NOT_ALLOWED;
		}
		if (other && !ownPlace) {
			install_log("Partition: refused, the EFI partition holds "
				"Windows' start files; next to Windows only free space or "
				"an earlier R5 is used");
			return B_NOT_ALLOWED;
		}
		if (!room) {
			refusal = R5_REFUSAL_START_FULL;
			return B_DEVICE_FULL;
		}
		if (other) {
			install_log("Partition: Windows' start files on the EFI "
				"partition stay as they are; R5 uses EFI/R5");
		}
		// The window asks this too, but its check may not be done yet.
		if (other && windows_is_asleep(deviceID)) {
			install_log("Partition: refused, Windows is hibernated or was "
				"shut down with Fast Startup");
			refusal = R5_REFUSAL_WINDOWS_ASLEEP;
			return B_NOT_ALLOWED;
		}
		device.Update();
	}
	off_t minimum = choices.GetInt64("minimum", 0);
	if (minimum < install_minimum_floor())
		minimum = install_minimum_floor();

	// The recovery partition already on this disk, from an earlier R5.
	partition_id existingRecovery = install_find_recovery(device);
	off_t needed = existingRecovery >= 0
		? minimum : minimum + R5_RECOVERY_PARTITION_SIZE;
	if (existingRecovery >= 0)
		install_log("Partition: the disk's recovery partition is used again");
	else {
		install_log("Partition: the recovery partition takes %" B_PRIdOFF
			" bytes of the choice", (off_t)R5_RECOVERY_PARTITION_SIZE);
	}

	if (mode == R5_INSTALL_PARTITION) {
		partition_id id = choices.GetInt32("partition", -1);
		BPartition* partition = device.FindDescendant(id);
		if (partition == NULL || partition->IsDevice()
			|| partition->CountChildren() > 0) {
			install_log("Partition: %" B_PRId32 " is not on disk %" B_PRId32,
				id, deviceID);
			return B_BAD_VALUE;
		}
		// The rule of the gray cards: BFS, or no file system with no type
		// or the BFS type; writable; no start, reserved or recovery
		// partition.
		if (!install_partition_usable(partition)) {
			const char* content = partition->ContentType();
			install_log("Partition: refused, type \"%s\", contents \"%s\"%s",
				partition->Type() != NULL ? partition->Type() : "",
				content != NULL ? content : "", partition->IsReadOnly()
					? ", read-only" : "");
			return B_NOT_ALLOWED;
		}
		// Without a recovery partition on the disk, R5 and a new one must
		// fit in this partition as they are placed (1 MiB boundaries),
		// before the partition is deleted to make room for them (audit A2).
		if (partition->Size() < needed || (existingRecovery < 0
				&& install_room_next_to_recovery(partition->Offset(),
					partition->Size()) < minimum)) {
			install_log("Partition: refused, %" B_PRIdOFF " bytes is too small",
				partition->Size());
			return B_DEVICE_FULL;
		}
		if (partition->IsMounted()) {
			status = partition->Unmount();
			if (status == B_BUSY) {
				// Still open from a run that stopped (Try again): the
				// partition is formatted next anyway.
				status = partition->Unmount(B_FORCE_UNMOUNT);
			}
			if (status != B_OK) {
				install_log("Partition: unmount: %s", strerror(status));
				return status;
			}
			device.Update();
			partition = device.FindDescendant(id);
			if (partition == NULL || !install_partition_usable(partition))
				return B_ENTRY_NOT_FOUND;
		}
		if (existingRecovery < 0) {
			// The partition makes room for two: it is deleted, as DriveSetup
			// deletes one (MainWindow::_Delete()), and R5 and the recovery
			// partition are made in its place. Everything on it was going
			// to be erased anyway; the erase alert said so.
			off_t offset = partition->Offset();
			off_t size = partition->Size();
			{
				R5ModificationScope scope(device);
				if ((status = scope.InitCheck()) != B_OK)
					return status;
				partition = device.FindDescendant(id);
				BPartition* parent = partition != NULL
					? partition->Parent() : NULL;
				if (parent == NULL)
					return B_ENTRY_NOT_FOUND;
				changed = true;
				status = parent->DeleteChild(partition->Index());
				if (status == B_OK)
					status = scope.Commit();
				install_log("Partition: delete %" B_PRId32 " to make room for "
					"recovery: %s", id, strerror(status));
				if (status != B_OK)
					return status;
			}
			device.Update();
			status = r5_create_r5_and_recovery(device, "Partition", offset, size,
				minimum, bfsID, recoveryID, changed);
			if (status != B_OK)
				return status;
			efiID = r5_find_efi_partition(deviceID);
			install_log("Partition: BFS %" B_PRId32 ", EFI %" B_PRId32
				", recovery %" B_PRId32, bfsID, efiID, recoveryID);
			return B_OK;
		}
		// An empty partition of another type gets the BFS type first, so
		// that the boot loader finds it; a commit of its own, as
		// DriveSetup changes a type.
		if (partition->Type() == NULL
			|| strcmp(partition->Type(), kPartitionTypeBFS) != 0) {
			R5ModificationScope scope(device);
			if ((status = scope.InitCheck()) != B_OK)
				return status;
			partition = device.FindDescendant(id);
			if (partition == NULL)
				return B_ENTRY_NOT_FOUND;
			status = partition->SetType(kPartitionTypeBFS);
			if (status == B_OK)
				status = scope.Commit();
			if (status == B_OK)
				changed = true;
			install_log("Partition: set type: %s", strerror(status));
			if (status != B_OK)
				return status;
			device.Update();
		}
		// Initializing can write part of the file system before it fails.
		changed = true;
		status = r5_initialize_partition(device, "Partition", id,
			kPartitionTypeBFS, kR5VolumeName, r5_bfs_parameters(device));
		if (status != B_OK)
			return status;
		bfsID = id;
	} else if (mode == R5_INSTALL_FREE_SPACE) {
		off_t offset = choices.GetInt64("offset", -1);
		off_t size = choices.GetInt64("size", -1);
		if (offset < 0 || size <= 0 || !device.ContainsPartitioningSystem())
			return B_BAD_VALUE;
		// Start and end on a 1 MiB boundary.
		off_t end = (offset + size) / kR5Alignment * kR5Alignment;
		offset = install_align_up(offset);
		size = end - offset;
		if (size < needed || size <= 0) {
			install_log("Free space: refused, %" B_PRIdOFF " bytes is too small",
				size);
			return B_DEVICE_FULL;
		}
		if (existingRecovery < 0) {
			status = r5_create_r5_and_recovery(device, "Free space", offset, size,
				minimum, bfsID, recoveryID, changed);
			if (status != B_OK)
				return status;
			efiID = r5_find_efi_partition(deviceID);
			install_log("Partition: BFS %" B_PRId32 ", EFI %" B_PRId32
				", recovery %" B_PRId32, bfsID, efiID, recoveryID);
			return B_OK;
		}
		status = r5_create_partition(device, "Free space", offset, size,
			minimum, kPartitionTypeBFS, kR5VolumeName, bfsID, changed);
		if (status != B_OK)
			return status;
		// Initializing can write part of the file system before it fails.
		changed = true;
		status = r5_initialize_partition(device, "Free space", bfsID,
			kPartitionTypeBFS, kR5VolumeName, r5_bfs_parameters(device));
		if (status != B_OK)
			return status;
	} else
		return B_BAD_VALUE;

	efiID = r5_find_efi_partition(deviceID);
	recoveryID = existingRecovery;
	install_log("Partition: BFS %" B_PRId32 ", EFI %" B_PRId32
		", recovery %" B_PRId32, bfsID, efiID, recoveryID);
	return B_OK;
}
