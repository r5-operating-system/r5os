/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * libr5storage.so: folders of a person that find_directory() has no
 * constant for (docs/LIBR5.md, "Storage calls"). The shape is
 * find_directory(): a BPath to fill, "create" to make a missing folder,
 * and a status_t.
 *
 * Since 8 Dec 2026 also the disk checks (docs/LIBR5.md, "Disk checks"):
 * BStorageKit::BSystemCheck, which finds the other operating systems on a
 * disk, and r5_is_windows_volume(). They take Haiku's disk device objects
 * (BDiskDevice, BPartition; UsePrivateHeaders storage).
 *
 * A function that shipped does not change. New ones go at the end.
 */
#ifndef _R5_STORAGE_H
#define _R5_STORAGE_H


#include <DiskDeviceDefs.h>
#include <ObjectList.h>
#include <String.h>
#include <SupportDefs.h>
#include <sys/types.h>


class BDiskDevice;
class BMessage;
class BPartition;
class BPath;
class BStringList;


// The person a call is for when no uid is given: the one this program
// runs as.
#define R5_CURRENT_USER	((uid_t)-1)


// The Documents folder in a person's home. Without "user" it is the home of
// the person this program runs as (find_directory(B_USER_DIRECTORY)). With
// a uid it is the home in that account's passwd entry, for a service that
// works for someone (the PDF printer); then the home and Documents must
// belong to that uid, else B_PERMISSION_DENIED, and a folder made here gets
// that uid and its group. A folder made here is mode 0700, like the one
// Users & Accounts makes. Without "create" a missing folder is
// B_ENTRY_NOT_FOUND.
status_t	r5_find_documents_directory(BPath* path, bool create = false,
				uid_t user = R5_CURRENT_USER);



// #pragma mark - Disk checks (added 8 Dec 2026)


namespace BStorageKit {


// What a partition holds, as bits of system_check_partition::flags.
enum {
	B_SYSTEM_CHECK_NTFS					= 1 << 0,
	B_SYSTEM_CHECK_WINDOWS_FOLDER		= 1 << 1,
		// NTFS with Windows/System32: this is Windows' own partition
	B_SYSTEM_CHECK_BITLOCKER			= 1 << 2,
		// the boot sector says "-FVE-FS-": encrypted, R5 never writes
	B_SYSTEM_CHECK_HIBERNATED			= 1 << 3,
		// hiberfil.sys starts with "hibr", "HIBR" or "RSTR": Windows is
		// hibernated, or Fast Startup kept its session
	B_SYSTEM_CHECK_CACHED_METADATA		= 1 << 4,
		// the NTFS journal's restart page is version 2.0: Windows kept
		// metadata for Fast Startup (also after a power cut)
	B_SYSTEM_CHECK_JOURNAL_NOT_CLEAN	= 1 << 5,
		// the NTFS journal was not closed: Windows did not shut down
	B_SYSTEM_CHECK_EXT					= 1 << 6,
		// ext2, ext3 or ext4 (Linux)
	B_SYSTEM_CHECK_BTRFS				= 1 << 7,
	B_SYSTEM_CHECK_SWAP					= 1 << 8,
		// Linux swap
	B_SYSTEM_CHECK_LUKS					= 1 << 9,
		// Linux disk encryption
	B_SYSTEM_CHECK_ESP					= 1 << 10,
		// the EFI system partition (start files)
	B_SYSTEM_CHECK_MICROSOFT_RESERVED	= 1 << 11,
	B_SYSTEM_CHECK_WINDOWS_RECOVERY		= 1 << 12,
	B_SYSTEM_CHECK_DYNAMIC_DISK			= 1 << 13,
		// Microsoft LDM ("dynamic disk"): R5 cannot change its layout
	B_SYSTEM_CHECK_OTHER_SYSTEM			= 1 << 14,
		// macOS, a BSD, ChromeOS, ... (by the partition type)
	B_SYSTEM_CHECK_READ_ERROR			= 1 << 15,
		// a read the checks need failed
	B_SYSTEM_CHECK_READ_ONLY			= 1 << 16,
	B_SYSTEM_CHECK_NOT_INSPECTED		= 1 << 17
		// an NTFS volume that could not be mounted read-only or whose
		// hiberfil.sys could not be read: hibernation, the Windows folder
		// and how full it is are unknown, so R5 does not touch it
};


// The answer for the whole disk. Only B_SYSTEM_CHECK_POSSIBLE lets R5 go
// next to the other systems; every other one is a reason why not, in this
// order of importance (the first that applies is Verdict(); all of them
// are in Reasons()).
enum system_check_verdict {
	B_SYSTEM_CHECK_POSSIBLE = 0,
	B_SYSTEM_CHECK_NO_OTHER_SYSTEM,
		// nothing to install next to
	B_SYSTEM_CHECK_DISK_PROBLEM,
		// the disk reports an error or a read failed
	B_SYSTEM_CHECK_ENCRYPTED,
		// BitLocker (or LUKS on the partition R5 would take room from)
	B_SYSTEM_CHECK_NOT_SHUT_DOWN,
		// hibernated, Fast Startup, or the journal is not clean
	B_SYSTEM_CHECK_CANNOT_INSPECT,
		// an NTFS volume could not be looked into
		// (B_SYSTEM_CHECK_NOT_INSPECTED): it may be a hibernated Windows
	B_SYSTEM_CHECK_DYNAMIC,
		// a Microsoft dynamic disk
	B_SYSTEM_CHECK_DISK_READ_ONLY,
	B_SYSTEM_CHECK_NO_PARTITION_SLOT,
		// an MBR disk with four primary partitions
	B_SYSTEM_CHECK_NO_START_PARTITION,
		// a GPT disk without an EFI system partition
	B_SYSTEM_CHECK_SPACE_UNKNOWN,
		// how full the partition is could not be read
	B_SYSTEM_CHECK_CANNOT_SHRINK,
		// R5 cannot shrink this file system yet (only NTFS)
	B_SYSTEM_CHECK_TOO_LITTLE_ROOM
		// no place gives R5 its 20 GB and the other system its 20 GB extra
};


// The flags of BSystemCheck.
enum {
	B_SYSTEM_CHECK_MAY_MOUNT = 1 << 0
		// mount NTFS and EFI partitions read-only when they are not
		// mounted, to read the Windows folder, hiberfil.sys, the start
		// folders and how full they are; unmounted again afterwards
};


// The kit makes these; a program only reads them.
struct system_check_partition {
	partition_id		id;
	off_t				offset;
	off_t				size;
	off_t				used;
		// -1 when not known (not mounted and not mountable)
	uint32				flags;
		// B_SYSTEM_CHECK_NTFS, ...
	BString				content_type;
		// Haiku's content type, or what the raw check found ("ext4",
		// "btrfs", "Linux swap", "BitLocker", "LUKS")
	BString				volume_name;
	char				hiber_header[5];
		// the first four bytes of hiberfil.sys, for a log
	uint32				_reserved[4];
};


// One other operating system on the disk, named for people ("Windows",
// "Ubuntu"; an unknown start folder as it is).
struct system_check_system {
	BString				name;
	BString				esp_folder;
		// the folder under EFI on the start partition, or empty
	partition_id		partition;
		// the partition it lives on, -1 when only its start files were
		// seen
	uint32				flags;
		// the flags of that partition
	uint32				_reserved[4];
};


// One place R5 can take room from: free space without a system, or a
// partition that is shrunk.
struct system_check_room {
	partition_id		source;
		// the partition that is shrunk, -1 for free space
	BString				system_name;
		// whose room it is ("Windows"), empty for free space
	off_t				offset;
	off_t				size;
		// of the free space or of the partition
	off_t				other_keeps;
		// what the other system keeps: used + 20 GB (0 for free space)
	off_t				r5_minimum;
		// 20 GB
	off_t				r5_maximum;
		// size - other_keeps, rounded down to 1 MiB
	off_t				r5_suggested;
		// 64 GB, or r5_maximum when that is smaller
	bool				needs_resize;
	system_check_verdict verdict;
		// B_SYSTEM_CHECK_POSSIBLE, or why this place is not usable
	uint32				_reserved[4];
};


struct system_check_health {
	status_t			media_status;
		// B_GET_MEDIA_STATUS of the device
	bool				read_only;
	int32				read_errors;
	bool				smart_available;
		// false: R5 has no SMART or NVMe health log call yet
	uint32				_reserved[4];
};


/*!	The checks of "Install next to Windows" for one disk: each other system
	on it, and whether R5 may go next to it (docs/design/INSTALLER.md).

	Nothing is written. Partitions are read through their device files,
	opened read-only. With B_SYSTEM_CHECK_MAY_MOUNT an NTFS or EFI
	partition that is not mounted is mounted read-only for the time of the
	check and unmounted again, also when the check fails. A mount is a
	device update, so a window runs the check on a thread of its own.
	Without that flag the check mounts nothing.
*/
class BSystemCheck {
public:
								BSystemCheck(partition_id disk,
									uint32 flags = B_SYSTEM_CHECK_MAY_MOUNT);
	virtual						~BSystemCheck();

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
									// Windows first
			int32				CountPartitions() const;
			const system_check_partition* PartitionAt(int32 index) const;
			int32				CountRooms() const;
			const system_check_room* RoomAt(int32 index) const;
									// free space first, then the largest
									// room
			const system_check_room* SuggestedRoom() const;
									// the room chosen in advance, or NULL
			const system_check_health& Health() const
									{ return fHealth; }

			BString				SystemNames() const;
									// "Windows", "Windows and Ubuntu",
									// "Windows, Ubuntu and Fedora", in
									// English, for a log

			status_t			Archive(BMessage* into) const;
									// the whole answer as fields

private:
								BSystemCheck(const BSystemCheck&);
			BSystemCheck&		operator=(const BSystemCheck&);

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
			uint32				_reserved[8];
};


}	// namespace BStorageKit


// True when the volume of "partition" belongs to Windows, so that R5 on its
// installation medium mounts it only read-only: NTFS, and FAT or exFAT
// (the EFI system partition included) on a disk where BSystemCheck sees
// Windows: an NTFS or BitLocker partition, a Microsoft reserved or
// recovery partition, a dynamic disk, or Windows' start folder on a start
// partition that is already mounted. Reads only; mounts nothing.
bool		r5_is_windows_volume(const BPartition* partition);

// The folders under EFI of the start partition mounted at "mountPoint"
// that belong to another system ("Microsoft", "ubuntu", ...), added to
// "folders". Not a system: BOOT, R5's and Haiku's own, and a computer
// maker's tools (HP, Dell, ...). The error of opening EFI when there is
// none; B_BAD_VALUE for a NULL argument.
status_t	r5_get_esp_system_folders(const char* mountPoint,
				BStringList* folders);

// Added 9 Dec 2026 (installer and recovery audit A6). True for a disk
// that is plugged in from outside: removable media, or any disk on USB or
// a memory card reader (/dev/disk/usb/, /dev/disk/mmc/), also one that
// says it is fixed (a USB hard disk or SSD). Never the disk R5 started
// from, and false when that disk is not known. Reads only.
bool		r5_is_external_disk(const BDiskDevice* device);

// Added 9 Dec 2026 (home layout). A path that a program stored while the
// administrator's home was /boot/home: "path" is /boot/home itself, or a
// path in it that is not under /boot/home/users or /boot/home/Shared.
// Then "path" becomes the same place in the home of the person this
// program runs as (find_directory(B_USER_DIRECTORY)), where the move to
// /boot/home/users/<name> put it, and the result is true. Extended 10 Dec
// 2026, before the first release (owner): also maps the old shared folder;
// /boot/home/Shared, or a path in it, becomes the same place in
// /boot/home/users/Shared, and the result is true. Any other path stays as
// it is, and the result is false. Reads nothing on disk but the home's
// location.
bool		r5_update_old_home_path(BString& path);


// #pragma mark - Standard folders (added 10 Dec 2026)


// The standard folders every home has (docs/MULTIUSER.md, "Standard
// folders"). Users & Accounts and the sign-in make them, Tracker gives
// them their icons and does not delete, move or rename them. Desktop has
// find_directory()'s B_DESKTOP_DIRECTORY and is not in this list. The
// numbers stay; a new folder is added at the end.
enum r5_user_folder {
	R5_USER_DOCUMENTS_FOLDER	= 1,
	R5_USER_PICTURES_FOLDER		= 2,
	R5_USER_VIDEOS_FOLDER		= 3,
	R5_USER_DOWNLOADS_FOLDER	= 4,
	R5_USER_MUSIC_FOLDER		= 5
};

// The folder's name in the home ("Documents", "Pictures", ...), not
// translated: the name on disk. NULL for a value that is not a folder, so
// a loop from 1 up to the first NULL visits every standard folder.
const char*	r5_user_folder_name(r5_user_folder folder);

// The standard folder in a person's home, as r5_find_documents_directory()
// does for Documents: without "user" the home of the person this program
// runs as, with a uid the home of that account (folder and home must
// belong to it, else B_PERMISSION_DENIED). With "create" a missing folder
// is made, mode 0700. B_BAD_VALUE for an unknown folder.
status_t	r5_find_user_folder(r5_user_folder folder, BPath* path,
				bool create = false, uid_t user = R5_CURRENT_USER);


// #pragma mark - Start files (added 14 Dec 2026)


// True when the file at "path" is a boot loader of Haiku's family, Haiku's
// or R5's: its data hold "Welcome to the Haiku boot loader!", which both
// log at the start, or "Haiku Boot Loader", the menu title of Haiku's and
// of older R5 loaders. R5 may replace such a loader on an EFI partition;
// any other loader belongs to another system and is never replaced. False
// when the file cannot be read. The Installer and the update service use
// it. Reads only.
bool		r5_is_haiku_loader(const char* path);


// #pragma mark - Atomic file install (added 17 Dec 2026)


// Move or copy the file at "sourcePath" into "targetDirectory" under the name
// "targetName", replacing an existing file only once the whole copy has
// succeeded. Tries a direct move first; when that fails, copies into a hidden
// temporary file (leading dot) inside "targetDirectory" via BCopyEngine and
// renames it onto the destination. On any error the temporary file is removed
// and an existing destination file stays untouched. Used by the Data
// translations Settings page and the DataTranslations launcher.
status_t	r5_install_file(const char* sourcePath, const char* targetDirectory,
				const char* targetName);


// #pragma mark - Saving a file (added 1 Jan 2027)


// Write "size" bytes at "data" to the file at "path", so that the file has
// either the old contents or all of the new ones, also when the computer stops
// or the disk is full halfway. The data go to a hidden file in the same
// folder, which is written to the disk and then renamed over "path". On an
// error the old file is untouched. A new file gets "mode"; one that is
// replaced keeps its own mode, and its owner when root saves it. When "path"
// is a link, the file it points to is replaced. The attributes of the old file
// are not kept, and the folder has to exist. For small files a program keeps
// in memory, such as its settings.
status_t	r5_save_file(const char* path, const void* data, size_t size,
				mode_t mode = 0644);


#endif	// _R5_STORAGE_H
