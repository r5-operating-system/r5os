/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "RoomSpace.h"

#include <windows.h>

#include <stdio.h>
#include <string.h>

#include <algorithm>

#include "R5EfiBoot.h"
#include "R5InstallLayout.h"


static const uint16_t kPartitionStyleGPT = 2;
static const uint16_t kBusTypeUSB = 7;
// The installer keeps 64 KiB for the partition map at the end of a disk
// (DiskList.cpp, install_erased_disk_fits()).
static const int64_t kMapReserve = 64LL * 1024;


int
r5_room_disk(StorageSession& storage, char letter, RoomSpace& space,
	std::string& error)
{
	space.windowsSizeMin = 0;
	if (storage.FindPartition(letter, space.windows) != 0
		|| storage.GetDisk(space.windows.diskNumber, space.disk) != 0
		|| storage.GetPartitions(space.disk.number, space.partitions) != 0) {
		error = storage.LastError();
		return 1;
	}
	if (space.disk.partitionStyle != kPartitionStyleGPT) {
		error = "the disk of Windows is not a GPT disk";
		return 1;
	}
	if (space.disk.busType == kBusTypeUSB) {
		error = "the disk of Windows is a USB disk";
		return 1;
	}

	int64_t windowsEnd = space.windows.offset + space.windows.size;
	space.spaceEnd = r5_install_align_down(space.disk.size - kMapReserve);
	for (size_t i = 0; i < space.partitions.size(); i++) {
		if ((int64_t)space.partitions[i].offset >= windowsEnd) {
			space.spaceEnd = r5_install_align_down(
				space.partitions[i].offset);
			break;
		}
	}
	return 0;
}


int
r5_room_space(StorageSession& storage, char letter, RoomSpace& space,
	std::string& error)
{
	if (r5_room_disk(storage, letter, space, error) != 0)
		return 1;
	uint64_t sizeMax;
	if (storage.GetSupportedSize(space.windows, space.windowsSizeMin, sizeMax)
			!= 0) {
		error = storage.LastError();
		return 1;
	}
	return 0;
}


int64_t
r5_room_most(const RoomSpace& space, int64_t reserve)
{
	// The volume shrinks to a whole number of MiB (r5_room_place()), or
	// stays as it is.
	int64_t smallest = std::min(r5_install_align_up(space.windowsSizeMin
		+ reserve), (int64_t)space.windows.size);
	int64_t smallestEnd = r5_install_align_up(space.windows.offset
		+ smallest);
	int64_t most = r5_install_room_next_to_recovery(smallestEnd,
		space.spaceEnd - smallestEnd);
	return most > 0 ? most : 0;
}


bool
r5_room_place(const RoomSpace& space, int64_t r5Wanted,
	RoomPlacement& placement)
{
	int64_t windowsOffset = space.windows.offset;
	int64_t windowsEnd = windowsOffset + space.windows.size;
	int64_t needed = r5_install_align_up(r5Wanted) + R5_RECOVERY_PARTITION_SIZE;
	placement.windowsSize = space.windows.size;
	if (space.spaceEnd - r5_install_align_up(windowsEnd) < needed) {
		// Whole MiB in size too, for a volume that does not start on one:
		// Windows then has nothing to round to its clusters.
		placement.windowsSize = r5_install_align_down(space.spaceEnd - needed
			- windowsOffset);
		if (placement.windowsSize < (int64_t)space.windowsSizeMin)
			return false;
	}
	int64_t spaceStart = windowsOffset + placement.windowsSize;
	return r5_install_place_next_to_recovery(spaceStart,
		space.spaceEnd - spaceStart, placement.r5Offset, placement.r5Size,
		placement.recoveryOffset, placement.recoverySize);
}


int
r5_find_esp(StorageSession& storage, char letter, DiskInfo& disk,
	PartitionInfo& partition, std::string& volume, std::string& error)
{
	PartitionInfo windows;
	std::vector<PartitionInfo> partitions;
	if (storage.FindPartition(letter, windows) != 0
		|| storage.GetDisk(windows.diskNumber, disk) != 0
		|| storage.GetPartitions(disk.number, partitions) != 0) {
		error = storage.LastError();
		return 1;
	}
	int found = 0;
	for (size_t i = 0; i < partitions.size(); i++) {
		if (partitions[i].gptType == R5_ESP_PARTITION_GUID_STRING) {
			partition = partitions[i];
			found++;
		}
	}
	if (found != 1) {
		char message[96];
		snprintf(message, sizeof(message), "the disk of %c: has %d EFI "
			"system partitions, not one", letter, found);
		error = message;
		return 1;
	}
	volume.clear();
	for (size_t i = 0; i < partition.accessPaths.size(); i++) {
		if (partition.accessPaths[i].compare(0, 11, "\\\\?\\Volume{") == 0)
			volume = partition.accessPaths[i];
	}
	if (volume.empty()) {
		error = "the EFI system partition has no volume path";
		return 1;
	}
	if (volume[volume.size() - 1] != '\\')
		volume += '\\';
	return 0;
}


bool
r5_esp_has_other_system(const std::string& volume, std::string& folder)
{
	bool other = false;
	WIN32_FIND_DATAA found;
	HANDLE search = FindFirstFileA((volume + "EFI\\*").c_str(), &found);
	if (search == INVALID_HANDLE_VALUE)
		return false;
	do {
		if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0
			|| strcmp(found.cFileName, ".") == 0
			|| strcmp(found.cFileName, "..") == 0) {
			continue;
		}
		if (r5_esp_folder_is_system(found.cFileName)
			&& _stricmp(found.cFileName, "Microsoft") != 0) {
			folder = found.cFileName;
			other = true;
		}
	} while (!other && FindNextFileA(search, &found));
	FindClose(search);
	return other;
}


bool
r5_replace_file(const std::string& temporary, const std::string& path)
{
	return MoveFileExA(temporary.c_str(), path.c_str(),
		MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}


bool
r5_file_there(const std::string& path)
{
	return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES
		|| (GetLastError() != ERROR_FILE_NOT_FOUND
			&& GetLastError() != ERROR_PATH_NOT_FOUND);
}
