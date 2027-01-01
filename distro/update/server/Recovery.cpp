/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The recovery build, for the update service. See Recovery.h.
 *
 * Only the update service writes the recovery partition (docs/design/
 * INSTALLER.md, section 16, "Locked down"): the mount_server never mounts
 * its type, so it is mounted here, at a folder only root can enter, and
 * unmounted again before the call returns.
 */


#include "Recovery.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Partition.h>
#include <Path.h>
#include <StringList.h>

#include <R5RecoveryPartition.h>
#include <R5Update.h>

#include "Install.h"
#include "Loader.h"


static const char* const kRecoveryMountPoint = "/r5-update-recovery";
static const char* const kPackagesDirectory = "/boot/system/packages";


namespace {


class MountedRecovery {
public:
	MountedRecovery(partition_id id)
		:
		fID(id),
		fMounted(false)
	{
	}

	~MountedRecovery()
	{
		if (!fMounted)
			return;
		sync();
		BDiskDeviceRoster roster;
		BDiskDevice device;
		BPartition* partition;
		status_t status = roster.GetPartitionWithID(fID, &device, &partition);
		if (status == B_OK)
			status = partition->Unmount();
		if (status != B_OK) {
			syslog(LOG_ERR, "update_service: the recovery partition was not "
				"unmounted: %s", strerror(status));
		}
		rmdir(kRecoveryMountPoint);
	}

	status_t Mount(BString& error)
	{
		BDiskDeviceRoster roster;
		BDiskDevice device;
		BPartition* partition;
		status_t status = roster.GetPartitionWithID(fID, &device, &partition);
		if (status != B_OK)
			return status;
		if (partition->IsMounted()) {
			// Not by the mount_server, which skips the type: someone
			// mounted it by hand. It is left alone.
			error = "The recovery partition is mounted; nothing was copied.";
			return B_BUSY;
		}

		if (mkdir(kRecoveryMountPoint, 0700) != 0 && errno != EEXIST) {
			status = errno;
			error.SetToFormat("Cannot make %s: %s", kRecoveryMountPoint,
				strerror(status));
			return status;
		}
		struct stat st;
		if (lstat(kRecoveryMountPoint, &st) != 0 || !S_ISDIR(st.st_mode)
			|| st.st_uid != 0 || (st.st_mode & 0077) != 0) {
			error.SetToFormat("%s is not root's own folder.",
				kRecoveryMountPoint);
			return B_NOT_ALLOWED;
		}

		status = partition->Mount(kRecoveryMountPoint, 0);
		if (status < B_OK) {
			error.SetToFormat("The recovery partition cannot be mounted: %s",
				strerror(status));
			rmdir(kRecoveryMountPoint);
			return status;
		}
		fMounted = true;
		return B_OK;
	}

private:
	partition_id	fID;
	bool			fMounted;
};


}	// namespace


status_t
refresh_recovery(const ChannelList& installed, BString& result,
	BString& error)
{
	partition_id ids[2];
	int32 count = 0;
	status_t status = find_boot_disk_partitions(R5_RECOVERY_PARTITION_TYPE,
		ids, 2, count, error);
	if (status != B_OK)
		return status;
	if (count == 0) {
		error = "This disk has no recovery partition.";
		return B_ENTRY_NOT_FOUND;
	}
	if (count > 1) {
		error = "This disk has more than one recovery partition; nothing was "
			"copied.";
		return B_NOT_SUPPORTED;
	}

	// Every package goes only when the running file is the one of the
	// signed list; checked before anything is mounted.
	BStringList paths;
	for (int32 i = 0; i < installed.packages.CountItems(); i++) {
		const ChannelPackage* package = installed.packages.ItemAt(i);
		BString file;
		status = active_package_file(package->name, file, error);
		if (status == B_ENTRY_NOT_FOUND)
			continue;
				// not on this computer: it was not installed either
		if (status != B_OK)
			return status;
		BPath path(kPackagesDirectory, file.String());
		uint8 digest[kSHA256Size];
		off_t size;
		status = sha256_file(path.Path(), digest, &size);
		if (status == B_OK && (size != package->size
				|| memcmp(digest, package->sha256, kSHA256Size) != 0)) {
			status = B_MISMATCHED_VALUES;
		}
		if (status != B_OK) {
			error.SetToFormat("%s is not the package of build %s; nothing "
				"was copied.", file.String(), installed.buildId.String());
			return status;
		}
		paths.Add(path.Path());
	}
	if (paths.IsEmpty()) {
		error = "No package of the signed list runs here.";
		return B_ENTRY_NOT_FOUND;
	}

	MountedRecovery recovery(ids[0]);
	status = recovery.Mount(error);
	if (status != B_OK)
		return status;

	BPath marker(kRecoveryMountPoint, R5_RECOVERY_MARKER);
	if (access(marker.Path(), F_OK) != 0) {
		error = "The recovery partition has no recovery system; nothing was "
			"copied.";
		return B_BAD_DATA;
	}

	const char** list = (const char**)malloc(
		paths.CountStrings() * sizeof(const char*));
	if (list == NULL)
		return B_NO_MEMORY;
	for (int32 i = 0; i < paths.CountStrings(); i++)
		list[i] = paths.StringAt(i).String();
	int32 replaced = 0;
	status = r5_update_install_offline(kRecoveryMountPoint, list,
		paths.CountStrings(), R5_UPDATE_OFFLINE_ADD_MISSING, NULL, 0,
		&replaced);
	free(list);
	if (status != B_OK) {
		error.SetToFormat("The recovery build was not changed: %s",
			strerror(status));
		return status;
	}

	if (replaced == 0)
		result.SetToFormat("build %s, already there",
			installed.buildId.String());
	else {
		result.SetToFormat("build %s, %" B_PRId32 " package(s) copied",
			installed.buildId.String(), replaced);
	}
	return B_OK;
}
