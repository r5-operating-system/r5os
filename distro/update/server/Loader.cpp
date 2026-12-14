/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The EFI loader on the EFI system partition, for the update service
 * (step 3 of docs/design/X1-TEST-UPDATER.md). See Loader.h.
 *
 * Package states cannot fix a broken loader, because the loader is what
 * reads them. So the loader that started this build is kept next to the
 * new one, and the firmware's start menu (F12 on most computers) gets an
 * entry for it. Mounting follows the installer (WorkerThread::
 * _MountPartition()): the EFI partition may be mounted read-only by the
 * mount_server; then it is mounted read-write for the write and put back
 * read-only afterwards.
 */


#include "Loader.h"

#include <errno.h>
#include <fcntl.h>
#include <fs_info.h>
#include <fs_volume.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <Directory.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceVisitor.h>
#include <Partition.h>
#include <Path.h>
#include <Volume.h>

#include <R5Admin.h>
#include <R5Storage.h>

#include "Channel.h"
#include "Install.h"


static const char* const kActiveLoader = "/boot/system/haiku_loader.efi";
static const char* const kESPType = "EFI system data";

// The fallback loader, and R5's own loader in EFI/R5 next to another system
// (the installer's WorkerThread::_WriteFallbackLoader(), 14 Dec 2026).
#if defined(__x86_64__)
#	define LOADER_PREFIX "BOOTX64"
#	define R5_LOADER_PREFIX "R5X64"
#elif defined(__aarch64__)
#	define LOADER_PREFIX "BOOTAA64"
#	define R5_LOADER_PREFIX "R5AA64"
#elif defined(__riscv)
#	define LOADER_PREFIX "BOOTRISCV64"
#	define R5_LOADER_PREFIX "R5RISCV64"
#endif


namespace {


/*!	Every partition of type "type" below "partition". */
static void
collect_partitions(BPartition* partition, const char* wanted,
	partition_id* ids, int32 max, int32& count)
{
	const char* type = partition->Type();
	if (type != NULL && strcmp(type, wanted) == 0) {
		if (count < max)
			ids[count] = partition->ID();
		count++;
	}
	for (int32 i = 0; i < partition->CountChildren(); i++)
		collect_partitions(partition->ChildAt(i), wanted, ids, max, count);
}


/*!	Finds the mounted partition of one volume. GetPartitionForPath() takes
	a device path (/dev/disk/...), not a mount point such as /boot.
*/
class VolumePartitionVisitor : public BDiskDeviceVisitor {
public:
	VolumePartitionVisitor(dev_t volume)
		:
		fVolume(volume)
	{
	}

	virtual bool Visit(BDiskDevice* device)
	{
		return Visit(device, 0);
	}

	virtual bool Visit(BPartition* partition, int32 level)
	{
		BVolume volume;
		return partition->GetVolume(&volume) == B_OK
			&& volume.Device() == fVolume;
	}

private:
	dev_t	fVolume;
};


}	// namespace


status_t
find_boot_disk_partitions(const char* type, partition_id* ids, int32 max,
	int32& count, BString& error)
{
	count = 0;
	dev_t bootVolume = dev_for_path("/boot");
	if (bootVolume < 0) {
		error.SetToFormat("/boot is not a volume: %s", strerror(bootVolume));
		return bootVolume;
	}
	BDiskDeviceRoster roster;
	BDiskDevice device;
	BPartition* bootPartition = NULL;
	VolumePartitionVisitor visitor(bootVolume);
	if (!roster.VisitEachMountedPartition(&visitor, &device,
			&bootPartition) || bootPartition == NULL) {
		error = "the disk of /boot is not known";
		return B_ENTRY_NOT_FOUND;
	}

	collect_partitions(&device, type, ids, max, count);
	return B_OK;
}


namespace {


/*!	The EFI system partition of the disk /boot is on. Exactly one: with two
	the firmware's choice is not known here, and nothing is written.
*/
static status_t
find_boot_esp(partition_id& _id, BString& error)
{
	partition_id ids[2];
	int32 count = 0;
	status_t status = find_boot_disk_partitions(kESPType, ids, 2, count,
		error);
	if (status != B_OK)
		return status;
	if (count != 1) {
		error.SetToFormat("the disk of /boot has %" B_PRId32 " EFI system "
			"partitions; exactly one is needed", count);
		return count == 0 ? B_ENTRY_NOT_FOUND : B_NOT_SUPPORTED;
	}
	_id = ids[0];
	return B_OK;
}


class MountedESP {
public:
	MountedESP(partition_id id)
		:
		fID(id),
		fMountedHere(false),
		fWasReadOnly(false)
	{
	}

	~MountedESP()
	{
		if (!fMountedHere)
			return;
		BDiskDeviceRoster roster;
		BDiskDevice device;
		BPartition* partition;
		if (roster.GetPartitionWithID(fID, &device, &partition) != B_OK)
			return;
		status_t status = partition->Unmount();
		if (status == B_OK && fWasReadOnly
			&& roster.GetPartitionWithID(fID, &device, &partition) == B_OK) {
			// As the mount_server had it.
			status = partition->Mount(NULL, B_MOUNT_READ_ONLY);
		}
		if (status != B_OK) {
			syslog(LOG_ERR, "update_service: EFI partition %" B_PRId32
				" not put back: %s", fID, strerror(status));
		}
	}

	/*!	Makes the partition's volume available at "mountPoint". Read-only
		is enough to compare the loader; "writable" mounts it read-write,
		also when the mount_server (or this object) has it read-only.
	*/
	status_t Mount(BPath& mountPoint, bool writable, BString& error)
	{
		BDiskDeviceRoster roster;
		BDiskDevice device;
		BPartition* partition;
		status_t status = roster.GetPartitionWithID(fID, &device, &partition);
		if (status != B_OK)
			return status;

		BVolume current;
		if (writable && partition->IsMounted()
			&& partition->GetVolume(&current) == B_OK
			&& current.IsReadOnly()) {
			status = partition->Unmount();
			if (status != B_OK) {
				error.SetToFormat("the EFI partition is mounted read-only "
					"and cannot be unmounted: %s", strerror(status));
				return status;
			}
			if (!fMountedHere)
				fWasReadOnly = true;
					// the mount_server's: the destructor puts it back
			fMountedHere = true;
			status = roster.GetPartitionWithID(fID, &device, &partition);
			if (status != B_OK)
				return status;
		}
		if (!partition->IsMounted()) {
			status = partition->Mount(NULL,
				writable ? 0 : B_MOUNT_READ_ONLY);
			if (status != B_OK) {
				error.SetToFormat("the EFI partition cannot be mounted%s: %s",
					writable ? " read-write" : "", strerror(status));
				return status;
			}
			fMountedHere = true;
			// BPartition::Mount() updates the device: read it again.
			status = roster.GetPartitionWithID(fID, &device, &partition);
			if (status != B_OK)
				return status;
		}

		BVolume volume;
		BDirectory root;
		status = partition->GetVolume(&volume);
		if (status == B_OK)
			status = volume.GetRootDirectory(&root);
		if (status == B_OK)
			status = mountPoint.SetTo(&root, NULL);
		if (status != B_OK) {
			error.SetToFormat("the mounted EFI partition cannot be found: %s",
				strerror(status));
		}
		return status;
	}

private:
	partition_id	fID;
	bool			fMountedHere;
	bool			fWasReadOnly;
};


/*!	Copies "source" to "target" (made or truncated), synced. */
static status_t
copy_file(const char* source, const char* target)
{
	int in = open(source, O_RDONLY | O_CLOEXEC);
	if (in < 0)
		return errno;
	int out = open(target, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (out < 0) {
		status_t status = errno;
		close(in);
		return status;
	}

	status_t status = B_OK;
	char buffer[64 * 1024];
	while (true) {
		ssize_t bytesRead = read(in, buffer, sizeof(buffer));
		if (bytesRead < 0) {
			status = errno;
			break;
		}
		if (bytesRead == 0)
			break;
		ssize_t done = 0;
		while (done < bytesRead) {
			ssize_t written = write(out, buffer + done, bytesRead - done);
			if (written <= 0) {
				status = written < 0 ? errno : B_IO_ERROR;
				break;
			}
			done += written;
		}
		if (status != B_OK)
			break;
	}
	if (status == B_OK && fsync(out) != 0)
		status = errno;
	close(in);
	if (close(out) != 0 && status == B_OK)
		status = errno;
	if (status != B_OK)
		unlink(target);
	return status;
}


/*!	Writes "source" as "target" through "target.part": copied, read back,
	compared with "sha256", renamed into place. FAT may refuse a rename onto
	an existing name; then the old one goes first. When the rename fails
	after that, "restore" (if given) is copied to "target", so "target" is
	not left missing.
*/
static status_t
install_file(const char* source, const char* target, const uint8* sha256,
	const char* restore, BString& error)
{
	BString part(target);
	part << ".part";
	status_t status = copy_file(source, part.String());
	if (status != B_OK) {
		error.SetToFormat("%s not written: %s", part.String(),
			strerror(status));
		return status;
	}

	uint8 digest[kSHA256Size];
	status = sha256_file(part.String(), digest);
	if (status != B_OK || memcmp(digest, sha256, sizeof(digest)) != 0) {
		unlink(part.String());
		error.SetToFormat("%s does not read back as written", part.String());
		return status != B_OK ? status : B_IO_ERROR;
	}

	if (rename(part.String(), target) != 0) {
		if (unlink(target) != 0 && errno != ENOENT) {
			status = errno;
			unlink(part.String());
			error.SetToFormat("%s cannot be replaced: %s", target,
				strerror(status));
			return status;
		}
		if (rename(part.String(), target) != 0) {
			status = errno;
			error.SetToFormat("%s cannot be renamed to %s: %s",
				part.String(), target, strerror(status));
			unlink(part.String());
			if (restore != NULL) {
				status_t restored = copy_file(restore, target);
				syslog(restored == B_OK ? LOG_ERR : LOG_CRIT,
					"update_service: %s put back from %s: %s", target, restore,
					strerror(restored));
			}
			return status;
		}
	}
	return B_OK;
}


}	// namespace


status_t
update_efi_loader(const uint8* expectedSha256, bool* _changed, BString& error)
{
	*_changed = false;
#ifndef LOADER_PREFIX
	error = "no EFI loader name for this architecture";
	return B_NOT_SUPPORTED;
#else

	uint8 digest[kSHA256Size];
	status_t status = sha256_file(kActiveLoader, digest);
	if (status != B_OK) {
		error.SetToFormat("%s cannot be read: %s", kActiveLoader,
			strerror(status));
		return status;
	}
	if (memcmp(digest, expectedSha256, sizeof(digest)) != 0) {
		error.SetToFormat("%s is not the loader of the list; the new build "
			"is not active (an old state runs?)", kActiveLoader);
		return B_MISMATCHED_VALUES;
	}

	partition_id espID;
	status = find_boot_esp(espID, error);
	if (status != B_OK)
		return status;

	// Compared at every install, read-only: the list's loader_changed only
	// says what changed since the previous publish, and this computer may
	// have skipped builds. Read-write only when it differs.
	MountedESP esp(espID);
	BPath mountPoint;
	status = esp.Mount(mountPoint, false, error);
	if (status != B_OK)
		return status;

	// Only R5's own loader is replaced: this computer starts R5 through it
	// (the installer wrote it). Next to Windows that is EFI/R5/R5X64.EFI
	// and its firmware entry; the fallback EFI/BOOT/BOOTX64.EFI is then
	// Windows' and is never touched. Without EFI/R5 the fallback is used
	// only when it is a loader of Haiku's family (r5_is_haiku_loader()).
	const char* folder = "R5";
	const char* prefix = R5_LOADER_PREFIX;
	{
		BPath own(mountPoint.Path(), "EFI/R5/" R5_LOADER_PREFIX ".EFI");
		struct stat st;
		if (stat(own.Path(), &st) != 0) {
			BPath fallback(mountPoint.Path(), "EFI/BOOT/" LOADER_PREFIX ".EFI");
			if (stat(fallback.Path(), &st) == 0
				&& !r5_is_haiku_loader(fallback.Path())) {
				error.SetToFormat("%s belongs to another system and R5 has "
					"no loader of its own in EFI/R5; nothing is written",
					fallback.Path());
				return B_NOT_ALLOWED;
			}
			folder = "BOOT";
			prefix = LOADER_PREFIX;
		}
	}
	BString currentName(prefix);
	currentName << ".EFI";
	BString previousName(prefix);
	previousName << "_prev.EFI";

	uint8 currentDigest[kSHA256Size];
	{
		BPath current(mountPoint.Path(), "EFI");
		current.Append(folder);
		current.Append(currentName.String());
		status = sha256_file(current.Path(), currentDigest);
		if (status != B_OK) {
			error.SetToFormat("%s cannot be read: %s", current.Path(),
				strerror(status));
			return status;
		}
	}
	if (memcmp(currentDigest, expectedSha256, sizeof(currentDigest)) == 0)
		return B_OK;

	status = esp.Mount(mountPoint, true, error);
	if (status != B_OK)
		return status;

	BPath bootDirectory(mountPoint.Path(), "EFI");
	bootDirectory.Append(folder);
	BPath current(bootDirectory.Path(), currentName.String());
	BPath previous(bootDirectory.Path(), previousName.String());

	// The loader that started this build is the one that works. It is
	// kept, with its firmware entry, before the loader is touched: if
	// the loader is lost while it is replaced (FAT renames by removing
	// the old name first), that entry still starts this computer.
	status = install_file(current.Path(), previous.Path(), currentDigest,
		NULL, error);
	if (status != B_OK)
		return status;
	sync();

	// Its firmware entry, once; it keeps its place after that.
	BDiskDeviceRoster roster;
	BDiskDevice device;
	BPartition* partition;
	BPath partitionPath;
	status = roster.GetPartitionWithID(espID, &device, &partition);
	if (status == B_OK)
		status = partition->GetPath(&partitionPath);
	uint16 number = 0;
	if (status == B_OK) {
		BString loaderPath("\\EFI\\");
		loaderPath << folder << "\\" << previous.Leaf();
		status = r5_efi_add_extra_boot_entry(partitionPath.Path(),
			loaderPath.String(), PREVIOUS_LOADER_DESCRIPTION, &number);
	}
	if (status != B_OK) {
		error.SetToFormat("no firmware entry for the previous loader, the "
			"loader is left as it is: %s", strerror(status));
		return status;
	}
	syslog(LOG_INFO, "update_service: firmware entry %04X \"%s\"", number,
		PREVIOUS_LOADER_DESCRIPTION);

	status = install_file(kActiveLoader, current.Path(), expectedSha256,
		previous.Path(), error);
	if (status != B_OK)
		return status;
	sync();
	*_changed = true;
	syslog(LOG_INFO, "update_service: EFI loader replaced on %s, the old one "
		"is %s", mountPoint.Path(), previous.Leaf());
	return B_OK;
#endif	// LOADER_PREFIX
}
