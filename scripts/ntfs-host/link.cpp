// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Gives a file a second name, which the driver itself cannot do.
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
