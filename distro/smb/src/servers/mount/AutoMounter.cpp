/*
 * Copyright 2007-2018, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Stephan Aßmus, superstippi@gmx.de
 *		Axel Dörfler, axeld@pinc-software.de
 */


#include "AutoMounter.h"

#include <new>

#include <string.h>
#include <unistd.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <strings.h>
#include <syslog.h>
#include <sys/stat.h>

#include <DataIO.h>
#include <MessageRunner.h>
#include <StringList.h>
// SPDX-SnippetEnd

#include <Alert.h>
#include <AutoLocker.h>
#include <Catalog.h>
#include <Debug.h>
#include <Directory.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceList.h>
#include <DiskDeviceTypes.h>
#include <DiskSystem.h>
#include <FindDirectory.h>
#include <fs_info.h>
#include <fs_volume.h>
#include <LaunchRoster.h>
#include <Locale.h>
#include <Message.h>
#include <Node.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PropertyInfo.h>
#include <StackOrHeapArray.h>
#include <String.h>
#include <VolumeRoster.h>

#include <NetworkNotifications.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Storage.h>
#include <R5RecoveryPartition.h>

#include "ArchiveMounts.h"
#include "DiskImages.h"
// SPDX-SnippetEnd
#include "MountServer.h"
#include "NetworkShares.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "NetworkSharePassword.h"
// SPDX-SnippetEnd

#include "Utilities.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "AutoMounter"


static const char* kMountFlagsKeyExtension = " mount flags";

static const char* kInitialMountEvent = "initial_volumes_mounted";


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Who owns a USB stick. The mount_server runs as uid 0, and FAT and exFAT
// keep no owners: the mounter owned the whole volume, so since the
// administrator moved off uid 0 (build 10007) nobody signed in could write to
// a FAT stick. Now a removable FAT or exFAT volume belongs to the person whose
// desktop is shown when it is mounted (like udisks on Linux, which mounts with
// uid= and gid= of the person at the seat). A volume mounted while nobody is
// signed in, or owned by a person who has signed out, goes to the person who
// signs in or is switched to next. A volume of a person who is still signed
// in stays theirs after a switch. Login names both people in root-owned files.

// watched for changes; read through libr5admin.so
static const char* kR5SettingsDirectory = "/boot/system/settings";
static const char* kR5SessionName = "r5-desktop-session";
static const char* kR5SessionsName = "r5-desktop-sessions";
static const int32 kR5MaxSignedIn = 64;
static const uint32 kMsgR5UpdateOwners = 'r5ow';
// Disk images of someone who logged out that were still in use
static const uint32 kMsgR5ReleaseImages = 'r5ri';
static const bigtime_t kR5FirstImageDelay = 3 * 1000000LL;
static const bigtime_t kR5MaxImageDelay = 60 * 1000000LL;
// The settings in uid 0's settings folder, read and written without
// following a link (root services audit R19). The file holds the modes and
// the volumes that were mounted, a few KB.
static const char* kR5MountServerSettings = "config/settings/mount_server";
static const size_t kR5MountServerSettingsLimit = 256 * 1024;


// The person whose desktop is shown. False while nobody is signed in.
// Login's root-owned files are read by libr5admin.so.
static bool
r5_shown_person(uid_t* _uid, gid_t* _gid)
{
	BString login;
	if (r5_admin_active_session(login) != B_OK)
		return false;

	struct passwd* pwd = getpwnam(login.String());
	if (pwd == NULL || pwd->pw_uid < 1000)
		return false;
	*_uid = pwd->pw_uid;
	*_gid = pwd->pw_gid;
	return true;
}


// The uids of everyone who is signed in (shown or hidden).
static int32
r5_signed_in_people(uid_t* uids, int32 maxCount)
{
	BStringList logins;
	r5_admin_signed_in_sessions(logins);
	int32 count = 0;
	for (int32 i = 0; count < maxCount && i < logins.CountStrings(); i++) {
		struct passwd* pwd = getpwnam(logins.StringAt(i).String());
		if (pwd != NULL && pwd->pw_uid >= 1000)
			uids[count++] = pwd->pw_uid;
	}
	return count;
}


// True for an ISO 9660 or UDF volume: a CD, DVD or Blu-ray. Such a volume
// is read-only and cannot change owner, so it is mounted again to give it
// to another person (#5433).
static bool
r5_is_disc_volume(BPartition* partition)
{
	const char* type = partition->ContentType();
	return type != NULL && (strcasecmp(type, kPartitionTypeISO9660) == 0
		|| strcasecmp(type, kPartitionTypeUDF) == 0);
}


// True for a FAT, exFAT, ISO 9660 or UDF volume on a USB stick, a memory
// card, a disc in a drive or other removable media, but never one on the
// disk R5 started from (an install stick's own EFI partition stays root's,
// and so does the DVD R5 started from).
static bool
r5_is_personal_volume(BPartition* partition)
{
	// The content type is the file system module's pretty name. The exFAT
	// module calls itself "ExFAT File System", kPartitionTypeEXFAT says
	// "exFAT File System": compare without case.
	const char* type = partition->ContentType();
	if (type == NULL
		|| (strcasecmp(type, kPartitionTypeFAT12) != 0
			&& strcasecmp(type, kPartitionTypeFAT16) != 0
			&& strcasecmp(type, kPartitionTypeFAT32) != 0
			&& strcasecmp(type, kPartitionTypeEXFAT) != 0
			&& !r5_is_disc_volume(partition))) {
		return false;
	}

	// A USB stick, a memory card or removable media, not the start disk
	// (libr5storage, the same rule recovery uses for its copy targets).
	return r5_is_external_disk(partition->Device());
}


// File systems R5 writes without asking first (#4667): FAT, and exFAT
// since R5's own driver writes it (#4655, tested with fsck and power cuts).
// The content type is the module's pretty name; compare without case, as
// r5_is_personal_volume() does.
static bool
r5_writes_without_question(const char* type)
{
	return type != NULL
		&& (strcasecmp(type, kPartitionTypeFAT12) == 0
			|| strcasecmp(type, kPartitionTypeFAT16) == 0
			|| strcasecmp(type, kPartitionTypeFAT32) == 0
			|| strcasecmp(type, kPartitionTypeEXFAT) == 0);
}


// Mount parameters that give a personal volume to the person on screen.
// A disc while nobody is shown (Sign in) goes to root, so it never keeps
// the owners, modes and setuid bits written on it (#5433); it is mounted
// again for the person who signs in.
static void
r5_owner_parameters(BPartition* partition, BString& parameters)
{
	parameters.Truncate(0);
	if (!r5_is_personal_volume(partition))
		return;
	uid_t uid;
	gid_t gid;
	if (!r5_shown_person(&uid, &gid)) {
		if (!r5_is_disc_volume(partition))
			return;
		uid = 0;
		gid = 0;
	}
	parameters.SetToFormat("uid %" B_PRIu32 " gid %" B_PRIu32,
		(uint32)uid, (uint32)gid);
}


// True for a Windows volume while R5 runs from its installation medium
// (r5_is_live_medium()). Owner, 8 Dec 2026: on the medium such a volume is
// only ever mounted read-only, so trying R5 or installing it next to
// Windows never writes to Windows. An installed R5 is unchanged. Windows'
// volumes are NTFS, and FAT or exFAT (its EFI system partition included)
// on a disk that holds Windows (installer audit M4); the Storage Kit's disk
// checks decide that (r5_is_windows_volume(), libr5storage.so).
static bool
r5_read_only_on_live_medium(const BPartition* partition)
{
	return r5_is_live_medium() && r5_is_windows_volume(partition);
}


// Every mount of the mount_server goes through here: the automatic ones at
// start and when a disk appears, the restore of an earlier mount, and a
// mount by hand from the Mount menu.
static status_t
r5_mount_partition(BPartition* partition, uint32 mountFlags)
{
	// The recovery partition is never mounted by the mount_server, however
	// the mount was asked for (an automatic one, the restore of an archived
	// mount, the Mount menu): installer and recovery audit A7. In recovery
	// itself only external disks are mounted, for copying files; the
	// recovery app mounts the R5 volume read-only on its own.
	if (r5_is_recovery_partition_type(partition->Type())
		|| (r5_is_recovery_system()
			&& !r5_is_external_disk(partition->Device()))) {
		syslog(LOG_INFO, "mount_server: %s is not mounted here",
			partition->ContentName().String());
		return B_NOT_ALLOWED;
	}
	// A disk image a person opened is mounted only for that person, by
	// DiskImages (#4977): not by Mount all, a restore or the Mount menu,
	// which would mount it without its owner.
	DiskImages* images = DiskImages::Default();
	if (images != NULL && partition->Device() != NULL
		&& images->IsImageDevice(partition->Device()->ID())) {
		syslog(LOG_INFO, "mount_server: %s is a disk image of a person",
			partition->ContentName().String());
		return B_NOT_ALLOWED;
	}
	if ((mountFlags & B_MOUNT_READ_ONLY) == 0
		&& r5_read_only_on_live_medium(partition)) {
		syslog(LOG_INFO, "mount_server: %s is mounted read-only on the "
			"installation medium", partition->ContentName().String());
		mountFlags |= B_MOUNT_READ_ONLY;
	}
	BString parameters;
	r5_owner_parameters(partition, parameters);
	return partition->Mount(NULL, mountFlags,
		parameters.IsEmpty() ? NULL : parameters.String());
}


// Whether "sender" may have the mount server do "request" (root services
// audit R11). Mount all and the settings change what happens to every disk:
// an administrator's Yes (r5_admin_sender_elevated()). So does mounting or
// unmounting a disk, but for the person whose desktop is shown with a USB
// stick or memory card (r5_is_personal_volume()), and a volume of theirs:
// one whose root folder they own (a stick mounted for them, a network share
// of theirs).
static status_t
r5_check_volume_request(const BMessage* request,
	const r5_admin_sender& sender)
{
	if (r5_admin_sender_elevated(sender))
		return B_OK;
	if (request->what != kMountVolume && request->what != kUnmountVolume)
		return B_NOT_ALLOWED;

	uid_t uid;
	gid_t gid;
	if (!r5_shown_person(&uid, &gid) || uid != sender.uid)
		return B_NOT_ALLOWED;

	int32 id;
	if (request->FindInt32("id", &id) == B_OK) {
		BDiskDeviceRoster roster;
		BDiskDevice device;
		BPartition* partition;
		if (roster.GetPartitionWithID(id, &device, &partition) != B_OK)
			return B_ENTRY_NOT_FOUND;
		if (!r5_is_personal_volume(partition))
			return B_NOT_ALLOWED;
		if (request->what == kMountVolume || !partition->IsMounted())
			return B_OK;

		BPath mountPoint;
		struct stat st;
		if (partition->GetMountPoint(&mountPoint) != B_OK
			|| stat(mountPoint.Path(), &st) != 0) {
			return B_ENTRY_NOT_FOUND;
		}
		return st.st_uid == sender.uid ? B_OK : B_NOT_ALLOWED;
	}

	if (request->what != kUnmountVolume)
		return B_BAD_VALUE;
	int32 device;
	if (request->FindInt32("device_id", &device) != B_OK)
		return B_BAD_VALUE;
	BVolume volume(device);
	BDirectory root;
	struct stat st;
	if (volume.InitCheck() != B_OK || volume.GetRootDirectory(&root) != B_OK
		|| root.GetStat(&st) != B_OK) {
		return B_ENTRY_NOT_FOUND;
	}
	return st.st_uid == sender.uid ? B_OK : B_NOT_ALLOWED;
}


class R5OwnerVisitor : public BDiskDeviceVisitor {
public:
	R5OwnerVisitor(uid_t uid, gid_t gid, const uid_t* signedIn,
			int32 signedInCount)
		:
		fUid(uid),
		fGid(gid),
		fSignedIn(signedIn),
		fSignedInCount(signedInCount),
		fDiscCount(0)
	{
	}

	virtual bool Visit(BDiskDevice* device)
	{
		return Visit(device, 0);
	}

	virtual bool Visit(BPartition* partition, int32 level)
	{
		if (!partition->IsMounted() || !r5_is_personal_volume(partition))
			return false;

		BPath mountPoint;
		struct stat st;
		if (partition->GetMountPoint(&mountPoint) != B_OK
			|| stat(mountPoint.Path(), &st) != 0) {
			return false;
		}
		if (st.st_uid == fUid)
			return false;
		if (st.st_uid != 0) {
			for (int32 i = 0; i < fSignedInCount; i++) {
				if (fSignedIn[i] == st.st_uid)
					return false;
			}
		}

		// A disc cannot change owner: it is mounted again afterwards, out
		// of this visit (#5433).
		if (r5_is_disc_volume(partition)) {
			if (fDiscCount < kMaxDiscs)
				fDiscs[fDiscCount++] = partition->ID();
			return false;
		}

		if (chown(mountPoint.Path(), fUid, fGid) == 0) {
			syslog(LOG_INFO, "mount_server: %s now belongs to uid %" B_PRIu32,
				mountPoint.Path(), (uint32)fUid);
		} else {
			syslog(LOG_WARNING, "mount_server: could not hand %s to uid %"
				B_PRIu32 ": %s", mountPoint.Path(), (uint32)fUid,
				strerror(errno));
		}
		return false;
	}

	int32 CountDiscs() const
	{
		return fDiscCount;
	}

	partition_id DiscAt(int32 index) const
	{
		return fDiscs[index];
	}

private:
	static const int32 kMaxDiscs = 16;

	uid_t			fUid;
	gid_t			fGid;
	const uid_t*	fSignedIn;
	int32			fSignedInCount;
	partition_id	fDiscs[kMaxDiscs];
	int32			fDiscCount;
};
// SPDX-SnippetEnd


class MountVisitor : public BDiskDeviceVisitor {
public:
								MountVisitor(mount_mode normalMode,
									mount_mode removableMode,
									bool initialRescan, BMessage& previous,
									partition_id deviceID);
	virtual						~MountVisitor()
									{}

	virtual	bool				Visit(BDiskDevice* device);
	virtual	bool				Visit(BPartition* partition, int32 level);

private:
			bool				_WasPreviouslyMounted(const BPath& path,
									const BPartition* partition);

private:
			mount_mode			fNormalMode;
			mount_mode			fRemovableMode;
			bool				fInitialRescan;
			BMessage&			fPrevious;
			partition_id		fOnlyOnDeviceID;
};


class MountArchivedVisitor : public BDiskDeviceVisitor {
public:
								MountArchivedVisitor(
									const BDiskDeviceList& devices,
									const BMessage& archived);
	virtual						~MountArchivedVisitor();

	virtual	bool				Visit(BDiskDevice* device);
	virtual	bool				Visit(BPartition* partition, int32 level);

private:
		enum {
			MATCHES_VOLUME_NAME	= (1 << 0),
			MATCHES_DEVICE_NAME	= (1 << 1),
			MATCHES_FS_NAME		= (1 << 2),
			MATCHES_BLOCK_SIZE	= (1 << 3),
			MATCHES_CAPACITY	= (1 << 4),
		};

			int					_Score(BPartition* partition);

private:
			const BDiskDeviceList& fDevices;
			const BMessage&		fArchived;
			int					fBestScore;
			partition_id		fBestID;
};


static bool
BootedInSafeMode()
{
	const char* safeMode = getenv("SAFEMODE");
	return safeMode != NULL && strcmp(safeMode, "yes") == 0;
}


class ArchiveVisitor : public BDiskDeviceVisitor {
public:
								ArchiveVisitor(BMessage& message);
	virtual						~ArchiveVisitor();

	virtual	bool				Visit(BDiskDevice* device);
	virtual	bool				Visit(BPartition* partition, int32 level);

private:
			BMessage&			fMessage;
};


// #pragma mark - MountVisitor


MountVisitor::MountVisitor(mount_mode normalMode, mount_mode removableMode,
		bool initialRescan, BMessage& previous, partition_id deviceID)
	:
	fNormalMode(normalMode),
	fRemovableMode(removableMode),
	fInitialRescan(initialRescan),
	fPrevious(previous),
	fOnlyOnDeviceID(deviceID)
{
}


bool
MountVisitor::Visit(BDiskDevice* device)
{
	return Visit(device, 0);
}


bool
MountVisitor::Visit(BPartition* partition, int32 level)
{
	if (fOnlyOnDeviceID >= 0) {
		// only mount partitions on the given device id
		// or if the partition ID is already matched
		BPartition* device = partition;
		while (device->Parent() != NULL) {
			if (device->ID() == fOnlyOnDeviceID) {
				// we are happy
				break;
			}
			device = device->Parent();
		}
		if (device->ID() != fOnlyOnDeviceID)
			return false;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: a USB hard disk or SSD says its media is fixed; it is plugged in
	// like a stick, so it follows the removable setting (audit A6). In
	// recovery and on the installation medium also at the start: a drive
	// that was already connected is there to copy files or a log to.
	mount_mode mode = (!fInitialRescan || r5_is_recovery_system()
				|| r5_is_live_medium())
			&& (partition->Device()->IsRemovableMedia()
				|| r5_is_external_disk(partition->Device()))
		? fRemovableMode : fNormalMode;
	// SPDX-SnippetEnd
	if (mode == kNoVolumes || partition->IsMounted()
		|| !partition->ContainsFileSystem()) {
		return false;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: the recovery partition is never mounted here (INSTALLER.md,
	// section 16). Only the update service mounts it, for a refresh.
	if (r5_is_recovery_partition_type(partition->Type()))
		return false;
	// In recovery itself only external disks are mounted, for copying
	// files, also a USB disk that says it is fixed (audit A6); the recovery
	// app mounts the R5 volume read-only on its own.
	if (r5_is_recovery_system() && !r5_is_external_disk(partition->Device()))
		return false;
	// SPDX-SnippetEnd

	BPath path;
	if (partition->GetPath(&path) != B_OK)
		return false;

	if (mode == kRestorePreviousVolumes) {
		// mount all volumes that were stored in the settings file
		if (!_WasPreviouslyMounted(path, partition))
			return false;
	} else if (mode == kOnlyBFSVolumes) {
		if (partition->ContentType() == NULL
			|| strcmp(partition->ContentType(), kPartitionTypeBFS))
			return false;
	}

	uint32 mountFlags;
	if (!fInitialRescan) {
		// Ask the user about mount flags if this is not the
		// initial scan.
		if (!AutoMounter::_SuggestMountFlags(partition, &mountFlags))
			return false;
	} else {
		BString mountFlagsKey(path.Path());
		mountFlagsKey << kMountFlagsKeyExtension;
		if (fPrevious.FindInt32(mountFlagsKey.String(),
				(int32*)&mountFlags) < B_OK) {
			mountFlags = 0;
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (r5_mount_partition(partition, mountFlags) != B_OK) {
	// SPDX-SnippetEnd
		// TODO: Error to syslog
	}
	return false;
}


bool
MountVisitor::_WasPreviouslyMounted(const BPath& path,
	const BPartition* partition)
{
	// We only check the legacy config data here; the current method
	// is implemented in ArchivedVolumeVisitor -- this can be removed
	// some day.
	BString volumeName;
	if (fPrevious.FindString(path.Path(), &volumeName) != B_OK
		|| volumeName != partition->ContentName())
		return false;

	return true;
}


// #pragma mark - MountArchivedVisitor


MountArchivedVisitor::MountArchivedVisitor(const BDiskDeviceList& devices,
		const BMessage& archived)
	:
	fDevices(devices),
	fArchived(archived),
	fBestScore(-1),
	fBestID(-1)
{
}


MountArchivedVisitor::~MountArchivedVisitor()
{
	// At least these fields, plus one other besides, must match for us to auto-mount.
	const int requiredMatches = MATCHES_FS_NAME | MATCHES_CAPACITY | MATCHES_BLOCK_SIZE;
	if ((fBestScore & requiredMatches) != requiredMatches)
		return;
	if ((fBestScore & ~requiredMatches) == 0)
		return;

	uint32 mountFlags = fArchived.GetUInt32("mountFlags", 0);
	BPartition* partition = fDevices.PartitionWithID(fBestID);
	if (partition != NULL)
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		r5_mount_partition(partition, mountFlags);
		// SPDX-SnippetEnd
}


bool
MountArchivedVisitor::Visit(BDiskDevice* device)
{
	return Visit(device, 0);
}


bool
MountArchivedVisitor::Visit(BPartition* partition, int32 level)
{
	if (partition->IsMounted() || !partition->ContainsFileSystem())
		return false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: an archived mount never brings the recovery partition back
	// (audit A7); r5_mount_partition() refuses it as well.
	if (r5_is_recovery_partition_type(partition->Type()))
		return false;
	// SPDX-SnippetEnd

	int score = _Score(partition);
	if (score > fBestScore) {
		fBestScore = score;
		fBestID = partition->ID();
	}

	return false;
}


int
MountArchivedVisitor::_Score(BPartition* partition)
{
	BPath path;
	if (partition->GetPath(&path) != B_OK)
		return 0;

	int score = 0;

	BString volumeName = fArchived.GetString("volumeName");
	if (volumeName == partition->ContentName())
		score |= MATCHES_VOLUME_NAME;

	BString deviceName = fArchived.GetString("deviceName");
	if (deviceName == path.Path())
		score |= MATCHES_DEVICE_NAME;

	BString fsName = fArchived.FindString("fsName");
	if (fsName == partition->ContentType())
		score |= MATCHES_FS_NAME;

	int64 capacity = fArchived.GetInt64("capacity", 0);
	if (capacity == partition->ContentSize())
		score |= MATCHES_CAPACITY;

	uint32 blockSize = fArchived.GetUInt32("blockSize", 0);
	if (blockSize == partition->BlockSize())
		score |= MATCHES_BLOCK_SIZE;

	return score;
}


// #pragma mark - ArchiveVisitor


ArchiveVisitor::ArchiveVisitor(BMessage& message)
	:
	fMessage(message)
{
}


ArchiveVisitor::~ArchiveVisitor()
{
}


bool
ArchiveVisitor::Visit(BDiskDevice* device)
{
	return Visit(device, 0);
}


bool
ArchiveVisitor::Visit(BPartition* partition, int32 level)
{
	if (!partition->ContainsFileSystem())
		return false;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: the recovery partition is not remembered for the next start
	// (audit A7).
	if (r5_is_recovery_partition_type(partition->Type()))
		return false;
	// SPDX-SnippetEnd

	BPath path;
	if (partition->GetPath(&path) != B_OK)
		return false;

	BMessage info;
	info.AddUInt32("blockSize", partition->BlockSize());
	info.AddInt64("capacity", partition->ContentSize());
	info.AddString("deviceName", path.Path());
	info.AddString("volumeName", partition->ContentName());
	info.AddString("fsName", partition->ContentType());
	BVolume volume;
	partition->GetVolume(&volume);
	fs_info fsInfo;
	if (fs_stat_dev(volume.Device(), &fsInfo) == 0) {
		if ((fsInfo.flags & B_FS_IS_READONLY) != 0)
			info.AddUInt32("mountFlags", B_MOUNT_READ_ONLY);
		else
			info.AddUInt32("mountFlags", 0);
	}

	fMessage.AddMessage("info", &info);
	return false;
}


// #pragma mark -


AutoMounter::AutoMounter()
	:
	BServer(kMountServerSignature, false, NULL),
	fNormalMode(kRestorePreviousVolumes),
	fRemovableMode(kAllVolumes),
	fEjectWhenUnmounting(true),
	fNetworkShares(NULL)
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	,
	fArchiveMounts(NULL),
	fDiskImages(NULL),
	fAdminPort(-1),
	fImageRetryPending(false),
	fImageRetryDelay(kR5FirstImageDelay)
	// SPDX-SnippetEnd
{
	set_thread_priority(Thread(), B_LOW_PRIORITY);

	if (!BootedInSafeMode()) {
		_ReadSettings();

		fNetworkShares = new(std::nothrow) NetworkShares;
		if (fNetworkShares != NULL && fNetworkShares->Init() != B_OK) {
			delete fNetworkShares;
			fNetworkShares = NULL;
		}
	} else {
		// defeat automounter in safe mode, don't even care about the settings
		fNormalMode = kNoVolumes;
		fRemovableMode = kNoVolumes;
	}

	BDiskDeviceRoster().StartWatching(this,
		B_DEVICE_REQUEST_DEVICE | B_DEVICE_REQUEST_DEVICE_LIST);
	BLaunchRoster().RegisterEvent(this, kInitialMountEvent, B_STICKY_EVENT);
}


AutoMounter::~AutoMounter()
{
	BLaunchRoster().UnregisterEvent(this, kInitialMountEvent);
	BDiskDeviceRoster().StopWatching(this);
	stop_watching_network(this);

	delete fNetworkShares;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fAdminPort >= 0)
		r5_admin_port_stop(fAdminPort);
	delete fArchiveMounts;
	delete fDiskImages;
	// SPDX-SnippetEnd
}


void
AutoMounter::ReadyToRun()
{
	// Do initial scan
	_MountVolumes(fNormalMode, fRemovableMode, true);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Installer audit C1: CD and DVD drives belong to the shown person.
	r5_admin_assign_seat_devices();
	// SPDX-SnippetEnd
	BLaunchRoster().NotifyEvent(this, kInitialMountEvent);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Follow Sign in, Switch user and Log out, so a USB stick goes to the
	// person on screen (see r5_is_personal_volume()).
	_WatchSessions();
	_UpdateVolumeOwners();

	// Archives as read-only folders (archivefs), and since 9 Dec 2026 every
	// mount, unmount and network share request (root services audit R11):
	// they come on the admin port, where the kernel names who asks.
	fArchiveMounts = new(std::nothrow) ArchiveMounts;
	// Disk images (.iso) a person opens, as a USB stick of theirs (#4977).
	fDiskImages = new(std::nothrow) DiskImages;
	if (r5_admin_port_start("mount_server admin", &_AdminRequest, this,
			&fAdminPort) != B_OK) {
		fAdminPort = -1;
	}
	// SPDX-SnippetEnd

	// The shares do not hold up anyone: they are mounted when they can be,
	// which is not before there is a network.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// And not before their person is signed in, see _UpdateVolumeOwners().
	// SPDX-SnippetEnd
	if (fNetworkShares != NULL) {
		start_watching_network(B_WATCH_NETWORK_INTERFACE_CHANGES
			| B_WATCH_NETWORK_LINK_CHANGES, this);
	}
}


void
AutoMounter::MessageReceived(BMessage* message)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fAdminPort >= 0 && r5_admin_port_reply(message, fAdminPort))
		return;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The shares are only asked for on the admin port (_AdminRequest()).
	// What is done for a person who asked there was checked there, and then
	// posted here, marked as this server's own (root services audit R11).
	switch (message->what) {
		case kMountVolume:
		case kUnmountVolume:
		case kSetAutomounterParams:
		case kMountAllNow:
			if (!r5_admin_is_local(message)) {
				syslog(LOG_NOTICE, "mount_server: a mount request that did "
					"not come on the admin port is ignored");
				return;
			}
			break;
	}
	// SPDX-SnippetEnd

	switch (message->what) {
		case B_NETWORK_MONITOR:
			if (fNetworkShares != NULL)
				fNetworkShares->NetworkChanged();
			break;

		case kMountVolume:
			_MountVolume(message);
			break;

		case kUnmountVolume:
			_UnmountAndEjectVolume(message);
			break;

		case kSetAutomounterParams:
		{
			bool rescanNow = false;
			message->FindBool("rescanNow", &rescanNow);

			_UpdateSettingsFromMessage(message);
			_GetSettings(&fSettings);
			_WriteSettings();

			if (rescanNow)
				_MountVolumes(fNormalMode, fRemovableMode);
			break;
		}

		case kGetAutomounterParams:
		{
			BMessage reply;
			_GetSettings(&reply);
			message->SendReply(&reply);
			break;
		}

		case kMountAllNow:
			_MountVolumes(kAllVolumes, kAllVolumes);
			break;

		case B_DEVICE_UPDATE:
			int32 event;
			if (message->FindInt32("event", &event) != B_OK
				|| (event != B_DEVICE_MEDIA_CHANGED
					&& event != B_DEVICE_ADDED))
				break;

			partition_id deviceID;
			if (message->FindInt32("id", &deviceID) != B_OK)
				break;

			_MountVolumes(kNoVolumes, fRemovableMode, false, deviceID);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Installer audit C1: a new CD or DVD drive goes to the person
			// whose desktop is shown, as at a sign-in.
			if (event == B_DEVICE_ADDED)
				r5_admin_assign_seat_devices();
			// SPDX-SnippetEnd
			break;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case B_NODE_MONITOR:
		{
			// Login rewrites the session file in place (stat changed) or
			// creates, removes and renames the two session files (entry
			// events in the settings folder). Other files there are ignored.
			int32 opcode = message->GetInt32("opcode", -1);
			if (opcode != B_STAT_CHANGED) {
				const char* name = message->GetString("name", NULL);
				const char* fromName = message->GetString("from name", NULL);
				bool ours = name == NULL
					|| strcmp(name, kR5SessionName) == 0
					|| strcmp(name, kR5SessionsName) == 0
					|| (fromName != NULL
						&& (strcmp(fromName, kR5SessionName) == 0
							|| strcmp(fromName, kR5SessionsName) == 0));
				if (!ours)
					break;
				_WatchSessions();
			}
			// Login writes the file in two steps (truncate, then the name):
			// look once it is done.
			BMessage update(kMsgR5UpdateOwners);
			BMessageRunner::StartSending(this, &update, 500000, 1);
			break;
		}

		case kMsgR5UpdateOwners:
			_UpdateVolumeOwners();
			break;

		case kMsgR5ReleaseImages:
		{
			fImageRetryPending = false;
			uid_t signedIn[kR5MaxSignedIn + 1];
			int32 people;
			if (_SignedIn(signedIn, people))
				_ReleaseDiskImages(signedIn, people);
			else
				_RetryDiskImages();
			break;
		}
		// SPDX-SnippetEnd

#if 0
		case B_NODE_MONITOR:
		{
			int32 opcode;
			if (message->FindInt32("opcode", &opcode) != B_OK)
				break;

			switch (opcode) {
				//	The name of a mount point has changed
				case B_ENTRY_MOVED: {
					WRITELOG(("*** Received Mount Point Renamed Notification"));

					const char *newName;
					if (message->FindString("name", &newName) != B_OK) {
						WRITELOG(("ERROR: Couldn't find name field in update "
							"message"));
						PRINT_OBJECT(*message);
						break ;
					}

					//
					// When the node monitor reports a move, it gives the
					// parent device and inode that moved.  The problem is
					// that  the inode is the inode of root *in* the filesystem,
					// which is generally always the same number for every
					// filesystem of a type.
					//
					// What we'd really like is the device that the moved
					// volume is mounted on.  Find this by using the
					// *new* name and directory, and then stat()ing that to
					// find the device.
					//
					dev_t parentDevice;
					if (message->FindInt32("device", &parentDevice) != B_OK) {
						WRITELOG(("ERROR: Couldn't find 'device' field in "
							"update message"));
						PRINT_OBJECT(*message);
						break;
					}

					ino_t toDirectory;
					if (message->FindInt64("to directory", &toDirectory)
						!= B_OK) {
						WRITELOG(("ERROR: Couldn't find 'to directory' field "
							"in update message"));
						PRINT_OBJECT(*message);
						break;
					}

					entry_ref root_entry(parentDevice, toDirectory, newName);

					BNode entryNode(&root_entry);
					if (entryNode.InitCheck() != B_OK) {
						WRITELOG(("ERROR: Couldn't create mount point entry "
							"node: %s/n", strerror(entryNode.InitCheck())));
						break;
					}

					node_ref mountPointNode;
					if (entryNode.GetNodeRef(&mountPointNode) != B_OK) {
						WRITELOG(("ERROR: Couldn't get node ref for new mount "
							"point"));
						break;
					}

					WRITELOG(("Attempt to rename device %li to %s",
						mountPointNode.device, newName));

					Partition *partition = FindPartition(mountPointNode.device);
					if (partition != NULL) {
						WRITELOG(("Found device, changing name."));

						BVolume mountVolume(partition->VolumeDeviceID());
						BDirectory mountDir;
						mountVolume.GetRootDirectory(&mountDir);
						BPath dirPath(&mountDir, 0);

						partition->SetMountedAt(dirPath.Path());
						partition->SetVolumeName(newName);
						break;
					} else {
						WRITELOG(("ERROR: Device %li does not appear to be "
							"present", mountPointNode.device));
					}
				}
			}
			break;
		}
#endif

		default:
			BLooper::MessageReceived(message);
			break;
	}
}


bool
AutoMounter::QuitRequested()
{
	if (!BootedInSafeMode()) {
		// Don't write out settings in safe mode - this would overwrite the
		// normal, non-safe mode settings.
		_WriteSettings();
	}

	return true;
}


// #pragma mark - private methods


void
AutoMounter::_MountVolumes(mount_mode normal, mount_mode removable,
	bool initialRescan, partition_id deviceID)
{
	if (normal == kNoVolumes && removable == kNoVolumes)
		return;

	BDiskDeviceList devices;
	status_t status = devices.Fetch();
	if (status != B_OK)
		return;

	if (normal == kRestorePreviousVolumes) {
		BMessage archived;
		for (int32 index = 0;
				fSettings.FindMessage("info", index, &archived) == B_OK;
				index++) {
			MountArchivedVisitor visitor(devices, archived);
			devices.VisitEachPartition(&visitor);
		}
	}

	MountVisitor visitor(normal, removable, initialRescan, fSettings, deviceID);
	devices.VisitEachPartition(&visitor);
}


void
AutoMounter::_MountVolume(const BMessage* message)
{
	int32 id;
	if (message->FindInt32("id", &id) != B_OK)
		return;

	BDiskDeviceRoster roster;
	BPartition *partition;
	BDiskDevice device;
	if (roster.GetPartitionWithID(id, &device, &partition) != B_OK)
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A mount on request skips the recovery partition too, like the
	// automatic mounts in MountVisitor::Visit() (INSTALLER.md, section 16).
	if (r5_is_recovery_partition_type(partition->Type())) {
		syslog(LOG_INFO, "mount_server: the recovery partition is not "
			"mounted");
		return;
	}
	// SPDX-SnippetEnd

	uint32 mountFlags;
	if (!_SuggestMountFlags(partition, &mountFlags))
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = r5_mount_partition(partition, mountFlags);
	// SPDX-SnippetEnd
	if (status < B_OK && InitGUIContext() == B_OK) {
		char text[512];
		snprintf(text, sizeof(text),
			B_TRANSLATE("Error mounting volume:\n\n%s"), strerror(status));
		BAlert* alert = new BAlert(B_TRANSLATE("Mount error"), text,
			B_TRANSLATE("OK"));
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
AutoMounter::_WatchSessions()
{
	node_ref ref;
	BNode directory(kR5SettingsDirectory);
	if (directory.GetNodeRef(&ref) == B_OK)
		watch_node(&ref, B_WATCH_DIRECTORY, this);

	BString path;
	path.SetToFormat("%s/%s", kR5SettingsDirectory, kR5SessionName);
	BNode session(path.String());
	if (session.GetNodeRef(&ref) == B_OK)
		watch_node(&ref, B_WATCH_STAT, this);
}


// Who is signed in, the person shown too. The array has room for
// kR5MaxSignedIn + 1. False when the list could not be read.
bool
AutoMounter::_SignedIn(uid_t* signedIn, int32& _count)
{
	_count = r5_signed_in_people(signedIn, kR5MaxSignedIn);
	uid_t uid;
	gid_t gid;
	const bool shown = r5_shown_person(&uid, &gid);
	if (_count <= 0 && shown)
		return false;
	if (_count < 0)
		_count = 0;
	if (shown)
		signedIn[_count++] = uid;
	return true;
}


void
AutoMounter::_ReleaseDiskImages(const uid_t* signedIn, int32 count)
{
	if (fDiskImages == NULL)
		return;
	if (fDiskImages->KeepSignedIn(signedIn, count))
		_RetryDiskImages();
	else
		fImageRetryDelay = kR5FirstImageDelay;
}


// A program that was started from an image can run on for a while after its
// owner logged out. This looper does not wait for it.
void
AutoMounter::_RetryDiskImages()
{
	if (fImageRetryPending)
		return;
	BMessage retry(kMsgR5ReleaseImages);
	if (BMessageRunner::StartSending(this, &retry, fImageRetryDelay, 1)
			!= B_OK) {
		return;
	}
	fImageRetryPending = true;
	fImageRetryDelay = min_c(fImageRetryDelay * 2, kR5MaxImageDelay);
}


void
AutoMounter::_UpdateVolumeOwners()
{
	uid_t signedIn[kR5MaxSignedIn + 1];
	int32 count = r5_signed_in_people(signedIn, kR5MaxSignedIn);
	uid_t uid;
	gid_t gid;
	bool shown = r5_shown_person(&uid, &gid);

	// A disk image whose volume was unmounted elsewhere (DriveSetup, a
	// script) is unregistered, and one whose owner logged out is unmounted
	// and unregistered (#4977), also when nobody is shown (Sign in). The
	// person shown is always signed in; nobody signed in while someone is
	// shown is a list that could not be read, and then nothing is done.
	// The network shares follow the same list (#5151).
	if (fDiskImages != NULL)
		fDiskImages->CleanUp();
	if (count > 0 || !shown) {
		int32 people = count;
		if (shown)
			signedIn[people++] = uid;
		_ReleaseDiskImages(signedIn, people);
		if (fNetworkShares != NULL)
			fNetworkShares->SetSignedIn(signedIn, people);
	}

	if (!shown)
		return;

	R5OwnerVisitor visitor(uid, gid, signedIn, count);
	BDiskDeviceRoster roster;
	roster.VisitEachMountedPartition(&visitor);

	// A disc of root (mounted at Sign in) or of someone who logged out is
	// mounted again for the person shown (#5433). A disc still in use stays
	// as it is.
	for (int32 i = 0; i < visitor.CountDiscs(); i++) {
		BDiskDevice device;
		BPartition* partition;
		if (roster.GetPartitionWithID(visitor.DiscAt(i), &device,
				&partition) != B_OK || !partition->IsMounted()) {
			continue;
		}
		BString name(partition->ContentName());
		status_t status = partition->Unmount();
		if (status == B_OK)
			status = r5_mount_partition(partition, B_MOUNT_READ_ONLY);
		if (status == B_OK) {
			syslog(LOG_INFO, "mount_server: disc %s now belongs to uid %"
				B_PRIu32, name.String(), (uint32)uid);
		} else {
			syslog(LOG_WARNING, "mount_server: could not hand disc %s to uid %"
				B_PRIu32 ": %s", name.String(), (uint32)uid, strerror(status));
		}
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*static*/ void
AutoMounter::_AdminRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply, void* cookie)
{
	AutoMounter* self = (AutoMounter*)cookie;
	switch (request->what) {
		case kMountVolume:
		case kUnmountVolume:
		case kMountAllNow:
		case kSetAutomounterParams:
		{
			// Checked here, done by the looper, which may have to ask on
			// the screen first: the answer only says that it was taken.
			status_t status = r5_check_volume_request(request, sender);
			if (status == B_OK) {
				BMessage message(*request);
				status = r5_admin_mark_local(&message);
				if (status == B_OK)
					status = self->PostMessage(&message);
			}
			if (status != B_OK) {
				syslog(LOG_NOTICE, "mount_server: request '%.4s' of uid %"
					B_PRIu32 ": %s", (const char*)&request->what,
					(uint32)sender.uid, strerror(status));
			}
			reply->AddInt32("error", status);
			return;
		}

		case kGetAutomounterParams:
		{
			// The looper may be waiting for an answer on the screen; this
			// thread is not to wait with it.
			if (self->LockWithTimeout(500000) != B_OK) {
				reply->AddInt32("error", B_BUSY);
				return;
			}
			self->_GetSettings(reply);
			self->Unlock();
			reply->AddInt32("error", B_OK);
			return;
		}

		case kGetNetworkShares:
		case kSetNetworkShare:
		case kRemoveNetworkShare:
		case kMountNetworkShare:
		case kUnmountNetworkShare:
		case kReleaseNetworkShares:
			if (self->fNetworkShares == NULL) {
				reply->AddInt32("error", B_NO_INIT);
				return;
			}
			self->fNetworkShares->HandleRequest(request, sender, reply);
			return;
	}

	if (request->what == kMountDiskImage) {
		if (self->fDiskImages == NULL)
			reply->AddInt32("error", B_NO_INIT);
		else
			self->fDiskImages->HandleRequest(request, sender, reply);
		return;
	}

	if (self->fArchiveMounts == NULL) {
		reply->AddInt32("error", B_NO_INIT);
		return;
	}
	self->fArchiveMounts->HandleRequest(request, sender, reply);
}
// SPDX-SnippetEnd


bool
AutoMounter::_SuggestForceUnmount(const char* name, status_t error)
{
	if (InitGUIContext() != B_OK)
		return false;

	char text[1024];
	snprintf(text, sizeof(text),
		B_TRANSLATE("Could not unmount disk \"%s\":\n\t%s\n\n"
			"Should unmounting be forced?\n\n"
			"Note: If an application is currently writing to the volume, "
			"unmounting it now might result in loss of data.\n"),
		name, strerror(error));

	BAlert* alert = new BAlert(B_TRANSLATE("Force unmount"), text,
		B_TRANSLATE("Cancel"), B_TRANSLATE("Force unmount"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Only the person at the screen answers (root services audit R11).
	if (r5_admin_guard_alert(alert) != B_OK) {
		alert->Lock();
		alert->Quit();
		return false;
	}
	// SPDX-SnippetEnd
	int32 choice = alert->Go();

	return choice == 1;
}


void
AutoMounter::_ReportUnmountError(const char* name, status_t error)
{
	if (InitGUIContext() != B_OK)
		return;

	char text[512];
	snprintf(text, sizeof(text), B_TRANSLATE("Could not unmount disk "
		"\"%s\":\n\t%s"), name, strerror(error));

	BAlert* alert = new BAlert(B_TRANSLATE("Unmount error"), text,
		B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}


void
AutoMounter::_UnmountAndEjectVolume(BPartition* partition, BPath& mountPoint,
	const char* name)
{
	BDiskDevice deviceStorage;
	BDiskDevice* device;
	if (partition == NULL) {
		// Try to retrieve partition
		BDiskDeviceRoster().FindPartitionByMountPoint(mountPoint.Path(),
			&deviceStorage, &partition);
			device = &deviceStorage;
	} else {
		device = partition->Device();
	}

	status_t status;
	if (partition != NULL)
		status = partition->Unmount();
	else
		status = fs_unmount_volume(mountPoint.Path(), 0);

	if (status != B_OK) {
		if (!_SuggestForceUnmount(name, status))
			return;

		if (partition != NULL)
			status = partition->Unmount(B_FORCE_UNMOUNT);
		else
			status = fs_unmount_volume(mountPoint.Path(), B_FORCE_UNMOUNT);
	}

	if (status != B_OK) {
		_ReportUnmountError(name, status);
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A disk image a person opened (#4977) is not ejected: it is
	// unregistered below, once its mount point is gone.
	partition_id imageDevice = -1;
	if (fDiskImages != NULL && partition != NULL && device != NULL
		&& fDiskImages->IsImageDevice(device->ID())) {
		imageDevice = device->ID();
	}
	if (fEjectWhenUnmounting && partition != NULL && imageDevice < 0) {
	// SPDX-SnippetEnd
		// eject device if it doesn't have any mounted partitions left
		class IsMountedVisitor : public BDiskDeviceVisitor {
		public:
			IsMountedVisitor()
				:
				fHasMounted(false)
			{
			}

			virtual bool Visit(BDiskDevice* device)
			{
				return Visit(device, 0);
			}

			virtual bool Visit(BPartition* partition, int32 level)
			{
				if (partition->IsMounted()) {
					fHasMounted = true;
					return true;
				}

				return false;
			}

			bool HasMountedPartitions() const
			{
				return fHasMounted;
			}

		private:
			bool	fHasMounted;
		} visitor;

		device->VisitEachDescendant(&visitor);

		if (!visitor.HasMountedPartitions())
			device->Eject();
	}

	// remove the directory if it's a directory in rootfs
	if (dev_for_path(mountPoint.Path()) == dev_for_path("/"))
		rmdir(mountPoint.Path());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (imageDevice >= 0)
		fDiskImages->Unmounted(imageDevice);
	// SPDX-SnippetEnd
}


void
AutoMounter::_UnmountAndEjectVolume(BMessage* message)
{
	int32 id;
	if (message->FindInt32("id", &id) == B_OK) {
		BDiskDeviceRoster roster;
		BPartition *partition;
		BDiskDevice device;
		if (roster.GetPartitionWithID(id, &device, &partition) != B_OK)
			return;

		BPath path;
		if (partition->GetMountPoint(&path) == B_OK)
			_UnmountAndEjectVolume(partition, path, partition->ContentName());
	} else {
		// see if we got a dev_t

		dev_t device;
		if (message->FindInt32("device_id", &device) != B_OK)
			return;

		if (fNetworkShares != NULL)
			fNetworkShares->VolumeUnmounted(device);

		BVolume volume(device);
		status_t status = volume.InitCheck();

		char name[B_FILE_NAME_LENGTH];
		if (status == B_OK)
			status = volume.GetName(name);
		if (status < B_OK)
			snprintf(name, sizeof(name), "device:%" B_PRIdDEV, device);

		BPath path;
		if (status == B_OK) {
			BDirectory mountPoint;
			status = volume.GetRootDirectory(&mountPoint);
			if (status == B_OK)
				status = path.SetTo(&mountPoint, ".");
		}

		if (status == B_OK)
			_UnmountAndEjectVolume(NULL, path, name);
	}
}


void
AutoMounter::_FromMode(mount_mode mode, bool& all, bool& bfs, bool& restore)
{
	all = bfs = restore = false;

	switch (mode) {
		case kAllVolumes:
			all = true;
			break;
		case kOnlyBFSVolumes:
			bfs = true;
			break;
		case kRestorePreviousVolumes:
			restore = true;
			break;

		default:
			break;
	}
}


mount_mode
AutoMounter::_ToMode(bool all, bool bfs, bool restore)
{
	if (all)
		return kAllVolumes;
	if (bfs)
		return kOnlyBFSVolumes;
	if (restore)
		return kRestorePreviousVolumes;

	return kNoVolumes;
}


void
AutoMounter::_ReadSettings()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// uid 0's settings folder, without following a link and only so much
	// (root services audit R19). No file yet is the defaults.
	BMallocIO file;
	if (r5_admin_read_home_file(NULL, kR5MountServerSettings, file,
			kR5MountServerSettingsLimit) != B_OK
		|| file.BufferLength() == 0) {
		return;
	}

	BMessage message('stng');
	status_t result = message.Unflatten(&file);
	if (result != B_OK) {
		PRINT(("error %s unflattening automounter settings\n",
			strerror(result)));
		return;
	}
	// SPDX-SnippetEnd

	// update flags and modes from the message
	_UpdateSettingsFromMessage(&message);
	// copy the previously mounted partitions
	fSettings = message;
}


void
AutoMounter::_WriteSettings()
{
	BMessage message('stng');
	_GetSettings(&message);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A new file renamed over the old one, without following a link (root
	// services audit R19).
	BMallocIO data;
	status_t result = message.Flatten(&data);
	if (result == B_OK) {
		result = r5_admin_replace_home_file(NULL, kR5MountServerSettings,
			data.Buffer(), data.BufferLength(), 0644);
	}
	if (result != B_OK)
		PRINT(("error writing automounter settings, %s\n", strerror(result)));
	// SPDX-SnippetEnd
}


void
AutoMounter::_UpdateSettingsFromMessage(BMessage* message)
{
	// auto mounter settings

	bool all, bfs, restore;
	if (message->FindBool("autoMountAll", &all) != B_OK)
		all = true;
	if (message->FindBool("autoMountAllBFS", &bfs) != B_OK)
		bfs = false;

	fRemovableMode = _ToMode(all, bfs, false);

	// initial mount settings

	if (message->FindBool("initialMountAll", &all) != B_OK)
		all = false;
	if (message->FindBool("initialMountAllBFS", &bfs) != B_OK)
		bfs = false;
	if (message->FindBool("initialMountRestore", &restore) != B_OK)
		restore = true;

	fNormalMode = _ToMode(all, bfs, restore);

	// eject settings
	bool eject;
	if (message->FindBool("ejectWhenUnmounting", &eject) == B_OK)
		fEjectWhenUnmounting = eject;
}


void
AutoMounter::_GetSettings(BMessage *message)
{
	message->MakeEmpty();

	bool all, bfs, restore;

	_FromMode(fNormalMode, all, bfs, restore);
	message->AddBool("initialMountAll", all);
	message->AddBool("initialMountAllBFS", bfs);
	message->AddBool("initialMountRestore", restore);

	_FromMode(fRemovableMode, all, bfs, restore);
	message->AddBool("autoMountAll", all);
	message->AddBool("autoMountAllBFS", bfs);

	message->AddBool("ejectWhenUnmounting", fEjectWhenUnmounting);

	// Save mounted volumes so we can optionally mount them on next
	// startup
	ArchiveVisitor visitor(*message);
	BDiskDeviceRoster().VisitEachMountedPartition(&visitor);
}


/*static*/ bool
AutoMounter::_SuggestMountFlags(const BPartition* partition, uint32* _flags)
{
	uint32 mountFlags = 0;

	bool askReadOnly = true;

	if (partition->ContentType() != NULL
		&& strcmp(partition->ContentType(), kPartitionTypeBFS) == 0) {
		askReadOnly = false;
	}

	BDiskSystem diskSystem;
	status_t status = partition->GetDiskSystem(&diskSystem);
	if (status == B_OK && !diskSystem.SupportsWriting())
		askReadOnly = false;

	if (partition->IsReadOnly())
		askReadOnly = false;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (r5_writes_without_question(partition->ContentType()))
		askReadOnly = false;

	// A Windows volume on the installation medium: read-only, without the
	// question (r5_mount_partition() makes it read-only in any case).
	if (askReadOnly && r5_read_only_on_live_medium(partition)) {
		mountFlags |= B_MOUNT_READ_ONLY;
		askReadOnly = false;
	}
	// In recovery an external disk is there to copy files to: read-write,
	// without the question, which a read-only answer would make useless
	// (audit A6). Recovery mounts nothing else (r5_mount_partition()).
	if (askReadOnly && r5_is_recovery_system()
		&& r5_is_external_disk(partition->Device())) {
		askReadOnly = false;
	}
	// SPDX-SnippetEnd

	if (askReadOnly && ((BServer*)be_app)->InitGUIContext() != B_OK) {
		// Mount read-only, just to be safe.
		mountFlags |= B_MOUNT_READ_ONLY;
		askReadOnly = false;
	}

	if (askReadOnly) {
		// Suggest to the user to mount read-only until Haiku is more mature.
		BString string;
		string.SetToFormat(B_TRANSLATE("Mounting volume '%s'\n\n"),
			partition->ContentName().String());

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// R5: the product's name, not Haiku's (AGENTS.md, "Name"; audit
		// A15). The reason names the real risk of the file system (#4667).
		// The drivers protect a volume themselves: NTFS mounts a Windows
		// that is hibernated or used Fast Startup read-only
		// (NTFS_MNT_MAY_RDONLY), ext2 refuses to write a volume with
		// read-only features it does not know (_UnsupportedReadOnlyFeatures()).
		const char* type = partition->ContentType();
		if (type != NULL && strcasecmp(type, "NT File System") == 0) {
			string << B_TRANSLATE("This is a Windows (NTFS) drive. When "
				"Windows is hibernated or used Fast Startup, R5 opens it "
				"read-only by itself. Writing to NTFS is still new in R5, so "
				"mount it read-only unless you need to change files on it.");
		} else if (type != NULL
			&& strcasecmp(type, "Linux Extended File System 2/3/4") == 0) {
			string << B_TRANSLATE("This is a Linux (ext2, ext3 or ext4) "
				"drive. R5 writes only the ext4 features it knows, and "
				"writing is still new in R5, so mount it read-only unless "
				"you need to change files on it.");
		} else {
			string << B_TRANSLATE("R5 cannot yet write to this file "
				"system as safely as to its own. It is recommended to "
				"mount it read-only, to prevent unintentional data loss.");
		}
		// SPDX-SnippetEnd

		BAlert* alert = new BAlert(B_TRANSLATE("Mount warning"),
			string.String(), B_TRANSLATE("Mount read/write"),
			B_TRANSLATE("Cancel"), B_TRANSLATE("Mount read-only"),
			B_WIDTH_FROM_WIDEST, B_WARNING_ALERT);
		alert->SetShortcut(1, B_ESCAPE);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Only the person at the screen answers (root services audit R11).
		if (r5_admin_guard_alert(alert) != B_OK) {
			alert->Lock();
			alert->Quit();
			return false;
		}
		// SPDX-SnippetEnd
		int32 choice = alert->Go();
		switch (choice) {
			case 0:
				break;
			case 1:
				return false;
			case 2:
				mountFlags |= B_MOUNT_READ_ONLY;
				break;
		}
	}

	*_flags = mountFlags;
	return true;
}


// #pragma mark -


int
main(int argc, char* argv[])
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (NetworkSharePassword::IsHelper(argc, argv))
		return NetworkSharePassword::RunHelper();
	// SPDX-SnippetEnd

	AutoMounter app;

	app.Run();
	return 0;
}


