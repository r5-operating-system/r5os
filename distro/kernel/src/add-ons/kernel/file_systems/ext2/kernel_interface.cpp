/*
 * Copyright 2010, Jérôme Duval, korli@users.berlios.de.
 * Copyright 2008, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */


#include <algorithm>
#include <dirent.h>
#include <sys/ioctl.h>
#include <util/kernel_cpp.h>
#include <string.h>

#include <AutoDeleter.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <file_cache.h>
// SPDX-SnippetEnd
#include <fs_cache.h>
#include <fs_info.h>
#include <io_requests.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <kernel.h>
// SPDX-SnippetEnd
#include <NodeMonitor.h>
#include <util/AutoLock.h>

#include "Attribute.h"
#include "CachedBlock.h"
#include "DirectoryIterator.h"
#include "ext2.h"
#include "HTree.h"
#include "Inode.h"
#include "Journal.h"
#include "Utility.h"


//#define TRACE_EXT2
#ifdef TRACE_EXT2
#	define TRACE(x...) dprintf("\33[34mext2:\33[0m " x)
#else
#	define TRACE(x...) ;
#endif
#define ERROR(x...) dprintf("\33[34mext2:\33[0m " x)


#define EXT2_IO_SIZE	65536


struct identify_cookie {
	ext2_super_block super_block;
};


//	#pragma mark - Scanning


static float
ext2_identify_partition(int fd, partition_data *partition, void **_cookie)
{
	STATIC_ASSERT(sizeof(struct ext2_super_block) == 1024);
	STATIC_ASSERT(sizeof(struct ext2_block_group) == 64);

	ext2_super_block superBlock;
	status_t status = Volume::Identify(fd, &superBlock);
	if (status != B_OK)
		return -1;

	identify_cookie *cookie = new identify_cookie;
	memcpy(&cookie->super_block, &superBlock, sizeof(ext2_super_block));

	*_cookie = cookie;
	return 0.8f;
}


static status_t
ext2_scan_partition(int fd, partition_data *partition, void *_cookie)
{
	identify_cookie *cookie = (identify_cookie *)_cookie;

	partition->status = B_PARTITION_VALID;
	partition->flags |= B_PARTITION_FILE_SYSTEM;
	partition->content_size = cookie->super_block.NumBlocks(
		(cookie->super_block.CompatibleFeatures()
			& EXT2_INCOMPATIBLE_FEATURE_64BIT) != 0)
			<< cookie->super_block.BlockShift();
	partition->block_size = 1UL << cookie->super_block.BlockShift();
	partition->content_name = strdup(cookie->super_block.name);
	if (partition->content_name == NULL)
		return B_NO_MEMORY;

	return B_OK;
}


static void
ext2_free_identify_partition_cookie(partition_data* partition, void* _cookie)
{
	delete (identify_cookie*)_cookie;
}


//	#pragma mark -


static status_t
ext2_mount(fs_volume* _volume, const char* device, uint32 flags,
	const char* args, ino_t* _rootID)
{
	Volume* volume = new(std::nothrow) Volume(_volume);
	if (volume == NULL)
		return B_NO_MEMORY;

	// TODO: this is a bit hacky: we can't use publish_vnode() to publish
	// the root node, or else its file cache cannot be created (we could
	// create it later, though). Therefore we're using get_vnode() in Mount(),
	// but that requires us to export our volume data before calling it.
	_volume->private_volume = volume;
	_volume->ops = &gExt2VolumeOps;

	status_t status = volume->Mount(device, flags);
	if (status != B_OK) {
		ERROR("Failed mounting the volume. Error: %s\n", strerror(status));
		delete volume;
		return status;
	}

	*_rootID = volume->RootNode()->ID();
	return B_OK;
}


static status_t
ext2_unmount(fs_volume *_volume)
{
	Volume* volume = (Volume *)_volume->private_volume;

	status_t status = volume->Unmount();
	delete volume;

	return status;
}


static status_t
ext2_read_fs_info(fs_volume* _volume, struct fs_info* info)
{
	Volume* volume = (Volume*)_volume->private_volume;

	// File system flags
	info->flags = B_FS_IS_PERSISTENT | B_FS_HAS_ATTR
		| (volume->IsReadOnly() ? B_FS_IS_READONLY : 0);
	info->io_size = EXT2_IO_SIZE;
	info->block_size = volume->BlockSize();
	info->total_blocks = volume->NumBlocks();
	info->free_blocks = volume->NumFreeBlocks();

	// Volume name
	strlcpy(info->volume_name, volume->Name(), sizeof(info->volume_name));

	// File system name
	if (volume->HasExtentsFeature())
		strlcpy(info->fsh_name, "ext4", sizeof(info->fsh_name));
	else if (volume->HasJournalFeature())
		strlcpy(info->fsh_name, "ext3", sizeof(info->fsh_name));
	else
		strlcpy(info->fsh_name, "ext2", sizeof(info->fsh_name));

	return B_OK;
}


static status_t
ext2_write_fs_info(fs_volume* _volume, const struct fs_info* info, uint32 mask)
{
	Volume* volume = (Volume*)_volume->private_volume;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	status_t status = B_BAD_VALUE;

	if (mask & FS_WRITE_FSINFO_NAME) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The lock of the journal is enough: whoever changes the super block has
		// it. A transaction takes that of the volume after it, and also at its
		// end, when it is aborted.
		Transaction transaction(volume->GetJournal());
		volume->SetName(info->volume_name);
		status = volume->WriteSuperBlock(transaction);
		if (status == B_OK)
			status = transaction.Done();
		// SPDX-SnippetEnd
	}
	return status;
}


static status_t
ext2_sync(fs_volume* _volume)
{
	Volume* volume = (Volume*)_volume->private_volume;
	return volume->Sync();
}


//	#pragma mark -


static status_t
ext2_get_vnode(fs_volume* _volume, ino_t id, fs_vnode* _node, int* _type,
	uint32* _flags, bool reenter)
{
	Volume* volume = (Volume*)_volume->private_volume;

	if (id < 2 || id > volume->NumInodes()) {
		ERROR("invalid inode id %" B_PRIdINO " requested!\n", id);
		return B_BAD_VALUE;
	}

	Inode* inode = new(std::nothrow) Inode(volume, id);
	if (inode == NULL)
		return B_NO_MEMORY;

	status_t status = inode->InitCheck();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// It was removed after somebody found its name. A new file can get the
	// number any moment.
	if (status == B_OK && inode->IsDeleted())
		status = B_ENTRY_NOT_FOUND;
	// SPDX-SnippetEnd
	if (status != B_OK)
		delete inode;

	if (status == B_OK) {
		_node->private_node = inode;
		_node->ops = &gExt2VnodeOps;
		*_type = inode->Mode();
		*_flags = 0;
	} else
		ERROR("get_vnode: InitCheck() failed. Error: %s\n", strerror(status));

	return status;
}


static status_t
ext2_put_vnode(fs_volume* _volume, fs_vnode* _node, bool reenter)
{
	delete (Inode*)_node->private_node;
	return B_OK;
}


static status_t
ext2_remove_vnode(fs_volume* _volume, fs_vnode* _node, bool reenter)
{
	TRACE("ext2_remove_vnode()\n");
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;
	ObjectDeleter<Inode> inodeDeleter(inode);

	if (!inode->IsDeleted())
		return B_OK;

	TRACE("ext2_remove_vnode(): Starting transaction\n");
	Transaction transaction(volume->GetJournal());

	if (!inode->IsSymLink() || inode->Size() >= EXT2_SHORT_SYMLINK_LENGTH) {
		TRACE("ext2_remove_vnode(): Truncating\n");
		status_t status = inode->Resize(transaction, 0);
		if (status != B_OK)
			return status;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = inode->FreeAttributesBlock(transaction);
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	TRACE("ext2_remove_vnode(): Setting deletion time\n");
	inode->Node().SetDeletionTime(real_time_clock());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = inode->WriteBack(transaction);
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	TRACE("ext2_remove_vnode(): Freeing inode\n");
	status = volume->FreeInode(transaction, inode->ID(), inode->IsDirectory());

	// TODO: When Transaction::Done() fails, do we have to re-add the vnode?
	if (status == B_OK)
		status = transaction.Done();

	return status;
}


static bool
ext2_can_page(fs_volume* _volume, fs_vnode* _node, void*)
{
	return true;
}


static status_t
ext2_read_pages(fs_volume* _volume, fs_vnode* _node, void*,
	off_t pos, const iovec* vecs, size_t count, size_t* _numBytes)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	rw_lock_read_lock(inode->Lock());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (with the lock: the file can be just being made)
	if (!inode->HasFileCache()) {
		rw_lock_read_unlock(inode->Lock());
		return B_BAD_VALUE;
	}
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
		status = read_file_io_vec_pages(volume->Device(), fileVecs,
			fileVecCount, vecs, count, &vecIndex, &vecOffset, &bytes);
		if (status != B_OK || !bufferOverflow)
			break;

		pos += bytes;
		bytesLeft -= bytes;
	}

	rw_lock_read_unlock(inode->Lock());

	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Writes zeros behind the end of the file, up to the end of its last block.
	Otherwise that part keeps what another file had there. The inode has to be
	locked.
*/
static status_t
clear_end_of_last_block(Volume* volume, Inode* inode)
{
	const off_t size = inode->Size();
	size_t left = -size & (volume->BlockSize() - 1);
	if (size == 0 || left == 0)
		return B_OK;

	file_io_vec last;
	size_t count = 1;
	status_t status = file_map_translate(inode->Map(), size - 1, 1, &last,
		&count, 0);
	if (status != B_OK)
		return status;
	if (count == 0 || last.offset == -1)
		return B_OK;

	static const uint8 kZeros[512] = {};
	off_t offset = last.offset + 1;
	while (left > 0) {
		const size_t bytes = min_c(left, sizeof(kZeros));
		const ssize_t written = write_pos(volume->Device(), offset, kZeros,
			bytes);
		if (written < 0)
			return written;
		if ((size_t)written != bytes)
			return B_IO_ERROR;
		offset += bytes;
		left -= bytes;
	}
	return B_OK;
}
// SPDX-SnippetEnd


static status_t
ext2_write_pages(fs_volume* _volume, fs_vnode* _node, void*,
	off_t pos, const iovec* vecs, size_t count, size_t* _numBytes)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	rw_lock_read_lock(inode->Lock());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (with the lock: the file can be just being made)
	if (!inode->HasFileCache()) {
		rw_lock_read_unlock(inode->Lock());
		return B_BAD_VALUE;
	}
	// SPDX-SnippetEnd

	uint32 vecIndex = 0;
	size_t vecOffset = 0;
	size_t bytesLeft = *_numBytes;
	status_t status;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const off_t end = pos + (off_t)*_numBytes;
	// SPDX-SnippetEnd

	while (true) {
		file_io_vec fileVecs[8];
		size_t fileVecCount = 8;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A page goes to the disk up to the end of the last block, with the
		// zeros that the file cache has behind the end of the file.
		status = file_map_translate(inode->Map(), pos, bytesLeft, fileVecs,
			&fileVecCount, volume->BlockSize());
		// SPDX-SnippetEnd
		if (status != B_OK && status != B_BUFFER_OVERFLOW)
			break;

		bool bufferOverflow = status == B_BUFFER_OVERFLOW;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A program can still get here with a hole, through mmap(). The kernel
		// would panic.
		status = B_OK;
		for (size_t i = 0; i < fileVecCount; i++) {
			if (fileVecs[i].offset == -1)
				status = B_NOT_SUPPORTED;
		}
		if (status != B_OK)
			break;
		// SPDX-SnippetEnd

		size_t bytes = bytesLeft;
		status = write_file_io_vec_pages(volume->Device(), fileVecs,
			fileVecCount, vecs, count, &vecIndex, &vecOffset, &bytes);
		if (status != B_OK || !bufferOverflow)
			break;

		pos += bytes;
		bytesLeft -= bytes;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Without the file cache, only the bytes of the file come here.
	const off_t size = inode->Size();
	if (status == B_OK && end >= size
		&& end < ROUNDUP(size, (off_t)volume->BlockSize()))
		status = clear_end_of_last_block(volume, inode);
	// SPDX-SnippetEnd

	rw_lock_read_unlock(inode->Lock());

	return status;
}


static status_t
ext2_get_file_map(fs_volume* _volume, fs_vnode* _node, off_t offset,
	size_t size, struct file_io_vec* vecs, size_t* _count)
{
	TRACE("ext2_get_file_map()\n");
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;
	size_t index = 0, max = *_count;

	while (true) {
		fsblock_t block;
		uint32 count = 1;
		status_t status = inode->FindBlock(offset, block, &count);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status != B_OK && index > 0) {
			// Up to here the file can be read. The file map asks again, from
			// this offset on, when it needs more.
			*_count = index;
			return B_BUFFER_OVERFLOW;
		}
		// SPDX-SnippetEnd
		if (status != B_OK)
			return status;

		off_t blockOffset = block << volume->BlockShift();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// (a hole of 4 GB does not fit in 32 bits)
		off_t blockLength = (off_t)volume->BlockSize() * count;

		// The file map asks from the middle of a block on when the file had
		// its end there. The answer has to start there as well.
		const uint32 inBlock = offset & (volume->BlockSize() - 1);
		blockOffset += inBlock;
		blockLength -= inBlock;
		// SPDX-SnippetEnd

		if (index > 0 && (vecs[index - 1].offset
				== blockOffset - vecs[index - 1].length
				|| (vecs[index - 1].offset == -1 && block == 0))) {
			vecs[index - 1].length += blockLength;
		} else {
			if (index >= max) {
				// we're out of file_io_vecs; let's bail out
				*_count = index;
				return B_BUFFER_OVERFLOW;
			}

			// 'block' is 0 for sparse blocks
			if (block != 0)
				vecs[index].offset = blockOffset;
			else
				vecs[index].offset = -1;

			vecs[index].length = blockLength;
			index++;
		}

		offset += blockLength;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (offset >= inode->Size() || size <= (uint64)blockLength) {
			// We're done!
			*_count = index;
			TRACE("ext2_get_file_map for inode %" B_PRIdINO "\n", inode->ID());
			return B_OK;
		}
		// SPDX-SnippetEnd

		size -= blockLength;
	}

	// can never get here
	return B_ERROR;
}


//	#pragma mark -


static status_t
ext2_lookup(fs_volume* _volume, fs_vnode* _directory, const char* name,
	ino_t* _vnodeID)
{
	TRACE("ext2_lookup: name address: %p\n", name);
	TRACE("ext2_lookup: name: %s\n", name);
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	// check access permissions
	status_t status = directory->CheckPermissions(X_OK);
	if (status < B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Whoever changes the directory has it locked until the transaction is
	// done, or taken back. So nobody finds a name before its file is complete,
	// and the entry cache gets nothing that is not there in the end.
	ReadLocker locker(directory->Lock());
	// SPDX-SnippetEnd

	HTree htree(volume, directory);
	DirectoryIterator* iterator;

	status = htree.Lookup(name, &iterator);
	if (status != B_OK)
		return status;

	ObjectDeleter<DirectoryIterator> iteratorDeleter(iterator);

	status = iterator->FindEntry(name, _vnodeID);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// As in bfs_lookup(): nobody would take the names of a removed directory
	// out of the cache again (#5539).
	const bool cache = !directory->IsDeleted() && !directory->IsAborted();
	if (status != B_OK) {
		if (status == B_ENTRY_NOT_FOUND && cache)
			entry_cache_add_missing(volume->ID(), directory->ID(), name);
		return status;
	}
	if (cache)
		entry_cache_add(volume->ID(), directory->ID(), name, *_vnodeID);

	// get_vnode() can wait for a node that somebody else is working on, and who
	// has the journal can be waiting for this directory. So without the lock.
	locker.Unlock();

	status = get_vnode(volume->FSVolume(), *_vnodeID, NULL);
	// It was removed after we found its name, and is not gone completely.
	return status == B_BUSY ? B_ENTRY_NOT_FOUND : status;
	// SPDX-SnippetEnd
}


static status_t
ext2_ioctl(fs_volume* _volume, fs_vnode* _node, void* _cookie, uint32 cmd,
	void* buffer, size_t bufferLength)
{
	TRACE("ioctl: %" B_PRIu32 "\n", cmd);

	Volume* volume = (Volume*)_volume->private_volume;
	switch (cmd) {
		case 56742:
		{
			TRACE("ioctl: Test the block allocator\n");
			// Test the block allocator
			TRACE("ioctl: Creating transaction\n");
			Transaction transaction(volume->GetJournal());
			TRACE("ioctl: Creating cached block\n");
			CachedBlock cached(volume);
			uint32 blocksPerGroup = volume->BlocksPerGroup();
			uint32 blockSize  = volume->BlockSize();
			uint32 firstBlock = volume->FirstDataBlock();
			fsblock_t start = 0;
			uint32 group = 0;
			uint32 length;

			TRACE("ioctl: blocks per group: %" B_PRIu32 ", block size: %"
				B_PRIu32 ", first block: %" B_PRIu32 ", start: %" B_PRIu64
				", group: %" B_PRIu32 "\n", blocksPerGroup,
				blockSize, firstBlock, start, group);

			while (volume->AllocateBlocks(transaction, 1, 2048, group, start,
					length) == B_OK) {
				TRACE("ioctl: Allocated blocks in group %" B_PRIu32 ": %"
					B_PRIu64 "-%" B_PRIu64 "\n", group, start, start + length);
				off_t blockNum = start + group * blocksPerGroup - firstBlock;

				for (uint32 i = 0; i < length; ++i) {
					uint8* block = cached.SetToWritable(transaction, blockNum);
					memset(block, 0, blockSize);
					blockNum++;
				}

				TRACE("ioctl: Blocks cleared\n");

				transaction.Done();
				transaction.Start(volume->GetJournal());
			}

			TRACE("ioctl: Done\n");

			return B_OK;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Rewritten from Haiku's handler, with the same results. lseek()
		// passes a kernel buffer; any other address must be a user range
		// and is only touched with user_memcpy().
		case FIOSEEKDATA:
		case FIOSEEKHOLE:
		{
			if (buffer == NULL)
				return B_BAD_VALUE;

			const bool kernelBuffer = IS_KERNEL_ADDRESS(buffer);
			if (!kernelBuffer
				&& !is_user_address_range(buffer, sizeof(off_t)))
				return B_BAD_ADDRESS;

			off_t offset;
			if (kernelBuffer)
				memcpy(&offset, buffer, sizeof(offset));
			else if (user_memcpy(&offset, buffer, sizeof(offset)) != B_OK)
				return B_BAD_ADDRESS;

			Inode* inode = (Inode*)_node->private_node;

			if (offset >= inode->Size())
				return ENXIO;

			status_t status = B_OK;
			bool found = false;
			while (offset < inode->Size()) {
				fsblock_t block;
				uint32 count = 1;
				status = inode->FindBlock(offset, block, &count);
				if (status != B_OK)
					break;
				if ((block != 0 && cmd == FIOSEEKDATA)
					|| (block == 0 && cmd == FIOSEEKHOLE)) {
					found = true;
					break;
				}
				// (from the start of the block: that is where the next one is)
				offset -= offset % volume->BlockSize();
				offset += (off_t)count * volume->BlockSize();
			}

			if (status == B_OK && !found) {
				if (offset > inode->Size())
					offset = inode->Size();
				status = cmd == FIOSEEKDATA ? ENXIO : B_OK;
			}

			if (kernelBuffer)
				memcpy(buffer, &offset, sizeof(offset));
			else if (user_memcpy(buffer, &offset, sizeof(offset)) != B_OK)
				return B_BAD_ADDRESS;

			return status;
		}
		// SPDX-SnippetEnd
	}

	return B_DEV_INVALID_IOCTL;
}


/*!	Sets the open-mode flags for the open file cookie - only
	supports O_APPEND currently, but that should be sufficient
	for a file system.
*/
static status_t
ext2_set_flags(fs_volume* _volume, fs_vnode* _node, void* _cookie, int flags)
{
	file_cookie* cookie = (file_cookie*)_cookie;
	cookie->open_mode = (cookie->open_mode & ~O_APPEND) | (flags & O_APPEND);

	return B_OK;
}


static status_t
ext2_fsync(fs_volume* _volume, fs_vnode* _node, bool dataOnly)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	status_t status = inode->Sync();

	// What was changed before the volume failed can be lost.
	if (volume->HasFailed())
		return B_IO_ERROR;

	// With dataOnly this is a program that calls fdatasync(), or free_vnode(),
	// for every node that it throws out. The second may not cost a write of the
	// log each time, or wait for the lock of the journal. Only then nobody has
	// the file open.
	if (status != B_OK || volume->IsReadOnly()
		|| (dataOnly && !inode->IsOpen()))
		return status;

	// The size of the file and where its blocks are can still be in a
	// transaction that is only in memory (#5943). fdatasync() needs those, but
	// not the times. (A size that is set from here on can come too late for this
	// call, so what counts is the number from before it.)
	const int32 sizeChanges = inode->SizeChanges();
	if (dataOnly && sizeChanges == inode->SyncedSizeChanges()
		&& !inode->IsDirectory()) {
		volume->FlushDriveCache();
		return B_OK;
	}

	status = volume->Sync();
	if (status == B_OK)
		inode->SetSyncedSizeChanges(sizeChanges);
	return status;
	// SPDX-SnippetEnd
}


static status_t
ext2_read_stat(fs_volume* _volume, fs_vnode* _node, struct stat* stat)
{
	Inode* inode = (Inode*)_node->private_node;
	const ext2_inode& node = inode->Node();

	stat->st_dev = inode->GetVolume()->ID();
	stat->st_ino = inode->ID();
	stat->st_nlink = node.NumLinks();
	stat->st_blksize = EXT2_IO_SIZE;

	stat->st_uid = node.UserID();
	stat->st_gid = node.GroupID();
	stat->st_mode = node.Mode();
	stat->st_type = 0;

	inode->GetAccessTime(&stat->st_atim);
	inode->GetModificationTime(&stat->st_mtim);
	inode->GetChangeTime(&stat->st_ctim);
	inode->GetCreationTime(&stat->st_crtim);

	stat->st_size = inode->Size();
	stat->st_blocks = inode->NumBlocks();

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Holds Inode::SizeLock() while the size of a file can change. When it ends and
	the file is shorter than it was at the start, or than it was in between, the
	page writer can still have pages that are not in the file cache any more. This
	waits for them before the file can grow again (Inode::WaitForRemovedPages()
	has the reason).

	Declare it before the Transaction: then the transaction is over, also when it
	failed, and no other lock is held during the wait. Writing a page needs
	Inode::Lock() of its file, and nobody waits for a SizeLock() with that or with
	a transaction held.
*/
class SizeLocker {
public:
	SizeLocker(Inode* inode, bool lock = true)
		:
		fInode(lock ? inode : NULL)
	{
		if (fInode != NULL)
			mutex_lock(&fInode->SizeLock());
	}

	~SizeLocker()
	{
		if (fInode == NULL)
			return;
		// (this returns at once when there are no such pages)
		if (fInode->HasFileCache())
			file_cache_wait_for_removed_pages(fInode->FileCache());
		mutex_unlock(&fInode->SizeLock());
	}

private:
	Inode*	fInode;
};
// SPDX-SnippetEnd


status_t
ext2_write_stat(fs_volume* _volume, fs_vnode* _node, const struct stat* stat,
	uint32 mask)
{
	TRACE("ext2_write_stat\n");
	Volume* volume = (Volume*)_volume->private_volume;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	Inode* inode = (Inode*)_node->private_node;

	ext2_inode& node = inode->Node();
	bool updateTime = false;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	SizeLocker sizeLocker(inode, (mask & B_STAT_SIZE) != 0);
	const off_t oldSize = inode->Size();
	// SPDX-SnippetEnd
	TRACE("ext2_write_stat: Starting transaction\n");
	Transaction transaction(volume->GetJournal());
	inode->WriteLockInTransaction(transaction);

	if (check_write_stat_permissions(node.GroupID(), node.UserID(), node.Mode(),
			mask, stat) != B_OK)
		return B_NOT_ALLOWED;

	if ((mask & B_STAT_SIZE) != 0 && inode->Size() != stat->st_size) {
		if (inode->IsDirectory())
			return B_IS_A_DIRECTORY;
		if (!inode->IsFile())
			return B_BAD_VALUE;

		TRACE("ext2_write_stat: Old size: %ld, new size: %ld\n",
			(long)inode->Size(), (long)stat->st_size);

		status_t status = inode->Resize(transaction, stat->st_size);
		if (status != B_OK)
			return status;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if ((mask & B_STAT_SIZE_INSECURE) == 0) {
			rw_lock_write_unlock(inode->Lock());
			status = inode->FillGapWithZeros(oldSize, inode->Size());
			if (status != B_OK)
				inode->RestoreCacheSize(oldSize);
			rw_lock_write_lock(inode->Lock());
			if (status != B_OK)
				return status;
		}
		// SPDX-SnippetEnd

		updateTime = true;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// As in Linux: only a new size changes the modification time, and every
	// change sets the change time (which a program can also give here).
	const bool newSize = updateTime;
	// SPDX-SnippetEnd

	if ((mask & B_STAT_MODE) != 0) {
		node.UpdateMode(stat->st_mode, S_IUMSK);
		updateTime = true;
	}

	if ((mask & B_STAT_UID) != 0) {
		node.SetUserID(stat->st_uid);
		updateTime = true;
	}

	if ((mask & B_STAT_GID) != 0) {
		node.SetGroupID(stat->st_gid);
		updateTime = true;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	struct timespec now;
	Inode::_BigtimeToTimespec(real_time_clock_usecs(), &now);

	if ((mask & B_STAT_MODIFICATION_TIME) != 0)
		inode->SetModificationTime(&stat->st_mtim);
	else if (newSize)
		inode->SetModificationTime(&now);

	if ((mask & B_STAT_CREATION_TIME) != 0)
		inode->SetCreationTime(&stat->st_crtim);

	if ((mask & (B_STAT_ACCESS_TIME | B_STAT_MODIFICATION_TIME
			| B_STAT_CREATION_TIME)) != 0) {
		updateTime = true;
	}

	if ((mask & B_STAT_CHANGE_TIME) != 0)
		inode->SetChangeTime(&stat->st_ctim);
	else if (updateTime)
		inode->SetChangeTime(&now);
	// SPDX-SnippetEnd

	status_t status = inode->WriteBack(transaction);
	if (status == B_OK)
		status = transaction.Done();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status != B_OK && newSize) {
		rw_lock_write_unlock(inode->Lock());
		inode->RestoreCacheSize(oldSize);
		rw_lock_write_lock(inode->Lock());
	}
	// SPDX-SnippetEnd
	if (status == B_OK)
		notify_stat_changed(volume->ID(), -1, inode->ID(), mask);

	return status;
}


static status_t
ext2_create(fs_volume* _volume, fs_vnode* _directory, const char* name,
	int openMode, int mode, void** _cookie, ino_t* _vnodeID)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	TRACE("ext2_create()\n");

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	if (!directory->IsDirectory())
		return B_BAD_TYPE;

	TRACE("ext2_create(): Creating cookie\n");

	// Allocate cookie
	file_cookie* cookie = new(std::nothrow) file_cookie;
	if (cookie == NULL)
		return B_NO_MEMORY;
	ObjectDeleter<file_cookie> cookieDeleter(cookie);

	cookie->open_mode = openMode;
	cookie->last_size = 0;
	cookie->last_notification = system_time();

	TRACE("ext2_create(): Starting transaction\n");

	Transaction transaction(volume->GetJournal());

	TRACE("ext2_create(): Creating inode\n");

	Inode* inode;
	bool created;
	status_t status = Inode::Create(transaction, directory, name,
		S_FILE | (mode & S_IUMSK), openMode, EXT2_TYPE_FILE, &created, _vnodeID,
		&inode, &gExt2VnodeOps);
	if (status != B_OK)
		return status;

	TRACE("ext2_create(): Created inode\n");

	if ((openMode & O_NOCACHE) != 0) {
		status = inode->DisableFileCache();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status != B_OK) {
			put_vnode(volume->FSVolume(), *_vnodeID);
			return status;
		}
		// SPDX-SnippetEnd
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The cache can say that there is no such name. ext2_lookup() puts it in:
	// after Done() the file can be gone again, and before it can still fail.
	entry_cache_remove(volume->ID(), directory->ID(), name);
	// SPDX-SnippetEnd

	status = transaction.Done();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status != B_OK) {
		put_vnode(volume->FSVolume(), *_vnodeID);
		return status;
	}
	// SPDX-SnippetEnd

	*_cookie = cookie;
	cookieDeleter.Detach();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inode->Opened();
	// SPDX-SnippetEnd

	if (created)
		notify_entry_created(volume->ID(), directory->ID(), name, *_vnodeID);

	return B_OK;
}


static status_t
ext2_create_symlink(fs_volume* _volume, fs_vnode* _directory, const char* name,
	const char* path, int mode)
{
	TRACE("ext2_create_symlink()\n");

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	if (!directory->IsDirectory())
		return B_BAD_TYPE;

	status_t status = directory->CheckPermissions(W_OK);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Linux has the target in one block, and nothing but zeros behind it.
	if (strlen(path) >= volume->BlockSize())
		return B_NAME_TOO_LONG;
	// SPDX-SnippetEnd

	TRACE("ext2_create_symlink(): Starting transaction\n");
	Transaction transaction(volume->GetJournal());

	Inode* link;
	ino_t id;
	status = Inode::Create(transaction, directory, name, S_SYMLINK | 0777,
		0, (uint8)EXT2_TYPE_SYMLINK, NULL, &id, &link);
	if (status != B_OK)
		return status;

	size_t length = strlen(path);
	TRACE("ext2_create_symlink(): Path (%s) length: %d\n", path, (int)length);
	if (length < EXT2_SHORT_SYMLINK_LENGTH) {
		strcpy(link->Node().symlink, path);
		link->Node().SetSize((uint32)length);
	} else {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Through the block cache, with the rest of the transaction. So the
		// link never has a target that is not written yet, or what the disk
		// held in that block.
		status = link->Resize(transaction, length);
		fsblock_t block;
		if (status == B_OK)
			status = link->FindBlock(0, block);
		if (status == B_OK) {
			CachedBlock cached(volume);
			uint8* data = cached.SetToWritable(transaction, block, true);
			if (data != NULL)
				memcpy(data, path, length);
			else
				status = B_IO_ERROR;
		}
		// SPDX-SnippetEnd
	}

	if (status == B_OK)
		status = link->WriteBack(transaction);

	if (status == B_OK) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// (see ext2_create())
		entry_cache_remove(volume->ID(), directory->ID(), name);
		// SPDX-SnippetEnd

		status = transaction.Done();
		if (status == B_OK)
			notify_entry_created(volume->ID(), directory->ID(), name, id);
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	put_vnode(volume->FSVolume(), id);
	// SPDX-SnippetEnd
	TRACE("ext2_create_symlink(): Done\n");

	return status;
}


static status_t
ext2_link(fs_volume* volume, fs_vnode* dir, const char* name, fs_vnode* node)
{
	// TODO

	return B_UNSUPPORTED;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Returns \c B_OK if \a directory holds only "." and "..",
	\c B_DIRECTORY_NOT_EMPTY if it holds more, and another error if it cannot be
	read as a whole: a directory that is not known to be empty has to stay.
	DirectoryIterator steps over unused entries, this looks at every byte.
*/
static status_t
check_directory_empty(Inode* directory)
{
	Volume* volume = directory->GetVolume();
	const uint32 blockSize = volume->BlockSize();
	const uint32 entriesSize = volume->HasMetaGroupChecksumFeature()
		? blockSize - sizeof(ext2_dir_entry_tail) : blockSize;
	const off_t size = directory->Size();
	if (size <= 0 || size % blockSize != 0)
		return B_BAD_DATA;

	CachedBlock cached(volume);
	for (off_t position = 0; position < size; position += blockSize) {
		fsblock_t blockNumber;
		status_t status = directory->FindBlock(position, blockNumber);
		if (status != B_OK)
			return status;
		if (blockNumber == 0) {
			// a hole
			return B_BAD_DATA;
		}

		const uint8* block = cached.SetTo(blockNumber);
		if (block == NULL)
			return B_IO_ERROR;

		uint32 index = 0;
		uint32 offset = 0;
		for (; offset < entriesSize; index++) {
			const ext2_dir_entry* entry = (const ext2_dir_entry*)&block[offset];
			const uint32 length = entry->Length();
			const uint8 nameLength = entry->NameLength();
			if (length < (uint32)EXT2_DIR_REC_LEN(1) || length % 4 != 0
				|| length < (uint32)EXT2_DIR_REC_LEN(nameLength)
				|| length > blockSize - offset) {
				return B_BAD_DATA;
			}

			if (position == 0 && index < 2) {
				if (entry->InodeID() == 0 || nameLength != index + 1
					|| memcmp(entry->name, "..", nameLength) != 0) {
					return B_BAD_DATA;
				}
			} else if (entry->InodeID() != 0)
				return nameLength == 0 ? B_BAD_DATA : B_DIRECTORY_NOT_EMPTY;

			offset += length;
		}

		// The blocks of an index are one unused entry, up to the very end.
		if ((offset != entriesSize && offset != blockSize)
			|| (position == 0 && index < 2)) {
			return B_BAD_DATA;
		}
	}

	return B_OK;
}


/*!	Sets the times of a directory whose entries changed, and writes it back. */
static status_t
update_directory(Transaction& transaction, Inode* directory)
{
	directory->SetTimesOfNow();
	return directory->WriteBack(transaction);
}


/*!	Takes back the link that the ".." of a former subdirectory was. As on Linux,
	a directory never gets less than two links this way, and a count of 1
	("too many to count") stays.
*/
static status_t
remove_subdirectory_link(Transaction& transaction, Inode* directory)
{
	if (directory->Node().NumLinks() > 2)
		directory->Node().SetNumLinks(directory->Node().NumLinks() - 1);

	return update_directory(transaction, directory);
}


/*!	Returns \c B_BAD_VALUE if \a directory is \a movedID, or is somewhere below
	it. \a movedParentID is the directory \a movedID is in; the search can stop
	there.
*/
static status_t
check_not_below(Volume* volume, Inode* directory, ino_t movedID,
	ino_t movedParentID)
{
	ino_t id = directory->ID();

	// On a damaged volume the parents may form a loop: compare with an earlier
	// one, that is replaced after 1, 2, 4, ... steps.
	ino_t earlierID = id;
	uint32 steps = 0;
	uint32 maxSteps = 1;

	while (id != movedID) {
		if (id == EXT2_ROOT_NODE || id == movedParentID)
			return B_OK;

		Vnode vnode(volume, id);
		Inode* inode;
		status_t status = vnode.Get(&inode);
		if (status != B_OK)
			return status;

		DirectoryIterator iterator(inode);
		status = iterator.InitCheck();
		if (status == B_OK)
			status = iterator.FindEntry("..", &id);
		if (status != B_OK)
			return status == B_ENTRY_NOT_FOUND ? B_BAD_DATA : status;

		if (id == earlierID)
			return B_BAD_DATA;
		if (++steps == maxSteps) {
			earlierID = id;
			steps = 0;
			maxSteps *= 2;
		}
	}

	return B_BAD_VALUE;
}


static uint8
directory_entry_type(Inode* inode)
{
	const mode_t mode = inode->Mode();
	if (S_ISDIR(mode))
		return EXT2_TYPE_DIRECTORY;
	if (S_ISLNK(mode))
		return EXT2_TYPE_SYMLINK;
	if (S_ISCHR(mode))
		return EXT2_TYPE_CHAR_DEVICE;
	if (S_ISBLK(mode))
		return EXT2_TYPE_BLOCK_DEVICE;
	if (S_ISFIFO(mode))
		return EXT2_TYPE_FIFO;
	if (S_ISSOCK(mode))
		return EXT2_TYPE_SOCKET;
	return EXT2_TYPE_FILE;
}
// SPDX-SnippetEnd


static status_t
ext2_unlink(fs_volume* _volume, fs_vnode* _directory, const char* name)
{
	TRACE("ext2_unlink()\n");
	if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0)
		return B_NOT_ALLOWED;

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	status_t status = directory->CheckPermissions(W_OK);
	if (status != B_OK)
		return status;

	TRACE("ext2_unlink(): Starting transaction\n");
	Transaction transaction(volume->GetJournal());

	directory->WriteLockInTransaction(transaction);

	TRACE("ext2_unlink(): Looking up for directory entry\n");
	HTree htree(volume, directory);
	DirectoryIterator* directoryIterator;

	status = htree.Lookup(name, &directoryIterator);
	if (status != B_OK)
		return status;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	ObjectDeleter<DirectoryIterator> iteratorDeleter(directoryIterator);
	// SPDX-SnippetEnd

	ino_t id;
	status = directoryIterator->FindEntry(name, &id);
	if (status != B_OK)
		return status;

	{
		Vnode vnode(volume, id);
		Inode* inode;
		status = vnode.Get(&inode);
		if (status != B_OK)
			return status;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (inode->IsDirectory())
			return B_IS_A_DIRECTORY;
		// SPDX-SnippetEnd

		inode->WriteLockInTransaction(transaction);

		status = inode->Unlink(transaction);
		if (status != B_OK)
			return status;

		status = directoryIterator->RemoveEntry(transaction);
		if (status != B_OK)
			return status;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status = update_directory(transaction, directory);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
	}
	entry_cache_remove(volume->ID(), directory->ID(), name);

	status = transaction.Done();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status == B_OK)
		notify_entry_removed(volume->ID(), directory->ID(), name, id);
	// SPDX-SnippetEnd

	return status;
}


static status_t
ext2_rename(fs_volume* _volume, fs_vnode* _oldDir, const char* oldName,
	fs_vnode* _newDir, const char* newName)
{
	TRACE("ext2_rename()\n");

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* oldDirectory = (Inode*)_oldDir->private_node;
	Inode* newDirectory = (Inode*)_newDir->private_node;

	if (oldDirectory == newDirectory && strcmp(oldName, newName) == 0)
		return B_OK;

	Transaction transaction(volume->GetJournal());

	oldDirectory->WriteLockInTransaction(transaction);
	if (oldDirectory != newDirectory)
		newDirectory->WriteLockInTransaction(transaction);

	status_t status = oldDirectory->CheckPermissions(W_OK);
	if (status == B_OK)
		status = newDirectory->CheckPermissions(W_OK);
	if (status != B_OK)
		return status;

	HTree oldHTree(volume, oldDirectory);
	DirectoryIterator* oldIterator;

	status = oldHTree.Lookup(oldName, &oldIterator);
	if (status != B_OK)
		return status;

	ObjectDeleter<DirectoryIterator> oldIteratorDeleter(oldIterator);

	ino_t oldID;
	status = oldIterator->FindEntry(oldName, &oldID);
	if (status != B_OK)
		return status;

	TRACE("ext2_rename(): found entry to rename\n");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// don't move anything into a removed directory
	bool removed;
	if (get_vnode_removed(volume->FSVolume(), newDirectory->ID(), &removed)
			== B_OK && removed) {
		return B_ENTRY_NOT_FOUND;
	}

	Vnode vnode(volume, oldID);
	Inode* inode;
	status = vnode.Get(&inode);
	if (status != B_OK)
		return status;

	// an entry for the directory it is in: the volume is damaged
	if (inode == oldDirectory)
		return B_BAD_DATA;

	// Don't move a directory into itself, or into one of its subdirectories.
	const bool parentChanged = oldDirectory != newDirectory
		&& inode->IsDirectory();
	if (parentChanged) {
		// its ".." changes
		status = inode->CheckPermissions(W_OK);
		if (status != B_OK)
			return status;

		status = check_not_below(volume, newDirectory, oldID,
			oldDirectory->ID());
		if (status != B_OK)
			return status;
	}
	// SPDX-SnippetEnd

	HTree newHTree(volume, newDirectory);
	DirectoryIterator* newIterator;

	status = newHTree.Lookup(newName, &newIterator);
	if (status != B_OK)
		return status;

	TRACE("ext2_rename(): found new directory\n");

	ObjectDeleter<DirectoryIterator> newIteratorDeleter(newIterator);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const uint8 fileType = directory_entry_type(inode);

	inode->WriteLockInTransaction(transaction);

	// Add entry in destination directory
	ino_t existentID;
	bool replaced = false;
	bool replacedDirectory = false;
	status = newIterator->FindEntry(newName, &existentID);
	if (status == B_OK) {
		TRACE("ext2_rename(): found existing new entry\n");
		// Two names of the same file: POSIX wants both to stay.
		if (existentID == oldID)
			return B_OK;

		Vnode vnodeExistent(volume, existentID);
		Inode* existent;
		status = vnodeExistent.Get(&existent);
		if (status != B_OK)
			return status;

		if (existent->IsDirectory() != inode->IsDirectory()) {
			return existent->IsDirectory() ? B_IS_A_DIRECTORY
				: B_NOT_A_DIRECTORY;
		}

		replaced = true;
		replacedDirectory = existent->IsDirectory();
		if (replacedDirectory) {
			// This is also what keeps oldDirectory and newDirectory from being
			// replaced (and locked twice): neither of them is empty.
			status = check_directory_empty(existent);
			if (status != B_OK)
				return status;
		}

		existent->WriteLockInTransaction(transaction);

		status = newIterator->ChangeEntry(transaction, oldID, fileType);
		if (status != B_OK)
			return status;

		status = existent->Unlink(transaction);
		if (status != B_OK)
			return status;
		if (replacedDirectory) {
			// its ".." is gone
			status = remove_subdirectory_link(transaction, newDirectory);
			if (status != B_OK)
				return status;
		}
	} else if (status == B_ENTRY_NOT_FOUND) {
		if (parentChanged && !newDirectory->IsIndexed()
			&& newDirectory->Node().NumLinks() >= EXT2_INODE_MAX_LINKS) {
			return EMLINK;
		}

		newIterator->Restart();

		status = newIterator->AddEntry(transaction, newName, strlen(newName),
			oldID, fileType);
		if (status != B_OK)
			return status;

	} else
		return status;
	// SPDX-SnippetEnd

	if (oldDirectory == newDirectory) {
		status = oldHTree.Lookup(oldName, &oldIterator);
		if (status != B_OK)
			return status;

		oldIteratorDeleter.SetTo(oldIterator);
		status = oldIterator->FindEntry(oldName, &oldID);
		if (status != B_OK)
			return status;
	}

	// Remove entry from source folder
	status = oldIterator->RemoveEntry(transaction);
	if (status != B_OK)
		return status;

	if (oldDirectory != newDirectory && inode->IsDirectory()) {
		DirectoryIterator inodeIterator(inode);

		status = inodeIterator.FindEntry("..");
		if (status == B_ENTRY_NOT_FOUND) {
			ERROR("Corrupt file system. Missing \"..\" in directory %"
				B_PRIdINO "\n", inode->ID());
			return B_BAD_DATA;
		} else if (status != B_OK)
			return status;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The folder gets a new parent, and that parent another link.
		status = inodeIterator.ChangeEntry(transaction, newDirectory->ID(),
			(uint8)EXT2_TYPE_DIRECTORY);
		if (status != B_OK)
			return status;
		status = remove_subdirectory_link(transaction, oldDirectory);
		if (status != B_OK)
			return status;
		newDirectory->IncrementNumLinks(transaction);
		status = newDirectory->WriteBack(transaction);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = update_directory(transaction, oldDirectory);
	if (status == B_OK && oldDirectory != newDirectory)
		status = update_directory(transaction, newDirectory);
	if (status != B_OK)
		return status;
	struct timespec now;
	Inode::_BigtimeToTimespec(real_time_clock_usecs(), &now);
	inode->SetChangeTime(&now);
	// SPDX-SnippetEnd

	status = inode->WriteBack(transaction);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Only the end of the transaction can fail now. What the cache has of these
	// names goes, and ext2_lookup() puts back what is there in the end (see
	// ext2_create(), and #5539).
	entry_cache_remove(volume->ID(), oldDirectory->ID(), oldName);
	entry_cache_remove(volume->ID(), newDirectory->ID(), newName);
	// The replaced directory is gone; its ID may be reused (#5539).
	if (replacedDirectory)
		entry_cache_remove(volume->ID(), existentID, "..");
	if (parentChanged)
		entry_cache_remove(volume->ID(), oldID, "..");

	status = transaction.Done();
	if (status != B_OK)
		return status;

	if (replaced) {
		notify_entry_removed(volume->ID(), newDirectory->ID(), newName,
			existentID);
	}
	// SPDX-SnippetEnd

	notify_entry_moved(volume->ID(), oldDirectory->ID(), oldName,
		newDirectory->ID(), newName, oldID);

	return B_OK;
}


static status_t
ext2_open(fs_volume* _volume, fs_vnode* _node, int openMode, void** _cookie)
{
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = inode->WaitUntilMade();
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	// opening a directory read-only is allowed, although you can't read
	// any data from it.
	if (inode->IsDirectory() && (openMode & O_RWMASK) != 0)
		return B_IS_A_DIRECTORY;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A symlink comes here with O_NOTRAVERSE.
	if ((openMode & O_TRUNC) != 0 && !inode->IsFile())
		return B_BAD_VALUE;
	status = inode->CheckPermissions(open_mode_to_access(openMode));
	// SPDX-SnippetEnd
	if (status != B_OK)
		return status;

	// Prepare the cookie
	file_cookie* cookie = new(std::nothrow) file_cookie;
	if (cookie == NULL)
		return B_NO_MEMORY;
	ObjectDeleter<file_cookie> cookieDeleter(cookie);

	cookie->open_mode = openMode & EXT2_OPEN_MODE_USER_MASK;
	cookie->last_size = inode->Size();
	cookie->last_notification = system_time();

	MethodDeleter<Inode, status_t, &Inode::EnableFileCache> fileCacheEnabler;
	if ((openMode & O_NOCACHE) != 0) {
		status = inode->DisableFileCache();
		if (status != B_OK)
			return status;
		fileCacheEnabler.SetTo(inode);
	}

	// Should we truncate the file?
	if ((openMode & O_TRUNC) != 0) {
		if ((openMode & O_RWMASK) == O_RDONLY)
			return B_NOT_ALLOWED;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		SizeLocker sizeLocker(inode);
		// SPDX-SnippetEnd
		Transaction transaction(volume->GetJournal());
		inode->WriteLockInTransaction(transaction);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		const off_t oldSize = inode->Size();
		inode->SetTimesOfNow();
		// SPDX-SnippetEnd
		status_t status = inode->Resize(transaction, 0);
		if (status == B_OK)
			status = inode->WriteBack(transaction);
		if (status == B_OK)
			status = transaction.Done();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status != B_OK) {
			rw_lock_write_unlock(inode->Lock());
			inode->RestoreCacheSize(oldSize);
			rw_lock_write_lock(inode->Lock());
			return status;
		}
		// SPDX-SnippetEnd

		if (cookie->last_size != 0) {
			cookie->last_size = inode->Size();
			notify_stat_changed(volume->ID(), -1, inode->ID(), B_STAT_SIZE);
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
ext2_read(fs_volume* _volume, fs_vnode* _node, void* _cookie, off_t pos,
	void* buffer, size_t* _length)
{
	Inode* inode = (Inode*)_node->private_node;

	if (!inode->IsFile()) {
		*_length = 0;
		return inode->IsDirectory() ? B_IS_A_DIRECTORY : B_BAD_VALUE;
	}

	return inode->ReadAt(pos, (uint8*)buffer, _length);
}


static status_t
ext2_write(fs_volume* _volume, fs_vnode* _node, void* _cookie, off_t pos,
	const void* buffer, size_t* _length)
{
	TRACE("ext2_write()\n");
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	if (inode->IsDirectory()) {
		*_length = 0;
		return B_IS_A_DIRECTORY;
	}

	TRACE("ext2_write(): Preparing cookie\n");

	file_cookie* cookie = (file_cookie*)_cookie;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	SizeLocker sizeLocker(inode);
	// (with the lock, or two programs that append get the same place)
	if ((cookie->open_mode & O_APPEND) != 0)
		pos = inode->Size();
	const off_t oldSize = inode->Size();
	// SPDX-SnippetEnd
	TRACE("ext2_write(): Creating transaction\n");
	Transaction transaction;

	status_t status = inode->WriteAt(transaction, pos, (const uint8*)buffer,
		_length);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status == B_OK) {
		status = transaction.Done();
		if (status != B_OK && inode->Size() > oldSize) {
			rw_lock_write_unlock(inode->Lock());
			inode->RestoreCacheSize(oldSize);
			rw_lock_write_lock(inode->Lock());
		}
	}
	// SPDX-SnippetEnd
	if (status == B_OK) {
		TRACE("ext2_write(): Finalizing\n");
		ReadLocker lock(*inode->Lock());

		if (cookie->last_size != inode->Size()
			&& system_time() > cookie->last_notification
				+ INODE_NOTIFICATION_INTERVAL) {
			notify_stat_changed(volume->ID(), -1, inode->ID(),
				B_STAT_MODIFICATION_TIME | B_STAT_SIZE | B_STAT_INTERIM_UPDATE);
			cookie->last_size = inode->Size();
			cookie->last_notification = system_time();
		}
	}

	TRACE("ext2_write(): Done\n");

	return status;
}


static status_t
ext2_close(fs_volume *_volume, fs_vnode *_node, void *_cookie)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (as ext2_fsync(), but this writes nothing)
	if (((Volume*)_volume->private_volume)->HasFailed())
		return B_IO_ERROR;
	// SPDX-SnippetEnd
	return B_OK;
}


static status_t
ext2_free_cookie(fs_volume* _volume, fs_vnode* _node, void* _cookie)
{
	file_cookie* cookie = (file_cookie*)_cookie;
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;

	if (inode->Size() != cookie->last_size)
		notify_stat_changed(volume->ID(), -1, inode->ID(), B_STAT_SIZE);

	if ((cookie->open_mode & O_NOCACHE) != 0)
		inode->EnableFileCache();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inode->Closed();
	// SPDX-SnippetEnd
	delete cookie;
	return B_OK;
}


static status_t
ext2_access(fs_volume* _volume, fs_vnode* _node, int accessMode)
{
	Inode* inode = (Inode*)_node->private_node;
	return inode->CheckPermissions(accessMode);
}


static status_t
ext2_read_link(fs_volume *_volume, fs_vnode *_node, char *buffer,
	size_t *_bufferSize)
{
	Inode* inode = (Inode*)_node->private_node;

	if (!inode->IsSymLink())
		return B_BAD_VALUE;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	ReadLocker locker(inode->Lock());
	if (inode->IsAborted())
		return B_ENTRY_NOT_FOUND;

	if (inode->Size() >= EXT2_SHORT_SYMLINK_LENGTH) {
		Volume* volume = (Volume*)_volume->private_volume;
		if (inode->Size() >= volume->BlockSize())
			return B_BAD_DATA;
		fsblock_t block;
		status_t status = inode->FindBlock(0, block);
		if (status != B_OK)
			return status;
		if (block == 0)
			return B_BAD_DATA;

		CachedBlock cached(volume);
		const uint8* data = cached.SetTo(block);
		if (data == NULL)
			return B_IO_ERROR;
		memcpy(buffer, data, std::min((size_t)inode->Size(), *_bufferSize));
	} else {
		size_t bytesToCopy = std::min(static_cast<size_t>(inode->Size()),
			*_bufferSize);

		memcpy(buffer, inode->Node().symlink, bytesToCopy);
	}
	// SPDX-SnippetEnd

	*_bufferSize = inode->Size();
	return B_OK;
}


//	#pragma mark - Directory functions


static status_t
ext2_create_dir(fs_volume* _volume, fs_vnode* _directory, const char* name,
	int mode)
{
	TRACE("ext2_create_dir()\n");
	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	if (volume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	if (!directory->IsDirectory())
		return B_BAD_TYPE;

	status_t status = directory->CheckPermissions(W_OK);
	if (status != B_OK)
		return status;

	TRACE("ext2_create_dir(): Starting transaction\n");
	Transaction transaction(volume->GetJournal());

	ino_t id;
	status = Inode::Create(transaction, directory, name,
		S_DIRECTORY | (mode & S_IUMSK), 0, EXT2_TYPE_DIRECTORY, NULL, &id);
	if (status != B_OK)
		return status;

	put_vnode(volume->FSVolume(), id);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (see ext2_create())
	entry_cache_remove(volume->ID(), directory->ID(), name);
	// SPDX-SnippetEnd

	status = transaction.Done();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	notify_entry_created(volume->ID(), directory->ID(), name, id);

	TRACE("ext2_create_dir(): Done\n");

	return B_OK;
}


static status_t
ext2_remove_dir(fs_volume* _volume, fs_vnode* _directory, const char* name)
{
	TRACE("ext2_remove_dir()\n");

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* directory = (Inode*)_directory->private_node;

	status_t status = directory->CheckPermissions(W_OK);
	if (status != B_OK)
		return status;

	TRACE("ext2_remove_dir(): Starting transaction\n");
	Transaction transaction(volume->GetJournal());

	directory->WriteLockInTransaction(transaction);

	TRACE("ext2_remove_dir(): Looking up for directory entry\n");
	HTree htree(volume, directory);
	DirectoryIterator* directoryIterator;

	status = htree.Lookup(name, &directoryIterator);
	if (status != B_OK)
		return status;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	ObjectDeleter<DirectoryIterator> iteratorDeleter(directoryIterator);
	// SPDX-SnippetEnd

	ino_t id;
	status = directoryIterator->FindEntry(name, &id);
	if (status != B_OK)
		return status;

	Vnode vnode(volume, id);
	Inode* inode;
	status = vnode.Get(&inode);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!inode->IsDirectory())
		return B_NOT_A_DIRECTORY;
	status = check_directory_empty(inode);
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	inode->WriteLockInTransaction(transaction);

	status = inode->Unlink(transaction);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = remove_subdirectory_link(transaction, directory);
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	status = directoryIterator->RemoveEntry(transaction);
	if (status != B_OK)
		return status;

	entry_cache_remove(volume->ID(), directory->ID(), name);
	entry_cache_remove(volume->ID(), id, "..");

	status = transaction.Done();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status == B_OK)
		notify_entry_removed(volume->ID(), directory->ID(), name, id);
	// SPDX-SnippetEnd

	return status;
}


static status_t
ext2_open_dir(fs_volume* _volume, fs_vnode* _node, void** _cookie)
{
	Inode* inode = (Inode*)_node->private_node;
	status_t status = inode->CheckPermissions(R_OK);
	if (status < B_OK)
		return status;

	if (!inode->IsDirectory())
		return B_NOT_A_DIRECTORY;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	ReadLocker locker(inode->Lock());
	// SPDX-SnippetEnd

	DirectoryIterator* iterator = new(std::nothrow) DirectoryIterator(inode);
	if (iterator == NULL)
		return B_NO_MEMORY;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (one without any block has nothing to read)
	status = inode->Size() > 0 ? iterator->InitCheck() : B_OK;
	if (status != B_OK) {
		delete iterator;
		return status;
	}
	// SPDX-SnippetEnd

	*_cookie = iterator;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inode->Opened();
	// SPDX-SnippetEnd
	return B_OK;
}


static status_t
ext2_read_dir(fs_volume *_volume, fs_vnode *_node, void *_cookie,
	struct dirent *dirent, size_t bufferSize, uint32 *_num)
{
	DirectoryIterator *iterator = (DirectoryIterator *)_cookie;
	Volume* volume = (Volume*)_volume->private_volume;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (see ext2_lookup())
	ReadLocker locker(((Inode*)_node->private_node)->Lock());
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t position = iterator->Continue();
	if (position != B_OK)
		return position;
	// SPDX-SnippetEnd

	uint32 maxCount = *_num;
	uint32 count = 0;

	while (count < maxCount && bufferSize > sizeof(struct dirent)) {

		size_t length = bufferSize - offsetof(struct dirent, d_name);
		ino_t id;

		status_t status = iterator->GetNext(dirent->d_name, &length, &id);
		if (status == B_ENTRY_NOT_FOUND)
			break;

		if (status == B_BUFFER_OVERFLOW) {
			// the remaining name buffer length was too small
			if (count == 0)
				return B_BUFFER_OVERFLOW;
			break;
		}

		if (status != B_OK)
			return status;

		status = iterator->Next();
		if (status != B_OK && status != B_ENTRY_NOT_FOUND)
			return status;

		dirent->d_dev = volume->ID();
		dirent->d_ino = id;

		dirent = next_dirent(dirent, length, bufferSize);
		count++;
	}

	*_num = count;
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
ext2_rewind_dir(fs_volume * /*_volume*/, fs_vnode *_node, void *_cookie)
{
	DirectoryIterator *iterator = (DirectoryIterator *)_cookie;
	ReadLocker locker(((Inode*)_node->private_node)->Lock());
	return iterator->Rewind();
}
// SPDX-SnippetEnd


static status_t
ext2_close_dir(fs_volume * /*_volume*/, fs_vnode * /*node*/, void * /*_cookie*/)
{
	return B_OK;
}


static status_t
ext2_free_dir_cookie(fs_volume *_volume, fs_vnode *_node, void *_cookie)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	((Inode*)_node->private_node)->Closed();
	// SPDX-SnippetEnd
	delete (DirectoryIterator*)_cookie;
	return B_OK;
}


static status_t
ext2_open_attr_dir(fs_volume *_volume, fs_vnode *_node, void **_cookie)
{
	Inode* inode = (Inode*)_node->private_node;
	Volume* volume = (Volume*)_volume->private_volume;
	TRACE("%s()\n", __FUNCTION__);

	if (!(volume->SuperBlock().CompatibleFeatures() & EXT2_FEATURE_EXT_ATTR))
		return ENOSYS;

	// on directories too ?
	if (!inode->IsFile())
		return EINVAL;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = inode->WaitUntilMade();
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	int32 *index = new(std::nothrow) int32;
	if (index == NULL)
		return B_NO_MEMORY;
	*index = 0;
	*(int32**)_cookie = index;
	return B_OK;
}

static status_t
ext2_close_attr_dir(fs_volume* _volume, fs_vnode* _node, void* cookie)
{
	TRACE("%s()\n", __FUNCTION__);
	return B_OK;
}


static status_t
ext2_free_attr_dir_cookie(fs_volume* _volume, fs_vnode* _node, void* _cookie)
{
	TRACE("%s()\n", __FUNCTION__);
	delete (int32 *)_cookie;
	return B_OK;
}


static status_t
ext2_read_attr_dir(fs_volume* _volume, fs_vnode* _node,
				void* _cookie, struct dirent* dirent, size_t bufferSize,
				uint32* _num)
{
	Inode* inode = (Inode*)_node->private_node;
	int32 index = *(int32 *)_cookie;
	Attribute attribute(inode);
	TRACE("%s()\n", __FUNCTION__);

	size_t length = bufferSize;
	status_t status = attribute.Find(index);
	if (status == B_ENTRY_NOT_FOUND) {
		*_num = 0;
		return B_OK;
	} else if (status != B_OK)
		return status;

	status = attribute.GetName(dirent->d_name, &length);
	if (status != B_OK)
		return B_OK;

	Volume* volume = (Volume*)_volume->private_volume;

	dirent->d_dev = volume->ID();
	dirent->d_ino = inode->ID();
	dirent->d_reclen = offsetof(struct dirent, d_name) + length + 1;

	*_num = 1;
	*(int32*)_cookie = index + 1;
	return B_OK;
}


static status_t
ext2_rewind_attr_dir(fs_volume* _volume, fs_vnode* _node, void* _cookie)
{
	*(int32*)_cookie = 0;
	TRACE("%s()\n", __FUNCTION__);
	return B_OK;
}


	/* attribute operations */
static status_t
ext2_open_attr(fs_volume* _volume, fs_vnode* _node, const char* name,
	int openMode, void** _cookie)
{
	TRACE("%s()\n", __FUNCTION__);

	Volume* volume = (Volume*)_volume->private_volume;
	Inode* inode = (Inode*)_node->private_node;
	Attribute attribute(inode);

	if (!(volume->SuperBlock().CompatibleFeatures() & EXT2_FEATURE_EXT_ATTR))
		return ENOSYS;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = inode->WaitUntilMade();
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	return attribute.Open(name, openMode, (attr_cookie**)_cookie);
}


static status_t
ext2_close_attr(fs_volume* _volume, fs_vnode* _node,
	void* cookie)
{
	return B_OK;
}


static status_t
ext2_free_attr_cookie(fs_volume* _volume, fs_vnode* _node,
	void* cookie)
{
	delete (attr_cookie*)cookie;
	return B_OK;
}


static status_t
ext2_read_attr(fs_volume* _volume, fs_vnode* _node, void* _cookie,
	off_t pos, void* buffer, size_t* _length)
{
	TRACE("%s()\n", __FUNCTION__);

	attr_cookie* cookie = (attr_cookie*)_cookie;
	Inode* inode = (Inode*)_node->private_node;

	Attribute attribute(inode, cookie);

	return attribute.Read(cookie, pos, (uint8*)buffer, _length);
}


static status_t
ext2_read_attr_stat(fs_volume* _volume, fs_vnode* _node,
	void* _cookie, struct stat* stat)
{
	attr_cookie* cookie = (attr_cookie*)_cookie;
	Inode* inode = (Inode*)_node->private_node;

	Attribute attribute(inode, cookie);

	return attribute.Stat(*stat);
}


fs_volume_ops gExt2VolumeOps = {
	&ext2_unmount,
	&ext2_read_fs_info,
	&ext2_write_fs_info,
	&ext2_sync,
	&ext2_get_vnode,
};


fs_vnode_ops gExt2VnodeOps = {
	/* vnode operations */
	&ext2_lookup,
	NULL,
	&ext2_put_vnode,
	&ext2_remove_vnode,

	/* VM file access */
	&ext2_can_page,
	&ext2_read_pages,
	&ext2_write_pages,

	NULL,	// io()
	NULL,	// cancel_io()

	&ext2_get_file_map,

	&ext2_ioctl,
	&ext2_set_flags,
	NULL,	// fs_select
	NULL,	// fs_deselect
	&ext2_fsync,

	&ext2_read_link,
	&ext2_create_symlink,

	&ext2_link,
	&ext2_unlink,
	&ext2_rename,

	&ext2_access,
	&ext2_read_stat,
	&ext2_write_stat,
	NULL,	// fs_preallocate

	/* file operations */
	&ext2_create,
	&ext2_open,
	&ext2_close,
	&ext2_free_cookie,
	&ext2_read,
	&ext2_write,

	/* directory operations */
	&ext2_create_dir,
	&ext2_remove_dir,
	&ext2_open_dir,
	&ext2_close_dir,
	&ext2_free_dir_cookie,
	&ext2_read_dir,
	&ext2_rewind_dir,

	/* attribute directory operations */
	&ext2_open_attr_dir,
	&ext2_close_attr_dir,
	&ext2_free_attr_dir_cookie,
	&ext2_read_attr_dir,
	&ext2_rewind_attr_dir,

	/* attribute operations */
	NULL,
	&ext2_open_attr,
	&ext2_close_attr,
	&ext2_free_attr_cookie,
	&ext2_read_attr,
	NULL,
	&ext2_read_attr_stat,
	NULL,
	NULL,
	NULL,
};


static file_system_module_info sExt2FileSystem = {
	{
		"file_systems/ext2" B_CURRENT_FS_API_VERSION,
		0,
		NULL,
	},

	"ext4",								// short_name
	"Linux Extended File System 2/3/4",	// pretty_name
	B_DISK_SYSTEM_SUPPORTS_WRITING
		| B_DISK_SYSTEM_SUPPORTS_CONTENT_NAME,	// DDM flags

	// scanning
	ext2_identify_partition,
	ext2_scan_partition,
	ext2_free_identify_partition_cookie,
	NULL,	// free_partition_content_cookie()

	&ext2_mount,

	NULL,
};


module_info *modules[] = {
	(module_info *)&sExt2FileSystem,
	NULL,
};
