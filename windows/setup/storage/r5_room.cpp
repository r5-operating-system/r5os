/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	r5-room: the third step of R5 Setup for Windows (docs/design/
	WINDOWS-SETUP.md, section 3 and "Order, and what happens when it stops
	halfway" in section 5). Windows shrinks its own volume and makes R5's
	partition and the recovery partition after it, as the R5 installer
	places them next to Windows (distro/installcore/R5InstallLayout.h);
	and takes all of that back.

	r5-room plan <drive letter> <R5 size in MiB>
	r5-room make <drive letter> <R5 size in MiB> <journal file>
	r5-room undo <journal file>

	"make" writes the journal before each change, so "undo" (and a failed
	"make", which undoes at once) knows what was made. Undo deletes only a
	partition at the offset the journal names that has R5's or the
	recovery partition's type, then gives the Windows volume its old size.
*/


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include <windows.h>
#include <io.h>

#include "R5InstallLayout.h"
#include "StorageSession.h"


static const int64_t kMiB = 1024LL * 1024;
static const int64_t kMapReserve = 64LL * 1024;
	// What the installer keeps free at the end of a disk for the backup
	// GUID partition map (DiskList.cpp, install_erased_disk_fits()).
static const uint16_t kPartitionStyleGPT = 2;
static const uint16_t kBusTypeUSB = 7;


struct Plan {
	DiskInfo		disk;
	PartitionInfo	windows;
	uint64_t		windowsSizeMin;
	int64_t			windowsNewSize;
	int64_t			spaceEnd;
	int64_t			r5Offset;
	int64_t			r5Size;
	int64_t			recoveryOffset;
	int64_t			recoverySize;
};


struct Journal {
	Journal()
		:
		disk(0),
		windowsOffset(0),
		windowsOldSize(0),
		windowsNewSize(0),
		r5Offset(0),
		recoveryOffset(0),
		step(0)
	{
	}

	uint32_t	disk;
	int64_t		windowsOffset;
	int64_t		windowsOldSize;
	int64_t		windowsNewSize;
	int64_t		r5Offset;
	int64_t		recoveryOffset;
	int			step;
		// 0 nothing changed, 1 Windows shrunk, 2 R5 made, 3 recovery made
};


static void
print_size(const char* what, int64_t bytes)
{
	printf("%-26s %14lld bytes (%.2f GiB)\n", what, (long long)bytes,
		bytes / (1024.0 * 1024 * 1024));
}


static bool
write_journal(const char* path, const Journal& journal)
{
	FILE* file = fopen(path, "w");
	if (file == NULL)
		return false;

	fprintf(file, "disk=%u\nwindows_offset=%lld\nwindows_old_size=%lld\n"
		"windows_new_size=%lld\nr5_offset=%lld\nrecovery_offset=%lld\n"
		"step=%d\n", journal.disk, (long long)journal.windowsOffset,
		(long long)journal.windowsOldSize, (long long)journal.windowsNewSize,
		(long long)journal.r5Offset, (long long)journal.recoveryOffset,
		journal.step);
	bool ok = fflush(file) == 0
		&& FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(file)));
	return fclose(file) == 0 && ok;
}


static bool
read_journal(const char* path, Journal& journal)
{
	FILE* file = fopen(path, "r");
	if (file == NULL)
		return false;

	char line[128];
	int found = 0;
	while (fgets(line, sizeof(line), file) != NULL) {
		char* value = strchr(line, '=');
		if (value == NULL)
			continue;
		*value++ = '\0';
		long long number = atoll(value);
		if (strcmp(line, "disk") == 0)
			journal.disk = (uint32_t)number;
		else if (strcmp(line, "windows_offset") == 0)
			journal.windowsOffset = number;
		else if (strcmp(line, "windows_old_size") == 0)
			journal.windowsOldSize = number;
		else if (strcmp(line, "windows_new_size") == 0)
			journal.windowsNewSize = number;
		else if (strcmp(line, "r5_offset") == 0)
			journal.r5Offset = number;
		else if (strcmp(line, "recovery_offset") == 0)
			journal.recoveryOffset = number;
		else if (strcmp(line, "step") == 0)
			journal.step = (int)number;
		else
			continue;
		found++;
	}
	fclose(file);
	return found == 7;
}


static int
make_plan(StorageSession& storage, char letter, int64_t r5Wanted, Plan& plan)
{
	if (storage.FindPartition(letter, plan.windows) != 0
		|| storage.GetDisk(plan.windows.diskNumber, plan.disk) != 0) {
		fprintf(stderr, "%s\n", storage.LastError().c_str());
		return 1;
	}
	if (plan.disk.partitionStyle != kPartitionStyleGPT) {
		fprintf(stderr, "the disk of %c: is not a GPT disk\n", letter);
		return 1;
	}
	if (plan.disk.busType == kBusTypeUSB) {
		fprintf(stderr, "the disk of %c: is a USB disk\n", letter);
		return 1;
	}

	std::vector<PartitionInfo> partitions;
	if (storage.GetPartitions(plan.disk.number, partitions) != 0) {
		fprintf(stderr, "%s\n", storage.LastError().c_str());
		return 1;
	}

	// The space after the Windows volume: up to the next partition (often
	// Windows' own recovery partition) or the end of the disk.
	int64_t windowsEnd = plan.windows.offset + plan.windows.size;
	plan.spaceEnd = r5_install_align_down(plan.disk.size - kMapReserve);
	for (size_t i = 0; i < partitions.size(); i++) {
		if ((int64_t)partitions[i].offset >= windowsEnd) {
			plan.spaceEnd = r5_install_align_down(partitions[i].offset);
			break;
		}
	}

	uint64_t sizeMax;
	if (storage.GetSupportedSize(plan.windows, plan.windowsSizeMin, sizeMax)
			!= 0) {
		fprintf(stderr, "%s\n", storage.LastError().c_str());
		return 1;
	}

	// Free space already there is used first; Windows only gives the rest.
	int64_t needed = r5_install_align_up(r5Wanted) + R5_RECOVERY_PARTITION_SIZE;
	plan.windowsNewSize = plan.windows.size;
	if (plan.spaceEnd - r5_install_align_up(windowsEnd) < needed) {
		int64_t newEnd = plan.spaceEnd - needed;
		plan.windowsNewSize = newEnd - (int64_t)plan.windows.offset;
		if (plan.windowsNewSize < (int64_t)plan.windowsSizeMin) {
			int64_t smallestEnd = r5_install_align_up(plan.windows.offset
				+ plan.windowsSizeMin);
			int64_t most = r5_install_room_next_to_recovery(smallestEnd,
				plan.spaceEnd - smallestEnd);
			fprintf(stderr, "Windows can give R5 at most %lld MiB; %lld MiB "
				"were asked for\n", (long long)(most > 0 ? most / kMiB : 0),
				(long long)(r5Wanted / kMiB));
			return 1;
		}
	}

	int64_t spaceStart = plan.windows.offset + plan.windowsNewSize;
	if (!r5_install_place_next_to_recovery(spaceStart,
			plan.spaceEnd - spaceStart, plan.r5Offset, plan.r5Size,
			plan.recoveryOffset, plan.recoverySize)) {
		fprintf(stderr, "no room for R5\n");
		return 1;
	}

	printf("Disk %u: %lld bytes, GPT\n", plan.disk.number,
		(long long)plan.disk.size);
	printf("Windows volume %c: partition %u at %lld\n", letter,
		plan.windows.partitionNumber, (long long)plan.windows.offset);
	print_size("  now", plan.windows.size);
	print_size("  smallest Windows allows", plan.windowsSizeMin);
	print_size("  after", plan.windowsNewSize);
	print_size("R5 partition at", plan.r5Offset);
	print_size("  size", plan.r5Size);
	print_size("Recovery partition at", plan.recoveryOffset);
	print_size("  size", plan.recoverySize);
	return 0;
}


static bool
find_at(StorageSession& storage, uint32_t disk, int64_t offset,
	PartitionInfo& partition)
{
	std::vector<PartitionInfo> partitions;
	if (storage.GetPartitions(disk, partitions) != 0)
		return false;
	for (size_t i = 0; i < partitions.size(); i++) {
		if ((int64_t)partitions[i].offset == offset) {
			partition = partitions[i];
			return true;
		}
	}
	return false;
}


static int
undo(StorageSession& storage, const char* journalPath)
{
	Journal journal;
	if (!read_journal(journalPath, journal)) {
		fprintf(stderr, "cannot read the journal %s\n", journalPath);
		return 1;
	}

	int result = 0;
	PartitionInfo partition;
	if (journal.step >= 3 && find_at(storage, journal.disk,
			journal.recoveryOffset, partition)) {
		if (partition.gptType != R5_RECOVERY_PARTITION_GUID_STRING) {
			fprintf(stderr, "the partition at %lld is not R5's recovery "
				"partition; left alone\n", (long long)journal.recoveryOffset);
			result = 1;
		} else if (storage.DeletePartition(partition) != 0) {
			fprintf(stderr, "%s\n", storage.LastError().c_str());
			result = 1;
		} else
			printf("Deleted the recovery partition\n");
	}
	if (journal.step >= 2 && find_at(storage, journal.disk, journal.r5Offset,
			partition)) {
		if (partition.gptType != R5_BFS_PARTITION_GUID_STRING) {
			fprintf(stderr, "the partition at %lld is not R5's; left alone\n",
				(long long)journal.r5Offset);
			result = 1;
		} else if (storage.DeletePartition(partition) != 0) {
			fprintf(stderr, "%s\n", storage.LastError().c_str());
			result = 1;
		} else
			printf("Deleted the R5 partition\n");
	}
	if (result != 0)
		return result;

	if (journal.step >= 1 && journal.windowsNewSize < journal.windowsOldSize) {
		if (!find_at(storage, journal.disk, journal.windowsOffset, partition)) {
			fprintf(stderr, "the Windows volume is not at %lld any more\n",
				(long long)journal.windowsOffset);
			return 1;
		}
		if ((int64_t)partition.size < journal.windowsOldSize
			&& storage.Resize(partition, journal.windowsOldSize) != 0) {
			fprintf(stderr, "%s\n", storage.LastError().c_str());
			return 1;
		}
		printf("Windows volume back to %lld bytes\n",
			(long long)journal.windowsOldSize);
	}

	DeleteFileA(journalPath);
	return 0;
}


static int
make(StorageSession& storage, const Plan& plan, const char* journalPath)
{
	Journal journal;
	journal.disk = plan.disk.number;
	journal.windowsOffset = plan.windows.offset;
	journal.windowsOldSize = plan.windows.size;
	journal.windowsNewSize = plan.windowsNewSize;
	journal.r5Offset = plan.r5Offset;
	journal.recoveryOffset = plan.recoveryOffset;
	if (!write_journal(journalPath, journal)) {
		fprintf(stderr, "cannot write the journal %s\n", journalPath);
		return 1;
	}

	// The journal names a step before it is taken: undo of a step that
	// did not happen finds nothing to take back.
	const char* failed = NULL;
	if (plan.windowsNewSize < (int64_t)plan.windows.size) {
		journal.step = 1;
		if (!write_journal(journalPath, journal))
			failed = "the journal";
		else if (storage.Resize(plan.windows, plan.windowsNewSize) != 0)
			failed = "shrinking Windows";
		else
			printf("Windows volume shrunk to %lld bytes\n",
				(long long)plan.windowsNewSize);
	}
	if (failed == NULL) {
		journal.step = 2;
		if (!write_journal(journalPath, journal))
			failed = "the journal";
		else if (storage.CreatePartition(plan.disk, plan.r5Offset,
				plan.r5Size, R5_BFS_PARTITION_GUID_STRING) != 0) {
			failed = "making the R5 partition";
		} else
			printf("Made the R5 partition\n");
	}
	if (failed == NULL) {
		journal.step = 3;
		if (!write_journal(journalPath, journal))
			failed = "the journal";
		else if (storage.CreatePartition(plan.disk, plan.recoveryOffset,
				plan.recoverySize, R5_RECOVERY_PARTITION_GUID_STRING) != 0) {
			failed = "making the recovery partition";
		} else
			printf("Made the recovery partition\n");
	}

	if (failed != NULL) {
		fprintf(stderr, "%s failed: %s; undoing\n", failed,
			storage.LastError().c_str());
		undo(storage, journalPath);
		return 1;
	}

	// The partitions as Windows made them, checked against the plan.
	PartitionInfo r5;
	PartitionInfo recovery;
	if (!find_at(storage, plan.disk.number, plan.r5Offset, r5)
		|| !find_at(storage, plan.disk.number, plan.recoveryOffset, recovery)
		|| (int64_t)r5.size != plan.r5Size
		|| (int64_t)recovery.size != plan.recoverySize
		|| r5.gptType != R5_BFS_PARTITION_GUID_STRING
		|| recovery.gptType != R5_RECOVERY_PARTITION_GUID_STRING
		|| r5.driveLetter != 0 || recovery.driveLetter != 0) {
		fprintf(stderr, "the new partitions are not as planned; undoing\n");
		undo(storage, journalPath);
		return 1;
	}

	printf("R5_DISK=\\\\.\\PhysicalDrive%u\nR5_OFFSET=%lld\nR5_SIZE=%lld\n"
		"RECOVERY_OFFSET=%lld\nRECOVERY_SIZE=%lld\n", plan.disk.number,
		(long long)plan.r5Offset, (long long)plan.r5Size,
		(long long)plan.recoveryOffset, (long long)plan.recoverySize);
	return 0;
}


static void
usage(const char* name)
{
	fprintf(stderr, "Usage: %s plan <drive letter> <R5 size in MiB>\n"
		"       %s make <drive letter> <R5 size in MiB> <journal file>\n"
		"       %s undo <journal file>\n", name, name, name);
}


int
main(int argc, char** argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	if (argc < 3) {
		usage(argv[0]);
		return 2;
	}

	StorageSession storage;
	if (storage.InitCheck() != 0) {
		fprintf(stderr, "%s\n", storage.LastError().c_str());
		return 1;
	}

	const char* command = argv[1];
	if (strcmp(command, "undo") == 0 && argc == 3)
		return undo(storage, argv[2]);

	bool doMake = strcmp(command, "make") == 0 && argc == 5;
	if (!doMake && !(strcmp(command, "plan") == 0 && argc == 4)) {
		usage(argv[0]);
		return 2;
	}

	char letter = argv[2][0];
	if (letter >= 'a' && letter <= 'z')
		letter = letter - 'a' + 'A';
	int64_t r5Wanted = atoll(argv[3]) * kMiB;
	if (letter < 'A' || letter > 'Z' || r5Wanted <= 0) {
		usage(argv[0]);
		return 2;
	}

	Plan plan;
	if (make_plan(storage, letter, r5Wanted, plan) != 0)
		return 1;
	if (!doMake)
		return 0;
	return make(storage, plan, argv[4]);
}
