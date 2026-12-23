/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the recovery app reads from the disk (docs/design/INSTALLER.md,
 * section 16): the R5 volume next to the recovery partition, mounted
 * read-only; its earlier package states; the people with a home on it; and
 * the USB drives and external disks that files can be copied to.
 */
#ifndef RECOVERY_VOLUMES_H
#define RECOVERY_VOLUMES_H


#include <ObjectList.h>
#include <String.h>
#include <SupportDefs.h>
#include <sys/types.h>


struct stat;


// The R5 volume of this computer, as recovery sees it.
class MainVolume {
public:
								MainVolume();
								~MainVolume();

			// Finds the partition of the R5 this recovery belongs to
			// (install_recovery_r5_partition()), on the disk recovery
			// started from, and mounts it read-only when it is not mounted
			// yet. Never another system's partition. mount_server mounts no
			// fixed disk in recovery.
			status_t			FindAndMount();
			status_t			InitCheck() const { return fStatus; }

			// The mount point ("/R5"), or "" before FindAndMount().
			const char*			Path() const { return fPath.String(); }
			int32				PartitionID() const { return fPartitionID; }
			dev_t				Device() const { return fDevice; }
			// The partition Erase formats: that same one, even when its
			// file system is damaged (audit A10). -1 when it was not found:
			// Erase is not offered.
			int32				EraseTarget() const
									{ return fEraseTarget; }
			// Windows, Linux or another system is on the disk too. Erase
			// leaves it as it is.
			bool				HasOtherSystems() const
									{ return fOtherSystems; }
			// "Internal disk (512 GB)" as the erase alert names it.
			const char*			DiskName() const { return fDiskName.String(); }

private:
			status_t			_TryPartition(int32 id, int32 bootDeviceID);

			status_t			fStatus;
			BString				fPath;
			BString				fDiskName;
			int32				fPartitionID;
			dev_t				fDevice;
			int32				fEraseTarget;
			bool				fOtherSystems;
};


// Opens "relative" under the volume at "root" without following any link
// on the way (r5_admin_open_nofollow()), and only when what it opens is on
// that volume. "st" gets its stat when not NULL. The descriptor, or -1.
// For everything recovery reads from the R5 volume, which is not trusted.
int				recovery_open(const char* root, const char* relative,
					int flags, struct stat* st);


// One earlier state of the R5 volume: a folder
// system/packages/administrative/state_<date> (Haiku's package daemon).
struct PackageState {
	BString		folder;		// "state_2026-12-08_14:02:11"
	time_t		when;		// the date in the name
	BString		title;		// "Today, 14:02"
	BString		summary;	// "Before today's update"
};

typedef BObjectList<PackageState, true> PackageStateList;

// The earlier states of the volume at "root", newest first.
int32			recovery_package_states(const char* root,
					PackageStateList& states);


// A person with a home on the R5 volume.
struct HomeOwner {
	BString		login;
	BString		realName;
	BString		home;		// the absolute path on the mounted volume
	off_t		size;		// -1 until counted
};

typedef BObjectList<HomeOwner, true> HomeOwnerList;

// The people of the R5 volume at "root" whose home is /boot/home (the
// administrator) or /boot/home/users/<name>, read from its passwd file.
int32			recovery_home_owners(const char* root, HomeOwnerList& owners);

// The bytes of the files under "path", without following links; for a
// home of the administrator, without home/users.
off_t			recovery_folder_size(const char* path, bool skipUsers);


// A USB drive or external disk that files can be copied to.
struct CopyTarget {
	BString		name;
	BString		path;		// its mount point
	off_t		capacity;
	off_t		free;
};

typedef BObjectList<CopyTarget, true> CopyTargetList;

// The mounted, writable, removable volumes, without the boot volume.
int32			recovery_copy_targets(CopyTargetList& targets);


#endif	// RECOVERY_VOLUMES_H
