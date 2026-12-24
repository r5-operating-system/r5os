/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DiskList.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <new>

#include <Bitmap.h>
#include <Catalog.h>
#include <Directory.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceTypes.h>
#include <Drivers.h>
#include <Entry.h>
#include <File.h>
#include <Partition.h>
#include <PartitioningInfo.h>
#include <Path.h>
#include <R5RecoveryPartition.h>
#include <R5Storage.h>
#include <StringForSize.h>
#include <StringList.h>
#include <Volume.h>
#include <r5_efi_vars.h>

#include "InstallLog.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerDisks"


const char* kInstallEFIType = "EFI system data";
static const char* kBootPath = "/boot";
static const off_t kMegabyte = 1000LL * 1000;
static const off_t kGigabyte = 1000LL * kMegabyte;
// Free space smaller than this is alignment slack, not a card.
static const off_t kSmallestFreeSpace = 16LL * 1024 * 1024;


BString
install_size_string(off_t bytes)
{
	// Haiku's own notation, the same as DriveSetup and Tracker (owner,
	// 7 Dec 2026).
	char text[64];
	return BString(string_for_size((double)bytes, text, sizeof(text)));
}


InstallPartition::InstallPartition()
	:
	id(-1),
	parent(-1),
	offset(0),
	size(0),
	freeSpace(false),
	selectable(false),
	hasFiles(false),
	tooSmall(false),
	earlierR5(false),
	fits(false),
	neededSize(0)
{
}


InstallDisk::InstallDisk()
	:
	id(-1),
	size(0),
	hasWindows(false),
	otherSystem(false),
	nextToWindows(false),
	windowsAsleep(false),
	hasESP(false),
	supported(true),
	selectable(false),
	neededSize(0),
	partitionNeeded(0),
	systemFraction(0),
	usedFraction(0),
	icon(NULL)
{
}


InstallDisk::~InstallDisk()
{
	delete icon;
}


static bool
type_is(const char* type, const char* name)
{
	return type != NULL && name != NULL && strcmp(type, name) == 0;
}


static bool
is_ntfs(BPartition* partition)
{
	return type_is(partition->ContentType(), "NT File System");
}


static bool
is_system_part(BPartition* partition)
{
	const char* type = partition->Type();
	return type_is(type, kInstallEFIType)
		|| type_is(type, "Microsoft Reserved")
		|| type_is(type, "Microsoft Recovery")
		|| type_is(type, "BIOS boot data")
		|| r5_is_recovery_partition_type(type);
}


static off_t
used_bytes(BPartition* partition)
{
	if (partition->IsMounted()) {
		BVolume volume;
		if (partition->GetVolume(&volume) == B_OK) {
			off_t used = volume.Capacity() - volume.FreeBytes();
			if (used >= 0)
				return used;
		}
	}
	return partition->Size();
}


static bool
mounted_windows(BPartition* partition)
{
	if (!is_ntfs(partition) || !partition->IsMounted())
		return false;
	BPath mountPoint;
	if (partition->GetMountPoint(&mountPoint) != B_OK)
		return false;
	BPath system(mountPoint.Path(), "Windows/System32");
	struct stat st;
	return stat(system.Path(), &st) == 0 && S_ISDIR(st.st_mode);
}

partition_id
install_find_esp(BDiskDevice& device)
{
	if (!type_is(device.ContentType(), kPartitionTypeEFI))
		return -1;
	for (int32 i = 0; i < device.CountChildren(); i++) {
		BPartition* child = device.ChildAt(i);
		if (type_is(child->Type(), kInstallEFIType)
			&& type_is(child->ContentType(), kPartitionTypeFAT32)
			&& !child->IsReadOnly()) {
			return child->ID();
		}
	}
	return -1;
}


// The partition types of other systems (the names of Haiku's GPT module,
// gpt_known_guids.h). "Windows data" alone is also used for FAT and exFAT
// data, so Windows counts by its reserved and recovery partitions or by
// NTFS with a Windows folder.
static bool
is_other_system_type(const char* type)
{
	if (type == NULL)
		return false;
	static const char* kPrefixes[] = {
		"Microsoft Reserved", "Microsoft Recovery", "Microsoft LDM",
		"Linux", "Apple", "ChromeOS", "FreeBSD", "MidnightBSD", "NetBSD",
		"OpenBSD", "DragonFlyBSD", "Freedesktop", "Systemd", "Solaris", "QNX",
		"VMware"
	};
	for (size_t i = 0; i < sizeof(kPrefixes) / sizeof(kPrefixes[0]); i++) {
		if (strncmp(type, kPrefixes[i], strlen(kPrefixes[i])) == 0)
			return true;
	}
	return false;
}


bool
install_esp_has_other_system(const char* mountPoint, bool* windows)
{
	if (windows != NULL)
		*windows = false;
	// The start folders as BSystemCheck reads them: a computer maker's
	// tools folder (HP, Dell, ...) is no system.
	BStringList folders;
	r5_get_esp_system_folders(mountPoint, &folders);
	bool other = !folders.IsEmpty();
	for (int32 i = 0; windows != NULL && i < folders.CountStrings(); i++) {
		if (strcasecmp(folders.StringAt(i).String(), "Microsoft") == 0)
			*windows = true;
	}
	BPath efiPath(mountPoint, "EFI");
	BEntry entry;
	// The fallback loaders, one per architecture (BOOTX64.EFI, BOOTAA64.EFI,
	// ...); the kept ones have an "_" (BOOTX64_old.EFI).
	BPath bootPath(efiPath.Path(), "BOOT");
	BDirectory boot(bootPath.Path());
	while (!other && boot.InitCheck() == B_OK
		&& boot.GetNextEntry(&entry) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) != B_OK || !entry.IsFile())
			continue;
		size_t length = strlen(name);
		if (length < 8 || strncasecmp(name, "BOOT", 4) != 0
			|| strcasecmp(name + length - 4, ".EFI") != 0
			|| strchr(name, '_') != NULL) {
			continue;
		}
		BPath loader(bootPath.Path(), name);
		if (!r5_is_haiku_loader(loader.Path()))
			other = true;
	}
	return other;
}


bool
install_esp_has_non_windows_system(const char* mountPoint)
{
	BStringList folders;
	r5_get_esp_system_folders(mountPoint, &folders);
	bool windows = false;
	for (int32 i = 0; i < folders.CountStrings(); i++) {
		if (strcasecmp(folders.StringAt(i).String(), "Microsoft") == 0)
			windows = true;
		else
			return true;
	}
	if (windows)
		return false;
	// No Windows folder: a fallback loader that is not R5's or Haiku's
	// belongs to a system R5 does not know.
	bool unused;
	return install_esp_has_other_system(mountPoint, &unused);
}


/*!	The EFI partition's start files, when it is mounted already. The scan
	does not mount it: a mount is a device update, and every device update
	scans again. The worker mounts it before it writes
	(r5_prepare_partition()).
*/
static bool
mounted_esp_has_other_system(BDiskDevice& device, bool* windows)
{
	if (windows != NULL)
		*windows = false;
	partition_id espID = install_find_esp(device);
	BPartition* esp = espID >= 0 ? device.FindDescendant(espID) : NULL;
	BPath mountPoint;
	if (esp == NULL || !esp->IsMounted()
		|| esp->GetMountPoint(&mountPoint) != B_OK) {
		return false;
	}
	return install_esp_has_other_system(mountPoint.Path(), windows);
}


/*!	The device update of SystemCheck's own read-only mount does not change
	it, so its answer is kept; DriveSetup's changes do.
*/
BString
install_disk_layout(BPartition* partition)
{
	BString layout;
	layout.SetToFormat("%" B_PRIdOFF "+%" B_PRIdOFF ":%s:%s;",
		partition->Offset(), partition->Size(),
		partition->Type() != NULL ? partition->Type() : "",
		partition->ContentType() != NULL ? partition->ContentType() : "");
	for (int32 i = 0; i < partition->CountChildren(); i++)
		layout << "(" << install_disk_layout(partition->ChildAt(i)) << ")";
	return layout;
}


bool
install_has_other_system(BDiskDevice& device)
{
	for (int32 i = 0; i < device.CountChildren(); i++) {
		BPartition* child = device.ChildAt(i);
		if (is_other_system_type(child->Type()) || mounted_windows(child))
			return true;
	}
	return mounted_esp_has_other_system(device, NULL);
}


bool
install_has_non_windows_system(BDiskDevice& device)
{
	for (int32 i = 0; i < device.CountChildren(); i++) {
		const char* type = device.ChildAt(i)->Type();
		// Windows' own reserved and recovery partitions; a dynamic disk
		// ("Microsoft LDM") is not plain Windows and stays out.
		if (is_other_system_type(type)
			&& !type_is(type, "Microsoft Reserved")
			&& !type_is(type, "Microsoft Recovery")) {
			return true;
		}
	}
	partition_id espID = install_find_esp(device);
	BPartition* esp = espID >= 0 ? device.FindDescendant(espID) : NULL;
	BPath mountPoint;
	if (esp == NULL || !esp->IsMounted()
		|| esp->GetMountPoint(&mountPoint) != B_OK) {
		return false;
	}
	return install_esp_has_non_windows_system(mountPoint.Path());
}


bool
install_partition_usable(BPartition* partition)
{
	// Without a file system, only a partition without a type or of R5's
	// own type: one of another system stays gray.
	const char* contentType = partition->ContentType();
	bool bfs = type_is(contentType, kPartitionTypeBFS);
	bool ownType = partition->Type() == NULL || strlen(partition->Type()) == 0
		|| type_is(partition->Type(), kPartitionTypeBFS);
	return !partition->IsReadOnly() && !partition->IsDevice()
		&& partition->CountChildren() == 0
		&& ((contentType == NULL && ownType) || bfs)
		&& !is_system_part(partition);
}


off_t
install_minimum_floor()
{
	return 4 * kGigabyte;
}


partition_id
install_find_recovery(BDiskDevice& device)
{
	for (int32 i = 0; i < device.CountChildren(); i++) {
		BPartition* child = device.ChildAt(i);
		if (r5_is_recovery_partition_type(child->Type())
			&& !child->IsReadOnly()
			&& child->Size() >= R5_RECOVERY_PARTITION_SIZE
				- R5_RECOVERY_PARTITION_SLACK) {
			return child->ID();
		}
	}
	return -1;
}


off_t
install_align_up(off_t offset)
{
	const off_t kAlignment = 1024LL * 1024;
	return (offset + kAlignment - 1) / kAlignment * kAlignment;
}


off_t
install_align_down(off_t offset)
{
	const off_t kAlignment = 1024LL * 1024;
	return offset / kAlignment * kAlignment;
}


status_t
install_sector_size(const BDiskDevice& device, uint32& sectorSize)
{
	sectorSize = 0;
	BPath path;
	status_t status = device.GetPath(&path);
	if (status != B_OK)
		return status;
	int fd = open(path.Path(), O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return errno;
	device_geometry geometry;
	if (ioctl(fd, B_GET_GEOMETRY, &geometry, sizeof(geometry)) != 0)
		status = errno;
	close(fd);
	if (status != B_OK)
		return status;
	sectorSize = geometry.bytes_per_sector;
	return sectorSize > 0 ? B_OK : B_ERROR;
}


/*!	Whether the computer started through EFI. The device is there on every
	EFI start, in Safe mode too, and never on a BIOS start; only x86 computers
	have a BIOS.
*/
static bool
started_through_efi()
{
#if defined(__x86_64__) || defined(__i386__)
	struct stat info;
	return stat(R5_EFI_VARS_DEVICE, &info) == 0;
#else
	return true;
#endif
}


status_t
install_check_sector_size(const BDiskDevice& device)
{
	uint32 sectorSize;
	status_t status = install_sector_size(device, sectorSize);
	if (status != B_OK) {
		install_log("Disk %" B_PRId32 ": sector size not known: %s",
			device.ID(), strerror(status));
		return status;
	}
	if (sectorSize != 512 && sectorSize != 4096) {
		install_log("Disk %" B_PRId32 ": R5 cannot start from sectors of %"
			B_PRIu32 " bytes", device.ID(), sectorSize);
		return B_NOT_SUPPORTED;
	}
	// Only the EFI loader reads a partition map in sectors of 4096 bytes.
	if (sectorSize == 4096 && !started_through_efi()) {
		install_log("Disk %" B_PRId32 ": R5 cannot start from sectors of 4096 "
			"bytes on a computer that started through BIOS", device.ID());
		return B_NOT_SUPPORTED;
	}
	return B_OK;
}


off_t
install_room_next_to_recovery(off_t offset, off_t size)
{
	off_t end = install_align_down(offset + size);
	off_t start = install_align_up(offset);
	off_t r5End = install_align_down(end - R5_RECOVERY_PARTITION_SIZE);
	return r5End - start;
}


bool
install_erased_disk_fits(off_t diskSize, off_t minimum)
{
	// A GUID partition map takes a header and 16 KiB of entries at the
	// start and again at the end of the disk (Haiku's gpt module: 128
	// entries of 128 bytes), at most 20 KiB with 4 KiB blocks. 64 KiB is
	// kept at each end, so the room is never more than the disk gives.
	const off_t kMapReserve = 64LL * 1024;
	off_t efiOffset = install_align_up(kMapReserve);
	off_t r5Offset = install_align_up(efiOffset + kInstallEFISize);
	off_t spaceEnd = install_align_down(diskSize - kMapReserve);
	if (spaceEnd <= r5Offset)
		return false;
	off_t room = install_room_next_to_recovery(r5Offset,
		spaceEnd - r5Offset);
	// The worker gives R5's partition the minimum without the EFI
	// partition, which has its own.
	return room > 0 && room >= minimum - kInstallEFISize;
}


off_t
install_erased_disk_needed(off_t minimum)
{
	// install_erased_disk_fits() turned around: R5's partition right after
	// the EFI partition, the recovery partition after it on a 1 MiB
	// boundary, and the 64 KiB kept for the partition map at the end.
	const off_t kMapReserve = 64LL * 1024;
	off_t efiOffset = install_align_up(kMapReserve);
	off_t r5Offset = install_align_up(efiOffset + kInstallEFISize);
	off_t r5Size = std::max(minimum - kInstallEFISize, (off_t)1);
	return install_align_up(r5Offset + r5Size) + R5_RECOVERY_PARTITION_SIZE
		+ kMapReserve;
}


off_t
install_partition_needed(off_t offset, off_t minimum, bool hasRecovery)
{
	if (hasRecovery)
		return minimum;
	// install_room_next_to_recovery() turned around: R5 starts on the next
	// 1 MiB boundary and ends on one, and the recovery partition follows.
	return install_align_up(offset) - offset + install_align_up(minimum)
		+ R5_RECOVERY_PARTITION_SIZE;
}


BPartition*
install_r5_partition_before(BPartition* recovery)
{
	if (recovery == NULL || recovery->Parent() == NULL
		|| !r5_is_recovery_partition_type(recovery->Type())) {
		return NULL;
	}
	BPartition* parent = recovery->Parent();
	BPartition* before = NULL;
	for (int32 i = 0; i < parent->CountChildren(); i++) {
		BPartition* child = parent->ChildAt(i);
		if (child == recovery || child->Offset() >= recovery->Offset())
			continue;
		if (before == NULL || child->Offset() > before->Offset())
			before = child;
	}
	// Nothing between the two but the 1 MiB boundary.
	if (before == NULL || before->Type() == NULL
		|| strcmp(before->Type(), kPartitionTypeBFS) != 0
		|| before->IsDevice() || before->CountChildren() > 0
		|| before->Offset() + before->Size() > recovery->Offset()
		|| recovery->Offset() - (before->Offset() + before->Size())
			>= 1024LL * 1024) {
		return NULL;
	}
	return before;
}


static const char* kMarkerPartition = "r5-partition=";


BString
install_recovery_marker_text(const BPartition* r5)
{
	BString text("R5 Operating System recovery partition\n");
	BString line;
	line.SetToFormat("%s%" B_PRIdOFF "+%" B_PRIdOFF "\n", kMarkerPartition,
		r5->Offset(), r5->Size());
	text << line;
	return text;
}


BPartition*
install_recovery_r5_partition(BPartition* recovery)
{
	if (recovery == NULL || recovery->Parent() == NULL)
		return NULL;

	// The marker is root's own file on the running recovery system, a few
	// lines long (r5_is_recovery_system() checked it).
	char text[512];
	BFile marker(R5_RECOVERY_MARKER_PATH, B_READ_ONLY);
	ssize_t length = marker.InitCheck() == B_OK
		? marker.Read(text, sizeof(text) - 1) : -1;
	if (length < 0) {
		install_log("Recovery: the marker cannot be read");
		return NULL;
	}
	text[length] = '\0';
	const char* line = strstr(text, kMarkerPartition);
	if (line == NULL)
		return install_r5_partition_before(recovery);

	char* end;
	off_t offset = strtoll(line + strlen(kMarkerPartition), &end, 10);
	off_t size = *end == '+' ? strtoll(end + 1, NULL, 10) : 0;
	BPartition* parent = recovery->Parent();
	for (int32 i = 0; size > 0 && i < parent->CountChildren(); i++) {
		BPartition* child = parent->ChildAt(i);
		if (child != recovery && child->Offset() == offset
			&& child->Size() == size && child->CountChildren() == 0
			&& !r5_is_recovery_partition_type(child->Type())) {
			return child;
		}
	}
	install_log("Recovery: no partition at %" B_PRIdOFF " of %" B_PRIdOFF
		" bytes, where its R5 was", offset, size);
	return NULL;
}


bool
install_is_earlier_r5(BDiskDevice& device, BPartition* partition)
{
	partition_id recovery = install_find_recovery(device);
	if (recovery < 0 || partition == NULL
		|| !install_partition_usable(partition)) {
		return false;
	}
	BPartition* before
		= install_r5_partition_before(device.FindDescendant(recovery));
	return before != NULL && before->ID() == partition->ID();
}


DiskList::DiskList()
	:
	fSource(-1),
	fMinimumSize(install_minimum_floor())
{
}


int32
DiskList::CountDisks() const
{
	return fDisks.CountItems();
}


InstallDisk*
DiskList::DiskAt(int32 index) const
{
	return fDisks.ItemAt(index);
}


InstallDisk*
DiskList::DiskWithID(partition_id id) const
{
	for (int32 i = 0; i < fDisks.CountItems(); i++) {
		if (fDisks.ItemAt(i)->id == id)
			return fDisks.ItemAt(i);
	}
	return NULL;
}


static BBitmap*
disk_icon(BDiskDevice& device, float side)
{
	// BPartition::GetIcon() fills a bitmap of any size, with the old
	// icon when the device has no vector one.
	BBitmap* icon = new(std::nothrow) BBitmap(BRect(0, 0, side - 1, side - 1),
		0, B_RGBA32);
	if (icon == NULL || icon->InitCheck() != B_OK
		|| device.GetIcon(icon, (icon_size)(int32)side) != B_OK) {
		delete icon;
		icon = NULL;
	}
	return icon;
}


// The model name the disk driver gives (B_GET_DEVICE_NAME), which the
// disk device manager keeps as the device's name; DriveSetup shows the same.
// Spaces trimmed and runs of them made one; at most 32 characters.
static BString
device_model(BDiskDevice& device)
{
	BString model(device.Name() != NULL ? device.Name() : "");
	model.Trim();
	while (model.FindFirst("  ") >= 0)
		model.ReplaceAll("  ", " ");
	if (model.CountChars() > 32) {
		model.TruncateChars(31);
		model.Trim();
		model << "\xe2\x80\xa6";
	}
	return model;
}


static int
compare_partitions(const InstallPartition* a, const InstallPartition* b)
{
	if (a->offset < b->offset)
		return -1;
	return a->offset > b->offset ? 1 : 0;
}


status_t
DiskList::Scan(float iconSide)
{
	fDisks.MakeEmpty();
	fSource = -1;
	BDiskDeviceRoster roster;

	// The source: the volume R5 runs from, the installation medium. Its disk
	// is never listed (answer 5).
	partition_id bootDevice = -1;
	BDiskDevice bootDisk;
	BPartition* bootPartition = NULL;
	if (roster.FindPartitionByMountPoint(kBootPath, &bootDisk, &bootPartition)
			== B_OK) {
		fSource = bootPartition->ID();
		bootDevice = bootDisk.ID();
		BVolume volume;
		if (bootPartition->GetVolume(&volume) == B_OK) {
			off_t used = volume.Capacity() - volume.FreeBytes();
			// What the copy needs, a fifth more for the first start, and
			// the EFI partition.
			off_t needed = used + used / 5 + kInstallEFISize;
			fMinimumSize = std::max(install_minimum_floor(), needed);
			// The recovery partition gets the same copy and must keep room
			// for one update of it (R5RecoveryPartition.h, #5199).
			install_log("Scan: the medium uses %" B_PRIdOFF " bytes; the "
				"recovery partition is %" B_PRIdOFF " bytes%s", used,
				(off_t)R5_RECOVERY_PARTITION_SIZE,
				2 * used > R5_RECOVERY_PARTITION_SIZE
					? ", too small for the system and one update" : "");
		}
	} else {
		// Without knowing the medium no disk is listed, as the worker
		// refuses every disk then (r5_is_installation_medium()).
		install_log("Scan: the disk of %s is not known, no disk is listed",
			kBootPath);
		return B_ENTRY_NOT_FOUND;
	}
	install_log("Scan: source partition %" B_PRId32 ", device %" B_PRId32
		", minimum size %" B_PRIdOFF, fSource, bootDevice, fMinimumSize);

	int32 internalCount = 0;
	BDiskDevice device;
	while (roster.GetNextDevice(&device) == B_OK) {
		BPath path;
		if (device.GetPath(&path) != B_OK || path.Path() == NULL) {
			// A disk that went away while it was read (a USB disk taken
			// out): not listed (installer and recovery audit A12).
			install_log("Scan: disk %" B_PRId32 " has no path, skipped",
				device.ID());
			continue;
		}
		if (device.ID() == bootDevice) {
			install_log("Scan: %s is the installation medium, not listed",
				path.Path());
			continue;
		}
		if (!device.HasMedia() || device.IsReadOnlyMedia()
			|| device.IsReadOnly() || device.IsFile()
			|| device.Size() <= 0) {
			install_log("Scan: %s skipped (no media, read-only or a file)",
				path.Path());
			continue;
		}
		InstallDisk* disk = new(std::nothrow) InstallDisk;
		if (disk == NULL || !fDisks.AddItem(disk)) {
			delete disk;
			return B_NO_MEMORY;
		}
		disk->id = device.ID();
		disk->path = path.Path();
		disk->size = device.Size();
		disk->icon = disk_icon(device, iconSide);
		disk->model = device_model(device);
		// A disk that cannot be asked now is not grey for that: the worker
		// asks again before it deletes anything.
		disk->supported = install_check_sector_size(device)
			!= B_NOT_SUPPORTED;

		bool usb = strstr(path.Path(), "/usb/") != NULL;
		if (usb || device.IsRemovableMedia()) {
			disk->name = usb ? B_TRANSLATE("USB disk")
				: B_TRANSLATE("Removable disk");
		} else {
			internalCount++;
			if (internalCount == 1)
				disk->name = B_TRANSLATE("Internal disk");
			else {
				disk->name.SetToFormat(B_TRANSLATE("Internal disk %" B_PRId32),
					internalCount);
			}
		}

		// Partitions, what is on the disk and how full it is.
		off_t systemBytes = 0;
		off_t usedBytes = 0;
		bool anyContent = false;
		bool msSystem = false;
		BString firstName;
		BPartition* largestNTFS = NULL;
		// The largest unreadable "Windows data" partition: Windows with
		// BitLocker.
		BPartition* lockedWindows = NULL;
		bool partitioned = device.ContainsPartitioningSystem();
		if (!partitioned && device.ContentType() != NULL) {
			// A file system on the whole disk.
			anyContent = true;
			usedBytes = used_bytes(&device);
			firstName = device.ContentName();
		}
		for (int32 i = 0; partitioned && i < device.CountChildren(); i++) {
			BPartition* child = device.ChildAt(i);
			if (is_system_part(child)) {
				systemBytes += child->Size();
				if (type_is(child->Type(), "Microsoft Reserved")
					|| type_is(child->Type(), "Microsoft Recovery"))
					msSystem = true;
				continue;
			}
			// A partition counts as used, also when R5 cannot read it: it may
			// be encrypted (BitLocker) or a file system R5 does not know.
			anyContent = true;
			if (child->ContentType() != NULL) {
				usedBytes += used_bytes(child);
				if (firstName.Length() == 0 && child->ContentName() != NULL)
					firstName = child->ContentName();
			} else {
				usedBytes += child->Size();
				if (type_is(child->Type(), "Windows data")
					&& (lockedWindows == NULL
						|| child->Size() > lockedWindows->Size())) {
					lockedWindows = child;
				}
			}
			if (mounted_windows(child))
				disk->hasWindows = true;
			if (is_ntfs(child) && (largestNTFS == NULL
					|| child->Size() > largestNTFS->Size()))
				largestNTFS = child;
		}
		if (msSystem && (largestNTFS != NULL || lockedWindows != NULL))
			disk->hasWindows = true;
		bool espWindows = false;
		if (mounted_esp_has_other_system(device, &espWindows) && espWindows)
			disk->hasWindows = true;
		if (largestNTFS == NULL && disk->hasWindows)
			largestNTFS = lockedWindows;
		disk->otherSystem = disk->hasWindows || install_has_other_system(device);
		disk->hasESP = install_find_esp(device) >= 0;
		// "Choose a partition myself" needs the disk's EFI partition for R5's
		// start files, and no other system whose start files R5 would touch
		// (owner, 7 Dec 2026). Next to Windows only the free space can be
		// used: R5's loader goes to EFI/R5 with its own firmware entry, and
		// Windows' partitions and start files stay as they are (owner, 14
		// Dec 2026).
		bool partitionable = disk->supported && disk->hasESP
			&& !disk->otherSystem;
		disk->nextToWindows = disk->supported && disk->hasWindows
			&& disk->hasESP
			&& !install_has_non_windows_system(device);

		if (usb && firstName.Length() > 0) {
			BString quoted;
			quoted.SetToFormat(B_TRANSLATE("USB disk \xE2\x80\x9C%s\xE2\x80\x9D"),
				firstName.String());
			disk->name = quoted;
		}
		if (disk->hasWindows)
			disk->contents = "Windows";
		else if (anyContent)
			disk->contents = B_TRANSLATE("Files");
		else
			disk->contents = B_TRANSLATE("Empty");
		disk->systemFraction = (float)((double)systemBytes / disk->size);
		disk->usedFraction = (float)((double)usedBytes / disk->size);
		// Every install makes the recovery partition of 6 GB too
		// (docs/design/INSTALLER.md, section 16). Erasing makes a new one;
		// a partition or free space next to an earlier R5's recovery
		// partition uses that one again, and needs no more room.
		// What fits is counted as the worker lays it out: the partition
		// map, the EFI partition and the 1 MiB boundaries take room too, so
		// a disk at the edge is gray here instead of failing after the
		// erase (installer and recovery audit A2).
		disk->selectable = disk->supported
			&& install_erased_disk_fits(disk->size, fMinimumSize);
		disk->neededSize = install_erased_disk_needed(fMinimumSize);
		bool hasRecovery = install_find_recovery(device) >= 0;
		disk->partitionNeeded = install_partition_needed(0, fMinimumSize,
			hasRecovery);
		disk->layout = install_disk_layout(&device);

		// The partition cards (answer 24, P9). Only the top level: an
		// extended MBR partition is shown as one card.
		if (partitioned) {
			for (int32 i = 0; i < device.CountChildren(); i++) {
				BPartition* child = device.ChildAt(i);
				if (type_is(child->Type(), "Microsoft Reserved"))
					continue;
				InstallPartition* card = new(std::nothrow) InstallPartition;
				if (card == NULL || !disk->partitions.AddItem(card)) {
					delete card;
					return B_NO_MEMORY;
				}
				card->id = child->ID();
				card->parent = device.ID();
				card->offset = child->Offset();
				card->size = child->Size();
				if (child->ContentName() != NULL)
					card->name = child->ContentName();
				const char* contentType = child->ContentType();
				if (type_is(child->Type(), kInstallEFIType))
					card->title = B_TRANSLATE("Start files");
				else if (type_is(child->Type(), "Microsoft Recovery"))
					card->title = B_TRANSLATE("Windows recovery");
				else if (r5_is_recovery_partition_type(child->Type()))
					card->title = B_TRANSLATE("R5 recovery");
				else if (child == largestNTFS && disk->hasWindows)
					card->title = "Windows";
				else if (contentType == NULL)
					card->title = B_TRANSLATE("Unknown contents");
				else if (child->ContentName() != NULL
					&& child->ContentName()[0] != '\0')
					card->title = child->ContentName();
				else
					card->title = B_TRANSLATE("Files");
				// Every existing partition asks before it is erased: R5 cannot
				// tell an empty partition from one it cannot read.
				card->hasFiles = true;
				// The same rule the worker checks again before it writes.
				bool fits = hasRecovery ? child->Size() >= fMinimumSize
					: install_room_next_to_recovery(child->Offset(),
						child->Size()) >= fMinimumSize;
				card->earlierR5 = install_is_earlier_r5(device, child);
				bool usable = (partitionable
						&& install_partition_usable(child))
					|| (disk->nextToWindows && card->earlierR5);
				card->fits = fits;
				card->selectable = usable && fits;
				card->tooSmall = usable && !fits;
				card->neededSize = install_partition_needed(child->Offset(),
					fMinimumSize, hasRecovery);
			}
			// The free spaces are only known while the disk is prepared for
			// changes (BPartition::GetPartitioningInfo() is B_NO_INIT
			// otherwise), as DriveSetup's DiskView does; nothing is changed.
			BPartitioningInfo info;
			status_t prepared = device.PrepareModifications();
			status_t infoStatus = prepared == B_OK
				? device.GetPartitioningInfo(&info) : prepared;
			// CancelModifications() reads the device again (_SetTo()): the
			// partition objects from above, such as child and largestNTFS,
			// are gone after it. Only the device and info are used below.
			if (prepared == B_OK)
				device.CancelModifications();
			if (infoStatus != B_OK) {
				install_log("Scan: %s: free space not known: %s",
					path.Path(), strerror(infoStatus));
			}
			if (infoStatus == B_OK) {
				for (int32 i = 0; i < info.CountPartitionableSpaces(); i++) {
					off_t offset;
					off_t size;
					if (info.GetPartitionableSpaceAt(i, &offset, &size) != B_OK)
						continue;
					// Aligned to 1 MiB, as the new partition will be; what
					// is left after that is measured, so a small gap gives
					// no "Free space" card of 0 bytes.
					off_t aligned = install_align_up(offset);
					off_t end = (offset + size) / (1024LL * 1024) * (1024LL * 1024);
					if (end <= aligned || end - aligned < kSmallestFreeSpace)
						continue;
					InstallPartition* card = new(std::nothrow) InstallPartition;
					if (card == NULL || !disk->partitions.AddItem(card)) {
						delete card;
						return B_NO_MEMORY;
					}
					card->parent = device.ID();
					card->offset = aligned;
					card->size = end - aligned;
					card->freeSpace = true;
					card->title = B_TRANSLATE("Free space");
					bool fits = hasRecovery ? card->size >= fMinimumSize
						: install_room_next_to_recovery(card->offset,
							card->size) >= fMinimumSize;
					bool usable = partitionable || disk->nextToWindows;
					card->fits = fits;
					card->selectable = usable && fits;
					card->tooSmall = usable && !fits;
					card->neededSize = install_partition_needed(card->offset,
						fMinimumSize, hasRecovery);
				}
			}
			disk->partitions.SortItems(compare_partitions);
		} else {
			// No partition table: the whole disk is one card.
			InstallPartition* card = new(std::nothrow) InstallPartition;
			if (card == NULL || !disk->partitions.AddItem(card)) {
				delete card;
				return B_NO_MEMORY;
			}
			card->id = device.ID();
			card->parent = -1;
			card->size = device.Size();
			card->title = device.ContentType() != NULL
				? B_TRANSLATE("Files") : B_TRANSLATE("Empty");
			card->hasFiles = device.ContentType() != NULL;
			card->selectable = false;
		}

		install_log("Scan: %s \"%s\", %" B_PRIdOFF " bytes, %s, %" B_PRId32
			" partition cards%s, erasing needs %" B_PRIdOFF " bytes",
			path.Path(), disk->name.String(), disk->size,
			disk->contents.String(), disk->partitions.CountItems(),
			disk->selectable ? ""
				: disk->supported ? ", too small" : ", not supported",
			disk->neededSize);
	}
	return B_OK;
}


BString
install_with_model(const InstallDisk* disk, const BString& rest)
{
	if (disk == NULL || disk->model.Length() == 0)
		return rest;
	BString line;
	line.SetToFormat("%s \xc2\xb7 %s", disk->model.String(), rest.String());
	return line;
}


BString
install_disk_detail(const InstallDisk* disk)
{
	if (disk == NULL)
		return BString();
	BString size = install_size_string(disk->size);
	if (disk->model.Length() == 0)
		return size;
	BString detail;
	detail.SetToFormat("%s, %s", disk->model.String(), size.String());
	return detail;
}
