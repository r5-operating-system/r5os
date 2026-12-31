/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_DISK_IMAGE_HOST_KDISKDEVICE_H
#define R5_DISK_IMAGE_HOST_KDISKDEVICE_H

// Just enough of the kernel to run KFileDiskDevice.cpp on a PC.

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

typedef int32_t int32;
typedef uint32_t uint32;
typedef int32 status_t;
typedef int32 partition_id;

enum {
	B_OK = 0,
	B_ERROR = -1,
	B_NO_MEMORY = -2,
	B_BAD_VALUE = -3,
	B_BAD_TYPE = -4,
	B_ENTRY_NOT_FOUND = -5,
	B_DEV_NO_MEDIA = -6
};

#define B_PATH_NAME_LENGTH PATH_MAX
#define B_PRId32 "d"
#define B_DISK_DEVICE_IS_FILE 0x80
#define B_DISK 0
#define O_NOTRAVERSE O_NOFOLLOW

struct device_geometry {
	uint32 bytes_per_sector, sectors_per_track, cylinder_count, head_count;
	unsigned char device_type;
	bool removable, read_only, write_once;
};

struct fs_volume {
	dev_t id;
};

status_t get_vnode_removed(fs_volume* volume, ino_t node, bool* _removed);
status_t devfs_publish_file_device(const char* path, const char* file);
status_t devfs_unpublish_file_device(const char* path);


static inline status_t
set_string(char*& target, const char* source)
{
	free(target);
	target = strdup(source);
	return target != NULL ? B_OK : B_NO_MEMORY;
}


namespace BPrivate {
namespace DiskDevice {


class KPath {
public:
	enum { NORMALIZE = 1 };

	KPath() { fPath[0] = '\0'; }
	status_t InitCheck() const { return B_OK; }
	status_t SetTo(const char* path, int32 = 0) { return SetPath(path); }
	status_t SetPath(const char* path)
	{
		strcpy(fPath, path);
		return B_OK;
	}
	status_t Append(const char* leaf)
	{
		strcat(strcat(fPath, "/"), leaf);
		return B_OK;
	}
	const char* Path() const { return fPath; }

private:
	char fPath[PATH_MAX];
};


class KDiskDevice {
public:
	KDiskDevice(partition_id id) : fID(id), fFlags(0), fPath(NULL) {}
	virtual ~KDiskDevice() { free(fPath); }

	status_t SetTo(const char* path) { return set_string(fPath, path); }
	void Unset()
	{
		free(fPath);
		fPath = NULL;
	}
	partition_id ID() const { return fID; }
	const char* Path() const { return fPath; }
	void SetDeviceFlags(uint32 flags) { fFlags = flags; }
	uint32 DeviceFlags() const { return fFlags; }

	virtual status_t GetMediaStatus(status_t* mediaStatus) = 0;
	virtual status_t GetGeometry(device_geometry* geometry) = 0;

private:
	partition_id fID;
	uint32 fFlags;
	char* fPath;
};


} // namespace DiskDevice
} // namespace BPrivate

#endif	// R5_DISK_IMAGE_HOST_KDISKDEVICE_H
