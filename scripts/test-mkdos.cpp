/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test: mkdos.cpp of the FAT driver makes volumes in sparse files, as if
 * they were partitions of disks with 512 and 4096-byte sectors. What it wrote
 * is read back and checked: the numbers in the boot sector, the place of the
 * FATs and the data, the rule by which the driver mounts a volume read-only
 * (kernel_interface.cpp, minTotalSectors), and fsck.fat when it is installed.
 */


// mkdos.cpp itself; the rest of the FAT driver's headers need the BSD layer.
#define DOSFS_H_
#define _DOSFS_ENCODINGS_H_
#define FAT_SUPPORT_H

#include <SupportDefs.h>

#include "bsd/fs/msdosfs/direntry.h"

#define LABEL_LENGTH 11


static const char kLabel[LABEL_LENGTH + 1] = "R5 TEST    ";


static status_t
label_to_fat(const uchar*, uint8* label, void*)
{
	for (int i = 0; i < LABEL_LENGTH; i++)
		label[i] = kLabel[i];
	return B_OK;
}


#include "mkdos.cpp"


static const uint64 kMiB = 1024 * 1024;
static const uint64 kGiB = 1024 * kMiB;

// what host_ioctl() answers
static struct {
	bool	isPartition;
	bool	noGeometry;
	uint32	sectorSize;
	uint32	physicalSize;
	uint64	offset;
	uint64	size;
} sDisk;

static int sErrors;
static const char* sName;


int
host_ioctl(int, int op, void* buffer, size_t)
{
	if (op == B_FLUSH_DRIVE_CACHE)
		return B_OK;
	if (!sDisk.isPartition)
		return -1;
	if (op == B_GET_GEOMETRY) {
		if (sDisk.noGeometry)
			return -1;
		device_geometry* geometry = (device_geometry*)buffer;
		memset(geometry, 0, sizeof(*geometry));
		geometry->bytes_per_sector = sDisk.sectorSize;
		geometry->bytes_per_physical_sector = sDisk.physicalSize;
		geometry->sectors_per_track = 1;
		geometry->head_count = 1;
		geometry->cylinder_count = sDisk.size / sDisk.sectorSize;
		return B_OK;
	}
	if (op == B_GET_PARTITION_INFO) {
		partition_info* info = (partition_info*)buffer;
		info->offset = sDisk.offset;
		info->size = sDisk.size;
		// as the kernel publishes a partition: the sector size is not set yet
		info->logical_block_size = 0;
		info->physical_block_size = sDisk.physicalSize;
		return B_OK;
	}
	return -1;
}


int fs_stat_dev(dev_t, fs_info*) { return -1; }
int64 system_time() { return 0x12345678; }
void* parse_driver_settings_string(const char* settings)
	{ return (void*)settings; }
void unload_driver_settings(void*) {}
bool get_driver_boolean_parameter(void*, const char*, bool unknownValue, bool)
	{ return unknownValue; }
status_t scan_partition(partition_id) { return B_OK; }
void update_disk_device_job_progress(disk_job_id, float) {}


const char*
get_driver_parameter(void* handle, const char* name, const char* unknownValue,
	const char*)
{
	// "fat 32"
	const char* settings = (const char*)handle;
	size_t length = strlen(name);
	return strncmp(settings, name, length) == 0 && settings[length] == ' '
		? settings + length + 1 : unknownValue;
}


static void
check(bool ok, const char* what, uint64 value = 0)
{
	if (ok)
		return;
	printf("FAILED: %s: %s (%" PRIu64 ")\n", sName, what, value);
	sErrors++;
}


static bool
read_at(int fd, uint64 position, void* buffer, size_t size)
{
	return pread(fd, buffer, size, position) == (ssize_t)size;
}


static void
check_volume(int fd, const char* path, int fatBits, bool runFsck)
{
	uint8 sector[512];
	check(read_at(fd, 0, sector, sizeof(sector)), "read the boot sector");
	const bootsector32* fat32 = (const bootsector32*)sector;
	const bootsector1216* fat16 = (const bootsector1216*)sector;

	const uint32 sectorSize = sDisk.sectorSize;
	check(sector[11] == (sectorSize & 0xff) && sector[12] == sectorSize >> 8,
		"bytes 11 and 12, the sector size", fat32->BPB_BytsPerSec);
	check(sector[510] == 0x55 && sector[511] == 0xaa, "signature");

	const uint32 clusterSectors = fat32->BPB_SecPerClus;
	check(clusterSectors > 0
			&& (clusterSectors & (clusterSectors - 1)) == 0
			&& clusterSectors * sectorSize <= 32768, "cluster size",
		clusterSectors * sectorSize);
	if (clusterSectors == 0)
		return;
	const uint32 reserved = fat32->BPB_RsvdSecCnt;
	const uint64 fatSize = fatBits == 32 ? fat32->BPB_FATSz32
		: fat16->BPB_FATSz16;
	const uint64 total = fat32->BPB_TotSec16 != 0 ? fat32->BPB_TotSec16
		: fat32->BPB_TotSec32;
	const uint64 rootSectors = (fat32->BPB_RootEntCnt * 32 + sectorSize - 1)
		/ sectorSize;
	const uint64 rootStart = reserved + 2 * fatSize;
	const uint64 dataStart = rootStart + rootSectors;
	const uint64 clusters = (total - dataStart) / clusterSectors;

	check(total == sDisk.size / sectorSize, "sectors", total);
	check(fat32->BPB_HiddSec == sDisk.offset / sectorSize, "hidden sectors",
		fat32->BPB_HiddSec);
	if (fatBits == 32)
		check(clusters > 65524 && clusters < 0x0ffffff5, "clusters", clusters);
	else if (fatBits == 16)
		check(clusters > 4084 && clusters <= 65524, "clusters", clusters);
	else
		check(clusters <= 4084, "clusters", clusters);
	check((clusters + 2) * fatBits <= fatSize * sectorSize * 8,
		"a FAT entry for every cluster", clusters);
	check((sDisk.offset + dataStart * sectorSize) % sDisk.physicalSize == 0,
		"data on a physical sector", dataStart);

	uint8 label[LABEL_LENGTH];
	check(read_at(fd, rootStart * sectorSize, label, sizeof(label))
		&& memcmp(label, kLabel, sizeof(label)) == 0, "volume label");
	uint8 fats[2][512];
	for (int i = 0; i < 2; i++) {
		check(read_at(fd, (reserved + i * fatSize) * sectorSize, fats[i],
			512), "read a FAT");
		check(fats[i][0] == 0xf8, "media byte in a FAT", fats[i][0]);
	}
	check(memcmp(fats[0], fats[1], 512) == 0, "the two FATs are the same");

	if (fatBits == 32) {
		uint8 backup[512];
		check(read_at(fd, 6 * sectorSize, backup, 512)
			&& memcmp(backup, sector, 512) == 0, "backup boot sector");
		fsinfosector32 info;
		check(read_at(fd, sectorSize, &info, 512)
			&& info.FSI_LeadSig == 0x41615252
			&& info.FSI_Free_Count == clusters - 1, "free clusters",
			info.FSI_Free_Count);

		// The driver's own rule, all in sectors: a volume with less than this
		// is mounted read-only.
		uint32 used = fatSize - fatSize / 64 - (clusterSectors - 1);
		uint32 entries = sectorSize / 4;
		uint64 minimum = reserved + 2 * fatSize
			+ (uint64)(used * entries - (entries - 1) - 2) * clusterSectors;
		check(total >= minimum, "the driver mounts it read-write", minimum);
	}

	if (runFsck) {
		char command[512];
		snprintf(command, sizeof(command), "fsck.fat -n %s", path);
		int status = system(command);
		check(status == 0, "fsck.fat", status);
	}

	check(_dosfs_uninitialize(fd, 0, sDisk.size, sectorSize, 0) == B_OK,
		"uninitialize");
	static const uint8 kZeros[512] = {};
	check(read_at(fd, 0, sector, 512) && memcmp(sector, kZeros, 512) == 0,
		"the boot sector is gone");
}


static void
test(const char* name, uint32 sectorSize, uint32 physicalSize, uint64 size,
	int fatBits, bool runFsck, uint64 offset = kMiB, bool isPartition = true)
{
	sName = name;
	sDisk.isPartition = isPartition;
	sDisk.sectorSize = sectorSize;
	sDisk.physicalSize = physicalSize;
	sDisk.offset = isPartition ? offset : 0;
	sDisk.size = size;

	char path[] = "/tmp/r5-test-mkdos-XXXXXX";
	int fd = mkstemp(path);
	if (fd < 0 || ftruncate(fd, size) != 0) {
		check(false, "make the file", errno);
		return;
	}
	char parameters[16];
	snprintf(parameters, sizeof(parameters), "fat %d", fatBits);
	status_t status = _dosfs_initialize(fd, 0, "R5 test", parameters, size, 0);
	check(status == B_OK, "initialize", (uint32)status);
	if (status == B_OK)
		check_volume(fd, path, fatBits, runFsck);
	close(fd);
	unlink(path);
}


int
main()
{
	bool fsck = system("command -v fsck.fat >/dev/null") == 0;
	printf("fsck.fat %s\n", fsck ? "checks the volumes too"
		: "is not installed: only the test's own checks");

	static const struct {
		const char*	name;
		uint32		sectorSize;
		uint32		physicalSize;
	} kDisks[] = {
		{ "512/512", 512, 512 },
		{ "512/4096", 512, 4096 },
		{ "4096/4096", 4096, 4096 }
	};
	static const struct {
		const char*	name;
		uint64		size;
	} kSizes[] = {
		{ "299 MiB", 299 * kMiB },
		{ "300 MiB", 300 * kMiB },
		{ "505 MiB", 505 * kMiB },
		{ "1 GiB", kGiB },
		{ "70 GiB", 70 * kGiB },
		{ "129 GiB", 129 * kGiB }
	};
	for (const auto& disk : kDisks) {
		for (const auto& size : kSizes) {
			char name[64];
			snprintf(name, sizeof(name), "%s, %s", disk.name, size.name);
			test(name, disk.sectorSize, disk.physicalSize, size.size, 32, fsck);
			printf("%s\n", name);
		}
	}

	// small clusters, and a partition that does not start on a physical sector
	test("512/4096, 200 MiB", 512, 4096, 200 * kMiB, 32, fsck);
	test("512/4096, sector 63", 512, 4096, 300 * kMiB, 32, fsck, 63 * 512);
	test("FAT16, 512/4096, 100 MiB", 512, 4096, 100 * kMiB, 16, fsck);
	// a plain file: no partition, no geometry
	test("FAT12, floppy file", 512, 512, 1474560, 12, fsck, 0, false);
	// The FAT's size is a formula: every size around whole FAT sectors.
	for (uint32 i = 0; i < 600; i++) {
		test("FAT16, sizes from 20 MiB", 512, 512, 20 * kMiB + i * 512, 16,
			false);
	}

	// sectors that FAT does not have are refused
	sName = "8192-byte sectors";
	sDisk.isPartition = true;
	sDisk.sectorSize = sDisk.physicalSize = 8192;
	sDisk.size = kGiB;
	check(_dosfs_initialize(-1, 0, "R5 test", "fat 32", kGiB, 0)
		== B_BAD_VALUE, "refused");

	// a partition of a disk that does not tell its sector size
	sName = "no geometry";
	sDisk.sectorSize = sDisk.physicalSize = 4096;
	sDisk.noGeometry = true;
	check(_dosfs_initialize(-1, 0, "R5 test", "fat 32", kGiB, 0)
		== B_ERROR, "refused");

	if (sErrors != 0) {
		printf("mkdos: %d failed\n", sErrors);
		return 1;
	}
	printf("mkdos: all passed, %s fsck.fat\n", fsck ? "with" : "without");
	return 0;
}
