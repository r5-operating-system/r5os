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


// The R5 volume of this computer, as recovery sees it.
class MainVolume {
public:
								MainVolume();
								~MainVolume();

			// Finds the R5 BFS volume (not the recovery partition, not a
			// removable drive), preferably on the disk recovery started
			// from, and mounts it read-only when it is not mounted yet.
			// mount_server mounts no fixed disk in recovery.
			status_t			FindAndMount();
			status_t			InitCheck() const { return fStatus; }

			// The mount point ("/R5"), or "" before FindAndMount().
			const char*			Path() const { return fPath.String(); }
			int32				PartitionID() const { return fPartitionID; }
			// "Internal disk (512 GB)" as the erase alert names it.
			const char*			DiskName() const { return fDiskName.String(); }

private:
			status_t			fStatus;
			BString				fPath;
			BString				fDiskName;
			int32				fPartitionID;
};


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
