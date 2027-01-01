/*
 * Copyright 2001-2026, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*
 * The R5 change in this file is the SPDX snippet. It is haiku-pi
 * 44cc183c0c (star row 57), copyright 2026 Witold Bołt. The Haiku copyright
 * and the license above still cover the original work. The snippet is
 * MIT.
 */
// SPDX-SnippetEnd


//!	file system interface to Haiku's vnode layer


#include "Attribute.h"
#include "CheckVisitor.h"
#include "Debug.h"
#include "Volume.h"
#include "Inode.h"
#include "Index.h"
#include "BPlusTree.h"
#include "Query.h"
#include "ResizeVisitor.h"
#include "bfs_control.h"
#include "bfs_disk_system.h"

// TODO: temporary solution as long as there is no public I/O requests API
#ifndef FS_SHELL
#	include <io_requests.h>
#	include <util/fs_trim_support.h>
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
#	include <vm/PageWriteFailures.h>
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
#	include <vfs.h>
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
#	include <fs/r5_ref_access.h>
	// SPDX-SnippetEnd
#endif


#define BFS_IO_SIZE	65536

#if defined(BFS_LITTLE_ENDIAN_ONLY)
#define BFS_ENDIAN_SUFFIX ""
#define BFS_ENDIAN_PRETTY_SUFFIX ""
#else
#define BFS_ENDIAN_SUFFIX "_big"
#define BFS_ENDIAN_PRETTY_SUFFIX " (Big Endian)"
#endif


struct identify_cookie {
	disk_super_block super_block;
};

extern void fill_stat_buffer(Inode* inode, struct stat& stat);


static void
fill_stat_time(const bfs_inode& node, struct stat& stat)
{
	bigtime_t now = real_time_clock_usecs();
	stat.st_atim.tv_sec = now / 1000000LL;
	stat.st_atim.tv_nsec = (now % 1000000LL) * 1000;

	stat.st_mtim.tv_sec = bfs_inode::ToSecs(node.LastModifiedTime());
	stat.st_mtim.tv_nsec = bfs_inode::ToNsecs(node.LastModifiedTime());
	stat.st_crtim.tv_sec = bfs_inode::ToSecs(node.CreateTime());
	stat.st_crtim.tv_nsec = bfs_inode::ToNsecs(node.CreateTime());

	// For BeOS compatibility, if on-disk ctime is invalid, fall back to mtime:
	bigtime_t changeTime = node.StatusChangeTime();
	if (changeTime < node.LastModifiedTime())
		stat.st_ctim = stat.st_mtim;
	else {
		stat.st_ctim.tv_sec = bfs_inode::ToSecs(changeTime);
		stat.st_ctim.tv_nsec = bfs_inode::ToNsecs(changeTime);
	}
}


void
fill_stat_buffer(Inode* inode, struct stat& stat)
{
	const bfs_inode& node = inode->Node();

	stat.st_dev = inode->GetVolume()->ID();
	stat.st_ino = inode->ID();
	stat.st_nlink = 1;
	stat.st_blksize = BFS_IO_SIZE;

	stat.st_uid = node.UserID();
	stat.st_gid = node.GroupID();
	stat.st_mode = node.Mode();
	stat.st_type = node.Type();

	fill_stat_time(node, stat);

	if (inode->IsSymLink() && (inode->Flags() & INODE_LONG_SYMLINK) == 0) {
		// symlinks report the size of the link here
		stat.st_size = strlen(node.short_symlink);
	} else
		stat.st_size = inode->Size();

	stat.st_blocks = inode->AllocatedSize() / DEV_BSIZE;
}


//!	bfs_io() callback hook
static status_t
iterative_io_get_vecs_hook(void* cookie, io_request* request, off_t offset,
	size_t size, struct file_io_vec* vecs, size_t* _count)
{
	Inode* inode = (Inode*)cookie;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
#ifndef FS_SHELL
	if (io_request_is_write(request))
		inode->PagesWritten(offset, size);
	else {
		bool hasContents;
		const off_t length = inode->ContentsAt(offset, size, &hasContents);
		if (!hasContents) {
			// the write that made the file longer has not been there yet
			vecs[0].offset = -1;
			vecs[0].length = length;
			*_count = 1;
			return B_OK;
		}
		if (length < (off_t)size) {
			status_t status = file_map_translate(inode->Map(), offset, length,
				vecs, _count, inode->GetVolume()->BlockSize());
			if (status != B_OK)
				return status;
			// (a block can be larger than a page)
			off_t left = length;
			for (size_t i = 0; i < *_count; i++) {
				vecs[i].length = min_c(vecs[i].length, left);
				left -= vecs[i].length;
			}
			return B_OK;
		}
	}
#endif
	// SPDX-SnippetEnd
	return file_map_translate(inode->Map(), offset, size, vecs, _count,
		inode->GetVolume()->BlockSize());
}


//!	bfs_io() callback hook
static status_t
iterative_io_finished_hook(void* cookie, io_request* request, status_t status,
	bool partialTransfer, size_t bytesTransferred)
{
	Inode* inode = (Inode*)cookie;
	rw_lock_read_unlock(&inode->Lock());

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
#ifdef FS_SHELL
	put_vnode(inode->GetVolume()->FSVolume(), inode->ID());
#else
	// This hook runs in the I/O scheduler's notifier thread. If this is the
	// last reference to a removed inode, put_vnode() would delete it here and
	// could wait for the journal while another thread waits for this notifier.
	// vfs_put_vnode() leaves deleting the vnode to the vnode undertaker.
	struct vnode* vnode;
	if (vfs_lookup_vnode(inode->GetVolume()->ID(), inode->ID(), &vnode) == B_OK)
		vfs_put_vnode(vnode);
#endif
	// SPDX-SnippetEnd
	return B_OK;
}


//	#pragma mark - Scanning


static float
bfs_identify_partition(int fd, partition_data* partition, void** _cookie)
{
	disk_super_block superBlock;
	status_t status = Volume::Identify(fd, &superBlock);
	if (status != B_OK)
		return -1;

	identify_cookie* cookie = new(std::nothrow) identify_cookie;
	if (cookie == NULL)
		return -1;

	memcpy(&cookie->super_block, &superBlock, sizeof(disk_super_block));

	*_cookie = cookie;
	return 0.85f;
}


static status_t
bfs_scan_partition(int fd, partition_data* partition, void* _cookie)
{
	identify_cookie* cookie = (identify_cookie*)_cookie;

	partition->status = B_PARTITION_VALID;
	partition->flags |= B_PARTITION_FILE_SYSTEM;
	partition->content_size = cookie->super_block.NumBlocks()
		* cookie->super_block.BlockSize();
	partition->block_size = cookie->super_block.BlockSize();
	partition->content_name = strdup(cookie->super_block.name);
	if (partition->content_name == NULL)
		return B_NO_MEMORY;

	return B_OK;
}


static void
bfs_free_identify_partition_cookie(partition_data* partition, void* _cookie)
{
	identify_cookie* cookie = (identify_cookie*)_cookie;
	delete cookie;
}


//	#pragma mark -


static status_t
bfs_mount(fs_volume* _volume, const char* device, uint32 flags,
	const char* args, ino_t* _rootID)
{
	FUNCTION();

	Volume* volume = new(std::nothrow) Volume(_volume);
	if (volume == NULL)
		return B_NO_MEMORY;

	status_t status = volume->Mount(device, flags);
	if (status != B_OK) {
		delete volume;
		RETURN_ERROR(status);
	}

	_volume->private_volume = volume;
	_volume->ops = &gBFSVolumeOps;
	*_rootID = volume->ToVnode(volume->Root());

	INFORM(("mounted \"%s\" (root node at %" B_PRIdINO ", device = %s)\n",
		volume->Name(), *_rootID, device));
	return B_OK;
}


static status_t
bfs_unmount(fs_volume* _volume)
{
	FUNCTION();
	Volume* volume = (Volume*)_volume->private_volume;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	volume->MarkDamagedIndices();
	// SPDX-SnippetEnd
	status_t status = volume->Unmount();
	delete volume;

	RETURN_ERROR(status);
}


static status_t
bfs_read_fs_stat(fs_volume* _volume, struct fs_info* info)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;
	MutexLocker locker(volume->Lock());

	// File system flags.
	info->flags = B_FS_IS_PERSISTENT | B_FS_HAS_ATTR | B_FS_HAS_MIME
		| (volume->IndicesNode() != NULL ? B_FS_HAS_QUERY : 0)
		| (volume->IsReadOnly() ? B_FS_IS_READONLY : 0)
		| B_FS_SUPPORTS_MONITOR_CHILDREN;

	info->io_size = BFS_IO_SIZE;
		// whatever is appropriate here?

	info->block_size = volume->BlockSize();
	info->total_blocks = volume->NumBlocks();
	info->free_blocks = volume->FreeBlocks();

	// Volume name
	strlcpy(info->volume_name, volume->Name(), sizeof(info->volume_name));

	// File system name
	strlcpy(info->fsh_name, "bfs", sizeof(info->fsh_name));

	return B_OK;
}


static status_t
bfs_write_fs_stat(fs_volume* _volume, const struct fs_info* info, uint32 mask)
{
	FUNCTION_START(("mask = %" B_PRId32 "\n", mask));

	Volume* volume = (Volume*)_volume->private_volume;
	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	MutexLocker locker(volume->Lock());

	status_t status = B_BAD_VALUE;

	if (mask & FS_WRITE_FSINFO_NAME) {
		disk_super_block& superBlock = volume->SuperBlock();

		strncpy(superBlock.name, info->volume_name,
			sizeof(superBlock.name) - 1);
		superBlock.name[sizeof(superBlock.name) - 1] = '\0';

		status = volume->WriteSuperBlock();
	}
	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Tries the indices again for the inodes that Volume::AddIndexRetry() has.
	When an index is damaged it can refuse all of them, and there can be very
	many. So this stops after a few that failed in a row, and the next call goes
	on behind them.
*/
static void
retry_indices(Volume* volume)
{
	if (volume->IsReadOnly())
		return;

	Stack<ino_t> ids;
	if (volume->GetIndexRetries(ids) != B_OK) {
		// no memory for all of them: the others are for the next time
		FATAL(("Not every index could be tried again\n"));
	}

	const int32 count = ids.CountItems();
	const uint32 start = volume->IndexRetryStart();
	int32 failed = 0;
	int32 done = 0;
	for (; done < count && failed < Volume::kMaxIndexRefusals; done++) {
		const ino_t id = ids.Array()[(start + done) % count];
		Vnode vnode(volume, id);
		Inode* inode;
		if (vnode.Get(&inode) != B_OK) {
			failed++;
			continue;
		}

		Transaction transaction(volume, inode->BlockNumber());
		if (!transaction.IsStarted())
			break;
		inode->WriteLockInTransaction(transaction);
		if (inode->IsDeleted() || inode->IsAborted()) {
			transaction.Abort();
			continue;
		}

		const uint32 changed
			= (inode->OldSize() != inode->IndexSize() ? B_STAT_SIZE : 0)
				| (inode->OldLastModified() != inode->LastModified()
					? B_STAT_MODIFICATION_TIME : 0);
		// (the date can be only in memory, when the file is open)
		status_t status = inode->UpdateIndices(transaction, true, true);
		if (status == B_BAD_DATA) {
			// the same one again, now without the index that is damaged
			transaction.Abort();
			done--;
			continue;
		}
		if (status == B_OK)
			status = inode->WriteBack(transaction);
		if (status == B_OK) {
			// (also when there is no such index) Nobody can add it again before
			// the transaction has ended.
			volume->RemoveIndexRetry(id);
			status = transaction.Done();
		}
		if (status != B_OK) {
			transaction.Abort();
			inode->NoteOldIndices();
			failed++;
			continue;
		}
		failed = 0;
		if (changed != 0) {
			notify_stat_changed(volume->ID(), inode->ParentID(), id,
				changed | inode->TakeStatChanges());
		}
	}
	volume->IndexRetryStart() = start + done;

	const int32 left = volume->CountIndexRetries();
	if (left > 0) {
		FATAL(("The indices still have the old size or date of %" B_PRId32
			" files\n", left));
	}
}
// SPDX-SnippetEnd


static status_t
bfs_sync(fs_volume* _volume)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The VFS has written the contents of all files already.
	const status_t sizesStatus = volume->SaveSizes();
	retry_indices(volume);
	volume->MarkDamagedIndices();
	const status_t status = volume->Sync();
	return status != B_OK ? status : sizesStatus;
	// SPDX-SnippetEnd
}


//	#pragma mark -


/*!	Reads in the node from disk and creates an inode object from it.
*/
static status_t
bfs_get_vnode(fs_volume* _volume, ino_t id, fs_vnode* _node, int* _type,
	uint32* _flags, bool reenter)
{
	//FUNCTION_START(("ino_t = %lld\n", id));
	Volume* volume = (Volume*)_volume->private_volume;

	// first inode may be after the log area, we don't go through
	// the hassle and try to load an earlier block from disk
	if (id < volume->ToBlock(volume->Log()) + volume->Log().Length()
		|| id > volume->NumBlocks()) {
		INFORM(("inode at %" B_PRIdINO " requested!\n", id));
		return B_ERROR;
	}
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Blocks count from 0: NumBlocks() itself is past the end of the volume.
	if (id == volume->NumBlocks()) {
		INFORM(("inode at %" B_PRIdINO " requested!\n", id));
		return B_ERROR;
	}
	// SPDX-SnippetEnd

	CachedBlock cached(volume);
	status_t status = cached.SetTo(id);
	if (status != B_OK) {
		FATAL(("could not read inode: %" B_PRIdINO ": %s\n", id,
			strerror(status)));
		return status;
	}
	bfs_inode* node = (bfs_inode*)cached.Block();

	status = node->InitCheck(volume, id);
	if (status != B_OK) {
		if ((node->Flags() & INODE_DELETED) != 0) {
			INFORM(("inode at %" B_PRIdINO " is already deleted!\n", id));
		} else {
			FATAL(("inode at %" B_PRIdINO " could not be read: %s!\n", id,
				strerror(status)));
		}
		return status;
	}

	Inode* inode = new(std::nothrow) Inode(volume, id);
	if (inode == NULL)
		return B_NO_MEMORY;

	status = inode->InitCheck(false);
	if (status != B_OK)
		delete inode;

	if (status == B_OK) {
		_node->private_node = inode;
		_node->ops = &gBFSVnodeOps;
		*_type = inode->Mode();
		*_flags = 0;
	}

	return status;
}


static status_t
bfs_put_vnode(fs_volume* _volume, fs_vnode* _node, bool reenter)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	// since a directory's size can be changed without having it opened,
	// we need to take care about their preallocated blocks here
	if (!volume->IsReadOnly() && !volume->IsCheckingThread()
		&& inode->NeedsTrimming()) {
		Transaction transaction(volume, inode->BlockNumber());

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// (they stay in use when it did not start)
		status_t status = transaction.IsStarted()
			? inode->TrimPreallocation(transaction) : B_NO_MEMORY;

		if (status == B_OK)
			transaction.Done();
		else if (transaction.HasParent()) {
			// TODO: for now, we don't let sub-transactions fail
			transaction.Done();
		}
		// SPDX-SnippetEnd
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (inode->IsSizeBehind()) {
		const bool isShorter = inode->WrittenSize() < inode->Size()
			|| volume->IsReadOnly();
		if (isShorter)
			volume->AddShorterFile();
		if (inode->WrittenSize() <= inode->IndexSize() || volume->IsReadOnly())
			volume->ForgetSize(inode->ID());
		else if (!volume->KeepSize(inode)) {
			// Without memory it is saved now, but whoever has the journal can be
			// waiting for this inode to leave.
			if (volume->IsCheckingThread()
				|| inode->SaveSize(false, true) != B_OK) {
				if (!isShorter)
					volume->AddShorterFile();
			}
		}
	} else
		volume->ForgetSize(inode->ID());
	volume->KeepIndexedKeys(inode);
	// SPDX-SnippetEnd
	delete inode;
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Deletes an \a inode that is removed, but could not be freed. Its blocks stay
	in use until the next checkfs. The list needs the journal, which can be
	locked without a transaction.
*/
static void
leave_removed_inode(Volume* volume, Inode* inode)
{
	Journal* journal = volume->GetJournal(inode->BlockNumber());
	if (journal->Lock(NULL, false) == B_OK) {
		if (inode->IsDeleted())
			volume->RemovedInodes().Remove(inode);
		journal->Unlock(NULL, true);
	}
	delete inode;
}
// SPDX-SnippetEnd


static status_t
bfs_remove_vnode(fs_volume* _volume, fs_vnode* _node, bool reenter)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	volume->RemoveIndexRetry(inode->ID());
	volume->ForgetSize(inode->ID());

	// Nothing of this inode is on the disk. The transaction below must not be
	// started for it: see Volume::AddAbortedInode().
	if (inode->IsAborted()) {
		delete inode;
		return B_OK;
	}

	// SPDX-SnippetEnd
	// Shrink the file cache before acquiring the journal lock to release
	// its pages (especially modifed pages that weren't written.)
	file_cache_set_size(inode->FileCache(), 0);

	// If the inode isn't in use anymore, we were called before
	// bfs_unlink() returns - in this case, we can just use the
	// transaction which has already deleted the inode.
	Transaction transaction(volume, volume->ToBlock(inode->Parent()));

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted()) {
		leave_removed_inode(volume, inode);
		return B_NO_MEMORY;
	}
	// SPDX-SnippetEnd

	// The file system check functionality uses this flag to prevent the space
	// used up by the inode from being freed - this flag is set only in
	// situations where this does not cause any harm as the block bitmap will
	// get fixed anyway in this case).
	if ((inode->Flags() & INODE_DONT_FREE_SPACE) != 0) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// checkfs removes files with this flag, and they are in the list like
		// all others
		if (inode->IsDeleted())
			volume->RemovedInodes().Remove(inode);
		// SPDX-SnippetEnd
		delete inode;
		return B_OK;
	}

	ASSERT((inode->Flags() & INODE_DELETED) != 0);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const int32 foundBefore = volume->DamagedIndicesFound();
	status_t status = inode->Free(transaction);
	if (status != B_OK && transaction.IsSeparate()
		&& foundBefore != volume->DamagedIndicesFound()) {
		// An index of an attribute is damaged, and is left alone from now on.
		// Its blocks are in use again, so the inode has to know them, too.
		transaction.Abort();
		status = inode->UpdateNodeFromDisk();
		if (status == B_OK)
			return bfs_remove_vnode(_volume, _node, reenter);
		leave_removed_inode(volume, inode);
		return status;
	}
	if (status != B_OK && transaction.IsSeparate()) {
		// No memory, for example. With only a part of it an index could name
		// blocks that belong to another file by then.
		transaction.Abort();
		leave_removed_inode(volume, inode);
		return status;
	}
	// SPDX-SnippetEnd
	volume->RemovedInodes().Remove(inode);

	if (status == B_OK) {
		status = transaction.Done();
	} else if (transaction.HasParent()) {
		// TODO: for now, we don't let sub-transactions fail
		status = transaction.Done();
	}

	// TODO: the VFS currently does not allow this to fail
	delete inode;

	return status;
}


static bool
bfs_can_page(fs_volume* _volume, fs_vnode* _v, void* _cookie)
{
	// TODO: we're obviously not even asked...
	return false;
}


static status_t
bfs_read_pages(fs_volume* _volume, fs_vnode* _node, void*,
	off_t pos, const iovec* vecs, size_t count, size_t* _numBytes)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	if (inode->FileCache() == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	InodeReadLocker _(inode);

	uint32 vecIndex = 0;
	size_t vecOffset = 0;
	size_t bytesLeft = *_numBytes;
	status_t status;

	while (true) {
		file_io_vec fileVecs[8];
		size_t fileVecCount = 8;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		bool hasContents;
		const off_t length = inode->ContentsAt(pos, bytesLeft, &hasContents);
		if (hasContents) {
			status = file_map_translate(inode->Map(), pos, length, fileVecs,
				&fileVecCount, 0);
			if (status != B_OK && status != B_BUFFER_OVERFLOW)
				break;
		} else {
			// the write that made the file longer has not been there yet
			fileVecs[0].offset = -1;
			fileVecs[0].length = length;
			fileVecCount = 1;
			status = B_OK;
		}

		bool bufferOverflow = status == B_BUFFER_OVERFLOW
			|| length < (off_t)bytesLeft;
		// SPDX-SnippetEnd

		size_t bytes = bytesLeft;
		status = read_file_io_vec_pages(volume->Device(), fileVecs,
			fileVecCount, vecs, count, &vecIndex, &vecOffset, &bytes);
		if (status != B_OK || !bufferOverflow)
			break;

		pos += bytes;
		bytesLeft -= bytes;
	}

	return status;
}


static status_t
bfs_write_pages(fs_volume* _volume, fs_vnode* _node, void*,
	off_t pos, const iovec* vecs, size_t count, size_t* _numBytes)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	if (inode->FileCache() == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	InodeReadLocker _(inode);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inode->PagesWritten(pos, *_numBytes);
	// SPDX-SnippetEnd
	uint32 vecIndex = 0;
	size_t vecOffset = 0;
	size_t bytesLeft = *_numBytes;
	status_t status;

	while (true) {
		file_io_vec fileVecs[8];
		size_t fileVecCount = 8;

		status = file_map_translate(inode->Map(), pos, bytesLeft, fileVecs,
			&fileVecCount, 0);
		if (status != B_OK && status != B_BUFFER_OVERFLOW)
			break;

		bool bufferOverflow = status == B_BUFFER_OVERFLOW;

		size_t bytes = bytesLeft;
		status = write_file_io_vec_pages(volume->Device(), fileVecs,
			fileVecCount, vecs, count, &vecIndex, &vecOffset, &bytes);
		if (status != B_OK || !bufferOverflow)
			break;

		pos += bytes;
		bytesLeft -= bytes;
	}

	return status;
}


static status_t
bfs_io(fs_volume* _volume, fs_vnode* _node, void* _cookie, io_request* request)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Augustin Cavalier
	// SPDX-License-Identifier: MIT
	// We depend on read-locks being implicitly transferrable across threads,
	// which they aren't if we own the write lock, or under RW_LOCK_DEBUG.
#if !KDEBUG_RW_LOCK_DEBUG
	if (inode->Lock().holder == find_thread(NULL))
#endif
		return B_UNSUPPORTED;
	// SPDX-SnippetEnd

#ifndef FS_SHELL
	if (io_request_is_write(request) && volume->IsReadOnly()) {
		notify_io_request(request, B_READ_ONLY_DEVICE);
		return B_READ_ONLY_DEVICE;
	}
#endif

	if (inode->FileCache() == NULL) {
#ifndef FS_SHELL
		notify_io_request(request, B_BAD_VALUE);
#endif
		RETURN_ERROR(B_BAD_VALUE);
	}

	// We lock the node here and will unlock it in the "finished" hook.
	rw_lock_read_lock(&inode->Lock());

	// Due to how I/O request notifications work, it is possible that
	// some other thread could be notified that the request completed
	// before we have a chance to release the read lock. We thus need
	// our own reference to the vnode.
	acquire_vnode(_volume, inode->ID());

	return do_iterative_fd_io(volume->Device(), request,
		iterative_io_get_vecs_hook, iterative_io_finished_hook, inode);
}


static status_t
bfs_get_file_map(fs_volume* _volume, fs_vnode* _node, off_t offset, size_t size,
	struct file_io_vec* vecs, size_t* _count)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	int32 blockShift = volume->BlockShift();
	uint32 index = 0, max = *_count;
	block_run run;
	off_t fileOffset;

	//FUNCTION_START(("offset = %lld, size = %lu\n", offset, size));

	while (true) {
		status_t status = inode->FindBlockRun(offset, run, fileOffset);
		if (status != B_OK)
			return status;

		vecs[index].offset = volume->ToOffset(run) + offset - fileOffset;
		vecs[index].length = ((uint32)run.Length() << blockShift)
			- offset + fileOffset;

		// are we already done?
		if ((uint64)size <= (uint64)vecs[index].length
			|| (uint64)offset + (uint64)vecs[index].length
				>= (uint64)inode->Size()) {
			if ((uint64)offset + (uint64)vecs[index].length
					> (uint64)inode->Size()) {
				// make sure the extent ends with the last official file
				// block (without taking any preallocations into account)
				vecs[index].length = round_up(inode->Size() - offset,
					volume->BlockSize());
			}
			*_count = index + 1;
			return B_OK;
		}

		offset += vecs[index].length;
		size -= vecs[index].length;
		index++;

		if (index >= max) {
			// we're out of file_io_vecs; let's bail out
			*_count = index;
			return B_BUFFER_OVERFLOW;
		}
	}

	// can never get here
	return B_ERROR;
}


//	#pragma mark -


static status_t
bfs_lookup(fs_volume* _volume, fs_vnode* _directory, const char* file,
	ino_t* _vnodeID)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	InodeReadLocker locker(directory);

	// check access permissions
	status_t status = directory->CheckPermissions(X_OK);
	if (status != B_OK)
		RETURN_ERROR(status);

	BPlusTree* tree = directory->Tree();
	if (tree == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	status = tree->Find((uint8*)file, (uint16)strlen(file), _vnodeID);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A removed directory that is still in use (someone's working
	// directory, an open descriptor, a ".." walk of the VFS) can still
	// be looked into, but nothing found there is cached:
	// bfs_remove_dir() has already taken its entries out, and nothing
	// would take them out again. Once its inode is freed, the next
	// directory created in its block gets its ID and would get the
	// cached "..", the parent of the removed directory (#5539).
	// Inode::Remove() marks the inode deleted while it is write locked,
	// so with our read lock the flag can't change under us.
	const bool cache = !directory->IsDeleted();
	if (status != B_OK) {
		//PRINT(("bfs_walk() could not find %lld:\"%s\": %s\n", directory->BlockNumber(), file, strerror(status)));
		if (status == B_ENTRY_NOT_FOUND && cache)
			entry_cache_add_missing(volume->ID(), directory->ID(), file);

		return status;
	}

	if (cache)
		entry_cache_add(volume->ID(), directory->ID(), file, *_vnodeID);
	// SPDX-SnippetEnd

	locker.Unlock();

	Inode* inode;
	status = get_vnode(volume->FSVolume(), *_vnodeID, (void**)&inode);
	if (status != B_OK) {
		REPORT_ERROR(status);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The entry is there, but the disk gives an error: that is not the same
		// as no such file (#6696).
		if (status == B_IO_ERROR)
			return status;
		// SPDX-SnippetEnd
		return B_ENTRY_NOT_FOUND;
	}

	return B_OK;
}


static status_t
bfs_get_vnode_name(fs_volume* _volume, fs_vnode* _node, char* buffer,
	size_t bufferSize)
{
	Inode* inode = (Inode*)_node->private_node;

	return inode->GetName(buffer, bufferSize);
}


static status_t
bfs_ioctl(fs_volume* _volume, fs_vnode* _node, void* _cookie, uint32 cmd,
	void* buffer, size_t bufferLength)
{
	FUNCTION_START(("node = %p, cmd = %" B_PRIu32 ", buf = %p"
		", len = %" B_PRIuSIZE "\n", _node, cmd, buffer, bufferLength));

	Volume* volume = (Volume*)_volume->private_volume;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Root only (#6254). A check locks the volume for everybody else until it
	// ends, also when it repairs nothing, and the boot block is code that
	// starts the computer.
	switch (cmd) {
		case BFS_IOCTL_START_CHECKING:
		case BFS_IOCTL_CHECK_NEXT_NODE:
		case BFS_IOCTL_STOP_CHECKING:
		case BFS_IOCTL_UPDATE_BOOT_BLOCK:
			if (geteuid() != 0)
				return B_NOT_ALLOWED;
			break;
	}
	// SPDX-SnippetEnd

	switch (cmd) {
#ifndef FS_SHELL
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case R5_BFS_IOCTL_GET_PARENT:
		{
			// R5: the VFS asks for the directory of a file (folders by
			// reference, docs/MULTIUSER.md). Kernel only: a file
			// descriptor always has a cookie, the VFS passes none. Only a
			// kernel buffer is written directly.
			if (_cookie != NULL || buffer == NULL || !IS_KERNEL_ADDRESS(buffer)
				|| bufferLength != sizeof(ino_t))
				return B_NOT_ALLOWED;

			Inode* inode = (Inode*)_node->private_node;
			*(ino_t*)buffer = inode->ParentID();
			return B_OK;
		}
		// SPDX-SnippetEnd

		case B_TRIM_DEVICE:
		{
			fs_trim_data* trimData;
			MemoryDeleter deleter;
			status_t status = get_trim_data_from_user(buffer, bufferLength,
				deleter, trimData);
			if (status != B_OK)
				return status;

			trimData->trimmed_size = 0;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// So that what was deleted just now is trimmed, too: the allocator
			// skips blocks that the log on the disk may still need.
			status = volume->Sync();
			if (status != B_OK)
				return status;
			// SPDX-SnippetEnd

			for (uint32 i = 0; i < trimData->range_count; i++) {
				uint64 trimmedSize = 0;
				status_t status = volume->Allocator().Trim(
					trimData->ranges[i].offset, trimData->ranges[i].size,
					trimmedSize);
				if (status != B_OK)
					return status;

				trimData->trimmed_size += trimmedSize;
			}

			return copy_trim_data_to_user(buffer, trimData);
		}
#endif

		case BFS_IOCTL_VERSION:
		{
			uint32 version = 0x10000;
			return user_memcpy(buffer, &version, sizeof(uint32));
		}
		case BFS_IOCTL_START_CHECKING:
		{
			// start checking
			status_t status = volume->CreateCheckVisitor();
			if (status != B_OK)
				return status;

			CheckVisitor* checker = volume->CheckVisitor();

			if (user_memcpy(&checker->Control(), buffer,
					sizeof(check_control)) != B_OK) {
				volume->DeleteCheckVisitor();
				return B_BAD_ADDRESS;
			}

			status = checker->StartBitmapPass();
			if (status != B_OK) {
				volume->DeleteCheckVisitor();
				return status;
			}

			file_cookie* cookie = (file_cookie*)_cookie;
			cookie->open_mode |= BFS_OPEN_MODE_CHECKING;
			return B_OK;
		}
		case BFS_IOCTL_STOP_CHECKING:
		{
			// stop checking
			CheckVisitor* checker = volume->CheckVisitor();
			if (checker == NULL)
				return B_NO_INIT;

			status_t status = checker->StopChecking();

			if (status == B_OK) {
				file_cookie* cookie = (file_cookie*)_cookie;
				cookie->open_mode &= ~BFS_OPEN_MODE_CHECKING;

				status = user_memcpy(buffer, &checker->Control(),
					sizeof(check_control));
			}

			volume->DeleteCheckVisitor();
			volume->SetCheckingThread(-1);

			return status;
		}
		case BFS_IOCTL_CHECK_NEXT_NODE:
		{
			// check next
			CheckVisitor* checker = volume->CheckVisitor();
			if (checker == NULL)
				return B_NO_INIT;

			volume->SetCheckingThread(find_thread(NULL));

			checker->Control().errors = 0;

			status_t status = checker->Next();
			if (status == B_ENTRY_NOT_FOUND) {
				checker->Control().status = B_ENTRY_NOT_FOUND;
					// tells StopChecking() that we finished the pass

				if (checker->Pass() == BFS_CHECK_PASS_BITMAP) {
					// SPDX-SnippetBegin
					// SPDX-License-Identifier: MIT
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					status = checker->WriteBackCheckBitmap();
					if (status == B_OK)
						status = checker->StartIndexPass();
					// SPDX-SnippetEnd
				}
			}
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// The run ends here with an error: StopChecking() hands it to
			// the caller.
			if (status != B_OK && status != B_ENTRY_NOT_FOUND)
				checker->Control().status = status;
			// SPDX-SnippetEnd

			if (status == B_OK) {
				status = user_memcpy(buffer, &checker->Control(),
					sizeof(check_control));
			}

			return status;
		}
		case BFS_IOCTL_UPDATE_BOOT_BLOCK:
		{
			// let's makebootable (or anyone else) update the boot block
			// while BFS is mounted
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The boot block is written together with the superblock, which
			// must stay as it is after the journal was aborted.
			if (volume->IsReadOnly())
				return B_READ_ONLY_DEVICE;
			// SPDX-SnippetEnd
			update_boot_block update;
			if (bufferLength != sizeof(update_boot_block))
				return B_BAD_VALUE;
			if (user_memcpy(&update, buffer, sizeof(update_boot_block)) != B_OK)
				return B_BAD_ADDRESS;

			uint32 minOffset = offsetof(disk_super_block, pad_to_block);
			if (update.offset < minOffset
				|| update.offset >= 512 || update.length > 512 - minOffset
				|| update.length + update.offset > 512) {
				return B_BAD_VALUE;
			}
			if (user_memcpy((uint8*)&volume->SuperBlock() + update.offset,
					update.data, update.length) != B_OK) {
				return B_BAD_ADDRESS;
			}

			return volume->WriteSuperBlock();
		}
		case BFS_IOCTL_RESIZE:
		{
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
#ifndef FS_SHELL
			// The kernel cannot give a vnode another number, and an inode that
			// moves needs that (ResizeVisitor::VisitInode()). A dry run is
			// refused as well: it limits where everybody else can write.
			return B_NOT_SUPPORTED;
#endif
			// SPDX-SnippetEnd

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Its log may hold changes that could not be replayed: the new
			// place of the log would be empty.
			if (volume->IsReadOnly())
				return B_READ_ONLY_DEVICE;
			// SPDX-SnippetEnd

			if (bufferLength != sizeof(resize_control))
				return B_BAD_VALUE;

			resize_control control;
			if (user_memcpy((uint8*)&control, buffer, sizeof(control)) != B_OK)
				return B_BAD_ADDRESS;

			ResizeVisitor resizer(volume);
			return resizer.Resize(control.new_size, control.dry_run, -1);
		}

#ifdef DEBUG_FRAGMENTER
		case 56741:
		{
			BlockAllocator& allocator = volume->Allocator();
			allocator.Fragment();
			return B_OK;
		}
#endif

#ifdef DEBUG
		case 56742:
		{
			// allocate all free blocks and zero them out
			// (a test for the BlockAllocator)!
			BlockAllocator& allocator = volume->Allocator();
			Transaction transaction(volume, 0);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (!transaction.IsStarted())
				return B_NO_MEMORY;
			// SPDX-SnippetEnd
			CachedBlock cached(volume);
			block_run run;
			while (allocator.AllocateBlocks(transaction, 8, 0, 64, 1, run)
					== B_OK) {
				PRINT(("write block_run(%" B_PRId32 ", %" B_PRIu16
					", %" B_PRIu16 ")\n", run.allocation_group, run.start,
					run.length));

				for (int32 i = 0;i < run.length;i++) {
					status_t status = cached.SetToWritable(transaction, run);
					if (status == B_OK)
						memset(cached.WritableBlock(), 0, volume->BlockSize());
				}
			}
			return B_OK;
		}
#endif
	}
	return B_DEV_INVALID_IOCTL;
}


/*!	Sets the open-mode flags for the open file cookie - only
	supports O_APPEND currently, but that should be sufficient
	for a file system.
*/
static status_t
bfs_set_flags(fs_volume* _volume, fs_vnode* _node, void* _cookie, int flags)
{
	FUNCTION_START(("node = %p, flags = %d", _node, flags));

	file_cookie* cookie = (file_cookie*)_cookie;
	cookie->open_mode = (cookie->open_mode & ~O_APPEND) | (flags & O_APPEND);

	return B_OK;
}


static status_t
bfs_fsync(fs_volume* _volume, fs_vnode* _node, bool dataOnly)
{
	FUNCTION();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	status_t status = inode->Sync();

	Journal* journal = volume->GetJournal(inode->BlockNumber());
	if (status != B_OK || journal == NULL)
		return status;

	// With dataOnly this is a program that calls fdatasync(), or free_vnode(),
	// for every node that it throws out. The second may not cost a write of the
	// log each time, or wait for the lock of the journal. Only then nobody has
	// the file open (as in ext2).
	if (volume->IsReadOnly() || (dataOnly && !inode->IsOpen()))
		return journal->AbortStatus();

	// The size of the file, where its blocks are and its name can still be in a
	// transaction that is only in memory. fdatasync() needs those, too.
	if (inode->IsSizeBehind()) {
		// (Sync() has written the contents)
		status = inode->SaveWrittenSize(B_OK);
		if (status != B_OK)
			return status;
	}
	return journal->FlushLogForInode(inode);
	// SPDX-SnippetEnd
}


static status_t
bfs_read_stat(fs_volume* _volume, fs_vnode* _node, struct stat* stat)
{
	FUNCTION();

	Inode* inode = (Inode*)_node->private_node;
	fill_stat_buffer(inode, *stat);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Waits for the pages that a change of the size took out of the file cache
	(Inode::WaitForRemovedPages()), also when the change fails after that.

	Declare it after the locker of fGapLock and before the Transaction: then the
	transaction is over and fLock free when it waits, and fGapLock is still held.
*/
class RemovedPagesWaiter {
public:
	RemovedPagesWaiter(Inode* inode, bool wait = true)
		:
		fInode(wait ? inode : NULL)
	{
	}

	~RemovedPagesWaiter()
	{
		Wait();
	}

	void Wait()
	{
		if (fInode != NULL)
			fInode->WaitForRemovedPages();
		fInode = NULL;
	}

private:
	Inode*	fInode;
};
// SPDX-SnippetEnd


static status_t
bfs_write_stat(fs_volume* _volume, fs_vnode* _node, const struct stat* stat,
	uint32 mask)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	// TODO: we should definitely check a bit more if the new stats are
	//	valid - or even better, the VFS should check this before calling us

	bfs_inode& node = inode->Node();
	bool updateChangeTime = false, updateModificationTime = false;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A file that grows gets its new blocks filled with zeros (BFS has no
	// sparse files, and the blocks hold what was there before). That is
	// writing the whole gap through the file cache, which for gigabytes takes
	// as long as the disk takes: it must not happen inside the transaction,
	// or nothing else can create, delete, rename or extend a file on this
	// volume until it is done. So the transaction only changes the size, and
	// the zeros follow when it has ended. fGapLock is held across both: a
	// write that finds the new size waits until its range has been zeroed,
	// instead of being overwritten by the zeros (as in Inode::WriteAt(), with
	// the same order: fGapLock, transaction, inode lock).
	WriteLocker gapLocker(inode->GapLock(), false, (mask & B_STAT_SIZE) != 0);
	RemovedPagesWaiter pagesWaiter(inode, (mask & B_STAT_SIZE) != 0);
	off_t gapStart = 0;
	off_t gapEnd = 0;
	status_t status;

	// When an index cannot be updated, the end of the transaction takes all of
	// it back, and the change is made again without the indices. They keep the
	// old size and time until they take the new ones (Volume::AddIndexRetry()).
	// A damaged index or a full disk may not keep anybody from making a file
	// shorter.
	bool updateIndices = true;
	bool again;
	do {
		again = false;
		Transaction transaction(volume, inode->BlockNumber());
		if (!transaction.IsStarted())
			return B_NO_MEMORY;
		inode->WriteLockInTransaction(transaction);
		if (inode->IsAborted())
			return B_ENTRY_NOT_FOUND;

		if (check_write_stat_permissions(node.GroupID(), node.UserID(),
				node.Mode(), mask, stat) != B_OK)
			RETURN_ERROR(B_NOT_ALLOWED);

		if ((mask & B_STAT_SIZE) != 0) {
			// Since B_STAT_SIZE is the only thing that can fail directly, we
			// do it first, so that the inode state will still be consistent
			// with the on-disk version
			if (inode->IsDirectory())
				return B_IS_A_DIRECTORY;
			if (!inode->IsFile())
				return B_BAD_VALUE;

			off_t oldSize = inode->Size();

			status = inode->SetFileSize(transaction, stat->st_size);
			if (status != B_OK)
				return status;

			// (only the kernel asks for this, for the swap file)
			if ((mask & B_STAT_SIZE_INSECURE) != 0 && inode->Size() > oldSize)
				inode->SetSizeSafe();

			// the new blocks (if any) are filled with zeros below
			if ((mask & B_STAT_SIZE_INSECURE) == 0 && inode->Size() > oldSize) {
				gapStart = oldSize;
				gapEnd = inode->Size();
			}

			if (!inode->IsDeleted())
				updateChangeTime = updateModificationTime = true;
		}

		if ((mask & B_STAT_UID) != 0) {
			node.uid = HOST_ENDIAN_TO_BFS_INT32(stat->st_uid);
			updateChangeTime = true;
		}

		if ((mask & B_STAT_GID) != 0) {
			node.gid = HOST_ENDIAN_TO_BFS_INT32(stat->st_gid);
			updateChangeTime = true;
		}

		if ((mask & B_STAT_MODE) != 0) {
			PRINT(("original mode = %u, stat->st_mode = %u\n",
				(unsigned int)node.Mode(), (unsigned int)stat->st_mode));
			node.mode = HOST_ENDIAN_TO_BFS_INT32((node.Mode() & ~S_IUMSK)
				| (stat->st_mode & S_IUMSK));
			updateChangeTime = true;
		}

		if ((mask & B_STAT_CREATION_TIME) != 0) {
			node.create_time
				= HOST_ENDIAN_TO_BFS_INT64(bfs_inode::ToInode(stat->st_crtim));
			updateChangeTime = true;
		}

		// POSIX: setting a file's times (utime(), utimes(), utimensat(), also
		// with only the access time, which BFS does not keep) marks its status
		// change time (#3375).
		if ((mask & (B_STAT_ACCESS_TIME | B_STAT_MODIFICATION_TIME)) != 0)
			updateChangeTime = true;

		if ((mask & B_STAT_MODIFICATION_TIME) != 0 || updateModificationTime) {
			int64 newTime;
			if ((mask & B_STAT_MODIFICATION_TIME) == 0)
				newTime = bfs_inode::ToInode(real_time_clock_usecs());
			else
				newTime = bfs_inode::ToInode(stat->st_mtim);

			if (!inode->InLastModifiedIndex() || !inode->IsDeleted()) {
				node.last_modified_time
					= HOST_ENDIAN_TO_BFS_INT64(newTime);
			}
		}

		if ((mask & B_STAT_CHANGE_TIME) != 0 || updateChangeTime) {
			int64 newTime;
			if ((mask & B_STAT_CHANGE_TIME) == 0)
				newTime = bfs_inode::ToInode(real_time_clock_usecs());
			else
				newTime = bfs_inode::ToInode(stat->st_ctim);

			node.status_change_time = HOST_ENDIAN_TO_BFS_INT64(newTime);
		}

		const bool changedSize = (mask & B_STAT_SIZE) != 0;
		if (updateIndices && !inode->IsDeleted()) {
			status = inode->UpdateIndices(transaction, changedSize,
				changedSize || (mask & B_STAT_MODIFICATION_TIME) != 0);
			if (status != B_OK) {
				// (a damaged index is left alone the next time)
				updateIndices = status == B_BAD_DATA;
				again = true;
				continue;
			}
		}

		status = inode->WriteBack(transaction);
		if (status == B_OK)
			status = transaction.Done();
	} while (again);
	if (status != B_OK)
		inode->NoteOldIndices();

	// The transaction has ended and with it the hold on the inode's lock,
	// which a write operation must not keep anyway. If it failed, the file has
	// its old size again, and there is nothing to fill. If the zeros do not all
	// get there (a signal can stop them), the file gets its old size back:
	// the new blocks still hold what was there before.
	if (status == B_OK && gapEnd > gapStart) {
		status = inode->FillGapWithZeros(gapStart, gapEnd);
		if (status != B_OK) {
			Transaction transaction;
			status_t undoStatus = inode->UndoGrowth(transaction, gapEnd,
				gapStart);
			if (undoStatus != B_OK) {
				FATAL(("Could not take back the size of inode %" B_PRIdINO
					": %s!\n", inode->ID(), strerror(undoStatus)));
			}
		}
	}
	pagesWaiter.Wait();
	gapLocker.Unlock();
	if (status == B_OK && (mask & (B_STAT_SIZE | B_STAT_MODIFICATION_TIME)) != 0)
		mask |= inode->TakeStatChanges();
	// SPDX-SnippetEnd

	if (status == B_OK)
		notify_stat_changed(volume->ID(), inode->ParentID(), inode->ID(), mask);

	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	For O_TRUNC. The size and the date go into their indices with it: when the
	computer stops before the file is closed, nothing would take the old ones out
	(#6248). As in bfs_write_stat(), an index that cannot be updated does not
	keep the file from being cut.
*/
static status_t
truncate_file(Volume* volume, Inode* inode)
{
	// Not while a write grows the file: it would find its data and its zeros
	// behind the end.
	WriteLocker gapLocker(inode->GapLock());
	RemovedPagesWaiter pagesWaiter(inode);

	bool updateIndices = true;
	bool again;
	status_t status;
	do {
		again = false;
		Transaction transaction(volume, inode->BlockNumber());
		if (!transaction.IsStarted())
			return B_NO_MEMORY;
		inode->WriteLockInTransaction(transaction);

		status = inode->SetFileSize(transaction, 0);
		if (status != B_OK)
			break;
		inode->Node().last_modified_time = HOST_ENDIAN_TO_BFS_INT64(
			bfs_inode::ToInode(real_time_clock_usecs()));
		if (updateIndices && !inode->IsDeleted()) {
			status = inode->UpdateIndices(transaction, true, true);
			if (status != B_OK) {
				// (a damaged index is left alone the next time)
				updateIndices = status == B_BAD_DATA;
				again = true;
				continue;
			}
		}

		status = inode->WriteBack(transaction);
		if (status == B_OK)
			status = transaction.Done();
	} while (again);
	if (status != B_OK)
		inode->NoteOldIndices();
	return status;
}
// SPDX-SnippetEnd


status_t
bfs_create(fs_volume* _volume, fs_vnode* _directory, const char* name,
	int openMode, int mode, void** _cookie, ino_t* _vnodeID)
{
	FUNCTION_START(("name = \"%s\", perms = %d, openMode = %d\n", name, mode,
		openMode));

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	if (!directory->IsDirectory())
		RETURN_ERROR(B_BAD_TYPE);

	// We are creating the cookie at this point, so that we don't have
	// to remove the inode if we don't have enough free memory later...
	file_cookie* cookie = new(std::nothrow) file_cookie;
	if (cookie == NULL)
		RETURN_ERROR(B_NO_MEMORY);

	// initialize the cookie
	cookie->open_mode = openMode;
	cookie->last_size = 0;
	cookie->last_notification = system_time();

	Transaction transaction(volume, directory->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted()) {
		delete cookie;
		return B_NO_MEMORY;
	}
	const int32 foundBefore = volume->DamagedIndicesFound();
	// SPDX-SnippetEnd

	Inode* inode;
	bool created;
	status_t status = Inode::Create(transaction, directory, name,
		S_FILE | (mode & S_IUMSK), openMode, 0, &created, _vnodeID, &inode);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool haveVnode = status == B_OK;
	// SPDX-SnippetEnd

	// Disable the file cache, if requested?
	if (status == B_OK && (openMode & O_NOCACHE) != 0
		&& inode->FileCache() != NULL) {
		status = file_cache_disable(inode->FileCache());
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Without an inode there is no ID either.
	if (haveVnode)
		entry_cache_add(volume->ID(), directory->ID(), name, *_vnodeID);
	// SPDX-SnippetEnd

	if (status == B_OK)
		status = transaction.Done();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (the VFS always passes O_EXCL, so only fs_shell gets there)
	if (status == B_OK && !created && (openMode & O_TRUNC) != 0)
		status = truncate_file(volume, inode);
	// SPDX-SnippetEnd

	if (status == B_OK) {
		// register the cookie
		*_cookie = cookie;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		inode->Opened();
		// SPDX-SnippetEnd

		if (created) {
			notify_entry_created(volume->ID(), directory->ID(), name,
				*_vnodeID);
		}
	} else {
		entry_cache_remove(volume->ID(), directory->ID(), name);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// only a caller that gets B_OK puts the vnode
		if (haveVnode)
			put_vnode(volume->FSVolume(), *_vnodeID);
		// SPDX-SnippetEnd
		delete cookie;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A damaged index is left alone from now on: it goes without that one.
	if (status != B_OK && foundBefore != volume->DamagedIndicesFound()) {
		transaction.Abort();
		return bfs_create(_volume, _directory, name, openMode, mode, _cookie,
			_vnodeID);
	}
	// SPDX-SnippetEnd

	return status;
}


static status_t
bfs_create_symlink(fs_volume* _volume, fs_vnode* _directory, const char* name,
	const char* path, int mode)
{
	FUNCTION_START(("name = \"%s\", path = \"%s\"\n", name, path));

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	if (!directory->IsDirectory())
		RETURN_ERROR(B_BAD_TYPE);

	status_t status = directory->CheckPermissions(W_OK);
	if (status < B_OK)
		RETURN_ERROR(status);

	Transaction transaction(volume, directory->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	const int32 foundBefore = volume->DamagedIndicesFound();
	// SPDX-SnippetEnd

	Inode* link;
	off_t id;
	status = Inode::Create(transaction, directory, name, S_SYMLINK | 0777,
		0, 0, NULL, &id, &link);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A damaged index is left alone from now on: it goes without that one.
	if (status != B_OK && foundBefore != volume->DamagedIndicesFound()) {
		transaction.Abort();
		return bfs_create_symlink(_volume, _directory, name, path, mode);
	}
	// SPDX-SnippetEnd
	if (status < B_OK)
		RETURN_ERROR(status);

	size_t length = strlen(path);
	if (length < SHORT_SYMLINK_NAME_LENGTH) {
		strcpy(link->Node().short_symlink, path);
	} else {
		link->Node().flags |= HOST_ENDIAN_TO_BFS_INT32(INODE_LONG_SYMLINK
			| INODE_LOGGED);

		// links usually don't have a file cache attached - but we now need one
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The map comes first: the VFS keeps its own reference to a cache once
		// it is created.
		link->SetMap(file_map_create(volume->ID(), link->ID(), 0));
		if (link->Map() != NULL)
			link->SetFileCache(file_cache_create(volume->ID(), link->ID(), 0));
		// SPDX-SnippetEnd

		// The following call will have to write the inode back, so
		// we don't have to do that here...
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (link->FileCache() == NULL || link->Map() == NULL)
			status = B_NO_MEMORY;
		else
			status = link->WriteAt(transaction, 0, (const uint8*)path, &length);
		if (status == B_OK && length != strlen(path))
			status = B_IO_ERROR;
		// SPDX-SnippetEnd
	}

	if (status == B_OK)
		status = link->WriteBack(transaction);

	// Inode::Create() left the inode locked in memory, and also doesn't
	// publish links
	publish_vnode(volume->FSVolume(), id, link, &gBFSVnodeOps, link->Mode(), 0);
	put_vnode(volume->FSVolume(), id);

	if (status == B_OK) {
		entry_cache_add(volume->ID(), directory->ID(), name, id);

		status = transaction.Done();
		if (status == B_OK)
			notify_entry_created(volume->ID(), directory->ID(), name, id);
		else
			entry_cache_remove(volume->ID(), directory->ID(), name);
	}

	return status;
}


status_t
bfs_link(fs_volume* _volume, fs_vnode* dir, const char* name, fs_vnode* node)
{
	FUNCTION_START(("name = \"%s\"\n", name));

	// This one won't be implemented in a binary compatible BFS
	return B_UNSUPPORTED;
}


status_t
bfs_unlink(fs_volume* _volume, fs_vnode* _directory, const char* name)
{
	FUNCTION_START(("name = \"%s\"\n", name));

	if (!strcmp(name, "..") || !strcmp(name, "."))
		return B_NOT_ALLOWED;

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	status_t status = directory->CheckPermissions(W_OK);
	if (status < B_OK)
		return status;

	Transaction transaction(volume, directory->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	const int32 foundBefore = volume->DamagedIndicesFound();
	// SPDX-SnippetEnd

	off_t id;
	status = directory->Remove(transaction, name, &id);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A damaged index is left alone from now on: it goes without that one.
	if (status != B_OK && foundBefore != volume->DamagedIndicesFound()) {
		transaction.Abort();
		return bfs_unlink(_volume, _directory, name);
	}
	// SPDX-SnippetEnd
	if (status == B_OK) {
		entry_cache_remove(volume->ID(), directory->ID(), name);

		status = transaction.Done();
		if (status == B_OK)
			notify_entry_removed(volume->ID(), directory->ID(), name, id);
		else
			entry_cache_add(volume->ID(), directory->ID(), name, id);
	}
	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A file that replaces another one has to be on the disk before the name leads
	to it: otherwise a power cut can leave neither the old contents nor the new
	ones. That cannot be done within the transaction of the rename. Returns
	whether there is a file with the new name.
*/
static bool
save_size_before_rename(Volume* volume, Inode* oldDirectory,
	const char* oldName, Inode* newDirectory, const char* newName)
{
	ino_t id;
	{
		InodeReadLocker locker(newDirectory);
		if (newDirectory->Tree() == NULL
			|| newDirectory->Tree()->Find((const uint8*)newName,
				strlen(newName), &id) != B_OK)
			return false;
	}
	{
		InodeReadLocker locker(oldDirectory);
		if (oldDirectory->Tree() == NULL
			|| oldDirectory->Tree()->Find((const uint8*)oldName,
				strlen(oldName), &id) != B_OK)
			return true;
	}

	Vnode vnode(volume, id);
	Inode* inode;
	if (vnode.Get(&inode) != B_OK || inode->FileCache() == NULL
		|| inode->IsDeleted())
		return true;
	// (also when the size is on the disk: it can have been changed since)
#ifndef FS_SHELL
	// ends when nothing could be written for 30 seconds
	PageWriteFailures pageFailures;
	PageWriteFailures* failures = &pageFailures;
#else
	class PageWriteFailures* failures = NULL;
#endif
	status_t status = inode->SaveWrittenSize(inode->WriteContents(failures));
	if (!inode->Attributes().IsZero()) {
		// the large ones have a file of their own
		AttributeIterator iterator(inode);
		char name[B_FILE_NAME_LENGTH];
		uint32 type;
		size_t length;
		status_t error;
		while (true) {
			{
				// (not kept: the sizes of the attributes are written below)
				CachedNode cached;
				error = iterator.GetNext(cached, name, &length, &type, &id);
			}
			if (error != B_OK)
				break;

			Inode* attribute;
			error = inode->GetAttribute(name, &attribute);
			if (error == B_OK) {
				if (attribute->FileCache() != NULL) {
					error = attribute->SaveWrittenSize(
						attribute->WriteContents(failures));
				}
				inode->ReleaseAttribute(attribute);
			}
			// (a small one is not found there, or was removed meanwhile)
			if (status == B_OK && error != B_ENTRY_NOT_FOUND)
				status = error;
		}
		if (status == B_OK && error != B_ENTRY_NOT_FOUND)
			status = error;
	}
	if (status != B_OK) {
		FATAL(("\"%s\" gets the name of another file, and its contents could "
			"not be written: %s\n", oldName, strerror(status)));
	}
	return true;
}
// SPDX-SnippetEnd


status_t
bfs_rename(fs_volume* _volume, fs_vnode* _oldDir, const char* oldName,
	fs_vnode* _newDir, const char* newName)
{
	FUNCTION_START(("oldDir = %p, oldName = \"%s\", newDir = %p, newName = "
		"\"%s\"\n", _oldDir, oldName, _newDir, newName));

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* oldDirectory = (Inode*)_oldDir->private_node;
	Inode* newDirectory = (Inode*)_newDir->private_node;

	// are we already done?
	if (oldDirectory == newDirectory && !strcmp(oldName, newName))
		return B_OK;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const bool sawNewName = save_size_before_rename(volume, oldDirectory,
		oldName, newDirectory, newName);
	// SPDX-SnippetEnd
	Transaction transaction(volume, oldDirectory->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	const int32 foundBefore = volume->DamagedIndicesFound();
	// SPDX-SnippetEnd

	oldDirectory->WriteLockInTransaction(transaction);
	if (oldDirectory != newDirectory)
		newDirectory->WriteLockInTransaction(transaction);

	// are we allowed to do what we've been told?
	status_t status = oldDirectory->CheckPermissions(W_OK);
	if (status == B_OK)
		status = newDirectory->CheckPermissions(W_OK);
	if (status != B_OK)
		return status;

	// Get the directory's tree, and a pointer to the inode which should be
	// changed
	BPlusTree* tree = oldDirectory->Tree();
	if (tree == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	off_t id;
	status = tree->Find((const uint8*)oldName, strlen(oldName), &id);
	if (status != B_OK)
		RETURN_ERROR(status);

	Vnode vnode(volume, id);
	Inode* inode;
	if (vnode.Get(&inode) != B_OK)
		return B_IO_ERROR;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// POSIX sticky bit (S_ISVTX) on the source directory: only root, the
	// directory owner, or the entry owner may rename or move an entry out.
	if ((oldDirectory->Mode() & S_ISVTX) != 0) {
		uid_t uid = geteuid();
		if (uid != 0 && uid != (uid_t)oldDirectory->Node().UserID()
			&& uid != (uid_t)inode->Node().UserID()) {
			return B_PERMISSION_DENIED;
		}
	}
	// SPDX-SnippetEnd

	// Don't move a directory into one of its children - we soar up
	// from the newDirectory to either the root node or the old
	// directory, whichever comes first.
	// If we meet our inode on that way, we have to bail out.

	if (oldDirectory != newDirectory) {
		ino_t parent = newDirectory->ID();
		ino_t root = volume->RootNode()->ID();
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// Damaged parent fields can lead in a circle that never meets the
		// root. A real way up never meets a folder twice: remember one
		// folder and look for it again, moving it on after 1, 2, 4, ...
		// steps (Brent), which finds any circle without extra reads.
		ino_t r5Saved = -1;
		off_t r5Steps = 0;
		off_t r5Power = 1;
		// SPDX-SnippetEnd

		while (true) {
			if (parent == id)
				return B_BAD_VALUE;
			else if (parent == root || parent == oldDirectory->ID())
				break;
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			if (parent == r5Saved) {
				FATAL(("rename: the parent folders above inode %" B_PRIdINO
					" lead in a circle\n", newDirectory->ID()));
				return B_BAD_DATA;
			}
			if (++r5Steps == r5Power) {
				r5Saved = parent;
				r5Power *= 2;
				r5Steps = 0;
			}
			// SPDX-SnippetEnd

			Vnode vnode(volume, parent);
			Inode* parentNode;
			if (vnode.Get(&parentNode) != B_OK)
				return B_ERROR;

			parent = volume->ToVnode(parentNode->Parent());
		}
	}

	// Everything okay? Then lets get to work...

	// First, try to make sure there is nothing that will stop us in
	// the target directory - since this is the only non-critical
	// failure, we will test this case first
	BPlusTree* newTree = tree;
	if (newDirectory != oldDirectory) {
		newTree = newDirectory->Tree();
		if (newTree == NULL)
			RETURN_ERROR(B_BAD_VALUE);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The index comes first: when it fails, nobody was told yet that a file
	// with the new name is gone. (The live queries hear about it at the end.)
	inode->WriteLockInTransaction(transaction);
	if (strcmp(oldName, newName) != 0) {
		Index index(volume);
		status = index.UpdateName(transaction, oldName, newName, inode, false);
		if (status != B_OK && status != B_BAD_INDEX) {
			if (foundBefore == volume->DamagedIndicesFound())
				return status;
			// A damaged index is left alone from now on.
			transaction.Abort();
			return bfs_rename(_volume, _oldDir, oldName, _newDir, newName);
		}
	}
	// SPDX-SnippetEnd

	status = newTree->Insert(transaction, (const uint8*)newName,
		strlen(newName), id);
	if (status == B_NAME_IN_USE) {
		// If there is already a file with that name, we have to remove
		// it, as long it's not a directory with files in it
		off_t clobber;
		if (newTree->Find((const uint8*)newName, strlen(newName), &clobber)
				< B_OK)
			return B_NAME_IN_USE;
		if (clobber == id)
			return B_BAD_VALUE;

		Vnode vnode(volume, clobber);
		Inode* other;
		if (vnode.Get(&other) < B_OK)
			return B_NAME_IN_USE;

		// only allowed, if either both nodes are directories or neither is
		if (inode->IsDirectory() != other->IsDirectory())
			return other->IsDirectory() ? B_IS_A_DIRECTORY : B_NOT_A_DIRECTORY;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (!sawNewName && inode->FileCache() != NULL) {
			// It was made since: write the contents first, after all.
			transaction.Abort();
			return bfs_rename(_volume, _oldDir, oldName, _newDir, newName);
		}
		// SPDX-SnippetEnd

		status = newDirectory->Remove(transaction, newName, NULL,
			other->IsDirectory());
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A damaged index is left alone from now on: it goes without that one.
		if (status != B_OK && foundBefore != volume->DamagedIndicesFound()) {
			transaction.Abort();
			return bfs_rename(_volume, _oldDir, oldName, _newDir, newName);
		}
		// SPDX-SnippetEnd
		if (status < B_OK)
			return status;

		entry_cache_remove(volume->ID(), newDirectory->ID(), newName);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// as in bfs_remove_dir(): the replaced directory's ".." goes too
		if (other->IsDirectory())
			entry_cache_remove(volume->ID(), clobber, "..");
		// SPDX-SnippetEnd

		notify_entry_removed(volume->ID(), newDirectory->ID(), newName,
			clobber);

		status = newTree->Insert(transaction, (const uint8*)newName,
			strlen(newName), id);
	}
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// set when the cache has the moved directory's new ".."
	bool parentCached = false;
	// SPDX-SnippetEnd

	inode->WriteLockInTransaction(transaction);

	// update the name only when they differ
	if (strcmp(oldName, newName)) {
		status = inode->SetName(transaction, newName);
	}

	if (status == B_OK) {
		status = tree->Remove(transaction, (const uint8*)oldName,
			strlen(oldName), id);
		if (status == B_OK) {
			inode->Parent() = newDirectory->BlockRun();

			// if it's a directory, update the parent directory pointer
			// in its tree if necessary
			BPlusTree* movedTree = inode->Tree();
			if (oldDirectory != newDirectory
				&& inode->IsDirectory()
				&& movedTree != NULL) {
				status = movedTree->Replace(transaction, (const uint8*)"..",
					2, newDirectory->ID());

				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// The old entry goes first: if the new one can't be
				// added (no memory), there is none rather than a wrong
				// one (#5539).
				if (status == B_OK) {
					entry_cache_remove(volume->ID(), id, "..");
					parentCached = true;
				}
				// SPDX-SnippetEnd
				if (status == B_OK) {
					// update/add the cache entry for the parent
					entry_cache_add(volume->ID(), id, "..", newDirectory->ID());
				}
			}

			if (status == B_OK && newDirectory != oldDirectory)
				status = oldDirectory->ContainerContentsChanged(transaction);
			if (status == B_OK)
				status = newDirectory->ContainerContentsChanged(transaction);

			if (status == B_OK)
				status = inode->WriteBack(transaction);

			if (status == B_OK) {
				entry_cache_remove(volume->ID(), oldDirectory->ID(), oldName);
				entry_cache_add(volume->ID(), newDirectory->ID(), newName, id);

				status = transaction.Done();
				if (status == B_OK) {
					notify_entry_moved(volume->ID(), oldDirectory->ID(),
						oldName, newDirectory->ID(), newName, id);
					volume->UpdateLiveQueriesRenameMove(inode, oldDirectory->ID(), oldName,
						newDirectory->ID(), newName);
					return B_OK;
				}

				entry_cache_remove(volume->ID(), newDirectory->ID(), newName);
				entry_cache_add(volume->ID(), oldDirectory->ID(), oldName, id);
			}
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The move was rolled back: the directory's ".." is the old one
	// again, which the cache will learn on the next lookup (#5539).
	if (status != B_OK && parentCached)
		entry_cache_remove(volume->ID(), id, "..");
	// SPDX-SnippetEnd

	return status;
}


static status_t
bfs_open(fs_volume* _volume, fs_vnode* _node, int openMode, void** _cookie)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	// Opening a directory read-only is allowed, although you can't read
	// any data from it.
	if (inode->IsDirectory() && (openMode & O_RWMASK) != O_RDONLY)
		return B_IS_A_DIRECTORY;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (the VFS refuses that too)
	if (inode->IsSymLink() && (openMode & O_TRUNC) != 0)
		return B_BAD_VALUE;
	// SPDX-SnippetEnd

	status_t status = inode->CheckPermissions(open_mode_to_access(openMode));
	if (status != B_OK)
		RETURN_ERROR(status);

	file_cookie* cookie = new(std::nothrow) file_cookie;
	if (cookie == NULL)
		RETURN_ERROR(B_NO_MEMORY);
	ObjectDeleter<file_cookie> cookieDeleter(cookie);

	// initialize the cookie
	cookie->open_mode = openMode & BFS_OPEN_MODE_USER_MASK;
	cookie->last_size = inode->Size();
	cookie->last_notification = system_time();

	// Disable the file cache, if requested?
	CObjectDeleter<void, void, file_cache_enable> fileCacheEnabler;
	if ((openMode & O_NOCACHE) != 0 && inode->FileCache() != NULL) {
		status = file_cache_disable(inode->FileCache());
		if (status != B_OK)
			return status;
		fileCacheEnabler.SetTo(inode->FileCache());
	}

	// Should we truncate the file?
	if ((openMode & O_TRUNC) != 0) {
		if ((openMode & O_RWMASK) == O_RDONLY)
			return B_NOT_ALLOWED;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status = truncate_file(volume, inode);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd

		if (cookie->last_size != 0) {
			cookie->last_size = inode->Size();
			notify_stat_changed(volume->ID(), inode->ParentID(), inode->ID(), B_STAT_SIZE);
		}
	}

	fileCacheEnabler.Detach();
	cookieDeleter.Detach();
	*_cookie = cookie;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inode->Opened();
	// SPDX-SnippetEnd
	return B_OK;
}


static status_t
bfs_read(fs_volume* _volume, fs_vnode* _node, void* _cookie, off_t pos,
	void* buffer, size_t* _length)
{
	//FUNCTION();
	Inode* inode = (Inode*)_node->private_node;

	if (!inode->HasUserAccessableStream()) {
		*_length = 0;
		return inode->IsDirectory() ? B_IS_A_DIRECTORY : B_BAD_VALUE;
	}

	return inode->ReadAt(pos, (uint8*)buffer, _length);
}


static status_t
bfs_write(fs_volume* _volume, fs_vnode* _node, void* _cookie, off_t pos,
	const void* buffer, size_t* _length)
{
	//FUNCTION();
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	if (!inode->HasUserAccessableStream()) {
		*_length = 0;
		return inode->IsDirectory() ? B_IS_A_DIRECTORY : B_BAD_VALUE;
	}

	file_cookie* cookie = (file_cookie*)_cookie;

	Transaction transaction;
		// We are not starting the transaction here, since
		// it might not be needed at all (the contents of
		// regular files aren't logged)

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = inode->WriteAt(transaction, pos, (const uint8*)buffer,
		_length, (cookie->open_mode & O_APPEND) != 0);
	// SPDX-SnippetEnd
	if (status == B_OK)
		status = transaction.Done();
	if (status == B_OK) {
		InodeReadLocker locker(inode);

		// periodically notify if the file size has changed
		// TODO: should we better test for a change in the last_modified time only?
		if (!inode->IsDeleted() && cookie->last_size != inode->Size()
			&& system_time() > cookie->last_notification
					+ INODE_NOTIFICATION_INTERVAL) {
			notify_stat_changed(volume->ID(), inode->ParentID(), inode->ID(),
				B_STAT_MODIFICATION_TIME | B_STAT_SIZE | B_STAT_INTERIM_UPDATE);
			cookie->last_size = inode->Size();
			cookie->last_notification = system_time();
		}
	}

	return status;
}


static status_t
bfs_close(fs_volume* _volume, fs_vnode* _node, void* _cookie)
{
	FUNCTION();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// This writes nothing, that is what fsync() is for. But when the volume has
	// stopped after an error, what was written to the file can be lost. The
	// VFS only passes that on for a file that was open for writing.
	Volume* volume = (Volume*)_volume->private_volume;
	Journal* journal = volume->GetJournal(0);
	if (journal != NULL)
		return journal->AbortStatus();
	// SPDX-SnippetEnd
	return B_OK;
}


static status_t
bfs_free_cookie(fs_volume* _volume, fs_vnode* _node, void* _cookie)
{
	FUNCTION();

	file_cookie* cookie = (file_cookie*)_cookie;
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	Transaction transaction;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool isLeft = false;
	// SPDX-SnippetEnd

	if (!volume->IsReadOnly() && !volume->IsCheckingThread()) {
		InodeReadLocker locker(inode);
		bool needsTrimming = inode->NeedsTrimming();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// (one whose creation was aborted has nothing on the disk to update)
		if ((cookie->open_mode & O_RWMASK) != 0
			&& !inode->IsDeleted() && !inode->IsAborted()
			&& (needsTrimming
				|| inode->OldLastModified() != inode->LastModified()
				|| (inode->InSizeIndex()
					// TODO: this can prevent the size update notification
					// for nodes not in the index!
					&& inode->OldSize() != inode->IndexSize()))) {
			locker.Unlock();
			transaction.Start(volume, inode->BlockNumber());
			isLeft = true;
		}
		// SPDX-SnippetEnd
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool updateIndices = true;

	// This is made again without the part that failed: first all of it is taken
	// back. An index that is not updated keeps the old size or time until it
	// takes the new one (Volume::AddIndexRetry()).
	while (transaction.IsStarted()) {
		inode->WriteLockInTransaction(transaction);

		// The file can have been removed before it was locked here. unlink() took
		// it out of the indices then, and it must not get back in: queries would
		// find whatever file gets the same inode later. Its blocks go with it.
		if (inode->IsDeleted() || inode->IsAborted()) {
			transaction.Abort();
			break;
		}

		// trim the preallocated blocks and update the size,
		// and last_modified indices if needed
		if (inode->NeedsTrimming()) {
			status_t status = inode->TrimPreallocation(transaction);
			if (status != B_OK) {
				FATAL(("Could not trim preallocated blocks: inode %" B_PRIdINO
					", transaction %d: %s!\n", inode->ID(),
					(int)transaction.ID(), strerror(status)));

				transaction.Abort();
				transaction.Start(volume, inode->BlockNumber());
				continue;
			}
		}

		const bool changedTime
			= inode->OldLastModified() != inode->LastModified();

		status_t status = B_OK;
		if (updateIndices)
			status = inode->UpdateIndices(transaction, true, true);
		if (status != B_OK) {
			// (a damaged index is left alone the next time)
			updateIndices = status == B_BAD_DATA;
			transaction.Abort();
			transaction.Start(volume, inode->BlockNumber());
			continue;
		}

		// updating the index doesn't write back the inode
		if (changedTime)
			status = inode->WriteBack(transaction);
		if (status == B_OK)
			status = transaction.Done();
		if (status != B_OK) {
			FATAL(("Could not write the size and date of inode %" B_PRIdINO
				" at its close: %s!\n", inode->ID(), strerror(status)));
			transaction.Abort();
			break;
		}

		// (now it is certain)
		isLeft = false;
	}
	if (!isLeft && (cookie->open_mode & O_RWMASK) != 0 && !inode->IsDeleted()
		&& !inode->IsAborted() && !volume->IsReadOnly()) {
		// (also when the size is in the index already)
		const uint32 changes = inode->TakeStatChanges();
		if (changes != 0) {
			notify_stat_changed(volume->ID(), inode->ParentID(), inode->ID(),
				changes);
		}
	}
	// No transaction started, or its end failed. (This does nothing for a file
	// that was removed.)
	if (isLeft)
		inode->NoteOldIndices();
	// SPDX-SnippetEnd

	if ((cookie->open_mode & BFS_OPEN_MODE_CHECKING) != 0) {
		// "chkbfs" exited abnormally, so we have to stop it here...
		FATAL(("check process was aborted!\n"));
		volume->CheckVisitor()->StopChecking();
		volume->DeleteCheckVisitor();
	}

	if ((cookie->open_mode & O_NOCACHE) != 0 && inode->FileCache() != NULL)
		file_cache_enable(inode->FileCache());

	delete cookie;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inode->Closed();
	if (inode->WasCut() && inode->IsSizeBehind())
		volume->HurrySizes();
	// SPDX-SnippetEnd
	return B_OK;
}


/*!	Checks access permissions, return B_NOT_ALLOWED if the action
	is not allowed.
*/
static status_t
bfs_access(fs_volume* _volume, fs_vnode* _node, int accessMode)
{
	//FUNCTION();

	Inode* inode = (Inode*)_node->private_node;
	status_t status = inode->CheckPermissions(accessMode);
	if (status < B_OK)
		RETURN_ERROR(status);

	return B_OK;
}


static status_t
bfs_read_link(fs_volume* _volume, fs_vnode* _node, char* buffer,
	size_t* _bufferSize)
{
	FUNCTION();

	Inode* inode = (Inode*)_node->private_node;

	if (!inode->IsSymLink())
		RETURN_ERROR(B_BAD_VALUE);

	if ((inode->Flags() & INODE_LONG_SYMLINK) != 0) {
		status_t status = inode->ReadAt(0, (uint8*)buffer, _bufferSize);
		if (status < B_OK)
			RETURN_ERROR(status);

		*_bufferSize = inode->Size();
		return B_OK;
	}

	size_t linkLength = strlen(inode->Node().short_symlink);

	size_t bytesToCopy = min_c(linkLength, *_bufferSize);

	*_bufferSize = linkLength;

	memcpy(buffer, inode->Node().short_symlink, bytesToCopy);
	return B_OK;
}


//	#pragma mark - Directory functions


static status_t
bfs_create_dir(fs_volume* _volume, fs_vnode* _directory, const char* name,
	int mode)
{
	FUNCTION_START(("name = \"%s\", perms = %d\n", name, mode));

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	if (!directory->IsDirectory())
		RETURN_ERROR(B_BAD_TYPE);

	status_t status = directory->CheckPermissions(W_OK);
	if (status < B_OK)
		RETURN_ERROR(status);

	Transaction transaction(volume, directory->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	const int32 foundBefore = volume->DamagedIndicesFound();
	// SPDX-SnippetEnd

	// Inode::Create() locks the inode if we pass the "id" parameter, but we
	// need it anyway
	off_t id;
	status = Inode::Create(transaction, directory, name,
		S_DIRECTORY | (mode & S_IUMSK), 0, 0, NULL, &id);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A damaged index is left alone from now on: it goes without that one.
	if (status != B_OK && foundBefore != volume->DamagedIndicesFound()) {
		transaction.Abort();
		return bfs_create_dir(_volume, _directory, name, mode);
	}
	// SPDX-SnippetEnd
	if (status == B_OK) {
		put_vnode(volume->FSVolume(), id);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The new directory's ID is the block of its inode, which may
		// have been a removed directory's before: whatever the cache
		// still knows as that directory's ".." goes, then the right one
		// is added (if that fails for lack of memory, there is none
		// rather than a wrong one). This happens before the name is
		// cached, so no lookup through the cache can reach the new
		// directory while it still has the old parent (#5539).
		entry_cache_remove(volume->ID(), id, "..");
		entry_cache_add(volume->ID(), id, "..", directory->ID());
		// SPDX-SnippetEnd
		entry_cache_add(volume->ID(), directory->ID(), name, id);

		status = transaction.Done();
		if (status == B_OK)
			notify_entry_created(volume->ID(), directory->ID(), name, id);
		else
			entry_cache_remove(volume->ID(), directory->ID(), name);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status != B_OK)
			entry_cache_remove(volume->ID(), id, "..");
		// SPDX-SnippetEnd
	}

	return status;
}


static status_t
bfs_remove_dir(fs_volume* _volume, fs_vnode* _directory, const char* name)
{
	FUNCTION_START(("name = \"%s\"\n", name));

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	Transaction transaction(volume, directory->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	const int32 foundBefore = volume->DamagedIndicesFound();
	// SPDX-SnippetEnd

	off_t id;
	status_t status = directory->Remove(transaction, name, &id, true);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A damaged index is left alone from now on: it goes without that one.
	if (status != B_OK && foundBefore != volume->DamagedIndicesFound()) {
		transaction.Abort();
		return bfs_remove_dir(_volume, _directory, name);
	}
	// SPDX-SnippetEnd
	if (status == B_OK) {
		// Remove the cache entry for the directory and potentially also
		// the parent entry still belonging to the directory
		entry_cache_remove(volume->ID(), directory->ID(), name);
		entry_cache_remove(volume->ID(), id, "..");

		status = transaction.Done();
		if (status == B_OK)
			notify_entry_removed(volume->ID(), directory->ID(), name, id);
		else {
			entry_cache_add(volume->ID(), directory->ID(), name, id);
			entry_cache_add(volume->ID(), id, "..", directory->ID());
		}
	}

	return status;
}


/*!	Opens a directory ready to be traversed.
	bfs_open_dir() is also used by bfs_open_index_dir().
*/
static status_t
bfs_open_dir(fs_volume* _volume, fs_vnode* _node, void** _cookie)
{
	FUNCTION();

	Inode* inode = (Inode*)_node->private_node;
	status_t status = inode->CheckPermissions(R_OK);
	if (status < B_OK)
		RETURN_ERROR(status);

	// we don't ask here for directories only, because the bfs_open_index_dir()
	// function utilizes us (so we must be able to open indices as well)
	if (!inode->IsContainer())
		RETURN_ERROR(B_NOT_A_DIRECTORY);

	BPlusTree* tree = inode->Tree();
	if (tree == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	TreeIterator* iterator = new(std::nothrow) TreeIterator(tree);
	if (iterator == NULL)
		RETURN_ERROR(B_NO_MEMORY);

	*_cookie = iterator;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inode->Opened();
	// SPDX-SnippetEnd
	return B_OK;
}


static status_t
bfs_read_dir(fs_volume* _volume, fs_vnode* _node, void* _cookie,
	struct dirent* dirent, size_t bufferSize, uint32* _num)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;
	TreeIterator* iterator = (TreeIterator*)_cookie;
	CachedNode cached;

	uint32 maxCount = *_num;
	uint32 count = 0;

	while (count < maxCount && bufferSize > sizeof(struct dirent)) {
		ino_t id;
		uint16 length;
		size_t nameBufferSize = bufferSize - offsetof(struct dirent, d_name);

		status_t status = iterator->GetNextEntry(cached,
			dirent->d_name, &length, nameBufferSize, &id);

		if (status == B_ENTRY_NOT_FOUND)
			break;

		if (status == B_BUFFER_OVERFLOW) {
			// the remaining name buffer length was too small
			if (count == 0)
				RETURN_ERROR(B_BUFFER_OVERFLOW);
			break;
		}

		if (status != B_OK)
			RETURN_ERROR(status);

		dirent->d_dev = volume->ID();
		dirent->d_ino = id;

		dirent = next_dirent(dirent, length, bufferSize);
		count++;
	}

	*_num = count;
	return B_OK;
}


/*!	Sets the TreeIterator back to the beginning of the directory. */
static status_t
bfs_rewind_dir(fs_volume* /*_volume*/, fs_vnode* /*node*/, void* _cookie)
{
	FUNCTION();
	TreeIterator* iterator = (TreeIterator*)_cookie;

	CachedNode cached;
	return iterator->Rewind(cached);
}


static status_t
bfs_close_dir(fs_volume* /*_volume*/, fs_vnode* /*node*/, void* /*_cookie*/)
{
	FUNCTION();
	return B_OK;
}


static status_t
bfs_free_dir_cookie(fs_volume* _volume, fs_vnode* node, void* _cookie)
{
	delete (TreeIterator*)_cookie;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	((Inode*)node->private_node)->Closed();
	// SPDX-SnippetEnd
	return B_OK;
}


//	#pragma mark - Attribute functions


static status_t
bfs_open_attr_dir(fs_volume* _volume, fs_vnode* _node, void** _cookie)
{
	Inode* inode = (Inode*)_node->private_node;

	FUNCTION();

	AttributeIterator* iterator = new(std::nothrow) AttributeIterator(inode);
	if (iterator == NULL)
		RETURN_ERROR(B_NO_MEMORY);

	*_cookie = iterator;
	return B_OK;
}


static status_t
bfs_close_attr_dir(fs_volume* _volume, fs_vnode* node, void* cookie)
{
	FUNCTION();
	return B_OK;
}


static status_t
bfs_free_attr_dir_cookie(fs_volume* _volume, fs_vnode* node, void* _cookie)
{
	FUNCTION();
	AttributeIterator* iterator = (AttributeIterator*)_cookie;

	delete iterator;
	return B_OK;
}


static status_t
bfs_rewind_attr_dir(fs_volume* _volume, fs_vnode* _node, void* _cookie)
{
	FUNCTION();

	AttributeIterator* iterator = (AttributeIterator*)_cookie;
	CachedNode cached;
	RETURN_ERROR(iterator->Rewind(cached));
}


static status_t
bfs_read_attr_dir(fs_volume* _volume, fs_vnode* node, void* _cookie,
	struct dirent* dirent, size_t bufferSize, uint32* _num)
{
	FUNCTION();
	AttributeIterator* iterator = (AttributeIterator*)_cookie;
	CachedNode cached;

	uint32 type;
	size_t length;
	status_t status = iterator->GetNext(cached, dirent->d_name, &length, &type,
		&dirent->d_ino);
	if (status == B_ENTRY_NOT_FOUND) {
		*_num = 0;
		return B_OK;
	} else if (status != B_OK) {
		RETURN_ERROR(status);
	}

	Volume* volume = (Volume*)_volume->private_volume;

	dirent->d_dev = volume->ID();
	dirent->d_reclen = offsetof(struct dirent, d_name) + length + 1;

	*_num = 1;
	return B_OK;
}


static status_t
bfs_create_attr(fs_volume* _volume, fs_vnode* _node, const char* name,
	uint32 type, int openMode, void** _cookie)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;
	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	Inode* inode = (Inode*)_node->private_node;
	Attribute attribute(inode);

	return attribute.Create(name, type, openMode, (attr_cookie**)_cookie);
}


static status_t
bfs_open_attr(fs_volume* _volume, fs_vnode* _node, const char* name,
	int openMode, void** _cookie)
{
	FUNCTION();

	Inode* inode = (Inode*)_node->private_node;
	Attribute attribute(inode);

	return attribute.Open(name, openMode, (attr_cookie**)_cookie);
}


static status_t
bfs_close_attr(fs_volume* _volume, fs_vnode* _file, void* cookie)
{
	return B_OK;
}


static status_t
bfs_free_attr_cookie(fs_volume* _volume, fs_vnode* _file, void* cookie)
{
	delete (attr_cookie*)cookie;
	return B_OK;
}


static status_t
bfs_read_attr(fs_volume* _volume, fs_vnode* _file, void* _cookie, off_t pos,
	void* buffer, size_t* _length)
{
	FUNCTION();

	attr_cookie* cookie = (attr_cookie*)_cookie;
	Inode* inode = (Inode*)_file->private_node;

	Attribute attribute(inode, cookie);

	return attribute.Read(cookie, pos, (uint8*)buffer, _length);
}


static status_t
bfs_write_attr(fs_volume* _volume, fs_vnode* _file, void* _cookie,
	off_t pos, const void* buffer, size_t* _length)
{
	FUNCTION();

	attr_cookie* cookie = (attr_cookie*)_cookie;
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_file->private_node;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// This can wait, so it comes before the attribute is locked.
	Transaction transaction;
	status_t status = inode->StartAttributeWrite(transaction, cookie->name);
	if (status != B_OK)
		return status;

	const int32 foundBefore = volume->DamagedIndicesFound();
	const size_t length = *_length;
	Attribute attribute(inode, cookie);

	bool created;
	status = attribute.Write(transaction, cookie, pos,
		(const uint8*)buffer, _length, &created);
	// A damaged index is left alone from now on: it goes without that one.
	if (status != B_OK && foundBefore != volume->DamagedIndicesFound()) {
		attribute.Put();
		transaction.Abort();
		*_length = length;
		return bfs_write_attr(_volume, _file, _cookie, pos, buffer, _length);
	}
	// SPDX-SnippetEnd
	if (status == B_OK) {
		status = transaction.Done();
		if (status == B_OK) {
			notify_attribute_changed(volume->ID(), inode->ParentID(),
				inode->ID(), cookie->name,
				created ? B_ATTR_CREATED : B_ATTR_CHANGED);
			notify_stat_changed(volume->ID(), inode->ParentID(), inode->ID(),
				B_STAT_CHANGE_TIME);
		}
	}

	return status;
}


static status_t
bfs_read_attr_stat(fs_volume* _volume, fs_vnode* _file, void* _cookie,
	struct stat* stat)
{
	FUNCTION();

	attr_cookie* cookie = (attr_cookie*)_cookie;
	Inode* inode = (Inode*)_file->private_node;

	Attribute attribute(inode, cookie);

	return attribute.Stat(*stat);
}


static status_t
bfs_write_attr_stat(fs_volume* _volume, fs_vnode* file, void* cookie,
	const struct stat* stat, int statMask)
{
	// TODO: Implement (at least setting the size)!
	return EOPNOTSUPP;
}


static status_t
bfs_rename_attr(fs_volume* _volume, fs_vnode* fromFile, const char* fromName,
	fs_vnode* toFile, const char* toName)
{
	FUNCTION_START(("name = \"%s\", to = \"%s\"\n", fromName, toName));

	// TODO: implement bfs_rename_attr()!
	// There will probably be an API to move one attribute to another file,
	// making that function much more complicated - oh joy ;-)

	return EOPNOTSUPP;
}


static status_t
bfs_remove_attr(fs_volume* _volume, fs_vnode* _node, const char* name)
{
	FUNCTION_START(("name = \"%s\"\n", name));

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	status_t status = inode->CheckPermissions(W_OK);
	if (status != B_OK)
		return status;

	Transaction transaction(volume, inode->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	const int32 foundBefore = volume->DamagedIndicesFound();
	// SPDX-SnippetEnd

	status = inode->RemoveAttribute(transaction, name);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A damaged index is left alone from now on: it goes without that one.
	if (status != B_OK && foundBefore != volume->DamagedIndicesFound()) {
		transaction.Abort();
		return bfs_remove_attr(_volume, _node, name);
	}
	// SPDX-SnippetEnd
	if (status == B_OK)
		status = transaction.Done();
	if (status == B_OK) {
		notify_attribute_changed(volume->ID(), inode->ParentID(), inode->ID(),
			name, B_ATTR_REMOVED);
	}

	return status;
}


//	#pragma mark - Special Nodes


status_t
bfs_create_special_node(fs_volume* _volume, fs_vnode* _directory,
	const char* name, fs_vnode* subVnode, mode_t mode, uint32 flags,
	fs_vnode* _superVnode, ino_t* _nodeID)
{
	// no need to support entry-less nodes
	if (name == NULL)
		return B_UNSUPPORTED;

	FUNCTION_START(("name = \"%s\", mode = %u, flags = 0x%" B_PRIx32
		", subVnode: %p\n", name, (unsigned int)mode, flags, subVnode));

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	if (!directory->IsDirectory())
		RETURN_ERROR(B_BAD_TYPE);

	status_t status = directory->CheckPermissions(W_OK);
	if (status < B_OK)
		RETURN_ERROR(status);

	Transaction transaction(volume, directory->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	const int32 foundBefore = volume->DamagedIndicesFound();
	// SPDX-SnippetEnd

	off_t id;
	Inode* inode;
	status = Inode::Create(transaction, directory, name, mode, O_EXCL, 0, NULL,
		&id, &inode, subVnode ? subVnode->ops : NULL, flags);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A damaged index is left alone from now on: it goes without that one.
	if (status != B_OK && foundBefore != volume->DamagedIndicesFound()) {
		transaction.Abort();
		return bfs_create_special_node(_volume, _directory, name, subVnode,
			mode, flags, _superVnode, _nodeID);
	}
	// SPDX-SnippetEnd
	if (status == B_OK) {
		_superVnode->private_node = inode;
		_superVnode->ops = &gBFSVnodeOps;
		*_nodeID = id;

		entry_cache_add(volume->ID(), directory->ID(), name, id);

		status = transaction.Done();
		if (status == B_OK)
			notify_entry_created(volume->ID(), directory->ID(), name, id);
		else
			entry_cache_remove(volume->ID(), directory->ID(), name);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// only a caller that gets B_OK puts the vnode
		if (status != B_OK)
			put_vnode(volume->FSVolume(), id);
		// SPDX-SnippetEnd
	}

	return status;
}


//	#pragma mark - Index functions


static status_t
bfs_open_index_dir(fs_volume* _volume, void** _cookie)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;

	if (volume->IndicesNode() == NULL) {
		// This volume does not have any indices
		RETURN_ERROR(B_ENTRY_NOT_FOUND);
	}

	// Since the indices root node is just a directory, and we are storing
	// a pointer to it in our Volume object, we can just use the directory
	// traversal functions.
	// In fact we're storing it in the Volume object for that reason.

	fs_vnode indicesNode;
	indicesNode.private_node = volume->IndicesNode();

	RETURN_ERROR(bfs_open_dir(_volume, &indicesNode, _cookie));
}


static status_t
bfs_close_index_dir(fs_volume* _volume, void* _cookie)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;

	fs_vnode indicesNode;
	indicesNode.private_node = volume->IndicesNode();

	RETURN_ERROR(bfs_close_dir(_volume, &indicesNode, _cookie));
}


static status_t
bfs_free_index_dir_cookie(fs_volume* _volume, void* _cookie)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;

	fs_vnode indicesNode;
	indicesNode.private_node = volume->IndicesNode();

	RETURN_ERROR(bfs_free_dir_cookie(_volume, &indicesNode, _cookie));
}


static status_t
bfs_rewind_index_dir(fs_volume* _volume, void* _cookie)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;

	fs_vnode indicesNode;
	indicesNode.private_node = volume->IndicesNode();

	RETURN_ERROR(bfs_rewind_dir(_volume, &indicesNode, _cookie));
}


static status_t
bfs_read_index_dir(fs_volume* _volume, void* _cookie, struct dirent* dirent,
	size_t bufferSize, uint32* _num)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;

	fs_vnode indicesNode;
	indicesNode.private_node = volume->IndicesNode();

	RETURN_ERROR(bfs_read_dir(_volume, &indicesNode, _cookie, dirent,
		bufferSize, _num));
}


static status_t
bfs_create_index(fs_volume* _volume, const char* name, uint32 type,
	uint32 flags)
{
	FUNCTION_START(("name = \"%s\", type = %" B_PRIu32
		", flags = %" B_PRIu32 "\n", name, type, flags));

	Volume* volume = (Volume*)_volume->private_volume;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	// only root users are allowed to create indices
	if (geteuid() != 0)
		return B_NOT_ALLOWED;

	Inode* indices = volume->IndicesNode();
	if (indices == NULL)
		return B_UNSUPPORTED;

	Transaction transaction(volume, volume->Indices());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	// SPDX-SnippetEnd

	Index index(volume);
	status_t status = index.Create(transaction, name, type);

	if (status == B_OK)
		status = transaction.Done();

	RETURN_ERROR(status);
}


static status_t
bfs_remove_index(fs_volume* _volume, const char* name)
{
	FUNCTION();

	Volume* volume = (Volume*)_volume->private_volume;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	// only root users are allowed to remove indices
	if (geteuid() != 0)
		return B_NOT_ALLOWED;

	Inode* indices = volume->IndicesNode();
	if (indices == NULL)
		return B_ENTRY_NOT_FOUND;

	Transaction transaction(volume, volume->Indices());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	ino_t id = -1;
	status_t status = indices->Remove(transaction, name, &id);
	if (status == B_OK)
		status = transaction.Done();
	if (status == B_OK)
		volume->RemoveDamagedIndex(id);
	// SPDX-SnippetEnd

	RETURN_ERROR(status);
}


static status_t
bfs_stat_index(fs_volume* _volume, const char* name, struct stat* stat)
{
	FUNCTION_START(("name = %s\n", name));

	Volume* volume = (Volume*)_volume->private_volume;

	Index index(volume);
	status_t status = index.SetTo(name);
	if (status < B_OK)
		RETURN_ERROR(status);

	bfs_inode& node = index.Node()->Node();

	stat->st_type = index.Type();
	stat->st_mode = node.Mode();

	stat->st_size = node.data.Size();
	stat->st_blocks = index.Node()->AllocatedSize() / DEV_BSIZE;

	stat->st_nlink = 1;
	stat->st_blksize = 65536;

	stat->st_uid = node.UserID();
	stat->st_gid = node.GroupID();

	fill_stat_time(node, *stat);

	return B_OK;
}


//	#pragma mark - Query functions


static status_t
bfs_open_query(fs_volume* _volume, const char* queryString, uint32 flags,
	port_id port, uint32 token, void** _cookie)
{
	FUNCTION_START(("bfs_open_query(\"%s\", flags = %" B_PRIu32
		", port_id = %" B_PRId32 ", token = %" B_PRIu32 ")\n",
		queryString, flags, port, token));

	Volume* volume = (Volume*)_volume->private_volume;

	Query* query;
	status_t error = Query::Create(volume, queryString, flags, port, token, query);
	if (error != B_OK)
		return error;

	*_cookie = (void*)query;

	return B_OK;
}


static status_t
bfs_close_query(fs_volume* _volume, void* cookie)
{
	FUNCTION();
	return B_OK;
}


static status_t
bfs_free_query_cookie(fs_volume* _volume, void* cookie)
{
	FUNCTION();

	Query* query = (Query*)cookie;
	delete query;

	return B_OK;
}


static status_t
bfs_read_query(fs_volume* /*_volume*/, void* cookie, struct dirent* dirent,
	size_t bufferSize, uint32* _num)
{
	FUNCTION();
	Query* query = (Query*)cookie;
	status_t status = query->GetNextEntry(dirent, bufferSize);
	if (status == B_OK)
		*_num = 1;
	else if (status == B_ENTRY_NOT_FOUND)
		*_num = 0;
	else
		return status;

	return B_OK;
}


static status_t
bfs_rewind_query(fs_volume* /*_volume*/, void* cookie)
{
	FUNCTION();

	Query* query = (Query*)cookie;
	return query->Rewind();
}


//	#pragma mark -


static uint32
bfs_get_supported_operations(partition_data* partition, uint32 mask)
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// An unmounted volume is renamed on disk by bfs_set_content_name(); a
	// mounted one keeps its super block in memory and is renamed through
	// write_fs_info instead.
	// The fs_shell has no disk device manager to run that job.
#ifndef FS_SHELL
	uint32 nameOperations = partition->volume < 0
		? B_DISK_SYSTEM_SUPPORTS_SETTING_CONTENT_NAME : 0;
#else
	uint32 nameOperations = 0;
#endif
	// SPDX-SnippetEnd

	// TODO: We should at least check the partition size.
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	return B_DISK_SYSTEM_SUPPORTS_INITIALIZING
#ifdef FS_SHELL
		| B_DISK_SYSTEM_SUPPORTS_RESIZING_WHILE_MOUNTED
#endif
		| B_DISK_SYSTEM_SUPPORTS_CONTENT_NAME
		| nameOperations
		| B_DISK_SYSTEM_SUPPORTS_WRITING;
	// SPDX-SnippetEnd
}


static status_t
bfs_resize(int fd, partition_id partitionID, off_t size, disk_job_id job)
{
//#ifndef FS_SHELL
#if 0
	// get Volume pointer from partitionID
	if (read_lock_disk_device(partitionID) == NULL)
		return B_ERROR;

	partition_data* partition = get_partition(partitionID);
	read_unlock_disk_device(partitionID);

	if (partition == NULL)
		return B_ERROR;

	Volume* volume = (Volume*)partition->mount_cookie;
	if (volume == NULL)
		return B_ERROR;

	// do the resize
	ResizeVisitor resizer(volume);
	return resizer.Resize(size, job);
#else
	// fs_shell can't use this interface as it doesn't have the
	// partion_data concept
	return B_ERROR;
#endif
}


static status_t
bfs_initialize(int fd, partition_id partitionID, const char* name,
	const char* parameterString, off_t /*partitionSize*/, disk_job_id job)
{
	// check name
	status_t status = check_volume_name(name);
	if (status != B_OK)
		return status;

	// parse parameters
	initialize_parameters parameters;
	status = parse_initialize_parameters(parameterString, parameters);
	if (status != B_OK)
		return status;

	update_disk_device_job_progress(job, 0);

	// initialize the volume
	Volume volume(NULL);
	status = volume.Initialize(fd, name, parameters.blockSize,
		parameters.flags);
	if (status < B_OK) {
		INFORM(("Initializing volume failed: %s\n", strerror(status)));
		return status;
	}

	// rescan partition
	status = scan_partition(partitionID);
	if (status != B_OK)
		return status;

	update_disk_device_job_progress(job, 1);

	// print some info, if desired
	if (parameters.verbose) {
		disk_super_block super = volume.SuperBlock();

		INFORM(("Disk was initialized successfully.\n"));
		INFORM(("\tname: \"%s\"\n", super.name));
		INFORM(("\tnum blocks: %" B_PRIdOFF "\n", super.NumBlocks()));
		INFORM(("\tused blocks: %" B_PRIdOFF "\n", super.UsedBlocks()));
		INFORM(("\tblock size: %u bytes\n", (unsigned)super.BlockSize()));
		INFORM(("\tnum allocation groups: %d\n",
			(int)super.AllocationGroups()));
		INFORM(("\tallocation group size: %ld blocks\n",
			1L << super.AllocationGroupShift()));
		INFORM(("\tlog size: %u blocks\n", super.log_blocks.Length()));
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#ifndef FS_SHELL
/*!	Whether \a name is valid UTF-8: the name is shown and used as the mount
	point, and the kernel's check_volume_name() only looks at its length and
	at '/'. Overlong forms, UTF-16 surrogates (U+D800 to U+DFFF) and code
	points past U+10FFFF are not valid (RFC 3629, section 4).
*/
static bool
r5_is_valid_utf8(const char* name)
{
	const uint8* bytes = (const uint8*)name;
	while (*bytes != 0) {
		int32 following;
		if (*bytes < 0x80)
			following = 0;
		else if ((*bytes & 0xe0) == 0xc0 && *bytes >= 0xc2)
			following = 1;
		else if ((*bytes & 0xf0) == 0xe0)
			following = 2;
		else if ((*bytes & 0xf8) == 0xf0 && *bytes <= 0xf4)
			following = 3;
		else
			return false;

		// The second byte of a three or four byte form has a narrower
		// range.
		uint8 low = 0x80;
		uint8 high = 0xbf;
		if (*bytes == 0xe0)
			low = 0xa0;
		else if (*bytes == 0xed)
			high = 0x9f;
		else if (*bytes == 0xf0)
			low = 0x90;
		else if (*bytes == 0xf4)
			high = 0x8f;

		bytes++;
		for (int32 i = 0; i < following; i++, bytes++) {
			if (*bytes < (i == 0 ? low : 0x80)
				|| *bytes > (i == 0 ? high : 0xbf))
				return false;
		}
	}

	return true;
}


/*!	Renames an unmounted volume: writes the new name into its super block
	(BPartition::SetContentName(), DriveSetup). Haiku issue #20390. Not in
	the fs_shell, which has no disk device manager (get_partition()).
	No mount can start while this runs: _user_set_partition_content_name()
	marks the partition busy (CheckAndMarkBusy()) before it calls this hook
	and unmarks it after, and fs_mount() refuses a busy partition under the
	same device write lock.
	The name is not cut here: a name that does not fit (31 bytes and the
	null byte) is refused, so that no caller can end up with half a UTF-8
	character; BFSPartitionHandle::ValidateSetContentName() cuts a long
	name at a character first. Like efi_gpt_set_name(), the hook then
	gives the partition its new content name itself: a rescan would keep
	the old one, as the disk system's priority does not change.
*/
static status_t
bfs_set_content_name(int fd, partition_id partitionID, const char* name,
	disk_job_id job)
{
	status_t status = check_volume_name(name);
	if (status != B_OK)
		return status;
	if (name[0] == '\0' || strlen(name) >= BFS_DISK_NAME_LENGTH
		|| !r5_is_valid_utf8(name))
		return B_BAD_VALUE;

	char* newName = strdup(name);
	if (newName == NULL)
		return B_NO_MEMORY;
	MemoryDeleter newNameDeleter(newName);

	if (write_lock_disk_device(partitionID) == NULL)
		return B_ERROR;

	status = B_OK;
	partition_data* partition = get_partition(partitionID);
	// A mounted volume would write its own copy of the super block back
	// over the new name.
	if (partition == NULL || partition->volume >= 0)
		status = B_BUSY;

	uint8 buffer[1024];
	disk_super_block* superBlock = NULL;
	uint32 offset = 0;
	if (status == B_OK) {
		update_disk_device_job_progress(job, 0.0);
		if (read_pos(fd, 0, buffer, sizeof(buffer))
				!= (ssize_t)sizeof(buffer))
			status = B_IO_ERROR;
	}
	if (status == B_OK && Volume::CheckSuperBlock(buffer, &offset) != B_OK)
		status = B_BAD_DATA;
	if (status == B_OK) {
		// A volume that was not unmounted cleanly replays its log at the
		// next mount, and the log may hold an older copy of this block.
		superBlock = (disk_super_block*)(buffer + offset);
		if (superBlock->Flags() != SUPER_BLOCK_DISK_CLEAN)
			status = B_NOT_ALLOWED;
	}
	if (status == B_OK) {
		memset(superBlock->name, 0, sizeof(superBlock->name));
		strlcpy(superBlock->name, name, sizeof(superBlock->name));
		if (write_pos(fd, offset, superBlock, sizeof(disk_super_block))
				!= (ssize_t)sizeof(disk_super_block))
			status = B_IO_ERROR;
	}
	if (status == B_OK) {
		free(partition->content_name);
		partition->content_name = (char*)newNameDeleter.Detach();
		partition_modified(partitionID);
		update_disk_device_job_progress(job, 1.0);
	}

	write_unlock_disk_device(partitionID);
	return status;
}
#endif	// !FS_SHELL
// SPDX-SnippetEnd


static status_t
bfs_uninitialize(int fd, partition_id partitionID, off_t partitionSize,
	uint32 blockSize, disk_job_id job)
{
	if (blockSize == 0)
		return B_BAD_VALUE;

	update_disk_device_job_progress(job, 0.0);

	// just overwrite the superblock
	disk_super_block superBlock;
	memset(&superBlock, 0, sizeof(superBlock));

	if (write_pos(fd, 512, &superBlock, sizeof(superBlock)) < 0)
		return errno;

	update_disk_device_job_progress(job, 1.0);

	return B_OK;
}


//	#pragma mark -


static status_t
bfs_std_ops(int32 op, ...)
{
	switch (op) {
		case B_MODULE_INIT:
#ifdef BFS_DEBUGGER_COMMANDS
			add_debugger_commands();
#endif
			return B_OK;
		case B_MODULE_UNINIT:
#ifdef BFS_DEBUGGER_COMMANDS
			remove_debugger_commands();
#endif
			return B_OK;

		default:
			return B_ERROR;
	}
}

fs_volume_ops gBFSVolumeOps = {
	&bfs_unmount,
	&bfs_read_fs_stat,
	&bfs_write_fs_stat,
	&bfs_sync,
	&bfs_get_vnode,

	/* index directory & index operations */
	&bfs_open_index_dir,
	&bfs_close_index_dir,
	&bfs_free_index_dir_cookie,
	&bfs_read_index_dir,
	&bfs_rewind_index_dir,

	&bfs_create_index,
	&bfs_remove_index,
	&bfs_stat_index,

	/* query operations */
	&bfs_open_query,
	&bfs_close_query,
	&bfs_free_query_cookie,
	&bfs_read_query,
	&bfs_rewind_query,
};

fs_vnode_ops gBFSVnodeOps = {
	/* vnode operations */
	&bfs_lookup,
	&bfs_get_vnode_name,
	&bfs_put_vnode,
	&bfs_remove_vnode,

	/* VM file access */
	&bfs_can_page,
	&bfs_read_pages,
	&bfs_write_pages,

	&bfs_io,
	NULL,	// cancel_io()

	&bfs_get_file_map,

	&bfs_ioctl,
	&bfs_set_flags,
	NULL,	// fs_select
	NULL,	// fs_deselect
	&bfs_fsync,

	&bfs_read_link,
	&bfs_create_symlink,

	&bfs_link,
	&bfs_unlink,
	&bfs_rename,

	&bfs_access,
	&bfs_read_stat,
	&bfs_write_stat,
	NULL,	// fs_preallocate

	/* file operations */
	&bfs_create,
	&bfs_open,
	&bfs_close,
	&bfs_free_cookie,
	&bfs_read,
	&bfs_write,

	/* directory operations */
	&bfs_create_dir,
	&bfs_remove_dir,
	&bfs_open_dir,
	&bfs_close_dir,
	&bfs_free_dir_cookie,
	&bfs_read_dir,
	&bfs_rewind_dir,

	/* attribute directory operations */
	&bfs_open_attr_dir,
	&bfs_close_attr_dir,
	&bfs_free_attr_dir_cookie,
	&bfs_read_attr_dir,
	&bfs_rewind_attr_dir,

	/* attribute operations */
	&bfs_create_attr,
	&bfs_open_attr,
	&bfs_close_attr,
	&bfs_free_attr_cookie,
	&bfs_read_attr,
	&bfs_write_attr,

	&bfs_read_attr_stat,
	&bfs_write_attr_stat,
	&bfs_rename_attr,
	&bfs_remove_attr,

	/* special nodes */
	&bfs_create_special_node
};

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// R5: the table as a whole, because two entries changed: the DDM flag
// SETTING_CONTENT_NAME and the set_content_name hook (#20390).
static file_system_module_info sBeFileSystem = {
	{
		"file_systems/bfs" BFS_ENDIAN_SUFFIX B_CURRENT_FS_API_VERSION,
		0,
		bfs_std_ops,
	},

	"bfs" BFS_ENDIAN_SUFFIX,						// short_name
	"Be File System" BFS_ENDIAN_PRETTY_SUFFIX,		// pretty_name

	// DDM flags
	0
//	| B_DISK_SYSTEM_SUPPORTS_CHECKING
//	| B_DISK_SYSTEM_SUPPORTS_REPAIRING
//	| B_DISK_SYSTEM_SUPPORTS_RESIZING
//	| B_DISK_SYSTEM_SUPPORTS_MOVING
#ifndef FS_SHELL
	| B_DISK_SYSTEM_SUPPORTS_SETTING_CONTENT_NAME
#endif
//	| B_DISK_SYSTEM_SUPPORTS_SETTING_CONTENT_PARAMETERS
	| B_DISK_SYSTEM_SUPPORTS_INITIALIZING
	| B_DISK_SYSTEM_SUPPORTS_CONTENT_NAME
//	| B_DISK_SYSTEM_SUPPORTS_DEFRAGMENTING
//	| B_DISK_SYSTEM_SUPPORTS_DEFRAGMENTING_WHILE_MOUNTED
//	| B_DISK_SYSTEM_SUPPORTS_CHECKING_WHILE_MOUNTED
//	| B_DISK_SYSTEM_SUPPORTS_REPAIRING_WHILE_MOUNTED
#ifdef FS_SHELL
	| B_DISK_SYSTEM_SUPPORTS_RESIZING_WHILE_MOUNTED
#endif
//	| B_DISK_SYSTEM_SUPPORTS_MOVING_WHILE_MOUNTED
//	| B_DISK_SYSTEM_SUPPORTS_SETTING_CONTENT_NAME_WHILE_MOUNTED
//	| B_DISK_SYSTEM_SUPPORTS_SETTING_CONTENT_PARAMETERS_WHILE_MOUNTED
	| B_DISK_SYSTEM_SUPPORTS_WRITING
	,

	// scanning
	bfs_identify_partition,
	bfs_scan_partition,
	bfs_free_identify_partition_cookie,
	NULL,	// free_partition_content_cookie()

	&bfs_mount,

	/* capability querying operations */
	&bfs_get_supported_operations,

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
	bfs_resize,
	NULL,	// move
#ifndef FS_SHELL
	bfs_set_content_name,
#else
	NULL,	// set_content_name
#endif
	NULL,	// set_content_parameters
	bfs_initialize,
	bfs_uninitialize
};
// SPDX-SnippetEnd

module_info* modules[] = {
	(module_info*)&sBeFileSystem,
	NULL,
};
