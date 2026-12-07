/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DiskList.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <algorithm>
#include <new>

#include <Bitmap.h>
#include <Catalog.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceTypes.h>
#include <IconUtils.h>
#include <Partition.h>
#include <PartitioningInfo.h>
#include <Path.h>
#include <Volume.h>

#include "InstallLog.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerDisks"


static const char* kBootPath = "/boot";
static const off_t kMegabyte = 1000LL * 1000;
static const off_t kGigabyte = 1000LL * kMegabyte;
// Free space smaller than this is alignment slack, not a card.
static const off_t kSmallestFreeSpace = 16LL * 1024 * 1024;
// The EFI partition the erase path makes (256 MiB, as air/OS).
static const off_t kEFISize = 256LL * 1024 * 1024;


BString
install_size_string(off_t bytes)
{
	static const char* const kUnits[] = { "KB", "MB", "GB", "TB" };
	double value = (double)bytes / 1000.0;
	int32 unit = 0;
	while (value >= 1000.0 && unit < 3) {
		value /= 1000.0;
		unit++;
	}
	BString text;
	if (value < 10.0 && (value - (int64)value) >= 0.05)
		text.SetToFormat("%.1f %s", value, kUnits[unit]);
	else
		text.SetToFormat("%" B_PRId64 " %s", (int64)(value + 0.5),
			kUnits[unit]);
	return text;
}


InstallPartition::InstallPartition()
	:
	id(-1),
	parent(-1),
	offset(0),
	size(0),
	freeSpace(false),
	selectable(false),
	hasFiles(false)
{
}


InstallDisk::InstallDisk()
	:
	id(-1),
	size(0),
	hasWindows(false),
	selectable(false),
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
	return type_is(type, "EFI system data")
		|| type_is(type, "Microsoft Reserved")
		|| type_is(type, "Microsoft Recovery")
		|| type_is(type, "BIOS boot data");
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


DiskList::DiskList()
	:
	fSource(-1),
	fMinimumSize(4 * kGigabyte)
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
device_icon(BDiskDevice& device, float side)
{
	uint8* data = NULL;
	size_t size = 0;
	type_code type = 0;
	if (device.GetIcon(&data, &size, &type) != B_OK || data == NULL)
		return NULL;
	BBitmap* icon = new(std::nothrow) BBitmap(BRect(0, 0, side - 1, side - 1),
		0, B_RGBA32);
	if (icon == NULL || icon->InitCheck() != B_OK
		|| BIconUtils::GetVectorIcon(data, size, icon) != B_OK) {
		delete icon;
		icon = NULL;
	}
	delete[] data;
	return icon;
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
			off_t needed = used + used / 5 + kEFISize;
			fMinimumSize = std::max(4 * kGigabyte, needed);
		}
	}
	install_log("Scan: source partition %" B_PRId32 ", device %" B_PRId32
		", minimum size %" B_PRIdOFF, fSource, bootDevice, fMinimumSize);

	int32 internalCount = 0;
	BDiskDevice device;
	while (roster.GetNextDevice(&device) == B_OK) {
		BPath path;
		device.GetPath(&path);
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
		disk->icon = device_icon(device, iconSide);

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
			if (child->ContentType() != NULL) {
				anyContent = true;
				usedBytes += used_bytes(child);
				if (firstName.Length() == 0 && child->ContentName() != NULL)
					firstName = child->ContentName();
			} else
				usedBytes += child->Size();
			if (mounted_windows(child))
				disk->hasWindows = true;
			if (is_ntfs(child) && (largestNTFS == NULL
					|| child->Size() > largestNTFS->Size()))
				largestNTFS = child;
		}
		if (msSystem && largestNTFS != NULL)
			disk->hasWindows = true;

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
		disk->selectable = disk->size >= fMinimumSize;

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
				const char* contentType = child->ContentType();
				if (type_is(child->Type(), "EFI system data"))
					card->title = B_TRANSLATE("Start files");
				else if (type_is(child->Type(), "Microsoft Recovery"))
					card->title = B_TRANSLATE("Windows recovery");
				else if (child == largestNTFS && disk->hasWindows)
					card->title = "Windows";
				else if (contentType == NULL)
					card->title = B_TRANSLATE("Empty");
				else if (child->ContentName() != NULL
					&& child->ContentName()[0] != '\0')
					card->title = child->ContentName();
				else
					card->title = B_TRANSLATE("Files");
				bool bfs = type_is(contentType, kPartitionTypeBFS);
				card->hasFiles = contentType != NULL;
				card->selectable = !child->IsReadOnly()
					&& child->CountChildren() == 0
					&& child->Size() >= fMinimumSize
					&& (contentType == NULL || bfs)
					&& !is_system_part(child);
			}
			BPartitioningInfo info;
			if (device.GetPartitioningInfo(&info) == B_OK) {
				for (int32 i = 0; i < info.CountPartitionableSpaces(); i++) {
					off_t offset;
					off_t size;
					if (info.GetPartitionableSpaceAt(i, &offset, &size) != B_OK
						|| size < kSmallestFreeSpace)
						continue;
					InstallPartition* card = new(std::nothrow) InstallPartition;
					if (card == NULL || !disk->partitions.AddItem(card)) {
						delete card;
						return B_NO_MEMORY;
					}
					card->parent = device.ID();
					card->offset = offset;
					card->size = size;
					card->freeSpace = true;
					card->title = B_TRANSLATE("Free space");
					card->selectable = size >= fMinimumSize;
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
			" partition cards%s", path.Path(), disk->name.String(), disk->size,
			disk->contents.String(), disk->partitions.CountItems(),
			disk->selectable ? "" : ", too small");
	}
	return B_OK;
}
