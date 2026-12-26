/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Storage Kit's disk checks (R5Storage.h, docs/LIBR5.md "Disk checks"):
 * BStorageKit::BSystemCheck, r5_is_windows_volume() and
 * r5_get_esp_system_folders(). Moved here from the installer on
 * 8 Dec 2026, so the installer, installer-check, mount_server and
 * DriveSetup link one implementation.
 */


#include "R5Storage.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <new>

#include <ByteOrder.h>
#include <Directory.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceTypes.h>
#include <DiskSystem.h>
#include <Drivers.h>
#include <Entry.h>
#include <File.h>
#include <Message.h>
#include <OS.h>
#include <Partition.h>
#include <PartitioningInfo.h>
#include <Path.h>
#include <StringList.h>
#include <Volume.h>
#include <fs_info.h>
#include <fs_volume.h>


namespace BStorageKit {


static const off_t kMegabyte = 1000LL * 1000;
static const off_t kGigabyte = 1000LL * kMegabyte;
static const off_t kMebibyte = 1024LL * 1024;

static const off_t kSystemCheckR5Minimum = 20 * kGigabyte;
static const off_t kSystemCheckOtherExtra = 20 * kGigabyte;
static const off_t kSystemCheckR5Suggested = 64 * kGigabyte;

// Haiku's names (the NTFS add-on's pretty name, the GPT module's
// gpt_known_guids.h, the MBR module's PartitionMap.cpp).
static const char* kNTFSContent = "NT File System";
static const char* kESPType = "EFI system data";
static const char* kExtContentPrefix = "Linux Extended File System";


static bool
type_is(const char* type, const char* name)
{
	return type != NULL && name != NULL && strcmp(type, name) == 0;
}


static bool
type_starts(const char* type, const char* prefix)
{
	return type != NULL && strncmp(type, prefix, strlen(prefix)) == 0;
}


static off_t
align_down(off_t value)
{
	return value / kMebibyte * kMebibyte;
}


static off_t
align_up(off_t value)
{
	return (value + kMebibyte - 1) / kMebibyte * kMebibyte;
}


/*!	Reads  length bytes at  offset of the device file  path, opened
	read-only. B_OK only when every byte was read.
*/
static status_t
read_raw(const char* path, off_t offset, void* buffer, size_t length)
{
	int fd = open(path, O_RDONLY);
	if (fd < 0)
		return errno;
	ssize_t bytesRead = pread(fd, buffer, length, offset);
	status_t status = errno;
	close(fd);
	if (bytesRead < 0)
		return status;
	return (size_t)bytesRead == length ? B_OK : B_IO_ERROR;
}


/*!	Little-endian fields of an on-disk structure. memcpy() rather than a
	cast: the offsets come from the disk and need not be aligned
	(installer security audit L3).
*/
static uint16
read_le16(const uint8* data)
{
	uint16 value;
	memcpy(&value, data, sizeof(value));
	return B_LENDIAN_TO_HOST_INT16(value);
}


static uint32
read_le32(const uint8* data)
{
	uint32 value;
	memcpy(&value, data, sizeof(value));
	return B_LENDIAN_TO_HOST_INT32(value);
}


static uint64
read_le64(const uint8* data)
{
	uint64 value;
	memcpy(&value, data, sizeof(value));
	return B_LENDIAN_TO_HOST_INT64(value);
}


// #pragma mark - single checks


/*!	Applies the update sequence array of an NTFS multi-sector record in
	place: the last two bytes of each 512-byte stride hold the sequence
	number and are replaced by the saved bytes. Facts of the documented
	on-disk format; no NTFS-3G code.
*/
static bool
apply_fixups(uint8* record, size_t size)
{
	uint16 arrayOffset = read_le16(record + 4);
	uint16 arrayCount = read_le16(record + 6);
	if (arrayCount < 2 || (size_t)(arrayCount - 1) * 512 > size
		|| arrayOffset + (size_t)arrayCount * 2 > size) {
		return false;
	}
	// Bytes, not uint16 pointers: the offset comes from the disk and need
	// not be even (installer security audit L3).
	const uint8* array = record + arrayOffset;
	for (uint16 i = 1; i < arrayCount; i++) {
		uint8* end = record + i * 512 - 2;
		if (memcmp(end, array, 2) != 0)
			return false;
		memcpy(end, array + 2 * i, 2);
	}
	return true;
}


static status_t
system_check_ntfs_journal(const char* path, bool* cachedMetadata,
	bool* notClean)
{
	*cachedMetadata = false;
	*notClean = false;

	// Boot sector: bytes per sector (0x0b), sectors per cluster (0x0d),
	// the MFT's first cluster (0x30), clusters per MFT record (0x40).
	uint8 boot[512];
	status_t status = read_raw(path, 0, boot, sizeof(boot));
	if (status != B_OK)
		return status;
	if (memcmp(boot + 3, "NTFS    ", 8) != 0)
		return B_BAD_DATA;

	// The disk is not trusted: every shift and product is bounded before it
	// is made (installer security audit L3). NTFS clusters are at most
	// 2 MiB (a shift of 21), MFT records at most 4 KiB.
	uint32 sectorSize = read_le16(boot + 0x0b);
	if (sectorSize < 512 || sectorSize > 4096)
		return B_BAD_DATA;
	uint8 sectorsByte = boot[0x0d];
	uint32 sectorsPerCluster;
	if (sectorsByte <= 0x80)
		sectorsPerCluster = sectorsByte;
	else {
		int shift = 256 - sectorsByte;
		if (shift > 21)
			return B_BAD_DATA;
		sectorsPerCluster = 1U << shift;
	}
	uint64 clusterSize64 = (uint64)sectorSize * sectorsPerCluster;
	if (clusterSize64 == 0 || clusterSize64 > 2 * 1024 * 1024)
		return B_BAD_DATA;
	uint32 clusterSize = (uint32)clusterSize64;
	int8 recordByte = (int8)boot[0x40];
	uint64 recordSize64;
	if (recordByte < 0) {
		int shift = -(int)recordByte;
		if (shift > 12)
			return B_BAD_DATA;
		recordSize64 = 1ULL << shift;
	} else
		recordSize64 = (uint64)recordByte * clusterSize;
	if (recordSize64 < 1024 || recordSize64 > 4096)
		return B_BAD_DATA;
	uint32 recordSize = (uint32)recordSize64;
	uint64 mftCluster = read_le64(boot + 0x30);
	// The offset below must fit in an off_t.
	if (mftCluster > ((uint64)INT64_MAX - 2 * recordSize) / clusterSize)
		return B_BAD_DATA;

	// MFT record 2 is $LogFile. The first MFT records are always in the
	// MFT's first run.
	uint8* record = new(std::nothrow) uint8[recordSize];
	if (record == NULL)
		return B_NO_MEMORY;
	off_t recordOffset = (off_t)mftCluster * clusterSize + 2 * recordSize;
	status = read_raw(path, recordOffset, record, recordSize);
	if (status == B_OK && (memcmp(record, "FILE", 4) != 0
			|| !apply_fixups(record, recordSize))) {
		status = B_BAD_DATA;
	}

	// The unnamed $DATA attribute (0x80), non-resident: its first run
	// gives the journal's first cluster.
	off_t journalOffset = -1;
	if (status == B_OK) {
		uint32 offset = read_le16(record + 0x14);
		while (offset + 16 <= recordSize) {
			uint8* attribute = record + offset;
			uint32 type = read_le32(attribute);
			uint32 length = read_le32(attribute + 4);
			// "length > recordSize - offset", not "offset + length >
			// recordSize": a length near 4 GiB from the disk would wrap
			// the sum, pass, and lead the walk outside the record.
			if (type == 0xffffffff || length < 16
				|| length > recordSize - offset) {
				break;
			}
			if (type == 0x80 && attribute[8] != 0 && attribute[9] == 0
				&& length >= 0x42) {
				uint16 pairs = read_le16(attribute + 0x20);
				if (pairs >= length)
					break;
				uint8 header = attribute[pairs];
				uint8 lengthBytes = header & 0x0f;
				uint8 offsetBytes = header >> 4;
				if (lengthBytes == 0 || offsetBytes == 0 || offsetBytes > 8
					|| (uint32)pairs + 1 + lengthBytes + offsetBytes > length) {
					break;
				}
				const uint8* cluster = attribute + pairs + 1 + lengthBytes;
				// Unsigned while it is put together, so no shift of a
				// signed value overflows (audit L3).
				uint64 raw = 0;
				for (int i = offsetBytes - 1; i >= 0; i--)
					raw = (raw << 8) | cluster[i];
				// sign-extend
				if ((cluster[offsetBytes - 1] & 0x80) != 0 && offsetBytes < 8)
					raw |= ~(uint64)0 << (offsetBytes * 8);
				int64 lcn = (int64)raw;
				if (lcn > 0 && (uint64)lcn <= (uint64)INT64_MAX / clusterSize)
					journalOffset = lcn * clusterSize;
				break;
			}
			offset += length;
		}
		if (journalOffset < 0)
			status = B_BAD_DATA;
	}
	delete[] record;
	if (status != B_OK)
		return status;

	// The first restart page: "RSTR" (or "CHKD"), minor version at 0x1a,
	// major at 0x1c, the restart area's offset at 0x18; in the restart
	// area the client in-use list (0x0c) and the flags (0x0e, 0x0002 =
	// clean). All of them lie in the first 510 bytes, before the first
	// fixup.
	uint8 page[512];
	status = read_raw(path, journalOffset, page, sizeof(page));
	if (status != B_OK)
		return status;
	if (memcmp(page, "RSTR", 4) != 0 && memcmp(page, "CHKD", 4) != 0)
		return B_BAD_DATA;
	int16 minor = (int16)read_le16(page + 0x1a);
	int16 major = (int16)read_le16(page + 0x1c);
	if (major == 2 && minor == 0)
		*cachedMetadata = true;
	uint16 areaOffset = read_le16(page + 0x18);
	if (memcmp(page, "CHKD", 4) == 0) {
		*notClean = true;
	} else if (areaOffset + 0x10 <= 510) {
		uint16 inUse = read_le16(page + areaOffset + 0x0c);
		uint16 flags = read_le16(page + areaOffset + 0x0e);
		if (inUse != 0xffff && (flags & 0x0002) == 0)
			*notClean = true;
	}
	return B_OK;
}


static bool
system_check_is_hibernated(const char* mountPoint, char header[5])
{
	memset(header, 0, 5);
	BPath path(mountPoint, "hiberfil.sys");
	BFile file(path.Path(), B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return false;
	if (file.ReadAt(0, header, 4) != 4)
		return false;
	// "hibr"/"HIBR": hibernated, also the session Fast Startup keeps;
	// "RSTR": a resume was in progress. "wake" and zeros are fine.
	return strncasecmp(header, "hibr", 4) == 0
		|| strncasecmp(header, "rstr", 4) == 0;
}


static uint32
system_check_raw_content(const char* path, BString* contentType,
	BString* volumeName)
{
	uint8 block[4096];
	if (read_raw(path, 0, block, sizeof(block)) != B_OK)
		return 0;

	if (memcmp(block + 3, "-FVE-FS-", 8) == 0) {
		contentType->SetTo("BitLocker");
		return B_SYSTEM_CHECK_BITLOCKER;
	}
	if (memcmp(block, "LUKS\xba\xbe", 6) == 0) {
		contentType->SetTo("LUKS");
		return B_SYSTEM_CHECK_LUKS;
	}
	if (memcmp(block + 4096 - 10, "SWAPSPACE2", 10) == 0
		|| memcmp(block + 4096 - 10, "SWAP-SPACE", 10) == 0) {
		contentType->SetTo("Linux swap");
		return B_SYSTEM_CHECK_SWAP;
	}

	// ext2/3/4: the superblock at 1024, magic 0xef53 at 0x38; has_journal
	// (compat 0x4) is ext3; extents (incompat 0x40), 64bit (0x80) or
	// flex_bg (0x200) is ext4.
	const uint8* super = block + 1024;
	if (read_le16(super + 0x38) == 0xef53) {
		uint32 compat = read_le32(super + 0x5c);
		uint32 incompat = read_le32(super + 0x60);
		if ((incompat & (0x40 | 0x80 | 0x200)) != 0)
			contentType->SetTo("ext4");
		else if ((compat & 0x4) != 0)
			contentType->SetTo("ext3");
		else
			contentType->SetTo("ext2");
		char name[17];
		memcpy(name, super + 0x78, 16);
		name[16] = '\0';
		volumeName->SetTo(name);
		return B_SYSTEM_CHECK_EXT;
	}

	// btrfs: the superblock at 64 KiB, magic "_BHRfS_M" at 0x40.
	// Whole 4 KiB blocks: a disk device reads in sectors.
	if (read_raw(path, 0x10000, block, sizeof(block)) == B_OK
		&& memcmp(block + 0x40, "_BHRfS_M", 8) == 0) {
		contentType->SetTo("btrfs");
		return B_SYSTEM_CHECK_BTRFS;
	}
	return 0;
}


static BString
system_check_esp_folder_name(const char* folder, bool* isSystem)
{
	*isSystem = false;
	// Not a system: the fallback folder, R5's and Haiku's own, and the
	// tools computer makers put there.
	static const char* kNoSystem[] = {
		"BOOT", "R5", "Haiku", "HP", "Dell", "Lenovo", "ASUS", "Acer",
		"MSI", "Toshiba", "Fujitsu", "tools", "Boot"
	};
	for (size_t i = 0; i < sizeof(kNoSystem) / sizeof(kNoSystem[0]); i++) {
		if (strcasecmp(folder, kNoSystem[i]) == 0)
			return BString();
	}
	*isSystem = true;
	// The tidy form of known names (B8); FAT ignores case.
	static const struct {
		const char* folder;
		const char* name;
	} kNames[] = {
		{ "Microsoft", "Windows" },
		{ "ubuntu", "Ubuntu" },
		{ "fedora", "Fedora" },
		{ "debian", "Debian" },
		{ "opensuse", "openSUSE" },
		{ "opensuse-secureboot", "openSUSE" },
		{ "manjaro", "Manjaro" },
		{ "arch", "Arch Linux" },
		{ "pop", "Pop!_OS" },
		{ "elementary", "elementary OS" },
		{ "centos", "CentOS" },
		{ "rocky", "Rocky Linux" },
		{ "almalinux", "AlmaLinux" },
		{ "redhat", "Red Hat" },
		{ "mageia", "Mageia" },
		{ "neon", "KDE neon" },
		{ "zorin", "Zorin OS" },
		{ "kali", "Kali Linux" },
		{ "gentoo", "Gentoo" },
		{ "nixos", "NixOS" },
		{ "freebsd", "FreeBSD" },
		{ "Apple", "macOS" },
		{ "systemd", "Linux" },
		{ "Linux", "Linux" },
		{ "GRUB", "Linux" }
	};
	for (size_t i = 0; i < sizeof(kNames) / sizeof(kNames[0]); i++) {
		if (strcasecmp(folder, kNames[i].folder) == 0)
			return BString(kNames[i].name);
	}
	return BString(folder);
}




/*!	What system_check_mount() mounted: the volume and the folder it made.
	volume is -1 when it mounted nothing.
*/
struct system_check_mounted {
	dev_t		volume;
	BPath		mountPoint;
};


/*!	Mounts the partition read-only to look, with fs_mount_volume(), so the
	volume it mounted is known by its dev_t (BPartition::Mount() returns the
	status of the device update after the mount, not the volume). A
	partition that is mounted already, by Tracker, DriveSetup or anyone
	else, is used as it is and never unmounted here. The partition is found
	again by its ID after the mount, as the update may make the partition
	objects again; the partition, or NULL, is returned.
*/
static BPartition*
system_check_mount(BPartition* partition, system_check_mounted* mounted)
{
	mounted->volume = -1;
	if (partition->IsMounted())
		return partition;
	partition_id id = partition->ID();
	BDiskDevice* device = partition->Device();
	BPath devicePath;
	BPath mountPoint;
	if (partition->GetPath(&devicePath) != B_OK
		|| partition->GetMountPoint(&mountPoint) != B_OK
		|| mkdir(mountPoint.Path(), S_IRWXU | S_IRWXG | S_IRWXO) != 0) {
		return partition;
	}
	dev_t volume = fs_mount_volume(mountPoint.Path(), devicePath.Path(), NULL,
		B_MOUNT_READ_ONLY, NULL);
	if (volume < 0) {
		// Someone else may have mounted it in the meantime: theirs.
		rmdir(mountPoint.Path());
		device->Update();
		return device->FindDescendant(id);
	}
	mounted->volume = volume;
	mounted->mountPoint = mountPoint;
	device->Update();
	return device->FindDescendant(id);
}


/*!	Unmounts what system_check_mount() mounted, only while that folder
	still holds that same volume. Tracker may still look at the new volume
	for a moment: it is tried again for a second, and then unmounted by
	force, only when the folder still holds the volume this check mounted
	(read-only, so nothing is lost). Otherwise it is left alone.
*/
static void
system_check_unmount(BDiskDevice* device, const system_check_mounted& mounted)
{
	if (mounted.volume < 0)
		return;
	const char* path = mounted.mountPoint.Path();
	status_t status = B_BUSY;
	for (int32 tries = 0; tries <= 10; tries++) {
		if (dev_for_path(path) != mounted.volume) {
			// Not ours any more: unmounted by someone else (the empty
			// folder goes), or another volume (rmdir() refuses).
			rmdir(path);
			return;
		}
		if (tries > 0)
			snooze(100000);
		status = fs_unmount_volume(path, 0);
		if (status != B_BUSY)
			break;
	}
	if (status == B_BUSY && dev_for_path(path) == mounted.volume)
		status = fs_unmount_volume(path, B_FORCE_UNMOUNT);
	if (status == B_OK) {
		rmdir(path);
		device->Update();
	} else {
		fprintf(stderr, "SystemCheck: %s stays mounted read-only: %s\n",
			path, strerror(status));
	}
}


// #pragma mark - BSystemCheck


BSystemCheck::BSystemCheck(partition_id disk, uint32 flags)
	:
	fDisk(disk),
	fFlags(flags),
	fStatus(B_NO_INIT),
	fVerdict(B_SYSTEM_CHECK_NO_OTHER_SYSTEM),
	fReasons(0),
	fGPT(false),
	fMBR(false),
	fPrimaryCount(0),
	fHasESP(false)
{
	fHealth.media_status = B_NO_INIT;
	fHealth.read_only = false;
	fHealth.read_errors = 0;
	fHealth.smart_available = false;

	BDiskDeviceRoster roster;
	BDiskDevice device;
	fStatus = roster.GetDeviceWithID(disk, &device);
	if (fStatus == B_OK)
		fStatus = _Run(device);
}


BSystemCheck::~BSystemCheck()
{
}


status_t
BSystemCheck::InitCheck() const
{
	return fStatus;
}


int32
BSystemCheck::CountSystems() const
{
	return fSystems.CountItems();
}


const system_check_system*
BSystemCheck::SystemAt(int32 index) const
{
	return fSystems.ItemAt(index);
}


int32
BSystemCheck::CountPartitions() const
{
	return fPartitions.CountItems();
}


const system_check_partition*
BSystemCheck::PartitionAt(int32 index) const
{
	return fPartitions.ItemAt(index);
}


int32
BSystemCheck::CountRooms() const
{
	return fRooms.CountItems();
}


const system_check_room*
BSystemCheck::RoomAt(int32 index) const
{
	return fRooms.ItemAt(index);
}


const system_check_room*
BSystemCheck::SuggestedRoom() const
{
	// P23: free space without a system first, otherwise the most free
	// space; RoomAt() is sorted that way, so the first usable one.
	for (int32 i = 0; i < fRooms.CountItems(); i++) {
		if (fRooms.ItemAt(i)->verdict == B_SYSTEM_CHECK_POSSIBLE)
			return fRooms.ItemAt(i);
	}
	return NULL;
}


BString
BSystemCheck::SystemNames() const
{
	// P22: "Windows", "Windows and Ubuntu", "Windows, Ubuntu and Fedora".
	// The words are joined by the window through its catalog; here only
	// the English form for the log and the PR's examples.
	BString names;
	int32 count = fSystems.CountItems();
	for (int32 i = 0; i < count; i++) {
		if (i > 0)
			names << (i == count - 1 ? " and " : ", ");
		names << fSystems.ItemAt(i)->name;
	}
	return names;
}


status_t
BSystemCheck::_Run(BDiskDevice& device)
{
	fGPT = type_is(device.ContentType(), kPartitionTypeEFI);
	fMBR = type_is(device.ContentType(), kPartitionTypeIntel);
	fHealth.read_only = device.IsReadOnly();

	BPath path;
	if (device.GetPath(&path) == B_OK) {
		int fd = open(path.Path(), O_RDONLY);
		if (fd >= 0) {
			status_t media = B_OK;
			if (ioctl(fd, B_GET_MEDIA_STATUS, &media, sizeof(media)) != 0)
				media = B_OK;
					// a driver without the call: no error known
			fHealth.media_status = media;
			device_geometry geometry;
			if (ioctl(fd, B_GET_GEOMETRY, &geometry, sizeof(geometry)) == 0
				&& geometry.read_only) {
				fHealth.read_only = true;
			}
			close(fd);
		} else
			fHealth.media_status = errno;
	}

	for (int32 i = 0; i < device.CountChildren(); i++) {
		BPartition* child = device.ChildAt(i);
		fPrimaryCount++;
		_CheckPartition(child);
		// An MBR extended partition holds logical partitions.
		for (int32 j = 0; j < child->CountChildren(); j++)
			_CheckPartition(child->ChildAt(j));
	}

	// A Windows that was seen only by its start files (BitLocker, or its
	// partition could not be read) is still a system on this disk.
	_AddRooms(device);
	_Decide();
	return B_OK;
}


void
BSystemCheck::_CheckPartition(BPartition* partition)
{
	system_check_partition* info
		= new(std::nothrow) system_check_partition;
	if (info == NULL)
		return;
	info->id = partition->ID();
	info->offset = partition->Offset();
	info->size = partition->Size();
	info->used = -1;
	info->flags = 0;
	memset(info->hiber_header, 0, sizeof(info->hiber_header));
	if (partition->ContentType() != NULL)
		info->content_type = partition->ContentType();
	if (partition->ContentName() != NULL)
		info->volume_name = partition->ContentName();
	fPartitions.AddItem(info);

	if (partition->IsReadOnly())
		info->flags |= B_SYSTEM_CHECK_READ_ONLY;

	const char* type = partition->Type();
	if (type_is(type, "Microsoft Reserved"))
		info->flags |= B_SYSTEM_CHECK_MICROSOFT_RESERVED;
	else if (type_is(type, "Microsoft Recovery"))
		info->flags |= B_SYSTEM_CHECK_WINDOWS_RECOVERY;
	else if (type_starts(type, "Microsoft LDM"))
		info->flags |= B_SYSTEM_CHECK_DYNAMIC_DISK;
	else if (type_is(type, "Linux swap"))
		info->flags |= B_SYSTEM_CHECK_SWAP;
	else if (type_starts(type, "Apple") || type_starts(type, "ChromeOS")
		|| type_starts(type, "FreeBSD") || type_starts(type, "NetBSD")
		|| type_starts(type, "OpenBSD") || type_starts(type, "MidnightBSD")
		|| type_starts(type, "DragonFlyBSD") || type_starts(type, "Solaris")) {
		info->flags |= B_SYSTEM_CHECK_OTHER_SYSTEM;
	}

	BPath path;
	if (partition->GetPath(&path) != B_OK) {
		info->flags |= B_SYSTEM_CHECK_READ_ERROR;
		fHealth.read_errors++;
		return;
	}

	if (type_is(type, kESPType)) {
		info->flags |= B_SYSTEM_CHECK_ESP;
		fHasESP = true;
		_CheckEsp(partition);
		return;
	}

	const char* content = partition->ContentType();
	if (type_is(content, kNTFSContent)) {
		info->flags |= B_SYSTEM_CHECK_NTFS;
		bool cached = false;
		bool notClean = false;
		status_t status = system_check_ntfs_journal(path.Path(), &cached,
			&notClean);
		if (status == B_OK) {
			if (cached)
				info->flags |= B_SYSTEM_CHECK_CACHED_METADATA;
			if (notClean)
				info->flags |= B_SYSTEM_CHECK_JOURNAL_NOT_CLEAN;
		} else if (status != B_BAD_DATA) {
			info->flags |= B_SYSTEM_CHECK_READ_ERROR;
			fHealth.read_errors++;
		}

		// Windows folder, hiberfil.sys, how full: from the mounted volume.
		// A read-only mount never writes: the driver opens the volume with
		// NTFS_MNT_RDONLY and skips the journal reset.
		partition_id id = partition->ID();
		BDiskDevice* device = partition->Device();
		system_check_mounted mounted;
		mounted.volume = -1;
		if ((fFlags & B_SYSTEM_CHECK_MAY_MOUNT) != 0)
			partition = system_check_mount(partition, &mounted);
		BPath mountPoint;
		if (partition != NULL && partition->IsMounted()
			&& partition->GetMountPoint(&mountPoint) == B_OK) {
			BVolume volume;
			if (partition->GetVolume(&volume) == B_OK) {
				off_t used = volume.Capacity() - volume.FreeBytes();
				if (used >= 0)
					info->used = used;
			}
			BPath system(mountPoint.Path(), "Windows/System32");
			struct stat st;
			if (stat(system.Path(), &st) == 0 && S_ISDIR(st.st_mode))
				info->flags |= B_SYSTEM_CHECK_WINDOWS_FOLDER;
			if (system_check_is_hibernated(mountPoint.Path(),
					info->hiber_header)) {
				info->flags |= B_SYSTEM_CHECK_HIBERNATED;
			} else {
				// hiberfil.sys is there but could not be read: unknown,
				// not "awake".
				BPath hiberfil(mountPoint.Path(), "hiberfil.sys");
				char header[4];
				BFile file(hiberfil.Path(), B_READ_ONLY);
				if (file.InitCheck() != B_ENTRY_NOT_FOUND
					&& (file.InitCheck() != B_OK
						|| file.ReadAt(0, header, 4) != 4)) {
					info->flags |= B_SYSTEM_CHECK_NOT_INSPECTED;
				}
			}
		} else {
			// No read-only mount (refused, failed, or not allowed): the
			// hibernation file and the Windows folder were not seen.
			info->flags |= B_SYSTEM_CHECK_NOT_INSPECTED;
		}
		system_check_unmount(device, mounted);

		if ((info->flags & B_SYSTEM_CHECK_WINDOWS_FOLDER) != 0)
			_AddSystem("Windows", NULL, id, info->flags);
		return;
	}

	if (type_starts(content, kExtContentPrefix)
		|| type_is(content, kPartitionTypeEXT2)
		|| type_is(content, kPartitionTypeEXT3)) {
		info->flags |= B_SYSTEM_CHECK_EXT;
	} else if (type_is(content, kPartitionTypeBTRFS))
		info->flags |= B_SYSTEM_CHECK_BTRFS;

	if (content == NULL) {
		// Not a file system Haiku knows: look at the raw signature.
		BString rawType;
		BString rawName;
		uint32 raw = system_check_raw_content(path.Path(), &rawType,
			&rawName);
		info->flags |= raw;
		if (raw != 0) {
			info->content_type = rawType;
			if (rawName.Length() > 0)
				info->volume_name = rawName;
		}
		// BitLocker on a Windows data partition: the encrypted Windows.
		// Its start folder (Microsoft) merges with it.
		if ((raw & B_SYSTEM_CHECK_BITLOCKER) != 0) {
			_AddSystem("Windows", NULL, info->id, info->flags);
			return;
		}
	} else if ((info->flags & B_SYSTEM_CHECK_EXT) != 0) {
		// Haiku says ext2/3/4 in one name; the superblock tells which.
		BString rawType;
		BString rawName;
		if (system_check_raw_content(path.Path(), &rawType, &rawName)
				== B_SYSTEM_CHECK_EXT) {
			info->content_type = rawType;
		}
	}

	if ((info->flags & (B_SYSTEM_CHECK_EXT | B_SYSTEM_CHECK_BTRFS
			| B_SYSTEM_CHECK_LUKS)) != 0) {
		// Named after the start folder when one is found (_AddSystem
		// merges them).
		_AddSystem("Linux", NULL, info->id, info->flags);
	} else if ((info->flags & B_SYSTEM_CHECK_OTHER_SYSTEM) != 0) {
		// "FreeBSD data (UFS)" is shown as "FreeBSD".
		BString name(type);
		int32 space = name.FindFirst(' ');
		if (space > 0)
			name.Truncate(space);
		if (name == "Apple")
			name = "macOS";
		_AddSystem(name.String(), NULL, info->id, info->flags);
	}
}


void
BSystemCheck::_CheckEsp(BPartition* partition)
{
	BDiskDevice* device = partition->Device();
	system_check_mounted mounted;
	mounted.volume = -1;
	if ((fFlags & B_SYSTEM_CHECK_MAY_MOUNT) != 0)
		partition = system_check_mount(partition, &mounted);
	BPath mountPoint;
	BStringList folders;
	if (mounted.volume >= 0)
		r5_get_esp_system_folders(mounted.mountPoint.Path(), &folders);
	else if (partition != NULL && partition->IsMounted()
		&& partition->GetMountPoint(&mountPoint) == B_OK) {
		r5_get_esp_system_folders(mountPoint.Path(), &folders);
	}
	system_check_unmount(device, mounted);

	for (int32 i = 0; i < folders.CountStrings(); i++) {
		bool isSystem = false;
		BString name = system_check_esp_folder_name(
			folders.StringAt(i).String(), &isSystem);
		_AddSystem(name.String(), folders.StringAt(i).String(), -1, 0);
	}
}


/*!	Adds a system, or merges it with one already seen: a start folder and
	its partition are one system. "Linux" from a partition takes the name
	of a Linux start folder ("Ubuntu"); "Windows" from the Microsoft folder
	and from the partition with Windows/System32 are one.
*/
void
BSystemCheck::_AddSystem(const char* name, const char* espFolder,
	partition_id partition, uint32 flags)
{
	// A start folder of a Linux system: every name that is not Windows,
	// macOS or a BSD (unknown folders are mostly Linux distributions).
	bool linuxFolder = espFolder != NULL && strcmp(name, "Windows") != 0
		&& strcmp(name, "macOS") != 0 && strcmp(name, "FreeBSD") != 0;
	for (int32 i = 0; i < fSystems.CountItems(); i++) {
		system_check_system* system = fSystems.ItemAt(i);
		bool same = system->name == name;
		// A Linux partition and a Linux start folder.
		bool linuxPair = (system->name == "Linux" && linuxFolder
				&& system->esp_folder.Length() == 0)
			|| (strcmp(name, "Linux") == 0 && espFolder == NULL
				&& system->esp_folder.Length() > 0
				&& system->partition < 0
				&& strcasecmp(system->esp_folder.String(), "Microsoft") != 0);
		if (!same && !linuxPair)
			continue;
		if (same && partition >= 0 && system->partition >= 0)
			break;
				// two partitions of the same kind: a second system
		if (espFolder != NULL && system->esp_folder.Length() == 0)
			system->esp_folder = espFolder;
		if (partition >= 0 && system->partition < 0) {
			system->partition = partition;
			system->flags = flags;
		}
		if (system->name == "Linux" && strcmp(name, "Linux") != 0)
			system->name = name;
		return;
	}

	system_check_system* system = new(std::nothrow) system_check_system;
	if (system == NULL)
		return;
	system->name = name;
	if (espFolder != NULL)
		system->esp_folder = espFolder;
	system->partition = partition;
	system->flags = flags;
	// Windows first, as in "Install next to Windows and Ubuntu".
	if (system->name == "Windows")
		fSystems.AddItem(system, 0);
	else
		fSystems.AddItem(system);
}


static int
compare_rooms(const system_check_room* a, const system_check_room* b)
{
	// Free space first (P23), then usable before not usable, then the
	// largest room for R5.
	if (a->needs_resize != b->needs_resize)
		return a->needs_resize ? 1 : -1;
	bool aOK = a->verdict == B_SYSTEM_CHECK_POSSIBLE;
	bool bOK = b->verdict == B_SYSTEM_CHECK_POSSIBLE;
	if (aOK != bOK)
		return aOK ? -1 : 1;
	if (a->r5_maximum != b->r5_maximum)
		return a->r5_maximum > b->r5_maximum ? -1 : 1;
	return 0;
}


void
BSystemCheck::_AddRooms(BDiskDevice& device)
{
	// Free space without a system.
	BPartitioningInfo info;
	if (device.GetPartitioningInfo(&info) == B_OK) {
		for (int32 i = 0; i < info.CountPartitionableSpaces(); i++) {
			off_t offset;
			off_t size;
			if (info.GetPartitionableSpaceAt(i, &offset, &size) != B_OK)
				continue;
			off_t start = align_up(offset);
			off_t end = align_down(offset + size);
			if (end - start < 16 * kMebibyte)
				continue;
					// alignment slack
			system_check_room* room = new(std::nothrow) system_check_room;
			if (room == NULL)
				return;
			room->source = -1;
			room->offset = start;
			room->size = end - start;
			room->other_keeps = 0;
			room->r5_minimum = kSystemCheckR5Minimum;
			room->r5_maximum = end - start;
			room->r5_suggested = std::min(kSystemCheckR5Suggested,
				room->r5_maximum);
			room->needs_resize = false;
			room->verdict = room->r5_maximum >= kSystemCheckR5Minimum
				? B_SYSTEM_CHECK_POSSIBLE : B_SYSTEM_CHECK_TOO_LITTLE_ROOM;
			fRooms.AddItem(room);
		}
	}

	// Each system partition that can be shrunk: today NTFS (ntfsresize).
	// ext4 shrinking is another tool and stays gray (design section 14).
	for (int32 i = 0; i < fSystems.CountItems(); i++) {
		system_check_system* system = fSystems.ItemAt(i);
		system_check_partition* partition = _FindPartition(system->partition);
		if (partition == NULL)
			continue;
		system_check_room* room = new(std::nothrow) system_check_room;
		if (room == NULL)
			return;
		room->source = partition->id;
		room->system_name = system->name;
		room->offset = partition->offset;
		room->size = partition->size;
		room->r5_minimum = kSystemCheckR5Minimum;
		room->needs_resize = true;
		room->other_keeps = 0;
		room->r5_maximum = 0;
		room->r5_suggested = 0;

		uint32 flags = partition->flags;
		if ((flags & B_SYSTEM_CHECK_READ_ERROR) != 0)
			room->verdict = B_SYSTEM_CHECK_DISK_PROBLEM;
		else if ((flags & (B_SYSTEM_CHECK_BITLOCKER | B_SYSTEM_CHECK_LUKS)) != 0)
			room->verdict = B_SYSTEM_CHECK_ENCRYPTED;
		else if ((flags & (B_SYSTEM_CHECK_HIBERNATED
				| B_SYSTEM_CHECK_CACHED_METADATA
				| B_SYSTEM_CHECK_JOURNAL_NOT_CLEAN)) != 0) {
			room->verdict = B_SYSTEM_CHECK_NOT_SHUT_DOWN;
		} else if ((flags & B_SYSTEM_CHECK_NOT_INSPECTED) != 0)
			room->verdict = B_SYSTEM_CHECK_CANNOT_INSPECT;
		else if ((flags & B_SYSTEM_CHECK_NTFS) == 0)
			room->verdict = B_SYSTEM_CHECK_CANNOT_SHRINK;
		else if ((flags & B_SYSTEM_CHECK_READ_ONLY) != 0)
			room->verdict = B_SYSTEM_CHECK_DISK_READ_ONLY;
		else if (partition->used < 0)
			room->verdict = B_SYSTEM_CHECK_SPACE_UNKNOWN;
		else {
			room->other_keeps = align_up(partition->used
				+ kSystemCheckOtherExtra);
			room->r5_maximum = room->other_keeps < partition->size
				? align_down(partition->size - room->other_keeps) : 0;
			room->r5_suggested = std::min(kSystemCheckR5Suggested,
				room->r5_maximum);
			room->verdict = room->r5_maximum >= kSystemCheckR5Minimum
				? B_SYSTEM_CHECK_POSSIBLE : B_SYSTEM_CHECK_TOO_LITTLE_ROOM;
		}
		fRooms.AddItem(room);
	}
	fRooms.SortItems(compare_rooms);
}


void
BSystemCheck::_AddReason(system_check_verdict verdict)
{
	fReasons |= 1U << verdict;
}


void
BSystemCheck::_Decide()
{
	if (fSystems.IsEmpty()) {
		fVerdict = B_SYSTEM_CHECK_NO_OTHER_SYSTEM;
		_AddReason(fVerdict);
		return;
	}

	// The disk as a whole.
	if (fHealth.media_status != B_OK || fHealth.read_errors > 0)
		_AddReason(B_SYSTEM_CHECK_DISK_PROBLEM);
	for (int32 i = 0; i < fPartitions.CountItems(); i++) {
		uint32 flags = fPartitions.ItemAt(i)->flags;
		// BitLocker anywhere on the disk: R5 never writes to it (23 Nov).
		if ((flags & B_SYSTEM_CHECK_BITLOCKER) != 0)
			_AddReason(B_SYSTEM_CHECK_ENCRYPTED);
		// A hibernated Windows or Fast Startup keeps a session that
		// includes this disk's layout; any change can lose its files.
		if ((flags & (B_SYSTEM_CHECK_HIBERNATED | B_SYSTEM_CHECK_CACHED_METADATA
				| B_SYSTEM_CHECK_JOURNAL_NOT_CLEAN)) != 0) {
			_AddReason(B_SYSTEM_CHECK_NOT_SHUT_DOWN);
		}
		// An NTFS volume R5 could not look into may be that hibernated
		// Windows: the same rule, no change to this disk.
		if ((flags & B_SYSTEM_CHECK_NOT_INSPECTED) != 0)
			_AddReason(B_SYSTEM_CHECK_CANNOT_INSPECT);
		if ((flags & B_SYSTEM_CHECK_DYNAMIC_DISK) != 0)
			_AddReason(B_SYSTEM_CHECK_DYNAMIC);
	}
	if (fHealth.read_only)
		_AddReason(B_SYSTEM_CHECK_DISK_READ_ONLY);
	if (fMBR && fPrimaryCount >= 4)
		_AddReason(B_SYSTEM_CHECK_NO_PARTITION_SLOT);
	if (fGPT && !fHasESP)
		_AddReason(B_SYSTEM_CHECK_NO_START_PARTITION);
	if (!fGPT && !fMBR)
		_AddReason(B_SYSTEM_CHECK_DISK_PROBLEM);
			// no partition map R5 knows

	const system_check_room* room = SuggestedRoom();
	if (room == NULL) {
		// Why no place: the reason of the first room, else too little.
		system_check_verdict why = B_SYSTEM_CHECK_TOO_LITTLE_ROOM;
		if (!fRooms.IsEmpty())
			why = fRooms.ItemAt(0)->verdict;
		_AddReason(why);
	}

	// The most important reason (the order of system_check_verdict).
	fVerdict = B_SYSTEM_CHECK_POSSIBLE;
	for (int32 verdict = B_SYSTEM_CHECK_DISK_PROBLEM;
			verdict <= B_SYSTEM_CHECK_TOO_LITTLE_ROOM; verdict++) {
		if ((fReasons & (1U << verdict)) != 0) {
			fVerdict = (system_check_verdict)verdict;
			break;
		}
	}
	if (fVerdict == B_SYSTEM_CHECK_POSSIBLE)
		_AddReason(B_SYSTEM_CHECK_POSSIBLE);
}


system_check_partition*
BSystemCheck::_FindPartition(partition_id id) const
{
	if (id < 0)
		return NULL;
	for (int32 i = 0; i < fPartitions.CountItems(); i++) {
		if (fPartitions.ItemAt(i)->id == id)
			return fPartitions.ItemAt(i);
	}
	return NULL;
}


status_t
BSystemCheck::Archive(BMessage* into) const
{
	if (into == NULL)
		return B_BAD_VALUE;
	into->AddInt32("disk", fDisk);
	into->AddInt32("status", fStatus);
	into->AddInt32("verdict", fVerdict);
	into->AddInt32("reasons", (int32)fReasons);
	into->AddString("names", SystemNames());
	into->AddInt32("health:media", fHealth.media_status);
	into->AddBool("health:read only", fHealth.read_only);
	into->AddInt32("health:read errors", fHealth.read_errors);
	into->AddBool("health:smart", fHealth.smart_available);

	for (int32 i = 0; i < fSystems.CountItems(); i++) {
		const system_check_system* system = fSystems.ItemAt(i);
		into->AddString("system:name", system->name);
		into->AddString("system:esp folder", system->esp_folder);
		into->AddInt32("system:partition", system->partition);
		into->AddInt32("system:flags", (int32)system->flags);
	}
	for (int32 i = 0; i < fPartitions.CountItems(); i++) {
		const system_check_partition* partition = fPartitions.ItemAt(i);
		into->AddInt32("partition:id", partition->id);
		into->AddInt64("partition:offset", partition->offset);
		into->AddInt64("partition:size", partition->size);
		into->AddInt64("partition:used", partition->used);
		into->AddInt32("partition:flags", (int32)partition->flags);
		into->AddString("partition:content", partition->content_type);
		into->AddString("partition:name", partition->volume_name);
		into->AddString("partition:hiberfil", partition->hiber_header);
	}
	const system_check_room* suggested = SuggestedRoom();
	for (int32 i = 0; i < fRooms.CountItems(); i++) {
		const system_check_room* room = fRooms.ItemAt(i);
		into->AddInt32("room:source", room->source);
		into->AddString("room:system", room->system_name);
		into->AddInt64("room:offset", room->offset);
		into->AddInt64("room:size", room->size);
		into->AddInt64("room:other keeps", room->other_keeps);
		into->AddInt64("room:r5 minimum", room->r5_minimum);
		into->AddInt64("room:r5 maximum", room->r5_maximum);
		into->AddInt64("room:r5 suggested", room->r5_suggested);
		into->AddBool("room:needs resize", room->needs_resize);
		into->AddInt32("room:verdict", room->verdict);
		if (room == suggested)
			into->AddInt32("suggested room", i);
	}
	return B_OK;
}


}	// namespace BStorageKit


using namespace BStorageKit;


// #pragma mark - C calls


bool
r5_is_windows_volume(const BPartition* partition)
{
	if (partition == NULL)
		return false;
	BDiskSystem diskSystem;
	if (partition->GetDiskSystem(&diskSystem) != B_OK
		|| diskSystem.ShortName() == NULL) {
		return false;
	}
	const char* name = diskSystem.ShortName();
	if (strcmp(name, "ntfs") == 0)
		return true;
	if (strcmp(name, "fat") != 0 && strcmp(name, "exfat") != 0)
		return false;

	// FAT or exFAT, the EFI system partition included: Windows' when this
	// disk holds Windows. The checks without a mount (a mount here would
	// be a device update in the middle of the caller's own mount).
	const BPartition* device = partition->Device();
	if (device == NULL)
		return false;
	BSystemCheck check(device->ID(), 0);
	if (check.InitCheck() != B_OK)
		return false;
	for (int32 i = 0; i < check.CountSystems(); i++) {
		if (check.SystemAt(i)->name == "Windows")
			return true;
	}
	const uint32 kWindowsFlags = B_SYSTEM_CHECK_NTFS | B_SYSTEM_CHECK_BITLOCKER
		| B_SYSTEM_CHECK_MICROSOFT_RESERVED | B_SYSTEM_CHECK_WINDOWS_RECOVERY
		| B_SYSTEM_CHECK_DYNAMIC_DISK;
	for (int32 i = 0; i < check.CountPartitions(); i++) {
		if ((check.PartitionAt(i)->flags & kWindowsFlags) != 0)
			return true;
	}
	return false;
}


bool
r5_is_haiku_loader(const char* path)
{
	// Moved here from the installer's DiskList.cpp on 14 Dec 2026, so the
	// update service checks with the same rule.
	// scripts/check-loader-mark.py reads this list and looks for it in the
	// loader of every build. A mark stays in the list for good: loaders on
	// people's disks have it.
	static const char* const kLoaderMarks[] = {
		// Logged by main.cpp of the loader, Haiku's and R5's.
		"Welcome to the Haiku boot loader!",
		// The title of Haiku's boot menu, and of R5's until Dec 2026.
		"Haiku Boot Loader",
	};
	size_t longestMark = 0;
	for (size_t i = 0; i < B_COUNT_OF(kLoaderMarks); i++)
		longestMark = std::max(longestMark, strlen(kLoaderMarks[i]));
	if (path == NULL)
		return false;
	BFile file(path, B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return false;
	// Read in blocks; the last bytes of a block stay in front of the next,
	// so a mark across two blocks is found too. The block is on the heap:
	// the Installer also calls this on its window thread.
	const size_t bufferSize = 64 * 1024;
	char* buffer = new(std::nothrow) char[bufferSize];
	if (buffer == NULL)
		return false;
	bool found = false;
	size_t kept = 0;
	while (!found) {
		ssize_t bytesRead = file.Read(buffer + kept, bufferSize - kept);
		if (bytesRead <= 0)
			break;
		size_t length = kept + bytesRead;
		for (size_t i = 0; i < B_COUNT_OF(kLoaderMarks) && !found; i++) {
			found = memmem(buffer, length, kLoaderMarks[i],
				strlen(kLoaderMarks[i])) != NULL;
		}
		kept = std::min(length, longestMark - 1);
		memmove(buffer, buffer + length - kept, kept);
	}
	delete[] buffer;
	return found;
}


status_t
r5_get_esp_system_folders(const char* mountPoint, BStringList* folders)
{
	if (mountPoint == NULL || folders == NULL)
		return B_BAD_VALUE;
	BPath efiPath(mountPoint, "EFI");
	BDirectory efi(efiPath.Path());
	BEntry entry;
	while (efi.InitCheck() == B_OK && efi.GetNextEntry(&entry) == B_OK) {
		char folder[B_FILE_NAME_LENGTH];
		if (entry.GetName(folder) != B_OK || !entry.IsDirectory())
			continue;
		bool isSystem = false;
		system_check_esp_folder_name(folder, &isSystem);
		if (isSystem)
			folders->Add(folder);
	}
	return efi.InitCheck();
}
