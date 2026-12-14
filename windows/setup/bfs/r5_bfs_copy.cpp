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

	r5-bfs-copy <source> <target> <target size in MiB>

	<source> is an R5 image (the anyboot image: its BFS partition is found
	in the MBR) or a bare BFS volume. <target> is a new file that becomes a
	BFS volume of that size, named "R5", with a block size of 2048, as the
	installer makes R5's partition (WorkerThread.cpp, kR5BFSParameters).

	init_kernel() follows fssh.cpp's.
*/


#include "compatibility.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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


/*!	Puts back what command_cp does not copy (owner, group, mode, times) and
	compares one entry of the two volumes.
*/
static void
fix_and_compare(const char* sourcePath, const char* targetPath,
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

	if (sourceStat.fssh_st_mode != targetStat.fssh_st_mode
		|| sourceStat.fssh_st_uid != targetStat.fssh_st_uid
		|| sourceStat.fssh_st_gid != targetStat.fssh_st_gid
		|| sourceStat.fssh_st_mtime != targetStat.fssh_st_mtime
		|| sourceStat.fssh_st_crtime != targetStat.fssh_st_crtime) {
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

	compare_attributes(sourcePath, targetPath, counts, bufferA, bufferB);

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
			fix_and_compare(source, target, counts, bufferA, bufferB);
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
		fflush(stdout);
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

	if (result != 0)
		return result;

	char* bufferA = (char*)malloc(kCopyChunk);
	char* bufferB = (char*)malloc(kCopyChunk);
	if (bufferA == NULL || bufferB == NULL) {
		free(bufferA);
		free(bufferB);
		return 1;
	}
	fix_and_compare(kSourceMount, kTargetMount, counts, bufferA, bufferB);
	free(bufferA);
	free(bufferB);
	return 0;
}


int
main(int argc, const char* const* argv)
{
	if (argc != 4) {
		fprintf(stderr, "Usage: %s <source image> <target image> "
			"<target size in MiB>\n", argv[0]);
		return 2;
	}

	setvbuf(stdout, NULL, _IONBF, 0);

	const char* source = argv[1];
	const char* target = argv[2];
	int64_t targetSize = atoll(argv[3]) * 1024 * 1024;
	if (targetSize <= 0) {
		fprintf(stderr, "bad target size\n");
		return 2;
	}

	if (r5_win_create_image(target, targetSize) != 0) {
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

	fssh_status_t error = _kern_initialize_volume("bfs", target, "R5",
		"block_size 2048");
	if (error != FSSH_B_OK) {
		fprintf(stderr, "initializing %s failed: %s\n", target,
			fssh_strerror(error));
		return 1;
	}

	fssh_dev_t sourceDevice = _kern_mount(kSourceMount, source, "bfs",
		FSSH_B_MOUNT_READ_ONLY, NULL, 0);
	if (sourceDevice < 0) {
		fprintf(stderr, "mounting %s failed: %s\n", source,
			fssh_strerror(sourceDevice));
		return 1;
	}

	fssh_dev_t targetDevice = _kern_mount(kTargetMount, target, "bfs", 0, NULL,
		0);
	if (targetDevice < 0) {
		fprintf(stderr, "mounting %s failed: %s\n", target,
			fssh_strerror(targetDevice));
		return 1;
	}
	printf("Mounted two BFS volumes: %s (device %d) and %s (device %d)\n",
		source, (int)sourceDevice, target, (int)targetDevice);

	Counts counts;
	int result = copy_volume(counts);

	_kern_setcwd(-1, "/");
	fssh_status_t sourceError = _kern_unmount(kSourceMount, 0);
	fssh_status_t targetError = _kern_unmount(kTargetMount, 0);
	if (sourceError != FSSH_B_OK || targetError != FSSH_B_OK) {
		fprintf(stderr, "unmounting failed: %s / %s\n",
			fssh_strerror(sourceError), fssh_strerror(targetError));
		result = 1;
	}

	printf("Directories %lld, files %lld, links %lld, attributes %lld, "
		"%lld bytes; owner/mode/times put back on %lld; differences %lld\n",
		(long long)counts.directories, (long long)counts.files,
		(long long)counts.links, (long long)counts.attributes,
		(long long)counts.bytes, (long long)counts.fixed,
		(long long)counts.problems);

	if (counts.problems > 0)
		result = 1;
	return result;
}
