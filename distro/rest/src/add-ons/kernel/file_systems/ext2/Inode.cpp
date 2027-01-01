/*
 * Copyright 2011, Jérôme Duval, korli@users.berlios.de.
 * Copyright 2008-2014, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */


#include "Inode.h"

#include <string.h>
#include <util/AutoLock.h>
#include <NodeMonitor.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <file_cache.h>
// SPDX-SnippetEnd

#include "CachedBlock.h"
#include "CRCTable.h"
#include "DataStream.h"
#include "DirectoryIterator.h"
#include "ExtentStream.h"
#include "HTree.h"
#include "Utility.h"


#undef ASSERT
//#define TRACE_EXT2
#ifdef TRACE_EXT2
#	define TRACE(x...) dprintf("\33[34mext2:\33[0m " x)
#	define ASSERT(x) { if (!(x)) kernel_debugger("ext2: assert failed: " #x "\n"); }
#else
#	define TRACE(x...) ;
#	define ASSERT(x) ;
#endif
#define ERROR(x...) dprintf("\33[34mext2:\33[0m " x)


#define EXT2_EA_CHECKSUM_SIZE (offsetof(ext2_inode, checksum_high) \
	+ sizeof(uint16) - EXT2_INODE_NORMAL_SIZE)


Inode::Inode(Volume* volume, ino_t id)
	:
	fVolume(volume),
	fID(id),
	fCache(NULL),
	fMap(NULL),
	fUnlinked(false),
	fHasExtraAttributes(false)
{
	rw_lock_init(&fLock, "ext2 inode");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_init(&fSizeLock, "ext2 file size");
	fOpenCount = 0;
	fSizeChanges = 1;
	fSyncedSizeChanges = 0;
	fCreationListener.fInode = this;
	fIsUncommitted = false;
	fIsAborted = false;
	fClearOnDisk = false;
	// SPDX-SnippetEnd
	recursive_lock_init(&fSmallDataLock, "ext2 inode small data");
	memset(&fNode, 0, sizeof(fNode));

	TRACE("Inode::Inode(): ext2_inode: %lu, disk inode: %" B_PRIu32
		"\n", sizeof(ext2_inode), fVolume->InodeSize());
	fNodeSize = sizeof(ext2_inode) > fVolume->InodeSize()
		? fVolume->InodeSize() : sizeof(ext2_inode);

	fInitStatus = UpdateNodeFromDisk();
	if (fInitStatus == B_OK) {
		fHasExtraAttributes = (fNodeSize == sizeof(ext2_inode)
			&& fNode.ExtraInodeSize() + EXT2_INODE_NORMAL_SIZE
				== sizeof(ext2_inode));

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The target of a symlink goes through the block cache.
		if (IsDirectory() || IsSymLink()) {
			TRACE("Inode::Inode(): Not creating the file cache\n");
			fInitStatus = B_OK;
		} else
			fInitStatus = CreateFileCache();
		// SPDX-SnippetEnd
	} else
		TRACE("Inode: Failed initialization\n");
}


Inode::Inode(Volume* volume)
	:
	fVolume(volume),
	fID(0),
	fCache(NULL),
	fMap(NULL),
	fUnlinked(false),
	fInitStatus(B_NO_INIT)
{
	rw_lock_init(&fLock, "ext2 inode");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_init(&fSizeLock, "ext2 file size");
	fOpenCount = 0;
	fSizeChanges = 1;
	fSyncedSizeChanges = 0;
	fCreationListener.fInode = this;
	fIsUncommitted = true;
	fIsAborted = false;
	fClearOnDisk = true;
	// SPDX-SnippetEnd
	recursive_lock_init(&fSmallDataLock, "ext2 inode small data");
	memset(&fNode, 0, sizeof(fNode));

	TRACE("Inode::Inode(): ext2_inode: %lu, disk inode: %" B_PRIu32 "\n",
		sizeof(ext2_inode), fVolume->InodeSize());
	fNodeSize = sizeof(ext2_inode) > fVolume->InodeSize()
		? fVolume->InodeSize() : sizeof(ext2_inode);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Create() sets the times right away. It gives the node the extra fields
	// under the same condition.
	fHasExtraAttributes = sizeof(ext2_inode) < fVolume->InodeSize();
	// SPDX-SnippetEnd
}


Inode::~Inode()
{
	TRACE("Inode destructor\n");

	DeleteFileCache();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fIsAborted)
		fVolume->RemoveAbortedInode(this);
	mutex_destroy(&fSizeLock);
	// SPDX-SnippetEnd

	TRACE("Inode destructor: Done\n");
}


status_t
Inode::InitCheck()
{
	return fInitStatus;
}


void
Inode::WriteLockInTransaction(Transaction& transaction)
{
	acquire_vnode(fVolume->FSVolume(), ID());

	TRACE("Inode::WriteLockInTransaction(): Locking\n");
	rw_lock_write_lock(&fLock);

	transaction.AddListener(this);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	As WriteLockInTransaction(), for a caller that has it locked already. */
void
Inode::StayLockedInTransaction(Transaction& transaction)
{
	acquire_vnode(fVolume->FSVolume(), ID());
	transaction.AddListener(this);
}


/*!	Somebody can have the vnode of a node that is just being made, by a number
	from before. Whoever opens it has to call this first: it waits until the
	transaction is over. From then on the node is complete, with its file cache,
	or there is no such file. The caller may not have a lock of the volume.
*/
status_t
Inode::WaitUntilMade()
{
	ReadLocker locker(fLock);
	return fIsAborted ? B_ENTRY_NOT_FOUND : B_OK;
}


/*!	For a node that was just published: when the \a transaction is aborted, there
	is no such file, so its vnode has to go as well.
*/
void
Inode::RemoveIfAborted(Transaction& transaction)
{
	acquire_vnode(fVolume->FSVolume(), ID());
	transaction.AddListener(&fCreationListener);
}


void
Inode::CreationListener::TransactionDone(bool success)
{
	if (success) {
		fInode->fIsUncommitted = false;
		return;
	}

	// Others can have the vnode already, and keep it for as long as they like.
	fInode->fIsAborted = true;
	fInode->fVolume->AddAbortedInode(fInode);

	// ext2_remove_vnode() leaves the disk alone, as this node is not deleted.
	remove_vnode(fInode->fVolume->FSVolume(), fInode->ID());
}


void
Inode::CreationListener::RemovedFromTransaction()
{
	put_vnode(fInode->fVolume->FSVolume(), fInode->ID());
}
// SPDX-SnippetEnd


status_t
Inode::WriteBack(Transaction& transaction)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The number is free on the disk, or belongs to another file by now. Every
	// change of a node ends here, and the error takes back the rest of it.
	if (fIsAborted)
		return B_ENTRY_NOT_FOUND;
	// SPDX-SnippetEnd

	off_t blockNum;

	status_t status = fVolume->GetInodeBlock(fID, blockNum);
	if (status != B_OK)
		return status;

 	if (Node().Size() > 0x7fffffffLL) {
		status = fVolume->ActivateLargeFiles(transaction);
		 if (status != B_OK)
			  return status;
	}

	CachedBlock cached(fVolume);
	uint8* inodeBlockData = cached.SetToWritable(transaction, blockNum);
	if (inodeBlockData == NULL)
		return B_IO_ERROR;

	TRACE("Inode::WriteBack(): Inode ID: %" B_PRIdINO ", inode block: %"
		B_PRIdOFF ", data: %p, index: %" B_PRIu32 ", inode size: %" B_PRIu32
		", node size: %" B_PRIu32 ", this: %p, node: %p\n",
		fID, blockNum, inodeBlockData, fVolume->InodeBlockIndex(fID),
		fVolume->InodeSize(), fNodeSize, this, &fNode);
	ext2_inode* inode = (ext2_inode*)(inodeBlockData +
			fVolume->InodeBlockIndex(fID) * fVolume->InodeSize());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fClearOnDisk) {
		// Behind what we know of a node there can still be the attributes of the
		// file that had it before. They would belong to this one now.
		memset(inode, 0, fVolume->InodeSize());
		fClearOnDisk = false;
	}
	// SPDX-SnippetEnd
	memcpy(inode, (uint8*)&fNode, fNodeSize);

	if (fVolume->HasMetaGroupChecksumFeature()) {
		uint32 checksum = _InodeChecksum(inode);
		inode->checksum = checksum & 0xffff;
		if (fNodeSize > EXT2_INODE_NORMAL_SIZE
			&& fNode.ExtraInodeSize() >= EXT2_EA_CHECKSUM_SIZE) {
			inode->checksum_high = checksum >> 16;
		}
	}
	TRACE("Inode::WriteBack() finished %" B_PRId32 "\n", Node().stream.direct[0]);

	return B_OK;
}


status_t
Inode::UpdateNodeFromDisk()
{
	off_t blockNum;

	status_t status = fVolume->GetInodeBlock(fID, blockNum);
	if (status != B_OK)
		return status;

	TRACE("inode %" B_PRIdINO " at block %" B_PRIdOFF "\n", fID, blockNum);

	CachedBlock cached(fVolume);
	const uint8* inodeBlock = cached.SetTo(blockNum);

	if (inodeBlock == NULL)
		return B_IO_ERROR;

	TRACE("Inode size: %" B_PRIu32 ", inode index: %" B_PRIu32 "\n",
		fVolume->InodeSize(), fVolume->InodeBlockIndex(fID));
	ext2_inode* inode = (ext2_inode*)(inodeBlock
		+ fVolume->InodeBlockIndex(fID) * fVolume->InodeSize());

	TRACE("Attempting to copy inode data from %p to %p, ext2_inode "
		"size: %" B_PRIu32 "\n", inode, &fNode, fNodeSize);

	memcpy(&fNode, inode, fNodeSize);

	if (fVolume->HasMetaGroupChecksumFeature()) {
		uint32 checksum = _InodeChecksum(inode);
		uint32 provided = fNode.checksum;
		if (fNodeSize > EXT2_INODE_NORMAL_SIZE
			&& fNode.ExtraInodeSize() >= EXT2_EA_CHECKSUM_SIZE) {
			provided |= ((uint32)fNode.checksum_high << 16);
		} else
			checksum &= 0xffff;
		if (provided != checksum) {
			ERROR("Inode::UpdateNodeFromDisk(%" B_PRIdOFF "): "
			"verification failed\n", blockNum);
			return B_BAD_DATA;
		}
	}

	uint32 numLinks = fNode.NumLinks();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A directory with 1 link has too many subdirectories to count them.
	fUnlinked = numLinks == 0;
	// SPDX-SnippetEnd

	return B_OK;
}


status_t
Inode::CheckPermissions(int accessMode) const
{
	// you never have write access to a read-only volume
	if ((accessMode & W_OK) != 0 && fVolume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	return check_access_permissions(accessMode, Mode(), (gid_t)fNode.GroupID(),
		(uid_t)fNode.UserID());
}


status_t
Inode::FindBlock(off_t offset, fsblock_t& block, uint32 *_count)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Its blocks are free again.
	if (fIsAborted)
		return B_ENTRY_NOT_FOUND;

	status_t status;
	if (Flags() & EXT2_INODE_EXTENTS) {
		ExtentStream stream(fVolume, this, &fNode.extent_stream, Size());
		status = stream.FindBlock(offset, block, _count);
	} else {
		DataStream stream(fVolume, &fNode.stream, Size());
		status = stream.FindBlock(offset, block, _count);
	}
	if (status != B_OK || block == 0)
		return status;

	const uint64 numBlocks = fVolume->NumBlocks();
	if (block >= numBlocks
		|| (_count != NULL && *_count > numBlocks - block)) {
		ERROR("Inode::FindBlock(): inode %" B_PRIdINO " has block %" B_PRIu64
			" for offset %" B_PRIdOFF ", the volume has %" B_PRIu64 "\n", fID,
			block, offset, numBlocks);
		return B_BAD_DATA;
	}
	// the journal is read and written through its own inode
	if (this != fVolume->JournalInode()
		&& fVolume->IsSystemBlock(block, _count != NULL ? *_count : 1)) {
		ERROR("Inode::FindBlock(): inode %" B_PRIdINO " has block %" B_PRIu64
			" for offset %" B_PRIdOFF ", which belongs to the file system\n",
			fID, block, offset);
		return B_BAD_DATA;
	}
	return B_OK;
	// SPDX-SnippetEnd
}


status_t
Inode::ReadAt(off_t pos, uint8* buffer, size_t* _length)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!HasFileCache())
		return B_BAD_VALUE;
	// SPDX-SnippetEnd

	return file_cache_read(FileCache(), pos, buffer, _length);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether there is a block to write to for every part of the file from the
	page of \a start up to the one of \a end. There is none in a hole, and in
	one that Linux only reserved, data would not be found again.
	The file cache writes whole pages, and a page can have several blocks.
	TODO: add the blocks, or mark them as written.
*/
static status_t
_check_blocks(Inode* inode, off_t start, off_t end)
{
	const uint32 blockSize = inode->GetVolume()->BlockSize();
	const uint32 unit = max_c(blockSize, (uint32)B_PAGE_SIZE);
	off_t offset = start - start % unit;
	end = min_c((end + unit - 1) / unit * unit, inode->Size());
	while (offset < end) {
		fsblock_t block;
		uint32 count = 1;
		status_t status = inode->FindBlock(offset, block, &count);
		if (status != B_OK)
			return status;
		if (block == 0)
			return B_NOT_SUPPORTED;
		offset += (off_t)count * blockSize;
	}
	return B_OK;
}
// SPDX-SnippetEnd


status_t
Inode::WriteAt(Transaction& transaction, off_t pos, const uint8* buffer,
	size_t* _length)
{
	TRACE("Inode::WriteAt(%" B_PRIdOFF ", %p, *(%p) = %" B_PRIuSIZE ")\n", pos,
		buffer, _length, *_length);
	ReadLocker readLocker(fLock);

	if (!HasFileCache())
		return B_BAD_VALUE;

	if (pos < 0)
		return B_BAD_VALUE;

	readLocker.Unlock();

	TRACE("Inode::WriteAt(): Starting transaction\n");
	transaction.Start(fVolume->GetJournal());

	WriteLocker writeLocker(fLock);

	TRACE("Inode::WriteAt(): Updating modification time\n");
	struct timespec timespec;
	_BigtimeToTimespec(real_time_clock_usecs(), &timespec);
	SetModificationTime(&timespec);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	SetChangeTime(&timespec);
	// SPDX-SnippetEnd

	// NOTE: Debugging info to find why sometimes resize doesn't happen
	size_t length = *_length;
#ifdef TRACE_EXT2
	off_t oldEnd = pos + length;
	TRACE("Inode::WriteAt(): Old calc for end? %x:%x\n",
		(int)(oldEnd >> 32), (int)(oldEnd & 0xFFFFFFFF));
#endif

	off_t end = pos + (off_t)length;
	off_t oldSize = Size();

	TRACE("Inode::WriteAt(): Old size: %" B_PRIdOFF ":%" B_PRIdOFF
		", new size: %" B_PRIdOFF ":%" B_PRIdOFF "\n",
		oldSize >> 32, oldSize & 0xFFFFFFFF,
		end >> 32, end & 0xFFFFFFFF);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = B_OK;
	if (pos < oldSize && length != 0)
		status = _check_blocks(this, pos, end);
	// (this writes the node back, with the new times)
	if (status == B_OK) {
		status = end > oldSize ? Resize(transaction, end)
			: WriteBack(transaction);
	}
	const bool grown = status == B_OK && end > oldSize;

	writeLocker.Unlock();

	// Without the zeros, the file would show what the disk held before.
	if (status == B_OK && oldSize < pos)
		status = FillGapWithZeros(oldSize, pos);

	// (length is 0 when only the size changes, with the pos parameter)
	if (status == B_OK && length != 0) {
		TRACE("Inode::WriteAt(): Performing write: %p, %" B_PRIdOFF ", %p, %"
			B_PRIuSIZE "\n", FileCache(), pos, buffer, *_length);
		status = file_cache_write(FileCache(), pos, buffer, _length);
	}

	// When it stopped early, the rest would show what the disk held as well.
	if (status == B_OK && grown && *_length < length) {
		writeLocker.Lock();
		status = Resize(transaction, max_c(oldSize, pos + (off_t)*_length));
		writeLocker.Unlock();
	}

	if (status != B_OK) {
		*_length = 0;
		if (grown)
			RestoreCacheSize(oldSize);
	}

	// The node gets its old contents back when the transaction is aborted.
	WriteLockInTransaction(transaction);
	// SPDX-SnippetEnd

	TRACE("Inode::WriteAt(): Done\n");

	return status;
}


status_t
Inode::FillGapWithZeros(off_t start, off_t end)
{
	TRACE("Inode::FileGapWithZeros(%" B_PRIdOFF " - %" B_PRIdOFF ")\n", start,
		end);

	while (start < end) {
		size_t size;

		if (end > start + 1024 * 1024 * 1024)
			size = 1024 * 1024 * 1024;
		else
			size = end - start;

		TRACE("Inode::FillGapWithZeros(): Calling file_cache_write(%p, NULL, "
			"%" B_PRIdOFF ", NULL, &(%" B_PRIuSIZE ") = %p)\n", fCache, start,
			size, &size);
		status_t status = file_cache_write(fCache, start, NULL, &size);
		if (status != B_OK)
			return status;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Nothing is written when the file was cut meanwhile: don't try that
		// forever.
		if (size == 0)
			return B_IO_ERROR;
		// SPDX-SnippetEnd

		start += size;
	}

	return B_OK;
}


status_t
Inode::Resize(Transaction& transaction, off_t size)
{
	TRACE("Inode::Resize() ID:%" B_PRIdINO " size: %" B_PRIdOFF "\n", ID(),
		size);
	if (size < 0)
		return B_BAD_VALUE;

	off_t oldSize = Size();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// It has its target where a file has its block numbers.
	if (IsSymLink() && oldSize > 0 && oldSize < EXT2_SHORT_SYMLINK_LENGTH)
		return B_BAD_VALUE;

	// An empty file can have blocks, too.
	if (size == oldSize && (size != 0 || (Flags() & EXT2_INODE_EXTENTS) == 0))
		return B_OK;

	if (size > oldSize && HasFileCache()) {
		// The rest of the last page gets zeros.
		status_t status = _check_blocks(this, oldSize, oldSize);
		if (status != B_OK)
			return status;
	}
	// SPDX-SnippetEnd

	TRACE("Inode::Resize(): old size: %" B_PRIdOFF ", new size: %" B_PRIdOFF
		"\n", oldSize, size);

	status_t status;
	if (size > oldSize) {
		status = _EnlargeDataStream(transaction, size);
	} else
		status = _ShrinkDataStream(transaction, size);

	TRACE("Inode::Resize(): Updating file map and cache\n");

	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// After an error the caller aborts the transaction, and that gives the node
	// its old contents back. The file cache and the map have to agree with that,
	// so they only change when nothing can go wrong here any more.
	status = WriteBack(transaction);
	if (status != B_OK)
		return status;

	atomic_add(&fSizeChanges, 1);
	// SPDX-SnippetEnd

	file_cache_set_size(FileCache(), size);
	file_map_set_size(Map(), size);

	TRACE("Inode::Resize(): Writing back inode changes. Size: %" B_PRIdOFF
		"\n", Size());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return B_OK;
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Waits until the page writer is done with the pages that Resize() took out of
	the file cache when it made the file shorter. ext2 has no io() hook, so the
	page writer writes the pages of a run one after the other, and it can come to
	such an old page after the file has grown again and got new data there.

	This is only for O_TRUNC in Create(), inside its transaction, which has locked
	the folder (it has no pages) and this inode. Every growth needs a transaction,
	so the file can't grow meanwhile. Writing a page needs fLock, so that is free
	during the wait. (The VFS always passes O_EXCL to ext2_create(), so only
	fs_shell gets there.) All others wait without a transaction: SizeLocker in
	kernel_interface.cpp.
*/
void
Inode::WaitForRemovedPages()
{
	if (!HasFileCache())
		return;

	rw_lock_write_unlock(&fLock);
	file_cache_wait_for_removed_pages(FileCache());
	rw_lock_write_lock(&fLock);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Takes back the size that Resize() gave the file cache and the map, because the
	transaction is going to be aborted. This has to come before that: afterwards
	another file can get the new blocks, and the page writer must not write there.
	The caller has the transaction and SizeLock(), but not fLock, which writing a
	page needs.
*/
void
Inode::RestoreCacheSize(off_t size)
{
	if (!HasFileCache())
		return;

	file_cache_set_size(FileCache(), size);
	file_map_set_size(Map(), size);
	file_cache_wait_for_removed_pages(FileCache());
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The content of the file changes now. The caller writes the node back. */
void
Inode::SetTimesOfNow()
{
	struct timespec now;
	_BigtimeToTimespec(real_time_clock_usecs(), &now);
	SetModificationTime(&now);
	SetChangeTime(&now);
}
// SPDX-SnippetEnd


status_t
Inode::InitDirectory(Transaction& transaction, Inode* parent)
{
	TRACE("Inode::InitDirectory()\n");
	uint32 blockSize = fVolume->BlockSize();

	status_t status = Resize(transaction, blockSize);
	if (status != B_OK)
		return status;

	fsblock_t blockNum;
	if (Flags() & EXT2_INODE_EXTENTS) {
		ExtentStream stream(fVolume, this, &fNode.extent_stream, Size());
		status = stream.FindBlock(0, blockNum);
	} else {
		DataStream stream(fVolume, &fNode.stream, Size());
		status = stream.FindBlock(0, blockNum);
	}
	if (status != B_OK)
		return status;

	CachedBlock cached(fVolume);
	uint8* block = cached.SetToWritable(transaction, blockNum, true);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (block == NULL)
		return B_IO_ERROR;
	// SPDX-SnippetEnd

	HTreeRoot* root = (HTreeRoot*)block;
	root->dot.inode_id = fID;
	root->dot.entry_length = 12;
	root->dot.name_length = 1;
	root->dot.file_type = EXT2_TYPE_DIRECTORY;
	root->dot_entry_name[0] = '.';

	root->dotdot.inode_id = parent == NULL ? fID : parent->ID();
	uint32 dotdotlength = blockSize - 12;
	if (fVolume->HasMetaGroupChecksumFeature())
		dotdotlength -= sizeof(ext2_dir_entry_tail);
	root->dotdot.entry_length = dotdotlength;
	root->dotdot.name_length = 2;
	root->dotdot.file_type = EXT2_TYPE_DIRECTORY;
	root->dotdot_entry_name[0] = '.';
	root->dotdot_entry_name[1] = '.';

	parent->IncrementNumLinks(transaction);

	SetDirEntryChecksum((uint8*)root);

	return parent->WriteBack(transaction);
}


status_t
Inode::Unlink(Transaction& transaction)
{
	uint32 numLinks = fNode.NumLinks();
	TRACE("Inode::Unlink(): Current links: %" B_PRIu32 "\n", numLinks);

	if (numLinks == 0) {
		ERROR("Inode::Unlink(): no links\n");
		return B_BAD_VALUE;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A directory has one name. It goes with it, also when an earlier error left
	// its link count too high.
	if (IsDirectory() || numLinks == 1) {
		fUnlinked = true;

		fNode.num_links = 0;

		status_t status = remove_vnode(fVolume->FSVolume(), fID);
		if (status != B_OK)
			return status;
	} else
		fNode.SetNumLinks(--numLinks);
	// SPDX-SnippetEnd

	return WriteBack(transaction);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The number of the block with the extended attributes, 0 if there is none. */
uint64
Inode::AttributesBlock() const
{
	uint64 block = fNode.ExtendedAttributesBlock();
	if (fVolume->Has64bitFeature()) {
		block |= (uint64)B_LENDIAN_TO_HOST_INT16(fNode.file_access_control_high)
			<< 32;
	}
	return block;
}


/*!	Gives up the block with the extended attributes, for a node that is about to
	be freed. On Linux, files with the same attributes can share one.
	When it can't be read or is damaged, it is only lost: the file still goes.
*/
status_t
Inode::FreeAttributesBlock(Transaction& transaction)
{
	const uint64 block = AttributesBlock();
	if (block == 0)
		return B_OK;

	fNode.SetExtendedAttributesBlock(0);
	fNode.file_access_control_high = 0;

	CachedBlock cached(fVolume);
	const ext2_xattr_header* header = block < (uint64)fVolume->NumBlocks()
			&& !fVolume->IsSystemBlock(block)
		? (const ext2_xattr_header*)cached.SetTo(block) : NULL;
	if (header == NULL || !header->IsValid() || header->refcount == 0) {
		ERROR("Inode::FreeAttributesBlock(): inode %" B_PRIdINO " has block %"
			B_PRIu64 ", which has no attributes\n", fID, block);
		return B_OK;
	}

	const uint32 references = B_LENDIAN_TO_HOST_INT32(header->refcount);
	if (references == 1) {
		cached.Unset();
		return fVolume->FreeBlocks(transaction, block, 1);
	}

	uint8* data = cached.SetToWritable(transaction, block);
	if (data == NULL)
		return B_IO_ERROR;

	ext2_xattr_header* shared = (ext2_xattr_header*)data;
	shared->refcount = B_HOST_TO_LENDIAN_INT32(references - 1);
	if (fVolume->HasMetaGroupChecksumFeature()) {
		shared->checksum = 0;
		const uint64 number = B_HOST_TO_LENDIAN_INT64(block);
		uint32 checksum = calculate_crc32c(fVolume->ChecksumSeed(),
			(const uint8*)&number, sizeof(number));
		checksum = calculate_crc32c(checksum, data, fVolume->BlockSize());
		shared->checksum = B_HOST_TO_LENDIAN_INT32(checksum);
	}
	return B_OK;
}
// SPDX-SnippetEnd


/*static*/ status_t
Inode::Create(Transaction& transaction, Inode* parent, const char* name,
	int32 mode, int openMode, uint8 type, bool* _created, ino_t* _id,
	Inode** _inode, fs_vnode_ops* vnodeOps, uint32 publishFlags)
{
	TRACE("Inode::Create()\n");
	Volume* volume = transaction.GetVolume();

	DirectoryIterator* entries = NULL;
	ObjectDeleter<DirectoryIterator> entriesDeleter;

	if (parent != NULL) {
		parent->WriteLockInTransaction(transaction);

		// don't create anything in removed directories
		bool removed;
		if (get_vnode_removed(volume->FSVolume(), parent->ID(), &removed)
				== B_OK && removed) {
			return B_ENTRY_NOT_FOUND;
		}

		TRACE("Inode::Create(): Looking up entry destination\n");
		HTree htree(volume, parent);

		status_t status = htree.Lookup(name, &entries);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status == B_ENTRY_NOT_FOUND) {
			// Every folder has a block, for "." and "..": this one is damaged.
			ERROR("Inode::Create(): folder %" B_PRIdINO " has no entries\n",
				parent->ID());
			return B_BAD_DATA;
		}
		// SPDX-SnippetEnd
		if (status != B_OK)
			return status;
		entriesDeleter.SetTo(entries);

		TRACE("Inode::Create(): Looking up to see if file already exists\n");
		ino_t entryID;

		status = entries->FindEntry(name, &entryID);
		if (status == B_OK) {
			// File already exists
			TRACE("Inode::Create(): File already exists\n");
			if (S_ISDIR(mode) || S_ISLNK(mode) || (openMode & O_EXCL) != 0)
				return B_FILE_EXISTS;

			Vnode vnode(volume, entryID);
			Inode* inode;

			status = vnode.Get(&inode);
			if (status != B_OK) {
				TRACE("Inode::Create() Failed to get the inode from the "
					"vnode\n");
				return B_ENTRY_NOT_FOUND;
			}

			if (inode->IsDirectory() && (openMode & O_RWMASK) != O_RDONLY)
				return B_IS_A_DIRECTORY;

			if (inode->CheckPermissions(open_mode_to_access(openMode)) != B_OK)
				return B_NOT_ALLOWED;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if ((openMode & O_TRUNC) != 0 && !inode->IsFile())
				return B_BAD_VALUE;
			// SPDX-SnippetEnd

			if ((openMode & O_TRUNC) != 0) {
				// Truncate requested
				TRACE("Inode::Create(): Truncating file\n");
				inode->WriteLockInTransaction(transaction);

				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				inode->SetTimesOfNow();
				// SPDX-SnippetEnd
				status = inode->Resize(transaction, 0);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// Also after an error: the pages can be gone already.
				inode->WaitForRemovedPages();
				// SPDX-SnippetEnd
				if (status != B_OK)
					return status;
			}

			if (_created != NULL)
				*_created = false;
			if (_id != NULL)
				*_id = inode->ID();
			if (_inode != NULL)
				*_inode = inode;

			if (_id != NULL || _inode != NULL)
				vnode.Keep();

			TRACE("Inode::Create(): Done opening file\n");
			return B_OK;
		/*} else if ((mode & S_ATTR_DIR) == 0) {
			TRACE("Inode::Create(): (mode & S_ATTR_DIR) == 0\n");
			return B_BAD_VALUE;*/
		} else if ((openMode & O_DIRECTORY) != 0) {
			TRACE("Inode::Create(): (openMode & O_DIRECTORY) != 0\n");
			return B_ENTRY_NOT_FOUND;
		}
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The folder could not be read, so the name may be there.
		if (status != B_ENTRY_NOT_FOUND)
			return status;
		// SPDX-SnippetEnd

		// Return to initial position
		TRACE("Inode::Create(): Restarting iterator\n");
		entries->Restart();
	}

	status_t status;
	if (parent != NULL) {
		status = parent->CheckPermissions(W_OK);
		if (status != B_OK)
			return status;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (parent != NULL && S_ISDIR(mode) && !parent->IsIndexed()
		&& parent->Node().NumLinks() >= EXT2_INODE_MAX_LINKS) {
		return EMLINK;
	}
	// SPDX-SnippetEnd

	TRACE("Inode::Create(): Allocating inode\n");
	ino_t id;
	status = volume->AllocateInode(transaction, parent, mode, id);
	if (status != B_OK) {
		ERROR("Inode::Create(): AllocateInode() failed\n");
		return status;
	}

	if (entries != NULL) {
		size_t nameLength = strlen(name);
		status = entries->AddEntry(transaction, name, nameLength, id, type);
		if (status != B_OK) {
			ERROR("Inode::Create(): AddEntry() failed\n");
			return status;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		parent->SetTimesOfNow();
		status = parent->WriteBack(transaction);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
	}

	TRACE("Inode::Create(): Creating inode\n");
	Inode* inode = new(std::nothrow) Inode(volume);
	if (inode == NULL)
		return B_NO_MEMORY;

	TRACE("Inode::Create(): Getting node structure\n");
	ext2_inode& node = inode->Node();
	TRACE("Inode::Create(): Initializing inode data\n");
	memset(&node, 0, sizeof(ext2_inode));
	node.SetMode(mode);
	node.SetUserID(geteuid());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Issue #5085: the group of the program that makes the node, as on
	// Linux. Only a folder with the set-group-ID bit hands its own group
	// on, and a folder made in it gets that bit too.
	gid_t group = getegid();
	if (parent != NULL && (parent->Mode() & S_ISGID) != 0) {
		group = parent->Node().GroupID();
		if (S_ISDIR(mode))
			node.SetMode(mode | S_ISGID);
	}
	node.SetGroupID(group);
// SPDX-SnippetEnd
	node.SetNumLinks(inode->IsDirectory() ? 2 : 1);
	TRACE("Inode::Create(): Updating time\n");
	struct timespec timespec;
	_BigtimeToTimespec(real_time_clock_usecs(), &timespec);
	inode->SetAccessTime(&timespec);
	inode->SetCreationTime(&timespec);
	inode->SetModificationTime(&timespec);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inode->SetChangeTime(&timespec);
	// SPDX-SnippetEnd
	if (parent != NULL)
		node.SetFlags(parent->Flags() & EXT2_INODE_INHERITED);
	if (volume->HasExtentsFeature()
		&& (inode->IsDirectory() || inode->IsFile())) {
		node.SetFlag(EXT2_INODE_EXTENTS);
		ExtentStream stream(volume, inode, &node.extent_stream, 0);
		stream.Init();
		ASSERT(stream.Check());
	}

	if (sizeof(ext2_inode) < volume->InodeSize())
		node.SetExtraInodeSize(sizeof(ext2_inode) - EXT2_INODE_NORMAL_SIZE);

	TRACE("Inode::Create(): Updating ID\n");
	inode->fID = id;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Before anything of the node is written. Somebody can still have this number
	// from the file that had it before: get_vnode() must find this vnode, or a
	// node without links on the disk. It must never read a file that is only half
	// made. (Not new_vnode(), which panics when there is a vnode with that number.
	// On a damaged volume that can be an open file whose number is marked as free.
	// InodeAllocator refuses the number of a file that has links. One without is
	// left, and for that publish_vnode() just fails.)
	TRACE("Inode::Create(): Creating vnode\n");
	Vnode vnode;
	// Locked first, so that nobody can look into it before it is complete.
	rw_lock_write_lock(inode->Lock());
	status = vnode.Publish(transaction, inode, vnodeOps, publishFlags);
	if (status != B_OK) {
		rw_lock_write_unlock(inode->Lock());
		delete inode;
		return status;
	}
	inode->StayLockedInTransaction(transaction);

	if (inode->IsDirectory()) {
		TRACE("Inode::Create(): Initializing directory\n");
		status = inode->InitDirectory(transaction, parent);
		if (status != B_OK) {
			ERROR("Inode::Create(): InitDirectory() failed\n");
			return status;
		}
	}
	// SPDX-SnippetEnd

	// TODO: Maybe it can be better
	/*if (volume->HasExtendedAttributes()) {
		TRACE("Inode::Create(): Initializing extended attributes\n");
		uint32 blockGroup = 0;
		uint32 pos = 0;
		uint32 allocated;

		status = volume->AllocateBlocks(transaction, 1, 1, blockGroup, pos,
			allocated);
		if (status != B_OK)
			return status;

		// Clear the new block
		uint32 blockNum = volume->FirstDataBlock() + pos +
			volume->BlocksPerGroup() * blockGroup;
		CachedBlock cached(volume);
		cached.SetToWritable(transaction, blockNum, true);

		node.SetExtendedAttributesBlock(blockNum);
	}*/

	TRACE("Inode::Create(): Saving inode\n");
	status = inode->WriteBack(transaction);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status != B_OK)
		return status;

	if (!inode->IsSymLink() && !inode->IsDirectory()) {
		status = inode->CreateFileCache();
		if (status != B_OK)
			return status;
	}
	// SPDX-SnippetEnd

	if (_created)
		*_created = true;
	if (_id != NULL)
		*_id = id;
	if (_inode != NULL)
		*_inode = inode;

	if (_id != NULL || _inode != NULL)
		vnode.Keep();

	TRACE("Inode::Create(): Deleting entries iterator\n");
	DirectoryIterator* iterator = entriesDeleter.Detach();
	TRACE("Inode::Create(): Entries iterator: %p\n", entries);
	delete iterator;
	TRACE("Inode::Create(): Done\n");

	return B_OK;
}


status_t
Inode::CreateFileCache()
{
	TRACE("Inode::CreateFileCache()\n");

	if (fCache != NULL)
		return B_OK;

	TRACE("Inode::CreateFileCache(): Creating file cache: %" B_PRIu32 ", %"
		B_PRIdINO ", %" B_PRIdOFF "\n", fVolume->ID(), ID(), Size());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The map comes first: the VFS keeps its own reference to a cache once it
	// is created. Others may only see the two together.
	void* map = file_map_create(fVolume->ID(), ID(), Size());
	if (map == NULL) {
		ERROR("Inode::CreateFileCache(): Failed to create file map\n");
		return B_ERROR;
	}

	void* cache = file_cache_create(fVolume->ID(), ID(), Size());
	if (cache == NULL) {
		ERROR("Inode::CreateFileCache(): Failed to create file cache\n");
		file_map_delete(map);
		return B_ERROR;
	}
	fMap = map;
	fCache = cache;
	// SPDX-SnippetEnd

	TRACE("Inode::CreateFileCache(): Done\n");

	return B_OK;
}


void
Inode::DeleteFileCache()
{
	TRACE("Inode::DeleteFileCache()\n");

	if (fCache == NULL)
		return;

	file_cache_delete(fCache);
	file_map_delete(fMap);

	fCache = NULL;
	fMap = NULL;
}


status_t
Inode::EnableFileCache()
{
	if (fCache == NULL)
		return B_BAD_VALUE;

	file_cache_enable(fCache);
	return B_OK;
}


status_t
Inode::DisableFileCache()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A folder has none, and can be opened with O_NOCACHE as well.
	if (!HasFileCache())
		return B_OK;
	// SPDX-SnippetEnd

	status_t error = file_cache_disable(fCache);
	if (error != B_OK)
		return error;

	return B_OK;
}


status_t
Inode::Sync()
{
	if (HasFileCache())
		return file_cache_sync(fCache);

	return B_OK;
}


void
Inode::TransactionDone(bool success)
{
	if (!success) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A new node has nothing on the disk to go back to, and its vnode is
		// about to go.
		if (fIsUncommitted)
			return;

		// Revert any changes to the inode
		const bool wasUnlinked = fUnlinked;
		if (UpdateNodeFromDisk() != B_OK)
			panic("Failed to reload inode from disk!\n");
		else if (wasUnlinked && !fUnlinked) {
			// Unlink() was undone, so the node has to stay.
			unremove_vnode(fVolume->FSVolume(), fID);
		}
		// SPDX-SnippetEnd
	}
}


void
Inode::RemovedFromTransaction()
{
	TRACE("Inode::RemovedFromTransaction(): Unlocking\n");
	rw_lock_write_unlock(&fLock);

	put_vnode(fVolume->FSVolume(), ID());
}


status_t
Inode::_EnlargeDataStream(Transaction& transaction, off_t size)
{
	if (size < 0)
		return B_BAD_VALUE;

	TRACE("Inode::_EnlargeDataStream()\n");

	uint32 blockSize = fVolume->BlockSize();
	off_t oldSize = Size();
	off_t maxSize = oldSize;
	if (maxSize % blockSize != 0)
		maxSize += blockSize - maxSize % blockSize;

	if (size <= maxSize) {
		// No need to allocate more blocks
		TRACE("Inode::_EnlargeDataStream(): No need to allocate more blocks\n");
		TRACE("Inode::_EnlargeDataStream(): Setting size to %" B_PRIdOFF "\n",
			size);
		fNode.SetSize(size);
		return B_OK;
	}

	off_t end = size == 0 ? 0 : (size - 1) / fVolume->BlockSize() + 1;
	if (Flags() & EXT2_INODE_EXTENTS) {
		ExtentStream stream(fVolume, this, &fNode.extent_stream, Size());
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t status = stream.Enlarge(transaction, end);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
		ASSERT(stream.Check());
	} else {
		DataStream stream(fVolume, &fNode.stream, oldSize);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t status = stream.Enlarge(transaction, end);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
	}
	TRACE("Inode::_EnlargeDataStream(): Setting size to %" B_PRIdOFF "\n",
		size);
	fNode.SetSize(size);
	TRACE("Inode::_EnlargeDataStream(): Setting allocated block count to %"
		B_PRIdOFF "\n", end);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// "end" is now the number of new blocks, with those for extents or indirect
	// blocks.
	return _SetNumBlocks(NumBlocks() + end * (fVolume->BlockSize() / 512));
	// SPDX-SnippetEnd
}


status_t
Inode::_ShrinkDataStream(Transaction& transaction, off_t size)
{
	TRACE("Inode::_ShrinkDataStream()\n");

	if (size < 0)
		return B_BAD_VALUE;

	uint32 blockSize = fVolume->BlockSize();
	off_t oldSize = Size();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const off_t oldEnd = (oldSize + blockSize - 1) / blockSize;

	// (an empty file can have blocks that Linux reserved)
	if (size != 0 && (size + blockSize - 1) / blockSize >= oldEnd) {
		// No need to free more blocks
		TRACE("Inode::_ShrinkDataStream(): No need to free more blocks\n");
		TRACE("Inode::_ShrinkDataStream(): Setting size to %" B_PRIdOFF "\n",
			size);
		fNode.SetSize(size);
		return B_OK;
	}
	// SPDX-SnippetEnd

	off_t end = size == 0 ? 0 : (size - 1) / fVolume->BlockSize() + 1;
	if (Flags() & EXT2_INODE_EXTENTS) {
		ExtentStream stream(fVolume, this, &fNode.extent_stream, Size());
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t status = stream.Shrink(transaction, end);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
		ASSERT(stream.Check());
	} else {
		DataStream stream(fVolume, &fNode.stream, oldSize);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t status = stream.Shrink(transaction, end);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
	}

	fNode.SetSize(size);
	TRACE("Inode::_ShrinkDataStream(): Setting allocated block count to %"
		B_PRIdOFF "\n", end);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// "end" is now the number of blocks that were freed. The old count can be
	// too small: earlier versions of this driver stored it wrong.
	const uint64 freed = end * (fVolume->BlockSize() / 512);
	const uint64 numBlocks = NumBlocks();
	return _SetNumBlocks(numBlocks > freed ? numBlocks - freed : 0);
	// SPDX-SnippetEnd
}


uint64
Inode::NumBlocks()
{
	if (fVolume->HugeFiles()) {
		if (fNode.Flags() & EXT2_INODE_HUGE_FILE)
			return fNode.NumBlocks64() * (fVolume->BlockSize() / 512);
		else
			return fNode.NumBlocks64();
	} else
		return fNode.NumBlocks();
}


status_t
Inode::_SetNumBlocks(uint64 numBlocks)
{
	if (numBlocks <= 0xffffffff) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// With huge files there are more bits, which can still be set.
		if (fVolume->HugeFiles())
			fNode.SetNumBlocks64(numBlocks);
		else
			fNode.SetNumBlocks(numBlocks);
		// SPDX-SnippetEnd
		fNode.ClearFlag(EXT2_INODE_HUGE_FILE);
		return B_OK;
	}
	if (!fVolume->HugeFiles())
		return E2BIG;

	if (numBlocks > 0xffffffffffffULL) {
		fNode.SetFlag(EXT2_INODE_HUGE_FILE);
		numBlocks /= (fVolume->BlockSize() / 512);
	} else
		fNode.ClearFlag(EXT2_INODE_HUGE_FILE);

	fNode.SetNumBlocks64(numBlocks);
	return B_OK;
}


void
Inode::IncrementNumLinks(Transaction& transaction)
{
	fNode.SetNumLinks(fNode.NumLinks() + 1);
	if (IsIndexed() && (fNode.NumLinks() >= EXT2_INODE_MAX_LINKS
		|| fNode.NumLinks() == 2)) {
		fNode.SetNumLinks(1);
		fVolume->ActivateDirNLink(transaction);
	}
}


uint32
Inode::_InodeChecksum(ext2_inode* inode)
{
	size_t offset = offsetof(ext2_inode, checksum);
	uint32 number = fID;
	uint32 checksum = calculate_crc32c(fVolume->ChecksumSeed(),
		(uint8*)&number, sizeof(number));
	uint32 gen = fNode.generation;
	checksum = calculate_crc32c(checksum, (uint8*)&gen, sizeof(gen));
	checksum = calculate_crc32c(checksum, (uint8*)inode, offset);
	uint16 dummy = 0;
	checksum = calculate_crc32c(checksum, (uint8*)&dummy, sizeof(dummy));
	offset += sizeof(dummy);
	checksum = calculate_crc32c(checksum, (uint8*)inode + offset,
		EXT2_INODE_NORMAL_SIZE - offset);
	if (fNodeSize > EXT2_INODE_NORMAL_SIZE) {
		offset = offsetof(ext2_inode, checksum_high);
		checksum = calculate_crc32c(checksum, (uint8*)inode
			+ EXT2_INODE_NORMAL_SIZE, offset - EXT2_INODE_NORMAL_SIZE);
		if (fNode.ExtraInodeSize() >= EXT2_EA_CHECKSUM_SIZE) {
			checksum = calculate_crc32c(checksum, (uint8*)&dummy,
				sizeof(dummy));
			offset += sizeof(dummy);
		}
		checksum = calculate_crc32c(checksum, (uint8*)inode + offset,
			fVolume->InodeSize() - offset);
	}
	return checksum;
}


ext2_dir_entry_tail*
Inode::_DirEntryTail(uint8* block) const
{
	return (ext2_dir_entry_tail*)(block + fVolume->BlockSize()
		- sizeof(ext2_dir_entry_tail));
}


uint32
Inode::_DirEntryChecksum(uint8* block, uint32 id, uint32 gen) const
{
	uint32 number = id;
	uint32 checksum = calculate_crc32c(fVolume->ChecksumSeed(),
		(uint8*)&number, sizeof(number));
	checksum = calculate_crc32c(checksum, (uint8*)&gen, sizeof(gen));
	checksum = calculate_crc32c(checksum, block,
		fVolume->BlockSize() - sizeof(ext2_dir_entry_tail));
	return checksum;
}


void
Inode::SetDirEntryChecksum(uint8* block, uint32 id, uint32 gen)
{
	if (fVolume->HasMetaGroupChecksumFeature()) {
		ext2_dir_entry_tail* tail = _DirEntryTail(block);
		tail->zero1 = 0;
		tail->twelve = 12;
		tail->zero2 = 0;
		tail->hexade = 0xde;
		tail->checksum = _DirEntryChecksum(block, id, gen);
	}
}


void
Inode::SetDirEntryChecksum(uint8* block)
{
	SetDirEntryChecksum(block, fID, fNode.generation);
}


uint32
Inode::_ExtentLength(ext2_extent_stream* stream) const
{
	return sizeof(struct ext2_extent_header)
		+ stream->extent_header.MaxEntries()
			* sizeof(struct ext2_extent_entry);
}


uint32
Inode::_ExtentChecksum(ext2_extent_stream* stream) const
{
	uint32 number = fID;
	uint32 checksum = calculate_crc32c(fVolume->ChecksumSeed(),
		(uint8*)&number, sizeof(number));
	checksum = calculate_crc32c(checksum, (uint8*)&fNode.generation,
		sizeof(fNode.generation));
	checksum = calculate_crc32c(checksum, (uint8*)stream,
		_ExtentLength(stream));
	return checksum;
}


void
Inode::SetExtentChecksum(ext2_extent_stream* stream)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The root is in the inode, and in its checksum. It has none of its own: what
	// follows it is the generation, which all other checksums depend on.
	if (stream == &fNode.extent_stream)
		return;
	// SPDX-SnippetEnd

	if (fVolume->HasMetaGroupChecksumFeature()) {
		uint32 checksum = _ExtentChecksum(stream);
		struct ext2_extent_tail *tail = (struct ext2_extent_tail *)
			((uint8*)stream + _ExtentLength(stream));
		tail->checksum = checksum;
	}
}


bool
Inode::VerifyExtentChecksum(ext2_extent_stream* stream)
{
	if (fVolume->HasMetaGroupChecksumFeature()) {
		uint32 checksum = _ExtentChecksum(stream);
		struct ext2_extent_tail *tail = (struct ext2_extent_tail *)
			((uint8*)stream + _ExtentLength(stream));
		return tail->checksum == checksum;
	}
	return true;
}

