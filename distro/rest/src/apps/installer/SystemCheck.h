/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef SYSTEM_CHECK_H
#define SYSTEM_CHECK_H


#include <DiskDeviceDefs.h>
#include <ObjectList.h>
#include <String.h>


class BDiskDevice;
class BMessage;
class BPartition;
class BStringList;


/*!	The checks of "Install next to Windows" (docs/design/INSTALLER.md,
	section 6 step 4, and the 23 Nov line under section 2). For one disk
	they report each other system on it and whether R5 may go next to it.

	Nothing is written. Partitions are read through their device files,
	opened read-only. With kSystemCheckMayMount an NTFS or EFI partition
	that is not mounted is mounted read-only for the time of the check and
	unmounted again, also when the check fails. A mount is a device update,
	so the window runs the check on a thread of its own, not in
	DiskList::Scan(), and keeps the answer per disk layout: the scan after
	the check's own mount finds it there and does not start it again.
*/


// What a partition holds, as bits of system_check_partition::flags.
enum {
	SYSTEM_CHECK_NTFS				= 1 << 0,
	SYSTEM_CHECK_WINDOWS_FOLDER		= 1 << 1,
		// NTFS with Windows/System32: this is Windows' own partition
	SYSTEM_CHECK_BITLOCKER			= 1 << 2,
		// the boot sector says "-FVE-FS-": encrypted, R5 never writes
	SYSTEM_CHECK_HIBERNATED			= 1 << 3,
		// hiberfil.sys starts with "hibr", "HIBR" or "RSTR": Windows is
		// hibernated, or Fast Startup kept its session
	SYSTEM_CHECK_CACHED_METADATA	= 1 << 4,
		// the NTFS journal's restart page is version 2.0: Windows kept
		// metadata for Fast Startup (also after a power cut)
	SYSTEM_CHECK_JOURNAL_NOT_CLEAN	= 1 << 5,
		// the NTFS journal was not closed: Windows did not shut down
	SYSTEM_CHECK_EXT				= 1 << 6,
		// ext2, ext3 or ext4 (Linux)
	SYSTEM_CHECK_BTRFS				= 1 << 7,
	SYSTEM_CHECK_SWAP				= 1 << 8,
		// Linux swap
	SYSTEM_CHECK_LUKS				= 1 << 9,
		// Linux disk encryption
	SYSTEM_CHECK_ESP				= 1 << 10,
		// the EFI system partition (start files)
	SYSTEM_CHECK_MICROSOFT_RESERVED	= 1 << 11,
	SYSTEM_CHECK_WINDOWS_RECOVERY	= 1 << 12,
	SYSTEM_CHECK_DYNAMIC_DISK		= 1 << 13,
		// Microsoft LDM ("dynamic disk"): R5 cannot change its layout
	SYSTEM_CHECK_OTHER_SYSTEM		= 1 << 14,
		// macOS, a BSD, ChromeOS, ... (by the partition type)
	SYSTEM_CHECK_READ_ERROR			= 1 << 15,
		// a read the checks need failed
	SYSTEM_CHECK_READ_ONLY			= 1 << 16,
	SYSTEM_CHECK_NOT_INSPECTED		= 1 << 17
		// an NTFS volume that could not be mounted read-only or whose
		// hiberfil.sys could not be read: hibernation, the Windows folder
		// and how full it is are unknown, so R5 does not touch it
};


// The answer for the whole disk. Only SYSTEM_CHECK_POSSIBLE lets the
// installer offer "Install next to ..."; every other one is a reason why
// not, in this order of importance (the first that applies is reported in
// Verdict(); all of them are in Reasons()).
enum system_check_verdict {
	SYSTEM_CHECK_POSSIBLE = 0,
	SYSTEM_CHECK_NO_OTHER_SYSTEM,
		// nothing to install next to: the card is not shown
	SYSTEM_CHECK_DISK_PROBLEM,
		// the disk reports an error or a read failed
	SYSTEM_CHECK_ENCRYPTED,
		// BitLocker (or LUKS on the partition R5 would take room from)
	SYSTEM_CHECK_NOT_SHUT_DOWN,
		// hibernated, Fast Startup, or the journal is not clean
	SYSTEM_CHECK_CANNOT_INSPECT,
		// an NTFS volume could not be looked into (SYSTEM_CHECK_NOT_INSPECTED):
		// it may be a hibernated Windows
	SYSTEM_CHECK_DYNAMIC,
		// a Microsoft dynamic disk
	SYSTEM_CHECK_DISK_READ_ONLY,
	SYSTEM_CHECK_NO_PARTITION_SLOT,
		// an MBR disk with four primary partitions
	SYSTEM_CHECK_NO_START_PARTITION,
		// a GPT disk without an EFI system partition
	SYSTEM_CHECK_SPACE_UNKNOWN,
		// how full the partition is could not be read
	SYSTEM_CHECK_CANNOT_SHRINK,
		// R5 cannot shrink this file system yet (only NTFS: ext4 and
		// btrfs need other tools, design section 14)
	SYSTEM_CHECK_TOO_LITTLE_ROOM
		// no place gives R5 its 20 GB and the other system its 20 GB extra
};


struct system_check_partition {
			partition_id		id;
			off_t				offset;
			off_t				size;
			off_t				used;
				// -1 when not known (not mounted and not mountable)
			uint32				flags;
			BString				contentType;
				// Haiku's content type, or what the raw check found
				// ("ext4", "btrfs", "Linux swap", "BitLocker", "LUKS")
			BString				volumeName;
			char				hiberHeader[5];
				// the first four bytes of hiberfil.sys, for the log
};


// One other operating system on the disk, named as the installer shows it
// (B8 of the design: "Windows", "Ubuntu"; an unknown start folder as it is).
struct system_check_system {
			BString				name;
			BString				espFolder;
				// the folder under EFI on the start partition, or empty
			partition_id		partition;
				// the partition it lives on, -1 when only its start files
				// were seen
			uint32				flags;
				// the flags of that partition
};


// One place R5 can take room from (P23): free space without a system, or
// a partition that is shrunk.
struct system_check_room {
			partition_id		source;
				// the partition that is shrunk, -1 for free space
			BString				systemName;
				// whose room it is ("Windows"), empty for free space
			off_t				offset;
			off_t				size;
				// of the free space or of the partition
			off_t				otherKeeps;
				// what the other system keeps: used + 20 GB (0 for free
				// space)
			off_t				r5Minimum;
				// 20 GB
			off_t				r5Maximum;
				// size - otherKeeps, rounded down to 1 MiB
			off_t				r5Suggested;
				// 64 GB, or r5Maximum when that is smaller
			bool				needsResize;
			system_check_verdict verdict;
				// SYSTEM_CHECK_POSSIBLE, or why this place is not usable
};


struct system_check_health {
			status_t			mediaStatus;
				// B_GET_MEDIA_STATUS of the device
			bool				readOnly;
			int32				readErrors;
			bool				smartAvailable;
				// false: R5 has no SMART or NVMe health log call yet
};


enum {
	kSystemCheckMayMount = 1 << 0
		// mount NTFS and EFI partitions read-only when they are not
		// mounted, to read the Windows folder, hiberfil.sys, the start
		// folders and how full they are
};


// The rules of 23 Nov 2026 (docs/design/INSTALLER.md, section 2).
extern const off_t kSystemCheckR5Minimum;		// 20 GB
extern const off_t kSystemCheckOtherExtra;		// 20 GB
extern const off_t kSystemCheckR5Suggested;	// 64 GB


class SystemCheck {
public:
								SystemCheck(partition_id disk,
									uint32 flags = kSystemCheckMayMount);
								~SystemCheck();

			status_t			InitCheck() const;
			partition_id		Disk() const
									{ return fDisk; }

			system_check_verdict Verdict() const
									{ return fVerdict; }
			uint32				Reasons() const
									{ return fReasons; }
									// 1 << verdict for each reason found

			int32				CountSystems() const;
			const system_check_system* SystemAt(int32 index) const;
			int32				CountPartitions() const;
			const system_check_partition* PartitionAt(int32 index) const;
			int32				CountRooms() const;
			const system_check_room* RoomAt(int32 index) const;
									// in the order of P23: free space
									// first, then the largest room
			const system_check_room* SuggestedRoom() const;
									// the room chosen in advance, or NULL
			const system_check_health& Health() const
									{ return fHealth; }

			BString				SystemNames() const;
									// "Windows", "Windows and Ubuntu",
									// "Windows, Ubuntu and Fedora" (P22)

			status_t			Archive(BMessage* into) const;
									// the whole answer as fields, for the
									// window (see the PR text)

private:
			status_t			_Run(BDiskDevice& device);
			void				_CheckPartition(BPartition* partition);
			void				_CheckEsp(BPartition* partition);
			void				_AddSystem(const char* name,
									const char* espFolder,
									partition_id partition, uint32 flags);
			void				_AddRooms(BDiskDevice& device);
			void				_Decide();
			void				_AddReason(system_check_verdict verdict);
			system_check_partition* _FindPartition(partition_id id) const;

private:
			partition_id		fDisk;
			uint32				fFlags;
			status_t			fStatus;
			system_check_verdict fVerdict;
			uint32				fReasons;
			bool				fGPT;
			bool				fMBR;
			int32				fPrimaryCount;
			bool				fHasESP;
			BObjectList<system_check_system, true> fSystems;
			BObjectList<system_check_partition, true> fPartitions;
			BObjectList<system_check_room, true> fRooms;
			system_check_health	fHealth;
};


// Single checks, also used by SystemCheck. Each reads only.

// True when the first sector of the partition device at  path has the
// BitLocker signature "-FVE-FS-" at offset 3.
bool system_check_is_bitlocker(const char* path);

// Reads the NTFS journal's first restart page of the partition device at
// path. Sets  cachedMetadata when its version is 2.0 (Fast Startup) and
// notClean when the volume was not closed. B_BAD_DATA when it is not NTFS.
status_t system_check_ntfs_journal(const char* path, bool* cachedMetadata,
	bool* notClean);

// The first four bytes of hiberfil.sys under the mounted NTFS volume at
// mountPoint ("" when there is none). True when they say hibernated.
bool system_check_is_hibernated(const char* mountPoint, char header[5]);

// What a partition without a Haiku file system holds, from its raw
// signature: SYSTEM_CHECK_EXT, _BTRFS, _SWAP, _LUKS or _BITLOCKER, with a
// content name ("ext4"). 0 when none of them.
uint32 system_check_raw_content(const char* path, BString* contentType,
	BString* volumeName);

// The name of the system that a folder under EFI on the start partition
// belongs to: "Windows" for Microsoft, "Ubuntu" for ubuntu, ... The folder
// itself when it is not known; NULL for a folder that is no system (BOOT,
// R5's and Haiku's own, the computer maker's tools).
BString system_check_esp_folder_name(const char* folder, bool* isSystem);

// The folders under EFI of the start partition mounted at  mountPoint that
// belong to a system (system_check_esp_folder_name()), added to  folders.
// The one reading of the start folders: SystemCheck and the installer's
// disk list both use it.
void system_check_esp_systems(const char* mountPoint, BStringList* folders);

// True when the volume of  partition belongs to Windows, so that R5 on its
// installation medium mounts it only read-only (installer audit M4, the
// mount_server and DriveSetup): NTFS, and FAT or exFAT (the EFI system
// partition included) on a disk where the checks above see Windows: an
// NTFS or BitLocker partition, a Microsoft reserved or recovery partition,
// a dynamic disk, or Windows' start folder on a start partition that is
// already mounted. Reads only; mounts nothing.
bool system_check_windows_volume(const BPartition* partition);


#endif	// SYSTEM_CHECK_H
