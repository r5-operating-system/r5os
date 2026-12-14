/*
 * SPDX-FileCopyrightText: 2007-2008 Ingo Weinhold, ingo_weinhold@gmx.de
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	r5-bfs-copy: the first step of R5 Setup for Windows (docs/design/
	WINDOWS-SETUP.md, section 5). It runs Haiku's BFS add-on inside
	fs_shell on Windows, mounts two BFS volumes at once, and copies one into
	the other with Haiku's own copier (fs_shell's command_cp, attributes
	included), then puts back owner, group, mode and times, and compares
	the two volumes: every directory, file, link and attribute.

	r5-bfs-copy <source> <target file> <size in MiB>
	r5-bfs-copy <source> \\.\PhysicalDriveN <offset> <size>

	<source> is an R5 image (the anyboot image: its BFS partition is found
	in the MBR) or a bare BFS volume. The target is a new file of that size,
	or the partition of a disk from <offset> for <size> bytes (both whole
	sectors); nothing outside it is read or written (win_disk.cpp). It
	becomes a BFS volume named "R5" with a block size of 2048, as the
	installer makes R5's partition (WorkerThread.cpp, kR5BFSParameters).

	After the copy the target is unmounted and mounted again read-only;
	the comparison and BFS's own check (bfs_check.cpp) then read what is
	on the disk, not what is still in the block cache.

	init_kernel() follows fssh.cpp's.
*/


#include "compatibility.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bfs_check.h"
#include "command_cp.h"
#include "driver_settings.h"
#include "fd.h"
#include "fssh_dirent.h"
#include "fssh_errno.h"
#include "fssh_errors.h"
#include "fssh_fcntl.h"
#include "fssh_fs_attr.h"
#include "fssh_fs_volume.h"
#include "fssh_module.h"
#include "fssh_node_monitor.h"
#include "fssh_stat.h"
#include "fssh_string.h"
#include "module.h"
#include "partition_support.h"
#include "syscalls.h"
#include "vfs.h"


extern fssh_module_info* modules[];
extern fssh_file_system_module_info gRootFileSystem;

extern "C" int r5_win_create_image(const char* path, int64_t size);
extern "C" int r5_win_set_disk_window(const char* path, int64_t start,
	int64_t end);
extern "C" int r5_win_disk_guard_test(const char* path);


using namespace FSShell;


static const char* kSourceMount = "/source";
static const char* kTargetMount = "/target";
static const uint8_t kMBRTypeBFS = 0xeb;
static const int kCopyChunk = 256 * 1024;


struct Counts {
	Counts()
		:
		directories(0),
		files(0),
		links(0),
		attributes(0),
		bytes(0),
		fixed(0),
		problems(0)
	{
	}

	int64_t	directories;
	int64_t	files;
	int64_t	links;
	int64_t	attributes;
	int64_t	bytes;
	int64_t	fixed;
	int64_t	problems;
};


static fssh_status_t
init_kernel()
{
	fssh_status_t error = module_init(NULL);
	if (error != FSSH_B_OK) {
		fprintf(stderr, "module_init() failed: %s\n", fssh_strerror(error));
		return error;
	}

	error = driver_settings_init();
	if (error != FSSH_B_OK) {
		fprintf(stderr, "driver settings: %s\n", fssh_strerror(error));
		return error;
	}

	register_builtin_module(&gRootFileSystem.info);
	for (int i = 0; modules[i] != NULL; i++)
		register_builtin_module(modules[i]);

	error = vfs_init(NULL);
	if (error != FSSH_B_OK) {
		fprintf(stderr, "vfs_init() failed: %s\n", fssh_strerror(error));
		return error;
	}

	gKernelIOContext = (io_context*)vfs_new_io_context(NULL);
	if (gKernelIOContext == NULL) {
		fprintf(stderr, "creating the IO context failed\n");
		return FSSH_B_NO_MEMORY;
	}

	fssh_dev_t rootDevice = _kern_mount("/", NULL, "rootfs", 0, NULL, 0);
	if (rootDevice < 0) {
		fprintf(stderr, "mounting rootfs failed: %s\n",
			fssh_strerror(rootDevice));
		return rootDevice;
	}

	error = _kern_setcwd(-1, "/");
	if (error == FSSH_B_OK)
		error = _kern_create_dir(-1, kSourceMount, 0775);
	if (error == FSSH_B_OK)
		error = _kern_create_dir(-1, kTargetMount, 0775);
	if (error != FSSH_B_OK)
		fprintf(stderr, "making the mount points failed: %s\n",
			fssh_strerror(error));
	return error;
}


/*!	Finds the BFS partition of an anyboot image in its MBR. Without one the
	whole file is the volume.
*/
static void
find_bfs_partition(const char* path, int64_t& start, int64_t& end)
{
	start = 0;
	end = -1;

	FILE* file = fopen(path, "rb");
	if (file == NULL)
		return;

	uint8_t sector[512];
	size_t bytesRead = fread(sector, 1, sizeof(sector), file);
	fclose(file);
	if (bytesRead != sizeof(sector) || sector[510] != 0x55
		|| sector[511] != 0xaa) {
		return;
	}

	for (int i = 0; i < 4; i++) {
		const uint8_t* entry = sector + 446 + i * 16;
		if (entry[4] != kMBRTypeBFS)
			continue;

		uint32_t firstSector = entry[8] | (entry[9] << 8) | (entry[10] << 16)
			| ((uint32_t)entry[11] << 24);
		uint32_t sectorCount = entry[12] | (entry[13] << 8)
			| (entry[14] << 16) | ((uint32_t)entry[15] << 24);
		start = (int64_t)firstSector * 512;
		end = start + (int64_t)sectorCount * 512;
		printf("BFS partition in the MBR: entry %d, bytes %lld to %lld\n", i,
			(long long)start, (long long)end);
		return;
	}
}


static void
problem(Counts& counts, const char* path, const char* what)
{
	counts.problems++;
	if (counts.problems <= 50)
		fprintf(stderr, "DIFFERENT: %s: %s\n", path, what);
}


static bool
same_contents(int sourceFD, int targetFD, fssh_off_t size, char* bufferA,
	char* bufferB)
{
	for (fssh_off_t pos = 0; pos < size; pos += kCopyChunk) {
		fssh_size_t chunk = size - pos < kCopyChunk
			? (fssh_size_t)(size - pos) : kCopyChunk;
		if (_kern_read(sourceFD, pos, bufferA, chunk) != (fssh_ssize_t)chunk
			|| _kern_read(targetFD, pos, bufferB, chunk)
				!= (fssh_ssize_t)chunk
			|| memcmp(bufferA, bufferB, chunk) != 0) {
			return false;
		}
	}

	return true;
}


static fssh_status_t
attribute_info(int fd, const char* name, fssh_attr_info& info)
{
	int attrFD = _kern_open_attr(fd, name, FSSH_O_RDONLY);
	if (attrFD < 0)
		return attrFD;

	struct fssh_stat st;
	fssh_status_t error = _kern_read_stat(attrFD, NULL, false, &st,
		sizeof(st));
	if (error == FSSH_B_OK) {
		info.type = st.fssh_st_type;
		info.size = st.fssh_st_size;
	}
	_kern_close(attrFD);
	return error;
}


static fssh_ssize_t
read_attribute(int fd, const char* name, void* buffer, fssh_size_t size)
{
	int attrFD = _kern_open_attr(fd, name, FSSH_O_RDONLY);
	if (attrFD < 0)
		return attrFD;

	fssh_ssize_t bytesRead = _kern_read(attrFD, 0, buffer, size);
	_kern_close(attrFD);
	return bytesRead;
}


static int
count_attributes(int fd)
{
	int dirFD = _kern_open_attr_dir(fd, NULL);
	if (dirFD < 0)
		return -1;

	char entryBuffer[sizeof(struct fssh_dirent) + FSSH_B_ATTR_NAME_LENGTH];
	struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
	int count = 0;
	while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1)
		count++;
	_kern_close(dirFD);
	return count;
}


static void
compare_attributes(const char* sourcePath, const char* targetPath,
	Counts& counts, char* bufferA, char* bufferB)
{
	int sourceFD = _kern_open(-1, sourcePath,
		FSSH_O_RDONLY | FSSH_O_NOTRAVERSE, 0);
	int targetFD = _kern_open(-1, targetPath,
		FSSH_O_RDONLY | FSSH_O_NOTRAVERSE, 0);
	if (sourceFD < 0 || targetFD < 0) {
		problem(counts, sourcePath, "cannot open for the attributes");
		if (sourceFD >= 0)
			_kern_close(sourceFD);
		if (targetFD >= 0)
			_kern_close(targetFD);
		return;
	}

	int dirFD = _kern_open_attr_dir(sourceFD, NULL);
	if (dirFD >= 0) {
		char entryBuffer[sizeof(struct fssh_dirent)
			+ FSSH_B_ATTR_NAME_LENGTH];
		struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
		while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1) {
			// Every volume has an identity of its own.
			if (strcmp(sourcePath, kSourceMount) == 0
				&& strcmp(entry->d_name, "be:volume_id") == 0) {
				continue;
			}
			counts.attributes++;
			fssh_attr_info sourceInfo;
			fssh_attr_info targetInfo;
			if (attribute_info(sourceFD, entry->d_name, sourceInfo)
					!= FSSH_B_OK) {
				problem(counts, sourcePath, "cannot read an attribute");
				continue;
			}
			if (attribute_info(targetFD, entry->d_name, targetInfo)
					!= FSSH_B_OK
				|| sourceInfo.type != targetInfo.type
				|| sourceInfo.size != targetInfo.size) {
				problem(counts, targetPath, entry->d_name);
				continue;
			}

			// Attributes are small; a larger one is compared by type and
			// size only.
			if (sourceInfo.size > kCopyChunk)
				continue;
			fssh_ssize_t sizeA = read_attribute(sourceFD, entry->d_name,
				bufferA, (fssh_size_t)sourceInfo.size);
			fssh_ssize_t sizeB = read_attribute(targetFD, entry->d_name,
				bufferB, (fssh_size_t)targetInfo.size);
			if (sizeA < 0 || sizeA != sizeB
				|| memcmp(bufferA, bufferB, (size_t)sizeA) != 0) {
				problem(counts, targetPath, entry->d_name);
			}
		}
		_kern_close(dirFD);
	}

	if (count_attributes(sourceFD) != count_attributes(targetFD))
		problem(counts, targetPath, "a different number of attributes");

	_kern_close(sourceFD);
	_kern_close(targetFD);
}


/*!	With \a fix, puts back what command_cp does not copy (owner, group,
	mode, times) on the target, which is mounted writable. Without, compares
	one entry of the two volumes, both mounted read-only, and changes
	nothing.
*/
static void
walk(const char* sourcePath, const char* targetPath, bool fix,
	Counts& counts, char* bufferA, char* bufferB)
{
	struct fssh_stat sourceStat;
	struct fssh_stat targetStat;
	if (_kern_read_stat(-1, sourcePath, false, &sourceStat, sizeof(sourceStat))
			!= FSSH_B_OK) {
		problem(counts, sourcePath, "cannot read the source");
		return;
	}
	if (_kern_read_stat(-1, targetPath, false, &targetStat, sizeof(targetStat))
			!= FSSH_B_OK) {
		problem(counts, targetPath, "missing");
		return;
	}

	if ((sourceStat.fssh_st_mode & FSSH_S_IFMT)
			!= (targetStat.fssh_st_mode & FSSH_S_IFMT)) {
		problem(counts, targetPath, "a different type");
		return;
	}

	bool statDiffers = sourceStat.fssh_st_mode != targetStat.fssh_st_mode
		|| sourceStat.fssh_st_uid != targetStat.fssh_st_uid
		|| sourceStat.fssh_st_gid != targetStat.fssh_st_gid
		|| sourceStat.fssh_st_mtime != targetStat.fssh_st_mtime
		|| sourceStat.fssh_st_crtime != targetStat.fssh_st_crtime;
	if (statDiffers && !fix)
		problem(counts, targetPath, "owner, mode or times differ");
	else if (statDiffers) {
		fssh_status_t error = _kern_write_stat(-1, targetPath, false,
			&sourceStat, sizeof(sourceStat), FSSH_B_STAT_MODE | FSSH_B_STAT_UID
				| FSSH_B_STAT_GID | FSSH_B_STAT_MODIFICATION_TIME
				| FSSH_B_STAT_CREATION_TIME);
		if (error != FSSH_B_OK) {
			problem(counts, targetPath, "cannot set owner, mode or times");
			return;
		}
		counts.fixed++;
		_kern_read_stat(-1, targetPath, false, &targetStat, sizeof(targetStat));
		if (sourceStat.fssh_st_mode != targetStat.fssh_st_mode
			|| sourceStat.fssh_st_uid != targetStat.fssh_st_uid
			|| sourceStat.fssh_st_gid != targetStat.fssh_st_gid
			|| sourceStat.fssh_st_mtime != targetStat.fssh_st_mtime) {
			problem(counts, targetPath, "owner, mode or times differ");
		}
	}

	if (!fix)
		compare_attributes(sourcePath, targetPath, counts, bufferA, bufferB);

	if (fix && !FSSH_S_ISDIR(sourceStat.fssh_st_mode))
		return;

	if (FSSH_S_ISLNK(sourceStat.fssh_st_mode)) {
		counts.links++;
		char linkA[FSSH_B_PATH_NAME_LENGTH];
		char linkB[FSSH_B_PATH_NAME_LENGTH];
		fssh_size_t sizeA = sizeof(linkA);
		fssh_size_t sizeB = sizeof(linkB);
		if (_kern_read_link(-1, sourcePath, linkA, &sizeA) != FSSH_B_OK
			|| _kern_read_link(-1, targetPath, linkB, &sizeB) != FSSH_B_OK
			|| sizeA != sizeB || memcmp(linkA, linkB, sizeA) != 0) {
			problem(counts, targetPath, "a different link");
		}
	} else if (FSSH_S_ISREG(sourceStat.fssh_st_mode)) {
		counts.files++;
		counts.bytes += sourceStat.fssh_st_size;
		if (sourceStat.fssh_st_size != targetStat.fssh_st_size) {
			problem(counts, targetPath, "a different size");
			return;
		}
		int sourceFD = _kern_open(-1, sourcePath, FSSH_O_RDONLY, 0);
		int targetFD = _kern_open(-1, targetPath, FSSH_O_RDONLY, 0);
		if (sourceFD < 0 || targetFD < 0
			|| !same_contents(sourceFD, targetFD, sourceStat.fssh_st_size,
				bufferA, bufferB)) {
			problem(counts, targetPath, "different contents");
		}
		if (sourceFD >= 0)
			_kern_close(sourceFD);
		if (targetFD >= 0)
			_kern_close(targetFD);
	} else if (FSSH_S_ISDIR(sourceStat.fssh_st_mode)) {
		if (!fix)
			counts.directories++;
		int dirFD = _kern_open_dir(-1, sourcePath);
		if (dirFD < 0) {
			problem(counts, sourcePath, "cannot open the directory");
			return;
		}
		char entryBuffer[sizeof(struct fssh_dirent) + FSSH_B_FILE_NAME_LENGTH];
		struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
		while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1) {
			if (strcmp(entry->d_name, ".") == 0
				|| strcmp(entry->d_name, "..") == 0) {
				continue;
			}
			char* source = (char*)malloc(FSSH_B_PATH_NAME_LENGTH);
			char* target = (char*)malloc(FSSH_B_PATH_NAME_LENGTH);
			if (source == NULL || target == NULL) {
				free(source);
				free(target);
				problem(counts, sourcePath, "out of memory");
				break;
			}
			snprintf(source, FSSH_B_PATH_NAME_LENGTH, "%s/%s", sourcePath,
				entry->d_name);
			snprintf(target, FSSH_B_PATH_NAME_LENGTH, "%s/%s", targetPath,
				entry->d_name);
			walk(source, target, fix, counts, bufferA, bufferB);
			free(source);
			free(target);
		}
		_kern_close(dirFD);
	}
}


static int
copy_volume(Counts& counts)
{
	int dirFD = _kern_open_dir(-1, kSourceMount);
	if (dirFD < 0) {
		fprintf(stderr, "cannot open %s: %s\n", kSourceMount,
			fssh_strerror(dirFD));
		return 1;
	}

	char entryBuffer[sizeof(struct fssh_dirent) + FSSH_B_FILE_NAME_LENGTH];
	struct fssh_dirent* entry = (struct fssh_dirent*)entryBuffer;
	int result = 0;
	while (_kern_read_dir(dirFD, entry, sizeof(entryBuffer), 1) == 1) {
		if (strcmp(entry->d_name, ".") == 0
			|| strcmp(entry->d_name, "..") == 0) {
			continue;
		}
		char source[FSSH_B_PATH_NAME_LENGTH];
		snprintf(source, sizeof(source), "%s/%s", kSourceMount, entry->d_name);
		printf("Copying %s\n", source);
		// -d: links are copied as links.
		const char* argv[] = { "cp", "-r", "-d", source, kTargetMount, NULL };
		fssh_status_t error = command_cp(5, argv);
		if (error != FSSH_B_OK) {
			fprintf(stderr, "copying %s failed: %s\n", source,
				fssh_strerror(error));
			result = 1;
		}
	}
	_kern_close(dirFD);

	return result;
}


static int
walk_volumes(bool fix, Counts& counts)
{
	char* bufferA = (char*)malloc(kCopyChunk);
	char* bufferB = (char*)malloc(kCopyChunk);
	if (bufferA == NULL || bufferB == NULL) {
		free(bufferA);
		free(bufferB);
		return 1;
	}
	walk(kSourceMount, kTargetMount, fix, counts, bufferA, bufferB);
	free(bufferA);
	free(bufferB);
	return 0;
}


static fssh_dev_t
mount(const char* mountPoint, const char* device, bool readOnly)
{
	fssh_dev_t volume = _kern_mount(mountPoint, device, "bfs",
		readOnly ? FSSH_B_MOUNT_READ_ONLY : 0, NULL, 0);
	if (volume < 0) {
		fprintf(stderr, "mounting %s failed: %s\n", device,
			fssh_strerror(volume));
	}
	return volume;
}


static bool
check_volume(const char* mountPoint)
{
	BFSCheckResult check;
	fssh_status_t error = r5_bfs_check(mountPoint, check);
	printf("checkfs %s: %llu nodes, %llu with errors, blocks: %llu not "
		"allocated, %llu allocated twice, %llu could be freed: %s\n",
		mountPoint, (unsigned long long)check.nodes,
		(unsigned long long)check.nodesWithErrors,
		(unsigned long long)check.missing,
		(unsigned long long)check.alreadySet,
		(unsigned long long)check.freed, fssh_strerror(error));
	return error == FSSH_B_OK && check.nodes > 0
		&& check.nodesWithErrors == 0 && check.missing == 0
		&& check.alreadySet == 0 && check.freed == 0;
}


int
main(int argc, const char* const* argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);

	bool disk = argc == 5;
	if (argc != 4 && argc != 5) {
		fprintf(stderr, "Usage: %s <source image> <target file> "
			"<size in MiB>\n"
			"       %s <source image> \\\\.\\PhysicalDriveN <offset> "
			"<size>\n", argv[0], argv[0]);
		return 2;
	}

	const char* source = argv[1];
	const char* target = argv[2];
	int64_t targetStart = 0;
	int64_t targetSize;
	if (disk) {
		targetStart = atoll(argv[3]);
		targetSize = atoll(argv[4]);
	} else
		targetSize = atoll(argv[3]) * 1024 * 1024;
	if (targetSize <= 0 || targetStart < 0) {
		fprintf(stderr, "bad target offset or size\n");
		return 2;
	}

	if (disk) {
		if (r5_win_set_disk_window(target, targetStart,
				targetStart + targetSize) != 0) {
			fprintf(stderr, "%s is not a disk, or the window is wrong\n",
				target);
			return 2;
		}
		if (r5_win_disk_guard_test(target) != 0) {
			fprintf(stderr, "the disk window does not hold: not writing\n");
			return 1;
		}
		printf("Disk window: bytes %lld to %lld of %s; reads outside it "
			"are refused\n", (long long)targetStart,
			(long long)(targetStart + targetSize), target);
	} else if (r5_win_create_image(target, targetSize) != 0) {
		fprintf(stderr, "cannot create %s\n", target);
		return 1;
	}

	if (init_kernel() != FSSH_B_OK)
		return 1;

	int64_t start;
	int64_t end;
	find_bfs_partition(source, start, end);
	if (end > start)
		add_file_restriction(source, start, end);
	if (disk)
		add_file_restriction(target, targetStart, targetStart + targetSize);

	fssh_status_t error = _kern_initialize_volume("bfs", target, "R5",
		"block_size 2048");
	if (error != FSSH_B_OK) {
		fprintf(stderr, "initializing %s failed: %s\n", target,
			fssh_strerror(error));
		return 1;
	}

	if (mount(kSourceMount, source, true) < 0
		|| mount(kTargetMount, target, false) < 0) {
		return 1;
	}
	printf("Mounted two BFS volumes: %s and %s\n", source, target);

	Counts fixCounts;
	int result = copy_volume(fixCounts);
	if (result == 0)
		result = walk_volumes(true, fixCounts);

	_kern_setcwd(-1, "/");
	if (_kern_unmount(kTargetMount, 0) != FSSH_B_OK) {
		fprintf(stderr, "unmounting %s failed\n", target);
		return 1;
	}
	if (result != 0 || fixCounts.problems > 0) {
		fprintf(stderr, "the copy failed\n");
		return 1;
	}

	// What is on the disk now, read back.
	if (mount(kTargetMount, target, true) < 0)
		return 1;

	Counts counts;
	result = walk_volumes(false, counts);
	bool sourceSound = check_volume(kSourceMount);
	bool targetSound = check_volume(kTargetMount);

	_kern_setcwd(-1, "/");
	if (_kern_unmount(kSourceMount, 0) != FSSH_B_OK
		|| _kern_unmount(kTargetMount, 0) != FSSH_B_OK) {
		fprintf(stderr, "unmounting failed\n");
		result = 1;
	}

	printf("Directories %lld, files %lld, links %lld, attributes %lld, "
		"%lld bytes; owner/mode/times put back on %lld; differences %lld\n",
		(long long)counts.directories, (long long)counts.files,
		(long long)counts.links, (long long)counts.attributes,
		(long long)counts.bytes, (long long)fixCounts.fixed,
		(long long)counts.problems);

	if (counts.problems > 0 || !targetSound)
		result = 1;
	if (!sourceSound)
		printf("note: the source volume itself does not check clean\n");
	return result;
}
