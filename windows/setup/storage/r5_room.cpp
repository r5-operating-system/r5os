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
	r5-room remove <drive letter> <journal file>

	"make" writes the journal before each change, so "undo" (and a failed
	"make", which undoes at once) knows what was made. Undo finds the
	disk and the Windows volume by their own GUIDs, deletes only a partition
	at the offset the journal names that has R5's or the recovery
	partition's type, then gives the Windows volume its old size. Without a
	journal nothing was changed, and there is nothing to undo.

	"remove" is the uninstall's step 4 and 5 (section 7), without the journal
	of the install: on the disk of the Windows volume, every R5 partition that
	the recovery partition directly follows (the pair R5 Setup and the
	installer make; a BFS partition alone, another Haiku say, stays), then the
	Windows volume grows back when the freed space follows it directly. Its own
	journal names those partitions before the first one goes; with it, "remove"
	goes on where it stopped.
*/


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <string>
#include <vector>

#include <windows.h>
#include <io.h>

#include "R5InstallLayout.h"
#include "RoomSpace.h"
#include "StorageSession.h"


// File-local, also the types: R5Setup.exe links every tool into one program
// (app/Tools.cpp), where two tools' types of the same name must not meet.
namespace {


static const int64_t kMiB = 1024LL * 1024;


struct Plan {
	DiskInfo		disk;
	PartitionInfo	windows;
	uint64_t		windowsSizeMin;
	int64_t			windowsNewSize;
	int64_t			r5Offset;
	int64_t			r5Size;
	int64_t			recoveryOffset;
	int64_t			recoverySize;
};


struct Journal {
	Journal()
		:
		windowsOffset(0),
		windowsOldSize(0),
		windowsNewSize(0),
		r5Offset(0),
		recoveryOffset(0),
		step(0)
	{
	}

	std::string	diskGuid;
	std::string	windowsGuid;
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
	std::string temporary = std::string(path) + ".new";
	FILE* file = fopen(temporary.c_str(), "w");
	if (file == NULL)
		return false;

	fprintf(file, "disk_guid=%s\nwindows_guid=%s\nwindows_offset=%lld\n"
		"windows_old_size=%lld\nwindows_new_size=%lld\nr5_offset=%lld\n"
		"recovery_offset=%lld\nstep=%d\n", journal.diskGuid.c_str(),
		journal.windowsGuid.c_str(), (long long)journal.windowsOffset,
		(long long)journal.windowsOldSize, (long long)journal.windowsNewSize,
		(long long)journal.r5Offset, (long long)journal.recoveryOffset,
		journal.step);
	bool ok = fflush(file) == 0 && ferror(file) == 0
		&& FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(file)));
	ok = fclose(file) == 0 && ok;
	return ok && r5_replace_file(temporary, path);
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
		value[strcspn(value, "\r\n")] = '\0';
		long long number = atoll(value);
		if (strcmp(line, "disk_guid") == 0)
			journal.diskGuid = value;
		else if (strcmp(line, "windows_guid") == 0)
			journal.windowsGuid = value;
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
	return found == 8;
}


static int
make_plan(StorageSession& storage, char letter, int64_t r5Wanted, Plan& plan)
{
	RoomSpace space;
	std::string error;
	if (r5_room_space(storage, letter, space, error) != 0) {
		fprintf(stderr, "%s\n", error.c_str());
		return 1;
	}
	plan.disk = space.disk;
	plan.windows = space.windows;
	plan.windowsSizeMin = space.windowsSizeMin;
	RoomPlacement placement;
	if (!r5_room_place(space, r5Wanted, placement)) {
		fprintf(stderr, "Windows can give R5 at most %lld MiB; %lld MiB "
			"were asked for\n", (long long)(r5_room_most(space) / kMiB),
			(long long)(r5Wanted / kMiB));
		return 1;
	}
	plan.windowsNewSize = placement.windowsSize;
	plan.r5Offset = placement.r5Offset;
	plan.r5Size = placement.r5Size;
	plan.recoveryOffset = placement.recoveryOffset;
	plan.recoverySize = placement.recoverySize;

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


enum FindResult {
	FIND_ERROR = -1,	// Windows did not say; LastError()
	FIND_NONE,
	FIND_FOUND
};


static FindResult
find_at(StorageSession& storage, uint32_t disk, int64_t offset,
	PartitionInfo& partition)
{
	std::vector<PartitionInfo> partitions;
	if (storage.GetPartitions(disk, partitions) != 0)
		return FIND_ERROR;
	for (size_t i = 0; i < partitions.size(); i++) {
		if ((int64_t)partitions[i].offset == offset) {
			partition = partitions[i];
			return FIND_FOUND;
		}
	}
	return FIND_NONE;
}


/*!	Deletes the partition at \a offset when it has \a type. One that is not
	there is fine; an answer Windows did not give is not, because the journal
	would go while the partition stays.
*/
static bool
delete_at(StorageSession& storage, uint32_t disk, int64_t offset,
	const char* type, const char* what)
{
	PartitionInfo partition;
	FindResult found = find_at(storage, disk, offset, partition);
	if (found == FIND_NONE)
		return true;
	if (found == FIND_FOUND && partition.gptType != type) {
		fprintf(stderr, "the partition at %lld is not %s; left alone\n",
			(long long)offset, what);
		return false;
	}
	if (found == FIND_ERROR || storage.DeletePartition(partition) != 0) {
		fprintf(stderr, "%s\n", storage.LastError().c_str());
		return false;
	}
	printf("Deleted %s\n", what);
	return true;
}


static int
undo(StorageSession& storage, const char* journalPath)
{
	// The journal is there before the first change and goes after the last
	// one is taken back.
	DeleteFileA((std::string(journalPath) + ".new").c_str());
	if (!r5_file_there(journalPath)) {
		printf("No journal: nothing to undo\n");
		return 0;
	}
	Journal journal;
	if (!read_journal(journalPath, journal)) {
		fprintf(stderr, "cannot read the journal %s\n", journalPath);
		return 1;
	}
	DiskInfo disk;
	if (storage.FindDisk(journal.diskGuid, disk) != 0) {
		fprintf(stderr, "the disk R5 was installed on was not found: %s\n",
			storage.LastError().c_str());
		return 1;
	}

	bool deleted = true;
	if (journal.step >= 3) {
		deleted = delete_at(storage, disk.number, journal.recoveryOffset,
			R5_RECOVERY_PARTITION_GUID_STRING, "R5's recovery partition");
	}
	if (journal.step >= 2) {
		deleted = delete_at(storage, disk.number, journal.r5Offset,
			R5_BFS_PARTITION_GUID_STRING, "R5's partition") && deleted;
	}
	if (!deleted)
		return 1;

	if (journal.step >= 1 && journal.windowsNewSize < journal.windowsOldSize) {
		PartitionInfo partition;
		FindResult found = find_at(storage, disk.number,
			journal.windowsOffset, partition);
		if (found == FIND_ERROR) {
			fprintf(stderr, "%s\n", storage.LastError().c_str());
			return 1;
		}
		if (found == FIND_NONE || partition.guid != journal.windowsGuid) {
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
	// The journal of an install that was not undone knows Windows' real old
	// size; a new one over it would lose that.
	if (r5_file_there(journalPath)) {
		fprintf(stderr, "an earlier install was not undone yet (%s)\n",
			journalPath);
		return 1;
	}
	Journal journal;
	journal.diskGuid = plan.disk.guid;
	journal.windowsGuid = plan.windows.guid;
	if (journal.diskGuid.empty() || journal.windowsGuid.empty()) {
		fprintf(stderr, "Windows does not say which disk this is\n");
		return 1;
	}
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
	if (find_at(storage, plan.disk.number, plan.r5Offset, r5) != FIND_FOUND
		|| find_at(storage, plan.disk.number, plan.recoveryOffset, recovery)
			!= FIND_FOUND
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


// What an uninstall is removing. Written before the first partition goes, so
// one that stopped half way (a power cut, an error of Windows) can go on:
// after the recovery partition is gone nothing on the disk says that the BFS
// partition before it was R5's, and after both nothing says that the free
// space belongs to Windows.
struct Removal {
	Removal()
		:
		grow(false)
	{
	}

	struct Part {
		std::string	guid;
		int64_t		offset;
	};

	std::string	diskGuid;
	std::string	windowsGuid;
	bool		grow;
		// The space follows the Windows volume directly.
	std::vector<Part> parts;
		// In the order in which they go.
};


static bool
write_removal(const char* path, const Removal& removal)
{
	std::string temporary = std::string(path) + ".new";
	FILE* file = fopen(temporary.c_str(), "w");
	if (file == NULL)
		return false;
	fprintf(file, "disk_guid=%s\nwindows_guid=%s\ngrow=%d\n",
		removal.diskGuid.c_str(), removal.windowsGuid.c_str(), removal.grow);
	for (const Removal::Part& part : removal.parts) {
		fprintf(file, "partition=%s %lld\n", part.guid.c_str(),
			(long long)part.offset);
	}
	bool ok = fflush(file) == 0 && ferror(file) == 0
		&& FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(file)));
	ok = fclose(file) == 0 && ok;
	return ok && r5_replace_file(temporary, path);
}


static bool
read_removal(const char* path, Removal& removal)
{
	FILE* file = fopen(path, "r");
	if (file == NULL)
		return false;
	char line[128];
	while (fgets(line, sizeof(line), file) != NULL) {
		line[strcspn(line, "\r\n")] = '\0';
		char* value = strchr(line, '=');
		if (value == NULL)
			continue;
		*value++ = '\0';
		if (strcmp(line, "disk_guid") == 0)
			removal.diskGuid = value;
		else if (strcmp(line, "windows_guid") == 0)
			removal.windowsGuid = value;
		else if (strcmp(line, "grow") == 0)
			removal.grow = atoi(value) != 0;
		else if (strcmp(line, "partition") == 0) {
			char* offset = strchr(value, ' ');
			if (offset == NULL)
				continue;
			*offset++ = '\0';
			Removal::Part part = { value, atoll(offset) };
			removal.parts.push_back(part);
		}
	}
	bool ok = !ferror(file);
	fclose(file);
	return ok && !removal.diskGuid.empty() && !removal.windowsGuid.empty()
		&& !removal.parts.empty();
}


/*!	The pairs that R5 Setup and the installer make on the disk of \a space:
	an R5 partition and the recovery partition directly after it.
*/
static void
find_pairs(const RoomSpace& space, Removal& removal)
{
	int64_t windowsEnd = space.windows.offset + space.windows.size;
	removal.diskGuid = space.disk.guid;
	removal.windowsGuid = space.windows.guid;
	for (size_t i = 0; i + 1 < space.partitions.size(); i++) {
		const PartitionInfo& r5 = space.partitions[i];
		const PartitionInfo& recovery = space.partitions[i + 1];
		if (r5.diskNumber != space.disk.number
			|| r5.gptType != R5_BFS_PARTITION_GUID_STRING
			|| recovery.gptType != R5_RECOVERY_PARTITION_GUID_STRING
			|| recovery.offset < r5.offset + r5.size
			|| (int64_t)recovery.offset
				> r5_install_align_up(r5.offset + r5.size)) {
			// With space between them they are not a pair: the BFS partition
			// is another system's.
			continue;
		}
		bool first = (int64_t)r5.offset >= windowsEnd;
		for (size_t j = 0; j < space.partitions.size(); j++) {
			if ((int64_t)space.partitions[j].offset >= windowsEnd
				&& space.partitions[j].offset < r5.offset) {
				first = false;
			}
		}
		if (first)
			removal.grow = true;
		Removal::Part parts[] = {
			{ recovery.guid, (int64_t)recovery.offset },
			{ r5.guid, (int64_t)r5.offset }
		};
		removal.parts.insert(removal.parts.end(), parts, parts + 2);
		i++;
	}
}


/*!	Removes R5's partitions and gives their space to the Windows volume when
	it follows that directly. Goes on where the removal in \a journalPath
	stopped. "R5_SPACE=" says where the space is at the end: "back" (part of
	the Windows volume), "free" (some of it isn't) or "none" (there was nothing
	to remove).
*/
static int
remove_r5(StorageSession& storage, char letter, const char* journalPath)
{
	Removal removal;
	if (r5_file_there(journalPath)) {
		if (!read_removal(journalPath, removal)) {
			fprintf(stderr, "cannot read the journal %s\n", journalPath);
			return 1;
		}
		printf("Going on with a removal that stopped\n");
	} else {
		RoomSpace space;
		std::string error;
		if (r5_room_disk(storage, letter, space, error) != 0) {
			fprintf(stderr, "%s\n", error.c_str());
			return 1;
		}
		find_pairs(space, removal);
		if (removal.parts.empty()) {
			printf("No R5 partitions on the disk of %c:\nR5_SPACE=none\n",
				letter);
			return 0;
		}
		bool named = !removal.diskGuid.empty() && !removal.windowsGuid.empty();
		for (const Removal::Part& part : removal.parts)
			named = named && !part.guid.empty();
		if (!named) {
			fprintf(stderr, "Windows does not say which disk this is\n");
			return 1;
		}
		if (!write_removal(journalPath, removal)) {
			fprintf(stderr, "cannot write the journal %s\n", journalPath);
			return 1;
		}
	}

	DiskInfo disk;
	std::vector<PartitionInfo> partitions;
	if (storage.FindDisk(removal.diskGuid, disk) != 0
		|| storage.GetPartitions(disk.number, partitions) != 0) {
		fprintf(stderr, "%s\n", storage.LastError().c_str());
		return 1;
	}
	for (const Removal::Part& part : removal.parts) {
		for (const PartitionInfo& partition : partitions) {
			// Its own GUID: another partition at that place is not R5's.
			if (partition.guid != part.guid
				|| (partition.gptType != R5_BFS_PARTITION_GUID_STRING
					&& partition.gptType
						!= R5_RECOVERY_PARTITION_GUID_STRING)) {
				continue;
			}
			if (storage.DeletePartition(partition) != 0) {
				fprintf(stderr, "%s\n", storage.LastError().c_str());
				return 1;
			}
			printf("Removed the partition at %llu\n",
				(unsigned long long)partition.offset);
		}
	}
	printf("R5_PARTITIONS=gone\n");

	if (storage.GetPartitions(disk.number, partitions) != 0) {
		fprintf(stderr, "%s\n", storage.LastError().c_str());
		return 1;
	}
	int64_t windowsEnd = 0;
	for (const PartitionInfo& partition : partitions) {
		if (partition.guid != removal.windowsGuid)
			continue;
		uint64_t size = partition.size;
		if (removal.grow) {
			// Asked for only now: Windows can't always say it, and that is no
			// reason to keep R5.
			uint64_t sizeMin;
			uint64_t sizeMax;
			if (storage.GetSupportedSize(partition, sizeMin, sizeMax) != 0
				|| (sizeMax > size
					&& storage.Resize(partition, sizeMax) != 0)) {
				fprintf(stderr, "the Windows volume did not grow back: %s\n",
					storage.LastError().c_str());
				return 1;
			}
			size = std::max(size, sizeMax);
		}
		windowsEnd = partition.offset + size;
		printf("Windows volume %c: %llu bytes\n", letter,
			(unsigned long long)size);
	}
	if (removal.grow && windowsEnd == 0) {
		fprintf(stderr, "the Windows volume was not found\n");
		return 1;
	}
	bool back = true;
	for (const Removal::Part& part : removal.parts)
		back = back && removal.grow && part.offset < windowsEnd;

	DeleteFileA((std::string(journalPath) + ".new").c_str());
	if (!DeleteFileA(journalPath)) {
		fprintf(stderr, "cannot remove the journal %s (%lu)\n", journalPath,
			GetLastError());
		return 1;
	}
	printf("R5_SPACE=%s\n", back ? "back" : "free");
	return 0;
}


static void
usage(const char* name)
{
	fprintf(stderr, "Usage: %s plan <drive letter> <R5 size in MiB>\n"
		"       %s make <drive letter> <R5 size in MiB> <journal file>\n"
		"       %s undo <journal file>\n"
		"       %s remove <drive letter> <journal file>\n", name, name, name, name);
}


}	// namespace


/*!	The drive letter \a text is, or 0. Nothing may follow it: this tool
	changes disks, so "C G" is not C.
*/
static char
drive_letter(const char* text)
{
	char letter = text[0];
	if (letter >= 'a' && letter <= 'z')
		letter = letter - 'a' + 'A';
	return letter >= 'A' && letter <= 'Z' && text[1] == '\0' ? letter : '\0';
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

	if (strcmp(command, "remove") == 0 && argc == 4) {
		char letter = drive_letter(argv[2]);
		if (letter == '\0') {
			usage(argv[0]);
			return 2;
		}
		return remove_r5(storage, letter, argv[3]);
	}

	bool doMake = strcmp(command, "make") == 0 && argc == 5;
	if (!doMake && !(strcmp(command, "plan") == 0 && argc == 4)) {
		usage(argv[0]);
		return 2;
	}

	char letter = drive_letter(argv[2]);
	int64_t r5Wanted = atoll(argv[3]) * kMiB;
	if (letter == '\0' || r5Wanted <= 0) {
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
