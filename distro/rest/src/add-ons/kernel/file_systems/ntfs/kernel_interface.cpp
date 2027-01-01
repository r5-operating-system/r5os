/*
 * Copyright 2021, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Augustin Cavalier <waddlesplash>
 */

#include <dirent.h>
#include <unistd.h>
#include <util/kernel_cpp.h>
#include <string.h>

#include <AutoDeleter.h>
#include <fs_cache.h>
#include <fs_info.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
// SPDX-License-Identifier: MIT
#include <kernel.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <file_cache.h>
#include <vm/VMCache.h>
// SPDX-SnippetEnd
#include <vfs.h>
#include <NodeMonitor.h>
#include <file_systems/DeviceOpener.h>
#include <file_systems/fs_ops_support.h>
#include <util/AutoLock.h>

#include "ntfs.h"

extern "C" {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "libntfs/attrib.h"
// SPDX-SnippetEnd
#include "libntfs/bootsect.h"
#include "libntfs/dir.h"
#include "utils/utils.h"
}

//#define TRACE_NTFS
#ifdef TRACE_NTFS
#	define TRACE(X...)	dprintf("ntfs: " X)
#else
#	define TRACE(X...) ;
#endif
#define CALLED()		TRACE("CALLED %s\n", __PRETTY_FUNCTION__)
#define ERROR(X...)		dprintf("ntfs: error: " X)


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/* The error in the result of a function of lowntfs.c. Not every one of them
 * sets errno, and closing a node can change it. The result is errno with
 * either sign, or -1 when errno has the reason.
 */
static status_t
ntfs_error(int result)
{
	if (result == -1)
		result = errno;
	if (result == 0)
		return B_IO_ERROR;
	return result > 0 ? -result : result;
}


/* The parent recorded in the vnode is lost when the vnode is rebuilt from
 * the inode number alone (an entry-cache hit does not call fs_lookup). ".."
 * then asks for inode -1. The directory's own FILE_NAME attribute still
 * names its parent, including after an open file in it was deleted.
 */
static u64
ntfs_file_name_parent(ntfs_inode* ni)
{
	if (ni == NULL || ni->mft_no == FILE_root)
		return (u64)-1;

	u64 parent = (u64)-1;
	ntfs_attr_search_ctx* ctx = ntfs_attr_get_search_ctx(ni, NULL);
	if (ctx == NULL)
		return parent;

	if (ntfs_attr_lookup(AT_FILE_NAME, AT_UNNAMED, 0, CASE_SENSITIVE, 0, NULL,
			0, ctx) == 0) {
		FILE_NAME_ATTR* name = (FILE_NAME_ATTR*)((u8*)ctx->attr
			+ le16_to_cpu(ctx->attr->value_offset));
		parent = MREF_LE(name->parent_directory);
	}
	ntfs_attr_put_search_ctx(ctx);
	return parent;
}


/*!	The name of a file without its path. When it has more than one, a long name
	goes before a short (DOS) one. The caller frees it; NULL when there is none.
*/
static char*
ntfs_own_name(ntfs_inode* ni)
{
	ntfs_attr_search_ctx* ctx = ntfs_attr_get_search_ctx(ni, NULL);
	if (ctx == NULL)
		return NULL;

	char* found = NULL;
	int foundType = FILE_NAME_WIN32_AND_DOS;
	while (ntfs_attr_lookup(AT_FILE_NAME, AT_UNNAMED, 0, CASE_SENSITIVE, 0, NULL,
			0, ctx) == 0) {
		const FILE_NAME_ATTR* name = (const FILE_NAME_ATTR*)((u8*)ctx->attr
			+ le16_to_cpu(ctx->attr->value_offset));
		const int type = name->file_name_type;
		if (found != NULL && type > foundType)
			continue;

		char* converted = NULL;
		if (ntfs_ucstombs(name->file_name, name->file_name_length, &converted, 0)
				< 0) {
			// not a valid name: the file can still be used
			char number[32];
			snprintf(number, sizeof(number), "<MFT%" B_PRIu64 ">",
				(uint64)ni->mft_no);
			converted = strdup(number);
		}
		if (converted == NULL)
			continue;
		free(found);
		found = converted;
		foundType = type;
	}
	ntfs_attr_put_search_ctx(ctx);
	if (found == NULL)
		errno = B_NO_MEMORY;
	return found;
}


/*!	A file made by Windows can have a long and a short (DOS) name in a folder.
	They are removed together. When \a name is one of them, this sets \a _other to
	the other one, which the caller frees, and else to NULL.
*/
static status_t
ntfs_other_name(ntfs_volume* ntfs, u64 file, u64 directory, const char* name,
	char** _other)
{
	*_other = NULL;

	ntfs_inode* ni = ntfs_inode_open(ntfs, file);
	if (ni == NULL)
		return errno;
	ntfs_attr_search_ctx* ctx = ntfs_attr_get_search_ctx(ni, NULL);
	if (ctx == NULL) {
		const status_t status = errno;
		ntfs_inode_close(ni);
		return status;
	}

	char* longName = NULL;
	char* shortName = NULL;
	status_t status = B_OK;
	while (status == B_OK && ntfs_attr_lookup(AT_FILE_NAME, AT_UNNAMED, 0,
			CASE_SENSITIVE, 0, NULL, 0, ctx) == 0) {
		const FILE_NAME_ATTR* attribute = (const FILE_NAME_ATTR*)((u8*)ctx->attr
			+ le16_to_cpu(ctx->attr->value_offset));
		if (MREF_LE(attribute->parent_directory) != directory)
			continue;

		char** target = NULL;
		if (attribute->file_name_type == FILE_NAME_WIN32)
			target = &longName;
		else if (attribute->file_name_type == FILE_NAME_DOS)
			target = &shortName;
		if (target != NULL && *target == NULL
			&& ntfs_ucstombs(attribute->file_name, attribute->file_name_length,
				target, 0) < 0
			&& errno == ENOMEM) {
			// (nobody can use a name that is not valid)
			status = errno;
		}
	}
	if (status == B_OK && errno != ENOENT)
		status = errno;
	ntfs_attr_put_search_ctx(ctx);
	ntfs_inode_close(ni);

	if (status == B_OK && longName != NULL && shortName != NULL) {
		if (strcmp(name, longName) == 0) {
			*_other = shortName;
			shortName = NULL;
		} else if (strcmp(name, shortName) == 0) {
			*_other = longName;
			longName = NULL;
		}
	}
	free(longName);
	free(shortName);
	return status;
}
// SPDX-SnippetEnd


struct identify_cookie {
	NTFS_BOOT_SECTOR boot;
};

extern "C" int mkntfs_main(const char* devpath, const char* label);

typedef CObjectDeleter<ntfs_inode, int, ntfs_inode_close> NtfsInodeCloser;
typedef CObjectDeleter<ntfs_attr, void, ntfs_attr_close> NtfsAttrCloser;
static status_t fs_access(fs_volume* _volume, fs_vnode* _node, int accessMode);


//	#pragma mark - Scanning


static float
fs_identify_partition(int fd, partition_data* partition, void** _cookie)
{
	CALLED();

	NTFS_BOOT_SECTOR boot;
	if (read_pos(fd, 0, (void*)&boot, 512) != 512) {
		ERROR("identify_partition: failed to read boot sector\n");
		return -1;
	}

	if (strncmp(((const char*)&boot) + 3, "NTFS", 4) != 0)
		return -1;

	if (!ntfs_boot_sector_is_ntfs(&boot)) {
		ERROR("identify_partition: boot signature invalid\n");
		return -1;
	}

	identify_cookie* cookie = new identify_cookie;
	if (cookie == NULL) {
		ERROR("identify_partition: cookie allocation failed\n");
		return -1;
	}

	memcpy(&cookie->boot, &boot, sizeof(boot));
	*_cookie = cookie;

	// This value overrides the Intel partition identifier.
	return 0.82f;
}


static status_t
fs_scan_partition(int fd, partition_data* partition, void* _cookie)
{
	CALLED();

	identify_cookie *cookie = (identify_cookie*)_cookie;
	partition->status = B_PARTITION_VALID;
	partition->flags |= B_PARTITION_FILE_SYSTEM;
	partition->content_size = sle64_to_cpu(cookie->boot.number_of_sectors)
		* le16_to_cpu(cookie->boot.bpb.bytes_per_sector);
	partition->block_size = le16_to_cpu(cookie->boot.bpb.bytes_per_sector);

	// get volume name
	ntfs_volume* ntVolume;
	char path[B_PATH_NAME_LENGTH];
	if (ioctl(fd, B_GET_PATH_FOR_DEVICE, path) != 0) {
		ntVolume = utils_mount_volume(path, NTFS_MNT_RDONLY | NTFS_MNT_RECOVER);
		if (ntVolume == NULL)
			return errno ? errno : B_ERROR;

		if (ntVolume->vol_name != NULL && ntVolume->vol_name[0] != '\0')
			partition->content_name = strdup(ntVolume->vol_name);
		else
			partition->content_name = strdup("");
		ntfs_umount(ntVolume, true);
	}

	return partition->content_name != NULL ? B_OK : B_NO_MEMORY;
}


static void
fs_free_identify_partition_cookie(partition_data* partition, void* _cookie)
{
	CALLED();

	delete (identify_cookie*)_cookie;
}


//	#pragma mark -


static status_t
fs_initialize(int fd, partition_id partitionID, const char* name,
	const char* parameterString, off_t partitionSize, disk_job_id job)
{
	TRACE("fs_initialize: '%s', %s\n", name, parameterString);

	update_disk_device_job_progress(job, 0);

	char path[B_PATH_NAME_LENGTH];
	if (ioctl(fd, B_GET_PATH_FOR_DEVICE, path) == 0)
		return B_BAD_VALUE;

	status_t result = mkntfs_main(path, name);
	if (result != 0)
		return result;

	result = scan_partition(partitionID);
	if (result != B_OK)
		return result;

	update_disk_device_job_progress(job, 1);
	return B_OK;
}


static status_t
fs_mount(fs_volume* _volume, const char* device, uint32 flags,
	const char* args, ino_t* _rootID)
{
	CALLED();

	volume* volume = new struct volume;
	vnode* root = new vnode;
	if (volume == NULL || root == NULL)
		return B_NO_MEMORY;
	ObjectDeleter<struct volume> volumeDeleter(volume);

	volume->fs_info_flags = B_FS_IS_PERSISTENT;

	unsigned long ntfsFlags = NTFS_MNT_RECOVER | NTFS_MNT_MAY_RDONLY;
	if ((flags & B_MOUNT_READ_ONLY) != 0 || DeviceOpener(device, O_RDWR).IsReadOnly())
		ntfsFlags |= NTFS_MNT_RDONLY;

	// mount
	volume->ntfs = utils_mount_volume(device, ntfsFlags);
	if (volume->ntfs == NULL)
		return errno;

	if (NVolReadOnly(volume->ntfs)) {
		if ((ntfsFlags & NTFS_MNT_RDONLY) == 0)
			ERROR("volume is hibernated, mounted as read-only\n");
		volume->fs_info_flags |= B_FS_IS_READONLY;
	}

	if (ntfs_volume_get_free_space(volume->ntfs) != 0) {
		ntfs_umount(volume->ntfs, true);
		return B_ERROR;
	}

	const bool showSystem = false, showHidden = true, hideDot = false;
	if (ntfs_set_shown_files(volume->ntfs, showSystem, showHidden, hideDot) != 0) {
		ntfs_umount(volume->ntfs, true);
		return B_ERROR;
	}

	// Fetch mount path, used when reading NTFS symlinks.
	dev_t deviceID;
	ino_t nodeID;
	status_t status = vfs_get_mount_point(_volume->id, &deviceID, &nodeID);
	char* mountpoint;
	if (status == B_OK) {
		mountpoint = (char*)malloc(PATH_MAX);
		status = vfs_entry_ref_to_path(deviceID, nodeID, NULL, true,
			mountpoint, PATH_MAX);
		if (status == B_OK) {
			char* reallocated = (char*)realloc(mountpoint, strlen(mountpoint) + 1);
			if (reallocated != NULL)
				mountpoint = reallocated;
		} else {
			free(mountpoint);
			mountpoint = NULL;
		}
	}
	if (status != B_OK)
		mountpoint = strdup("");

	// TODO: uid/gid mapping and real permissions

	// construct lowntfs_context
	volume->lowntfs.haiku_fs_volume = _volume;
	volume->lowntfs.current_close_state_vnode = NULL;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
	// SPDX-License-Identifier: MIT
	volume->lowntfs.busy_vnode = 0;
	// SPDX-SnippetEnd

	volume->lowntfs.vol = volume->ntfs;
	volume->ntfs->abs_mnt_point = volume->lowntfs.abs_mnt_point = mountpoint;
	volume->lowntfs.dmask = 0;
	volume->lowntfs.fmask = S_IXUSR | S_IXGRP | S_IXOTH;
	volume->lowntfs.dmtime = 0;
	volume->lowntfs.special_files = NTFS_FILES_INTERIX;
	volume->lowntfs.posix_nlink = 0;
	volume->lowntfs.inherit = 0;
	volume->lowntfs.windows_names = 1;
	volume->lowntfs.latest_ghost = 0;

	*_rootID = root->inode = FILE_root;
	root->parent_inode = (u64)-1;
	root->mode = S_IFDIR | ACCESSPERMS;
	root->uid = root->gid = 0;
	root->size = 0;

	status = publish_vnode(_volume, root->inode, root, &gNtfsVnodeOps, S_IFDIR, 0);
	if (status != B_OK) {
		ntfs_umount(volume->ntfs, true);
		return status;
	}

	volumeDeleter.Detach();

	_volume->private_volume = volume;
	_volume->ops = &gNtfsVolumeOps;
	return B_OK;
}


static status_t
fs_unmount(fs_volume* _volume)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// This calls fs_fsync() for the root folder, which needs the device.
	put_vnode(_volume, FILE_root);
	// The volume is gone after an error too.
	status_t status = B_OK;
	if (ntfs_umount(volume->ntfs, false) < 0)
		status = errno;
	// SPDX-SnippetEnd

	delete volume;
	_volume->private_volume = NULL;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return status;
	// SPDX-SnippetEnd
}


static status_t
fs_read_fs_info(fs_volume* _volume, struct fs_info* info)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	MutexLocker lock(volume->lock);

	info->flags = volume->fs_info_flags;
	info->block_size = volume->ntfs->cluster_size;
	info->total_blocks = volume->ntfs->nr_clusters;
	info->free_blocks = volume->ntfs->free_clusters;

	info->io_size = 65536;

	strlcpy(info->volume_name, volume->ntfs->vol_name, sizeof(info->volume_name));
	strlcpy(info->fsh_name, "NTFS", sizeof(info->fsh_name));

	return B_OK;
}


static status_t
fs_write_fs_info(fs_volume* _volume, const struct fs_info* info, uint32 mask)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	MutexLocker lock(volume->lock);

	if ((volume->fs_info_flags & B_FS_IS_READONLY) != 0)
		return B_READ_ONLY_DEVICE;

	status_t status = B_OK;

	if ((mask & FS_WRITE_FSINFO_NAME) != 0) {
		ntfschar* label = NULL;
		int label_len = ntfs_mbstoucs(info->volume_name, &label);
		if (label_len <= 0 || label == NULL)
			return -1;
		MemoryDeleter nameDeleter(label);

		if (ntfs_volume_rename(volume->ntfs, label, label_len) != 0)
			status = errno;
	}

	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Holds vnode::size_lock while the size of a file changes. When the file got
	shorter, the page writer can still have pages that are not in the file cache
	any more. NTFS has no io() hook, so it writes them one after the other, and
	such an old page could be written after new data at the same place. So before
	the lock is free, and the file can grow again, this waits for them.

	The file cache gets the new size only then, too: file_cache_set_size() can
	wait for a page that is being copied from or to a program, and when that
	memory is a mapped NTFS file, its page needs volume::lock to be read.

	fs_read_pages() and fs_write_pages() need volume::lock: it must be free when
	this ends. Neither needs vnode::size_lock. Declare this before the
	MutexLocker of the volume.
*/
class SizeLocker {
public:
	SizeLocker(vnode* node, bool lock = true)
		:
		fNode(lock ? node : NULL),
		fSize(-1),
		fShorter(false)
	{
		if (fNode != NULL)
			mutex_lock(&fNode->size_lock);
	}

	~SizeLocker()
	{
		Unlock();
	}

	void SetSize(s64 size)
	{
		ASSERT_LOCKED_MUTEX(&fNode->size_lock);
		if (size < fNode->size)
			fShorter = true;
		fNode->size = size;
		fSize = size;
	}

	void Unlock()
	{
		if (fNode == NULL)
			return;
		if (fSize >= 0)
			file_cache_set_size(fNode->file_cache, fSize);
		if (fShorter)
			file_cache_wait_for_removed_pages(fNode->file_cache);
		mutex_unlock(&fNode->size_lock);
		fNode = NULL;
	}

private:
	vnode*	fNode;
	s64		fSize;
	bool	fShorter;
};


/*!	Holds the lock of the volume for an operation that gives back references to
	vnodes (put_vnode_locked()). While the volume is being unmounted, giving back
	the last one writes what is unsaved in the file and frees the vnode, in this
	thread, and both need the lock. So that waits until the lock is free.
*/
class OperationLocker {
public:
	OperationLocker(fs_volume* volume)
		:
		fVolume(volume),
		fLocked(false)
	{
		Lock();
	}

	~OperationLocker()
	{
		Unlock();
	}

	void Lock()
	{
		mutex_lock(&_Volume()->lock);
		fLocked = true;
	}

	void Unlock()
	{
		if (!fLocked)
			return;

		volume* volume = _Volume();
		ino_t ids[B_COUNT_OF(volume->later_puts)];
		const int32 count = volume->later_put_count;
		memcpy(ids, volume->later_puts, sizeof(ids));
		volume->later_put_count = 0;
		mutex_unlock(&volume->lock);
		fLocked = false;

		for (int32 i = 0; i < count; i++) {
			// put_vnode() would tell our hooks that this thread has the lock.
			// The other call does not, but it wants the VFS's own vnode.
			struct vnode* vfsNode;
			const status_t status = vfs_get_vnode(fVolume->id, ids[i], false,
				&vfsNode);
			put_vnode(fVolume, ids[i]);
			if (status == B_OK)
				vfs_put_vnode(vfsNode);
		}
	}

private:
	volume* _Volume() const
	{
		return (struct volume*)fVolume->private_volume;
	}

	fs_volume*	fVolume;
	bool		fLocked;
};


/*!	put_vnode() for when an OperationLocker has locked the volume. A removed vnode
	goes at once: nothing of it is written any more, and the number of a folder
	is free already, so nobody may make a file before the vnode is gone.
*/
static void
put_vnode_locked(fs_volume* _volume, ino_t id)
{
	volume* volume = (struct volume*)_volume->private_volume;
	ASSERT_LOCKED_MUTEX(&volume->lock);

	bool removed = false;
	if (get_vnode_removed(_volume, id, &removed) == B_OK && removed) {
		put_vnode(_volume, id);
		return;
	}
	if (volume->later_put_count >= (int32)B_COUNT_OF(volume->later_puts)) {
		panic("NTFS: too many vnodes to put");
		return;
	}
	volume->later_puts[volume->later_put_count++] = id;
}
// SPDX-SnippetEnd


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	With \a publish: \a *_vnode is set after an error as well when the vnode was
	published already. Then the kernel has the node, and the caller has the
	reference to it.
*/
// SPDX-SnippetEnd
static status_t
fs_init_vnode(fs_volume* _volume, ino_t parent, ino_t nid, vnode** _vnode, bool publish = false)
{
	volume* volume = (struct volume*)_volume->private_volume;
	ASSERT_LOCKED_MUTEX(&volume->lock);

	ntfs_inode* ni = ntfs_inode_open(volume->ntfs, nid);
	if (ni == NULL)
		return ENOENT;
	NtfsInodeCloser niCloser(ni);

	vnode* node = new vnode;
	if (node == NULL)
		return B_NO_MEMORY;
	ObjectDeleter<vnode> vnodeDeleter(node);

	struct stat statbuf;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int result = ntfs_fuse_getstat(&volume->lowntfs, NULL, ni, &statbuf);
	if (result != 0)
		return ntfs_error(result);
	// SPDX-SnippetEnd

	node->inode = nid;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (parent == (u64)-1)
		parent = ntfs_file_name_parent(ni);
	// SPDX-SnippetEnd
	node->parent_inode = parent;
	node->uid = statbuf.st_uid;
	node->gid = statbuf.st_gid;
	node->mode = statbuf.st_mode;
	node->size = statbuf.st_size;

	// cache the node's name
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	node->name = ntfs_own_name(ni);
	if (node->name == NULL)
		return errno;
	// SPDX-SnippetEnd

	if (publish) {
		status_t status = publish_vnode(_volume, node->inode, node, &gNtfsVnodeOps, node->mode, 0);
		if (status != B_OK)
			return status;
	}

	if ((node->mode & S_IFDIR) == 0) {
		node->file_cache = file_cache_create(_volume->id, nid, node->size);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (node->file_cache == NULL) {
			if (publish) {
				vnodeDeleter.Detach();
				*_vnode = node;
			}
			return B_NO_INIT;
		}
		// SPDX-SnippetEnd
	}

	vnodeDeleter.Detach();
	*_vnode = node;

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether a hook of the VFS has to lock the volume. Not when the driver itself
	is the cause of the call: that thread has the lock.
*/
static mutex*
lock_for_hook(volume* volume, bool reenter)
{
	const bool locked = reenter || volume->loading_thread == find_thread(NULL);
	return locked ? NULL : &volume->lock;
}
// SPDX-SnippetEnd


static status_t
fs_get_vnode(fs_volume* _volume, ino_t nid, fs_vnode* _node, int* _type,
	uint32* _flags, bool reenter)
{
	TRACE("get_vnode %" B_PRIdINO "\n", nid);
	volume* volume = (struct volume*)_volume->private_volume;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	MutexLocker lock(lock_for_hook(volume, reenter));
	// SPDX-SnippetEnd

	vnode* vnode;
	status_t status = fs_init_vnode(_volume, -1 /* set by fs_lookup */, nid, &vnode);
	if (status != B_OK)
		return status;

	_node->private_node = vnode;
	_node->ops = &gNtfsVnodeOps;
	*_type = vnode->mode;
	*_flags = 0;

	return B_OK;
}


static status_t
fs_put_vnode(fs_volume* _volume, fs_vnode* _node, bool reenter)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	MutexLocker lock(lock_for_hook(volume, reenter));
	// SPDX-SnippetEnd
	vnode* node = (vnode*)_node->private_node;

	file_cache_delete(node->file_cache);
	delete node;
	return B_OK;
}


static status_t
fs_remove_vnode(fs_volume* _volume, fs_vnode* _node, bool reenter)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	MutexLocker lock(reenter ? NULL : &volume->lock);
	vnode* node = (vnode*)_node->private_node;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int result = ntfs_fuse_release(&volume->lowntfs, node->lowntfs_ghost_parent,
			node->inode, node->lowntfs_close_state, node->lowntfs_ghost);
	if (result != 0) {
		// the VFS forgets the vnode in any case
		file_cache_delete(node->file_cache);
		delete node;
		return ntfs_error(result);
	}
	// SPDX-SnippetEnd

	file_cache_delete(node->file_cache);
	delete node;
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	get_vnode() for when the volume is locked. The VFS needs that lock to evict a
	vnode (to write back its pages and to free it) and to load one, so waiting
	here for such a vnode would be in vain. This returns B_BUSY at once instead,
	and the caller has to give up what it is doing, and to call BusyWait::Again().
*/
static status_t
get_vnode_locked(fs_volume* _volume, ino_t id, vnode** _node)
{
	volume* volume = (struct volume*)_volume->private_volume;
	ASSERT_LOCKED_MUTEX(&volume->lock);

	// Only this call does not wait. What it returns is the VFS's own struct
	// vnode, not ours. It calls our hooks as if we had not locked the volume.
	struct vnode* vfsNode;
	volume->loading_thread = find_thread(NULL);
	status_t status = vfs_get_vnode(_volume->id, id, false, &vfsNode);
	volume->loading_thread = -1;
	if (status == B_BUSY)
		volume->lowntfs.busy_vnode = id;
	if (status != B_OK)
		return status;

	// With that reference the vnode is not busy, and this is not the last one.
	status = get_vnode(_volume, id, (void**)_node);
	put_vnode(_volume, id);
	return status;
}


/*!	Decides whether an operation that failed with B_BUSY shall be tried again, and
	waits before that without the lock of the volume. It does not ask for the vnode
	itself: that would load it when it is gone by now, and the one who has the lock
	could be making a file with the same number.
	Writing back a large file can take long; the limit of 10 minutes only prevents
	waiting forever. The VFS logs each attempt, so the waits get longer.
*/
class BusyWait {
public:
	BusyWait()
		:
		fEnd(system_time() + 10 * 60 * 1000000LL),
		fDelay(5000)
	{
	}

	bool Again(volume* volume, OperationLocker& locker)
	{
		const bool isBusy = volume->lowntfs.busy_vnode != 0;
		volume->lowntfs.busy_vnode = 0;
		if (!isBusy || system_time() >= fEnd)
			return false;

		locker.Unlock();
		snooze(fDelay);
		fDelay = min_c(fDelay * 2, 500000);
		locker.Lock();
		return true;
	}

private:
	bigtime_t	fEnd;
	bigtime_t	fDelay;
};


int*
ntfs_haiku_get_close_state(struct lowntfs_context* ctx, u64 ino)
{
	if (ctx->current_close_state_vnode != NULL)
		panic("NTFS current_close_state_vnode should be NULL!");

	vnode* node = NULL;
	status_t status = get_vnode_locked((fs_volume*)ctx->haiku_fs_volume, ino,
		&node);
	if (status != B_OK) {
		errno = status;
		return NULL;
	}
	ctx->current_close_state_vnode = node;
	return &node->lowntfs_close_state;
}


/*!	With \a removed, the file has no name any more, except maybe a hidden one
	(\a ghost, in \a parent), and goes away when nobody uses it any more. The VFS
	does not write back what is still in its cache then, so this must not be
	called with \a removed for a file that has another name.
*/
void
ntfs_haiku_put_close_state(struct lowntfs_context* ctx, BOOL removed,
	u64 parent, u64 ghost)
{
	vnode* node = (vnode*)ctx->current_close_state_vnode;
	if (node == NULL)
		return;

	fs_volume* _volume = (fs_volume*)ctx->haiku_fs_volume;
	if (removed) {
		node->lowntfs_ghost = ghost;
		node->lowntfs_ghost_parent = parent;
		if ((node->mode & S_IFDIR) != 0)
			entry_cache_remove(_volume->id, node->inode, "..");
		remove_vnode(_volume, node->inode);
	}

	ctx->current_close_state_vnode = NULL;
	put_vnode_locked(_volume, node->inode);
}


void
ntfs_haiku_forget_name(struct lowntfs_context* ctx, u64 parent, const char* name)
{
	entry_cache_remove(((fs_volume*)ctx->haiku_fs_volume)->id, parent, name);
}


/*!	Whether something can still use the data of the file: a program that has it open,
	or memory it is mapped to. A running program has its file mapped, not open.
*/
static bool
is_used(volume* volume, vnode* node)
{
	fs_volume* _volume = (fs_volume*)volume->lowntfs.haiku_fs_volume;
	if (atomic_get(&node->open_count) != 0)
		return true;

	struct vnode* vfsNode;
	if (vfs_get_vnode(_volume->id, node->inode, false, &vfsNode) != B_OK)
		return true;

	bool used = false;
	VMCache* cache;
	if (vfs_get_vnode_cache(vfsNode, &cache, false) == B_OK) {
		cache->Lock();
		used = !cache->areas.IsEmpty() || !cache->consumers.IsEmpty();
		cache->ReleaseRefAndUnlock();
	}
	// not the last one: the caller has another
	put_vnode(_volume, node->inode);
	return used;
}


BOOL
ntfs_haiku_is_used(struct lowntfs_context* ctx)
{
	fs_volume* _volume = (fs_volume*)ctx->haiku_fs_volume;
	return is_used((volume*)_volume->private_volume,
		(vnode*)ctx->current_close_state_vnode);
}
// SPDX-SnippetEnd


static bool
fs_can_page(fs_volume* _volume, fs_vnode* _node, void* _cookie)
{
	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether the file is deleted and nobody can read it any more. The page writer
	has references to it for as long as it has pages to write. On a full disk
	each of those takes long and fails, and it tries them again. All that time
	the space is not free, and the volume cannot be unmounted.
*/
static bool
is_forgotten(volume* volume, vnode* node)
{
	ASSERT_LOCKED_MUTEX(&volume->lock);

	if (!node->forgotten && S_ISREG(node->mode)
		&& (node->lowntfs_close_state & (CLOSE_GHOST | CLOSE_UNLINKED)) != 0) {
		node->forgotten = !is_used(volume, node);
	}
	return node->forgotten;
}


/*!	Reads or writes up to \a _length bytes at \a pos, stopping at the end of
	the file; at or after its end, \a _length is set to 0. \a buffer must be in
	the kernel: it is accessed with the volume locked, and without a fault
	handler.
*/
static status_t
transfer_data(fs_volume* _volume, fs_vnode* _node, off_t pos, char* buffer,
	size_t* _length, bool write)
{
	volume* volume = (struct volume*)_volume->private_volume;
	MutexLocker lock(volume->lock);
	vnode* node = (vnode*)_node->private_node;

	if (write && is_forgotten(volume, node))
		return B_OK;

	const size_t length = *_length;
	*_length = 0;

	ntfs_inode* ni = ntfs_inode_open(volume->ntfs, node->inode);
	if (ni == NULL)
		return B_IO_ERROR;
	NtfsInodeCloser niCloser(ni);

	if (pos < 0)
		return B_BAD_VALUE;
	if (pos >= ni->data_size)
		return B_OK;

	const size_t ioSize = min_c((off_t)length, ni->data_size - pos);
	const int transferred = write
		? ntfs_fuse_write(&volume->lowntfs, ni, buffer, ioSize, pos)
		: ntfs_fuse_read(ni, pos, buffer, ioSize);
	if (transferred < 0)
		return ntfs_error(transferred);

	*_length = transferred;
	if (size_t(transferred) != ioSize)
		return B_IO_ERROR;

	return B_OK;
}


/*!	Implements the read_pages() and write_pages() hooks.
	When memory is low, the file cache passes on the buffer of the caller, which
	may be in userland. Such a buffer is copied while the volume is not locked,
	as accessing it can cause a page fault that needs this volume.
*/
static status_t
transfer_pages(fs_volume* _volume, fs_vnode* _node, off_t pos,
	const iovec* vecs, size_t count, size_t* _numBytes, bool write)
{
	size_t bytesLeft = *_numBytes;
	*_numBytes = 0;

	size_t bounceSize = 64 * 1024;
	char* bounceBuffer = NULL;
	MemoryDeleter bounceDeleter;

	for (size_t i = 0; i < count && bytesLeft > 0; i++) {
		char* buffer = (char*)vecs[i].iov_base;
		size_t vecLeft = min_c(bytesLeft, vecs[i].iov_len);
		const bool isUser = IS_USER_ADDRESS(buffer);

		if (isUser && bounceBuffer == NULL) {
			bounceBuffer = (char*)malloc(bounceSize);
			if (bounceBuffer == NULL) {
				bounceSize = B_PAGE_SIZE;
				bounceBuffer = (char*)malloc(bounceSize);
				if (bounceBuffer == NULL)
					return B_NO_MEMORY;
			}
			bounceDeleter.SetTo(bounceBuffer);
		}

		while (vecLeft > 0) {
			const size_t ioSize = isUser ? min_c(vecLeft, bounceSize) : vecLeft;
			if (isUser && write
				&& user_memcpy(bounceBuffer, buffer, ioSize) != B_OK)
				return B_BAD_ADDRESS;

			size_t transferred = ioSize;
			status_t status = transfer_data(_volume, _node, pos,
				isUser ? bounceBuffer : buffer, &transferred, write);

			if (isUser && !write && transferred > 0
				&& user_memcpy(buffer, bounceBuffer, transferred) != B_OK)
				return B_BAD_ADDRESS;

			*_numBytes += transferred;
			if (status != B_OK)
				return status;
			if (*_numBytes == 0)
				return B_BAD_VALUE;
			if (transferred != ioSize)
				return B_OK;

			pos += transferred;
			buffer += transferred;
			bytesLeft -= transferred;
			vecLeft -= transferred;
		}
	}

	return B_OK;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
// SPDX-License-Identifier: MIT
static status_t
fs_read_pages(fs_volume* _volume, fs_vnode* _node, void*,
	off_t pos, const iovec* vecs, size_t count, size_t* _numBytes)
{
	TRACE("read_pages inode: %" B_PRIdINO", pos: %" B_PRIdOFF "; vecs: %p; "
		"count: %" B_PRIuSIZE "; numBytes: %" B_PRIuSIZE "\n",
		((vnode*)_node->private_node)->inode, pos, vecs, count, *_numBytes);

	return transfer_pages(_volume, _node, pos, vecs, count, _numBytes, false);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
// SPDX-License-Identifier: MIT
static status_t
fs_write_pages(fs_volume* _volume, fs_vnode* _node, void*,
	off_t pos, const iovec* vecs, size_t count, size_t* _numBytes)
{
	TRACE("write_pages inode: %" B_PRIdINO", pos: %" B_PRIdOFF "; vecs: %p; "
		"count: %" B_PRIuSIZE "; numBytes: %" B_PRIuSIZE "\n",
		((vnode*)_node->private_node)->inode, pos, vecs, count, *_numBytes);

	return transfer_pages(_volume, _node, pos, vecs, count, _numBytes, true);
}
// SPDX-SnippetEnd


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
lookup_locked(fs_volume* _volume, fs_vnode* _directory, const char* name,
	ino_t* _vnodeID)
// SPDX-SnippetEnd
{
	TRACE("fs_lookup: name address: %p (%s)\n", name, name);
	volume* volume = (struct volume*)_volume->private_volume;
	vnode* directory = (vnode*)_directory->private_node;

	status_t result;
	if (strcmp(name, ".") == 0) {
		*_vnodeID = directory->inode;
	} else if (strcmp(name, "..") == 0) {
		if (directory->inode == FILE_root)
			return ENOENT;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		u64 parent = directory->parent_inode;
		if (parent == (u64)-1) {
			ntfs_inode* ni = ntfs_inode_open(volume->ntfs, directory->inode);
			if (ni != NULL) {
				parent = ntfs_file_name_parent(ni);
				ntfs_inode_close(ni);
			}
			if (parent != (u64)-1)
				directory->parent_inode = parent;
		}
		if (parent == (u64)-1)
			return ENOENT;
		*_vnodeID = parent;
		// SPDX-SnippetEnd
	} else {
		u64 inode = ntfs_fuse_inode_lookup(&volume->lowntfs, directory->inode, name);
		if (inode == (u64)-1)
			return errno;
		*_vnodeID = inode;
	}

	vnode* node = NULL;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	result = get_vnode_locked(_volume, *_vnodeID, &node);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A remembered parent can name a file that was deleted while open. The
	// directory's FILE_NAME attribute still names the real parent.
	if (result != B_OK && result != B_BUSY && strcmp(name, "..") == 0) {
		ntfs_inode* ni = ntfs_inode_open(volume->ntfs, directory->inode);
		u64 diskParent = (u64)-1;
		if (ni != NULL) {
			diskParent = ntfs_file_name_parent(ni);
			ntfs_inode_close(ni);
		}
		if (diskParent != (u64)-1 && diskParent != (u64)*_vnodeID) {
			*_vnodeID = diskParent;
			directory->parent_inode = diskParent;
			result = get_vnode_locked(_volume, *_vnodeID, &node);
		}
	}
	// SPDX-SnippetEnd
	if (result != B_OK)
		return result;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A lookup of ".." must not record the child as the parent's parent.
	if (strcmp(name, "..") != 0 && node->parent_inode == (u64)-1)
		node->parent_inode = directory->inode;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Cached only after the lookup succeeded, so a miss is not remembered.
	// On failure the reference from get_vnode() is given back.
	result = entry_cache_add(_volume->id, directory->inode, name, *_vnodeID);
	if (result != B_OK) {
		put_vnode_locked(_volume, *_vnodeID);
		return result;
	}
	// SPDX-SnippetEnd

	TRACE("fs_lookup: ID %" B_PRIdINO "\n", *_vnodeID);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
fs_lookup(fs_volume* _volume, fs_vnode* _directory, const char* name,
	ino_t* _vnodeID)
{
	volume* volume = (struct volume*)_volume->private_volume;
	OperationLocker lock(_volume);

	BusyWait wait;
	status_t status;
	do {
		status = lookup_locked(_volume, _directory, name, _vnodeID);
	} while (status == B_BUSY && wait.Again(volume, lock));

	return status;
}
// SPDX-SnippetEnd


static status_t
fs_get_vnode_name(fs_volume* _volume, fs_vnode* _node, char* buffer, size_t bufferSize)
{
	// CALLED();
	vnode* node = (vnode*)_node->private_node;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A rename replaces the name. The VFS and the attribute layer ask for it only
	// outside of the driver's hooks, so nobody has the lock here already.
	volume* volume = (struct volume*)_volume->private_volume;
	MutexLocker lock(volume->lock);
	// SPDX-SnippetEnd
	if (strlcpy(buffer, node->name, bufferSize) >= bufferSize)
		return B_BUFFER_OVERFLOW;
	return B_OK;
}


static status_t
fs_ioctl(fs_volume* _volume, fs_vnode* _node, void* _cookie, uint32 cmd,
	void* buffer, size_t bufferLength)
{
	// TODO?
	return B_DEV_INVALID_IOCTL;
}


static status_t
fs_read_stat(fs_volume* _volume, fs_vnode* _node, struct stat* stat)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	MutexLocker lock(volume->lock);
	vnode* node = (vnode*)_node->private_node;

	ntfs_inode* ni = ntfs_inode_open(volume->ntfs, node->inode);
	if (ni == NULL)
		return errno;
	NtfsInodeCloser niCloser(ni);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int result = ntfs_fuse_getstat(&volume->lowntfs, NULL, ni, stat);
	if (result != 0)
		return ntfs_error(result);
	// SPDX-SnippetEnd
	return B_OK;
}


static status_t
fs_write_stat(fs_volume* _volume, fs_vnode* _node, const struct stat* stat, uint32 mask)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	vnode* node = (vnode*)_node->private_node;
	SizeLocker sizeLocker(node, (mask & B_STAT_SIZE) != 0);
	MutexLocker lock(volume->lock);
	// SPDX-SnippetEnd

	if ((volume->fs_info_flags & B_FS_IS_READONLY) != 0)
		return B_READ_ONLY_DEVICE;

	ntfs_inode* ni = ntfs_inode_open(volume->ntfs, node->inode);
	if (ni == NULL)
		return B_IO_ERROR;
	NtfsInodeCloser niCloser(ni);

	bool updateTime = false;
	const uid_t euid = geteuid();

	const bool isOwnerOrRoot = (euid == 0 || euid == (uid_t)node->uid);
	const bool hasWriteAccess = fs_access(_volume, _node, W_OK) == B_OK;

	if ((mask & B_STAT_SIZE) != 0 && node->size != stat->st_size) {
		if ((node->mode & S_IFDIR) != 0)
			return B_IS_A_DIRECTORY;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The data of a symbolic link is where it points to.
		if (!S_ISREG(node->mode))
			return B_BAD_VALUE;
		// SPDX-SnippetEnd
		if (!hasWriteAccess)
			return B_NOT_ALLOWED;

		ntfs_attr* na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
		if (na == NULL)
			return errno;
		NtfsAttrCloser naCloser(na);

		if (ntfs_attr_truncate(na, stat->st_size) != 0)
			return errno;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		sizeLocker.SetSize(na->data_size);
		// SPDX-SnippetEnd

		updateTime = true;
	}

	if ((mask & B_STAT_UID) != 0) {
		// only root should be allowed
		if (euid != 0)
			return B_NOT_ALLOWED;

		// We don't support this (yet.)
		if (node->uid != stat->st_uid)
			return B_UNSUPPORTED;
	}

	if ((mask & B_STAT_GID) != 0) {
		// only the user or root can do that
		if (!isOwnerOrRoot)
			return B_NOT_ALLOWED;

		// We don't support this (yet.)
		if (node->gid != stat->st_gid)
			return B_UNSUPPORTED;
	}

	if ((mask & B_STAT_MODE) != 0) {
		// only the user or root can do that
		if (!isOwnerOrRoot)
			return B_NOT_ALLOWED;

		// We don't support this (yet.)
		if (node->mode != stat->st_mode)
			return B_UNSUPPORTED;
	}

	if ((mask & B_STAT_CREATION_TIME) != 0) {
		// the user or root can do that or any user with write access
		if (!isOwnerOrRoot && !hasWriteAccess)
			return B_NOT_ALLOWED;

		ni->creation_time = timespec2ntfs(stat->st_crtim);
	}

	if ((mask & B_STAT_MODIFICATION_TIME) != 0) {
		// the user or root can do that or any user with write access
		if (!isOwnerOrRoot && !hasWriteAccess)
			return B_NOT_ALLOWED;

		ni->last_data_change_time = timespec2ntfs(stat->st_mtim);
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// ntfs_attr_truncate() leaves the times alone. For truncate() only st_size of
	// the stat is set.
	if (updateTime) {
		const ntfs_time now = ntfs_current_time();
		if ((mask & B_STAT_MODIFICATION_TIME) == 0)
			ni->last_data_change_time = now;
		if ((mask & B_STAT_CHANGE_TIME) == 0)
			ni->last_mft_change_time = now;
	}

	if ((mask & B_STAT_CHANGE_TIME) != 0) {
		// the user or root can do that or any user with write access
		if (!isOwnerOrRoot && !hasWriteAccess)
			return B_NOT_ALLOWED;

		ni->last_mft_change_time = timespec2ntfs(stat->st_ctim);
	}
	// SPDX-SnippetEnd

	if ((mask & B_STAT_ACCESS_TIME) != 0) {
		// the user or root can do that or any user with write access
		if (!isOwnerOrRoot && !hasWriteAccess)
			return B_NOT_ALLOWED;

		ni->last_access_time = timespec2ntfs(stat->st_atim);
	}

	ntfs_inode_mark_dirty(ni);

	notify_stat_changed(_volume->id, node->parent_inode, node->inode, mask);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
fs_generic_create(fs_volume* _volume, vnode* directory, const char* name, int mode,
	ino_t* _inode, vnode** _node = NULL)
// SPDX-SnippetEnd
{
	volume* volume = (struct volume*)_volume->private_volume;
	ASSERT_LOCKED_MUTEX(&volume->lock);

	if ((directory->mode & S_IFDIR) == 0)
		return B_BAD_TYPE;

	ino_t inode = -1;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int result = ntfs_fuse_create(&volume->lowntfs, directory->inode, name, mode & (S_IFMT | 07777),
			0, (char*)NULL, &inode);
	if (result != 0)
		return ntfs_error(result);

	vnode* node = NULL;
	status_t status = fs_init_vnode(_volume, directory->inode, inode, &node, true);
	if (status != B_OK) {
		// The program gets an error, so the new file has to go again. Nobody has
		// it open: the lock of the volume is held since it was made.
		ntfs_fuse_rm(&volume->lowntfs, directory->inode, name,
			(RM_TYPES)(RM_ANY | RM_NO_CHECK_OPEN));
		if (node != NULL) {
			remove_vnode(_volume, inode);
			put_vnode(_volume, inode);
		}
		return status;
	}
	// SPDX-SnippetEnd

	entry_cache_add(_volume->id, directory->inode, name, inode);
	notify_entry_created(_volume->id, directory->inode, name, inode);
	*_inode = inode;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (_node != NULL)
		*_node = node;
	// SPDX-SnippetEnd
	return B_OK;
}


static status_t
fs_create(fs_volume* _volume, fs_vnode* _directory, const char* name,
	int openMode, int mode, void** _cookie, ino_t* _vnodeID)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	MutexLocker lock(volume->lock);
	vnode* directory = (vnode*)_directory->private_node;

	if ((directory->mode & S_IFDIR) == 0)
		return B_NOT_A_DIRECTORY;

	status_t status = fs_access(_volume, _directory, W_OK);
	if (status != B_OK)
		return status;

#if 1
	if ((openMode & O_NOCACHE) != 0)
		return B_UNSUPPORTED;
#endif

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Before the file, as nothing can go wrong after that.
	file_cookie* cookie = new file_cookie;
	if (cookie == NULL)
		return B_NO_MEMORY;
	ObjectDeleter<file_cookie> cookieDeleter(cookie);

	cookie->open_mode = openMode;

	vnode* node = NULL;
	status = fs_generic_create(_volume, directory, name, S_IFREG | (mode & 07777), _vnodeID,
		&node);
	if (status != B_OK)
		return status;
	cookie->SetNode(node);
	// SPDX-SnippetEnd

	cookieDeleter.Detach();
	*_cookie = cookie;
	return B_OK;
}


static status_t
fs_open(fs_volume* _volume, fs_vnode* _node, int openMode, void** _cookie)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	vnode* node = (vnode*)_node->private_node;
	SizeLocker sizeLocker(node, (openMode & O_TRUNC) != 0);
	MutexLocker lock(volume->lock);
	if (node->forgotten)
		return B_ENTRY_NOT_FOUND;
	// SPDX-SnippetEnd

	// opening a directory read-only is allowed (but no data can be read)
	if ((node->mode & S_IFDIR) != 0 && (openMode & O_RWMASK) != 0)
		return B_IS_A_DIRECTORY;

	status_t status = fs_access(_volume, _node, open_mode_to_access(openMode));
	if (status != B_OK)
		return status;

	ntfs_inode* ni = ntfs_inode_open(volume->ntfs, node->inode);
	if (ni == NULL)
		return errno;
	NtfsInodeCloser niCloser(ni);

	file_cookie* cookie = new file_cookie;
	if (cookie == NULL)
		return B_NO_MEMORY;
	ObjectDeleter<file_cookie> cookieDeleter(cookie);

	cookie->open_mode = openMode;
	cookie->last_size = node->size;
	cookie->last_notification = system_time();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
	// SPDX-License-Identifier: MIT
	// We don't actually support uncached mode; the handling of user buffers in
	// transfer_pages() would not be enough for that.
	// SPDX-SnippetEnd
#if 0
	if ((openMode & O_NOCACHE) != 0 && node->file_cache != NULL) {
		status_t status = file_cache_disable(node->file_cache);
		if (status != B_OK)
			return status;
	}
#else
	if ((openMode & O_NOCACHE) != 0)
		return B_UNSUPPORTED;
#endif

	if ((openMode & O_TRUNC) != 0) {
		if ((openMode & O_RWMASK) == O_RDONLY)
			return B_NOT_ALLOWED;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (!S_ISREG(node->mode))
			return B_BAD_VALUE;
		// SPDX-SnippetEnd

		ntfs_attr* na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
		if (na == NULL)
			return errno;
		NtfsAttrCloser naCloser(na);

		if (ntfs_attr_truncate(na, 0) != 0)
			return errno;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		sizeLocker.SetSize(na->data_size);
		// SPDX-SnippetEnd

		if (cookie->last_size != 0) {
			cookie->last_size = node->size;
			notify_stat_changed(_volume->id, node->parent_inode, node->inode, B_STAT_SIZE);
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	cookie->SetNode(node);
	// SPDX-SnippetEnd
	cookieDeleter.Detach();
	*_cookie = cookie;
	return B_OK;
}


static status_t
fs_read(fs_volume* _volume, fs_vnode* _node, void* _cookie, off_t pos,
	void* buffer, size_t* length)
{
	vnode* node = (vnode*)_node->private_node;
	file_cookie* cookie = (file_cookie*)_cookie;

	if ((node->mode & S_IFDIR) != 0)
		return B_IS_A_DIRECTORY;

	ASSERT((cookie->open_mode & O_RWMASK) == O_RDONLY || (cookie->open_mode & O_RDWR) != 0);

	return file_cache_read(node->file_cache, pos, buffer, length);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Makes a file longer for data from \a pos up to \a end. The data is written
	later, from the file cache, when nobody can be told that it did not fit. So
	this gives the file its clusters now. What is between the old end and the
	data stays a hole.
*/
static status_t
extend_for_write(ntfs_attr* na, off_t pos, off_t end)
{
	// A compressed or sparse file gets its clusters when it is written.
	if ((na->data_flags & (ATTR_COMPRESSION_MASK | ATTR_IS_SPARSE
			| ATTR_IS_ENCRYPTED)) != 0) {
		return ntfs_attr_truncate(na, end) == 0 ? B_OK : ntfs_error(-1);
	}

	const s64 oldSize = na->data_size;
	const off_t start = pos - pos % na->ni->vol->cluster_size;
	if (start > oldSize && ntfs_attr_truncate(na, start) != 0)
		return ntfs_error(-1);
	if (ntfs_attr_truncate_solid(na, end) == 0)
		return B_OK;

	const status_t status = ntfs_error(-1);
	if (na->data_size != oldSize)
		ntfs_attr_truncate(na, oldSize);
	return status;
}
// SPDX-SnippetEnd


static status_t
fs_write(fs_volume* _volume, fs_vnode* _node, void* _cookie, off_t pos,
	const void* buffer, size_t* _length)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	vnode* node = (vnode*)_node->private_node;
	SizeLocker sizeLocker(node);
	MutexLocker lock(volume->lock);
	// SPDX-SnippetEnd
	file_cookie* cookie = (file_cookie*)_cookie;

	if ((node->mode & S_IFDIR) != 0)
		return B_IS_A_DIRECTORY;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!S_ISREG(node->mode))
		return B_BAD_VALUE;
	// SPDX-SnippetEnd

	ASSERT((cookie->open_mode & O_WRONLY) != 0 || (cookie->open_mode & O_RDWR) != 0);

	if (cookie->open_mode & O_APPEND)
		pos = node->size;
	if (pos < 0)
		return B_BAD_VALUE;

	if (pos + s64(*_length) > node->size) {
		ntfs_inode* ni = ntfs_inode_open(volume->ntfs, node->inode);
		if (ni == NULL)
			return errno;
		NtfsInodeCloser niCloser(ni);

		ntfs_attr* na = ntfs_attr_open(ni, AT_DATA, AT_UNNAMED, 0);
		if (na == NULL)
			return errno;
		NtfsAttrCloser naCloser(na);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t status = extend_for_write(na, pos, pos + *_length);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		sizeLocker.SetSize(na->data_size);
		// SPDX-SnippetEnd
	}

	lock.Unlock();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	sizeLocker.Unlock();
	// SPDX-SnippetEnd

	status_t status = file_cache_write(node->file_cache, pos, buffer, _length);
	if (status != B_OK)
		return status;

	lock.Lock();

	// periodically notify if the file size has changed
	if ((node->lowntfs_close_state & CLOSE_GHOST) == 0
			&& cookie->last_size != node->size
			&& system_time() > cookie->last_notification + INODE_NOTIFICATION_INTERVAL) {
		notify_stat_changed(_volume->id, node->parent_inode, node->inode,
			B_STAT_MODIFICATION_TIME | B_STAT_SIZE | B_STAT_INTERIM_UPDATE);
		cookie->last_size = node->size;
		cookie->last_notification = system_time();
	}
	return status;
}


static status_t
fs_fsync(fs_volume* _volume, fs_vnode* _node, bool dataOnly)
{
	CALLED();
	vnode* node = (vnode*)_node->private_node;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = file_cache_sync(node->file_cache);

	// libntfs wrote the file record when the write was done. What is left is
	// the write cache of the drive. With dataOnly this can also be
	// free_vnode(), for every node that it throws out. That may not cost a
	// flush each time; nobody has the file open then.
	if (dataOnly && atomic_get(&node->open_count) == 0)
		return status;

	volume* volume = (struct volume*)_volume->private_volume;
	if ((volume->fs_info_flags & B_FS_IS_READONLY) != 0)
		return status;

	struct ntfs_device* device = volume->ntfs->dev;
	if (device->d_ops->control(device, B_FLUSH_DRIVE_CACHE, NULL) != 0) {
		status_t flushStatus = errno;
		switch (flushStatus) {
			case B_DEV_INVALID_IOCTL:
			case ENOTTY:
			case B_UNSUPPORTED:
			case B_NOT_SUPPORTED:
			case B_BAD_VALUE:
			case B_ERROR:
				// The drive has no such cache. B_ERROR is what usb_disk and
				// scsi_periph pass on when no flush of it ever worked.
				break;
			case B_OK:
			case B_INTERRUPTED:
				// nobody has to call again for this
				flushStatus = B_IO_ERROR;
				// fall through
			default:
				if (status == B_OK)
					status = flushStatus;
				break;
		}
	}
	return status;
	// SPDX-SnippetEnd
}


static status_t
fs_close(fs_volume *_volume, fs_vnode *_node, void *_cookie)
{
	CALLED();

	// Nothing to do.
	return B_OK;
}


static status_t
fs_free_cookie(fs_volume* _volume, fs_vnode* _node, void* _cookie)
{
	file_cookie* cookie = (file_cookie*)_cookie;
	delete cookie;
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
// SPDX-License-Identifier: MIT
static status_t
generic_unlink_locked(fs_volume* _volume, fs_vnode* _directory,
	const char* name, RM_TYPES type)
// SPDX-SnippetEnd
{
	volume* volume = (struct volume*)_volume->private_volume;
	vnode* directory = (vnode*)_directory->private_node;

	status_t status = fs_access(_volume, _directory, W_OK);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const u64 id = ntfs_fuse_inode_lookup(&volume->lowntfs, directory->inode, name);
	if (id == (u64)-1)
		return errno;
	if (id < FILE_first_user)
		return B_NOT_ALLOWED;

	char* otherName;
	status = ntfs_other_name(volume->ntfs, id, directory->inode, name, &otherName);
	if (status != B_OK)
		return status;
	MemoryDeleter otherNameDeleter(otherName);

	vnode* node;
	status = get_vnode_locked(_volume, id, &node);
	if (status != B_OK)
		return status;
	const bool isDirectory = S_ISDIR(node->mode);
	if (isDirectory != (type == RM_DIR)) {
		put_vnode_locked(_volume, id);
		return isDirectory ? B_IS_A_DIRECTORY : B_NOT_A_DIRECTORY;
	}

	int result = ntfs_fuse_rm(&volume->lowntfs, directory->inode, name, type);
	entry_cache_remove(_volume->id, directory->inode, name);
	if (otherName != NULL)
		entry_cache_remove(_volume->id, directory->inode, otherName);
	put_vnode_locked(_volume, id);
	if (result != 0)
		return ntfs_error(result);
	notify_entry_removed(_volume->id, directory->inode, name, id);
	// SPDX-SnippetEnd

	// remove_vnode() is called by put_close_state.
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
// SPDX-License-Identifier: MIT
static status_t
fs_generic_unlink(fs_volume* _volume, fs_vnode* _directory, const char* name,
	RM_TYPES type)
{
	volume* volume = (struct volume*)_volume->private_volume;
	OperationLocker lock(_volume);

	BusyWait wait;
	status_t status;
	do {
		status = generic_unlink_locked(_volume, _directory, name, type);
	} while (status == B_BUSY && wait.Again(volume, lock));

	return status;
}
// SPDX-SnippetEnd


static status_t
fs_unlink(fs_volume* _volume, fs_vnode* _directory, const char* name)
{
	CALLED();
	return fs_generic_unlink(_volume, _directory, name, RM_LINK);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
// SPDX-License-Identifier: MIT
static status_t
rename_locked(fs_volume* _volume, fs_vnode* _oldDir, const char* oldName,
	fs_vnode* _newDir, const char* newName)
// SPDX-SnippetEnd
{
	volume* volume = (struct volume*)_volume->private_volume;

	vnode* old_directory = (vnode*)_oldDir->private_node;
	vnode* new_directory = (vnode*)_newDir->private_node;

	if (old_directory == new_directory && strcmp(oldName, newName) == 0)
		return B_OK;

	status_t status = fs_access(_volume, _oldDir, W_OK);
	if (status == B_OK)
		status = fs_access(_volume, _newDir, W_OK);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const u64 oldIno = ntfs_fuse_inode_lookup(&volume->lowntfs, old_directory->inode, oldName);
	if (oldIno == (u64)-1)
		return B_ENTRY_NOT_FOUND;

	// Two names of the same file: POSIX wants nothing to happen.
	const u64 targetIno = ntfs_fuse_inode_lookup(&volume->lowntfs, new_directory->inode, newName);
	if (targetIno == oldIno)
		return B_OK;

	// the volume's own files, such as $MFT
	if (oldIno < FILE_first_user || targetIno < FILE_first_user
		|| old_directory->inode == FILE_Extend
		|| new_directory->inode == FILE_Extend) {
		return B_NOT_ALLOWED;
	}
	// SPDX-SnippetEnd

	// Prevent moving a directory into one of its own children.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (old_directory != new_directory) {
		// This asks the disk, not the vnodes: they need not be in memory. A path has
		// at most 32767 characters, so more folders than that are a circle.
		u64 parent = new_directory->inode;
		for (int32 depth = 0; parent != FILE_root && parent != old_directory->inode;
				depth++) {
			if (parent == oldIno)
				return B_BAD_VALUE;

			ntfs_inode* ni = ntfs_inode_open(volume->ntfs, parent);
			if (ni == NULL)
				return errno;
			parent = ntfs_file_name_parent(ni);
			ntfs_inode_close(ni);
			if (parent == (u64)-1 || depth > 32767)
				return B_ERROR;
		}
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// All that can fail comes before the rename, or the program would get an
	// error for something that is on the disk already.
	char* nodeName = strdup(newName);
	if (nodeName == NULL)
		return B_NO_MEMORY;
	MemoryDeleter nameDeleter(nodeName);

	char* oldOtherName;
	status = ntfs_other_name(volume->ntfs, oldIno, old_directory->inode, oldName,
		&oldOtherName);
	if (status != B_OK)
		return status;
	MemoryDeleter oldOtherNameDeleter(oldOtherName);

	char* targetOtherName = NULL;
	if (targetIno != (u64)-1) {
		status = ntfs_other_name(volume->ntfs, targetIno, new_directory->inode,
			newName, &targetOtherName);
		if (status != B_OK)
			return status;
	}
	MemoryDeleter targetOtherNameDeleter(targetOtherName);

	const ino_t ino = oldIno;
	vnode* node;
	status = get_vnode_locked(_volume, ino, &node);
	if (status != B_OK)
		return status;
	if (node->forgotten) {
		put_vnode_locked(_volume, ino);
		return B_ENTRY_NOT_FOUND;
	}

	// ntfs_fuse_rename() needs the vnode of the file that it replaces when half
	// of the work is done. It must not be busy then.
	if (targetIno != (u64)-1) {
		vnode* target;
		status = get_vnode_locked(_volume, targetIno, &target);
		if (status != B_OK) {
			put_vnode_locked(_volume, ino);
			return status;
		}
		const bool isDirectory = S_ISDIR(target->mode);
		if (isDirectory != S_ISDIR(node->mode)) {
			put_vnode_locked(_volume, targetIno);
			put_vnode_locked(_volume, ino);
			return isDirectory ? B_IS_A_DIRECTORY : B_NOT_A_DIRECTORY;
		}
	}

	int result = ntfs_fuse_rename(&volume->lowntfs, old_directory->inode, oldName,
			new_directory->inode, newName);
	entry_cache_remove(_volume->id, new_directory->inode, newName);
	if (targetOtherName != NULL)
		entry_cache_remove(_volume->id, new_directory->inode, targetOtherName);
	if (oldOtherName != NULL)
		entry_cache_remove(_volume->id, old_directory->inode, oldOtherName);
	if (targetIno != (u64)-1) {
		if (result == 0) {
			notify_entry_removed(_volume->id, new_directory->inode, newName,
				targetIno);
		}
		put_vnode_locked(_volume, targetIno);
	}
	if (result != 0) {
		status = ntfs_error(result);
		entry_cache_remove(_volume->id, old_directory->inode, oldName);
		put_vnode_locked(_volume, ino);
		return status;
	}

	if ((node->lowntfs_close_state & CLOSE_GHOST) != 0) {
		// The hidden name of a removed file became a real one.
		node->lowntfs_close_state &= ~CLOSE_GHOST;
		unremove_vnode(_volume, ino);
	}

	free(node->name);
	node->name = nodeName;
	nameDeleter.Detach();
	node->parent_inode = new_directory->inode;
	// SPDX-SnippetEnd

	if ((node->mode & S_IFDIR) != 0)
		entry_cache_add(_volume->id, ino, "..", new_directory->inode);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	put_vnode_locked(_volume, ino);
	// SPDX-SnippetEnd

	entry_cache_remove(_volume->id, old_directory->inode, oldName);
	entry_cache_add(_volume->id, new_directory->inode, newName, ino);
	notify_entry_moved(_volume->id, old_directory->inode, oldName,
		new_directory->inode, newName, ino);

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer (RenkuOS)
// SPDX-License-Identifier: MIT
static status_t
fs_rename(fs_volume* _volume, fs_vnode* _oldDir, const char* oldName,
	fs_vnode* _newDir, const char* newName)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	OperationLocker lock(_volume);

	BusyWait wait;
	status_t status;
	do {
		status = rename_locked(_volume, _oldDir, oldName, _newDir, newName);
	} while (status == B_BUSY && wait.Again(volume, lock));

	return status;
}
// SPDX-SnippetEnd


static status_t
fs_access(fs_volume* _volume, fs_vnode* _node, int accessMode)
{
	// CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	vnode* node = (vnode*)_node->private_node;

	if ((accessMode & W_OK) != 0 && (volume->fs_info_flags & B_FS_IS_READONLY) != 0)
		return B_READ_ONLY_DEVICE;

	return check_access_permissions(accessMode, node->mode, node->gid, node->uid);
}


static status_t
fs_read_link(fs_volume* _volume, fs_vnode* _node, char* buffer, size_t* bufferSize)
{
	CALLED();
	volume* volume = (struct volume*)_volume->private_volume;
	MutexLocker lock(volume->lock);
	vnode* node = (vnode*)_node->private_node;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int result = ntfs_fuse_readlink(&volume->lowntfs, node->inode, buffer, bufferSize);
	if (result != 0)
		return ntfs_error(result);
	// SPDX-SnippetEnd
	return B_OK;
}


//	#pragma mark - Directory functions


static status_t
fs_create_dir(fs_volume* _volume, fs_vnode* _directory, const char* name, int mode)
{
	CALLED();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	OperationLocker lock(_volume);
	// SPDX-SnippetEnd
	vnode* directory = (vnode*)_directory->private_node;

	status_t status = fs_access(_volume, _directory, W_OK);
	if (status != B_OK)
		return status;

	ino_t inode = -1;
	status = fs_generic_create(_volume, directory, name, S_IFDIR | (mode & 07777), &inode);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	put_vnode_locked(_volume, inode);
	// SPDX-SnippetEnd
	return B_OK;
}


static status_t
fs_remove_dir(fs_volume* _volume, fs_vnode* _directory, const char* name)
{
	CALLED();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return fs_generic_unlink(_volume, _directory, name, RM_DIR);
// SPDX-SnippetEnd
}


static status_t
fs_open_dir(fs_volume* _volume, fs_vnode* _node, void** _cookie)
{
	CALLED();
	vnode* node = (vnode*)_node->private_node;

	status_t status = fs_access(_volume, _node, R_OK);
	if (status != B_OK)
		return status;

	if ((node->mode & S_IFDIR) == 0)
		return B_NOT_A_DIRECTORY;

	directory_cookie* cookie = new directory_cookie;
	if (cookie == NULL)
		return B_NO_MEMORY;

	cookie->first = cookie->current = NULL;
	*_cookie = (void*)cookie;
	return B_OK;
}


static int
_ntfs_readdir_callback(void* _cookie, const ntfschar* ntfs_name, const int ntfs_name_len,
	const int name_type, const s64 pos, const MFT_REF mref, const unsigned dt_type)
{
	if (name_type == FILE_NAME_DOS)
		return 0;

	directory_cookie* cookie = (directory_cookie*)_cookie;

	char* name = NULL;
	int name_len = ntfs_ucstombs(ntfs_name, ntfs_name_len, &name, 0);
	if (name_len <= 0 || name == NULL)
		return -1;
	MemoryDeleter nameDeleter(name);

	directory_cookie::entry* entry =
		(directory_cookie::entry*)malloc(sizeof(directory_cookie::entry) + name_len);
	if (entry == NULL)
		return -1;
	entry->next = NULL;

	entry->inode = MREF(mref);
	entry->name_length = name_len;
	memcpy(entry->name, name, name_len + 1);

	if (cookie->first == NULL) {
		cookie->first = cookie->current = entry;
	} else {
		cookie->current->next = entry;
		cookie->current = entry;
	}

	return 0;
}


static status_t
fs_read_dir(fs_volume* _volume, fs_vnode* _node, void* _cookie,
	struct dirent* dirent, size_t bufferSize, uint32* _num)
{
	CALLED();
	directory_cookie* cookie = (directory_cookie*)_cookie;

	// TODO: While lowntfs-3g seems to also read the entire directory at once into memory,
	// we could optimize things here by storing the data in the vnode, not the inode, and
	// only freeing it after some period of inactivity.

	// See if we need to read the directory ourselves first.
	if (cookie->first == NULL) {
		volume* volume = (struct volume*)_volume->private_volume;
		MutexLocker lock(volume->lock);
		vnode* node = (vnode*)_node->private_node;

		ntfs_inode* ni = ntfs_inode_open(volume->ntfs, node->inode);
		if (ni == NULL)
			return errno;
		NtfsInodeCloser niCloser(ni);

		s64 pos = 0;
		if (ntfs_readdir(ni, &pos, cookie, _ntfs_readdir_callback) != 0)
			return errno;
		cookie->current = cookie->first;
	}
	if (cookie->first == NULL)
		return ENOENT;
	if (cookie->current == NULL) {
		*_num = 0;
		return B_OK;
	}

	uint32 maxCount = *_num;
	uint32 count = 0;
	while (count < maxCount && bufferSize > sizeof(struct dirent)) {
		size_t length = bufferSize - offsetof(struct dirent, d_name);
		if (length < (cookie->current->name_length + 1)) {
			// the remaining name buffer length is too small
			if (count == 0)
				return B_BUFFER_OVERFLOW;
			break;
		}
		length = cookie->current->name_length;

		dirent->d_dev = _volume->id;
		dirent->d_ino = cookie->current->inode;
		strlcpy(dirent->d_name, cookie->current->name, length + 1);

		dirent = next_dirent(dirent, length, bufferSize);
		count++;

		cookie->current = cookie->current->next;
		if (cookie->current == NULL)
			break;
	}

	*_num = count;
	return B_OK;
}


static status_t
fs_rewind_dir(fs_volume* /*_volume*/, fs_vnode* /*node*/, void *_cookie)
{
	CALLED();
	directory_cookie* cookie = (directory_cookie*)_cookie;
	cookie->current = cookie->first;
	return B_OK;
}


static status_t
fs_close_dir(fs_volume* /*_volume*/, fs_vnode* /*node*/, void* /*_cookie*/)
{
	return B_OK;
}


static status_t
fs_free_dir_cookie(fs_volume* _volume, fs_vnode* _node, void* _cookie)
{
	CALLED();
	directory_cookie* cookie = (directory_cookie*)_cookie;
	if (cookie == NULL)
		return B_OK;

	// Free entries.
	cookie->current = cookie->first;
	while (cookie->current != NULL) {
		directory_cookie::entry* next = cookie->current->next;
		free(cookie->current);
		cookie->current = next;
	}

	delete cookie;
	return B_OK;
}


fs_volume_ops gNtfsVolumeOps = {
	&fs_unmount,
	&fs_read_fs_info,
	&fs_write_fs_info,
	NULL,	// fs_sync,
	&fs_get_vnode,
};


fs_vnode_ops gNtfsVnodeOps = {
	/* vnode operations */
	&fs_lookup,
	&fs_get_vnode_name,
	&fs_put_vnode,
	&fs_remove_vnode,

	/* VM file access */
	&fs_can_page,
	&fs_read_pages,
	&fs_write_pages,

	NULL,	// io
	NULL,	// cancel_io

	NULL,	// get_file_map

	&fs_ioctl,
	NULL,
	NULL,	// fs_select
	NULL,	// fs_deselect
	&fs_fsync,

	&fs_read_link,
	NULL,	// fs_create_symlink

	NULL,	// fs_link,
	&fs_unlink,
	&fs_rename,

	&fs_access,
	&fs_read_stat,
	&fs_write_stat,
	NULL,	// fs_preallocate

	/* file operations */
	&fs_create,
	&fs_open,
	&fs_close,
	&fs_free_cookie,
	&fs_read,
	&fs_write,

	/* directory operations */
	&fs_create_dir,
	&fs_remove_dir,
	&fs_open_dir,
	&fs_close_dir,
	&fs_free_dir_cookie,
	&fs_read_dir,
	&fs_rewind_dir,

	/* attribute directory operations */
	NULL, 	// fs_open_attr_dir,
	NULL,	// fs_close_attr_dir,
	NULL,	// fs_free_attr_dir_cookie,
	NULL,	// fs_read_attr_dir,
	NULL,	// fs_rewind_attr_dir,

	/* attribute operations */
	NULL,	// fs_create_attr,
	NULL,	// fs_open_attr,
	NULL,	// fs_close_attr,
	NULL,	// fs_free_attr_cookie,
	NULL,	// fs_read_attr,
	NULL,	// fs_write_attr,
	NULL,	// fs_read_attr_stat,
	NULL,	// fs_write_attr_stat,
	NULL,	// fs_rename_attr,
	NULL,	// fs_remove_attr,
};


static file_system_module_info sNtfsFileSystem = {
	{
		"file_systems/ntfs" B_CURRENT_FS_API_VERSION,
		0,
		NULL,
	},

	"ntfs",							// short_name
	"NT File System",				// pretty_name

	// DDM flags
	0
	| B_DISK_SYSTEM_IS_FILE_SYSTEM
	| B_DISK_SYSTEM_SUPPORTS_INITIALIZING
	| B_DISK_SYSTEM_SUPPORTS_CONTENT_NAME
	| B_DISK_SYSTEM_SUPPORTS_WRITING
	,

	// scanning
	fs_identify_partition,
	fs_scan_partition,
	fs_free_identify_partition_cookie,
	NULL,	// free_partition_content_cookie()

	&fs_mount,

	// capability querying operations
	NULL,	// get_supported_operations

	NULL,	// validate_resize
	NULL,	// validate_move
	NULL,	// validate_set_content_name
	NULL,	// validate_set_content_parameters
	NULL,	// validate_initialize,

	/* shadow partition modification */
	NULL,	// shadow_changed

	/* writing */
	NULL,	// defragment
	NULL,	// repair
	NULL,	// resize
	NULL,	// move
	NULL,	// set_content_name
	NULL,	// set_content_parameters
	fs_initialize,
	NULL	// uninitialize
};


module_info *modules[] = {
	(module_info *)&sNtfsFileSystem,
	NULL,
};
