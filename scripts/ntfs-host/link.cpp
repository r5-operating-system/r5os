// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Gives a file a second or a short name, which the driver itself cannot do, and
// lets the library fail (the linker sends the driver's calls here).
#include "host.h"
#include "ntfs.h"

extern "C" {
#include "libntfs/dir.h"
#include "libntfs/inode.h"
#include "libntfs/unistr.h"
}


extern "C" int
test_link(void* privateVolume, ino_t file, ino_t dir, const char* name)
{
	ntfs_volume* volume = ((struct volume*)privateVolume)->ntfs;
	ntfs_inode* directory = ntfs_inode_open(volume, dir);
	ntfs_inode* node = ntfs_inode_open(volume, file);
	ntfschar* unicode = NULL;
	const int length = ntfs_mbstoucs(name, &unicode);
	int result = -1;
	if (directory != NULL && node != NULL && length > 0)
		result = ntfs_link(node, directory, unicode, length);
	free(unicode);
	ntfs_inode_close(directory);
	ntfs_inode_close(node);
	return result;
}


extern "C" int
test_short_name(void* privateVolume, ino_t file, ino_t dir, const char* name)
{
	ntfs_volume* volume = ((struct volume*)privateVolume)->ntfs;
	ntfs_inode* directory = ntfs_inode_open(volume, dir);
	ntfs_inode* node = ntfs_inode_open(volume, file);
	// closes both
	return ntfs_set_ntfs_dos_name(node, directory, name, strlen(name), 0);
}


int gFailDelete = 0;
int gFailLink = 0;
	// which call from now on fails, or 0


extern "C" int __real_ntfs_delete(ntfs_volume* volume, const char* path,
	ntfs_inode* node, ntfs_inode* directory, const ntfschar* name, u8 length);
extern "C" int __real_ntfs_link(ntfs_inode* node, ntfs_inode* directory,
	const ntfschar* name, u8 length);


extern "C" int
__wrap_ntfs_delete(ntfs_volume* volume, const char* path, ntfs_inode* node,
	ntfs_inode* directory, const ntfschar* name, u8 length)
{
	if (gFailDelete > 0 && --gFailDelete == 0) {
		ntfs_inode_close(directory);
		ntfs_inode_close(node);
		errno = EIO;
		return -1;
	}
	return __real_ntfs_delete(volume, path, node, directory, name, length);
}


extern "C" int
__wrap_ntfs_link(ntfs_inode* node, ntfs_inode* directory, const ntfschar* name,
	u8 length)
{
	if (gFailLink > 0 && --gFailLink == 0) {
		errno = EIO;
		return -1;
	}
	return __real_ntfs_link(node, directory, name, length);
}
