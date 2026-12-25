/*
 * Copyright 2001-2011, Haiku Inc. All rights reserved.
 * This file may be used under the terms of the MIT License.
 *
 * Authors:
 *		Jérôme Duval
 *		Janito V. Ferreira Filho
 */


#include "InodeAllocator.h"

#include <util/AutoLock.h>

#include "BitmapBlock.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "CachedBlock.h"
// SPDX-SnippetEnd
#include "Inode.h"
#include "Volume.h"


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


InodeAllocator::InodeAllocator(Volume* volume)
	:
	fVolume(volume)
{
	mutex_init(&fLock, "ext2 inode allocator");
}


InodeAllocator::~InodeAllocator()
{
	mutex_destroy(&fLock);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const status_t kNodeRefused = B_BUSY;


/*!	Returns kNodeRefused when the node still belongs to a file, although the bitmap
	says that it is free, or when that cannot be found out. A node that was removed
	has no links; its mode can still be there.
*/
static status_t
check_unused(Volume* volume, ext2_block_group* group, uint32 pos, ino_t id)
{
	// What is behind the nodes that were ever used does not have to be cleared.
	if ((volume->HasChecksumFeature() || volume->HasMetaGroupChecksumFeature())
		&& pos + group->UnusedInodes(volume->Has64bitFeature())
			>= volume->InodesPerGroup())
		return B_OK;

	off_t blockNumber;
	status_t status = volume->GetInodeBlock(id, blockNumber);
	if (status != B_OK)
		return kNodeRefused;

	CachedBlock cached(volume);
	const uint8* block = cached.SetTo(blockNumber);
	if (block == NULL)
		return kNodeRefused;
	const ext2_inode* node = (const ext2_inode*)(block
		+ volume->InodeBlockIndex(id) * volume->InodeSize());
	if (node->NumLinks() == 0)
		return B_OK;

	ERROR("The volume is damaged: inode %" B_PRIdINO " is marked as free, but a "
		"file has it. Nothing can be made until e2fsck has repaired it.\n", id);
	return kNodeRefused;
}
// SPDX-SnippetEnd


/*virtual*/ status_t
InodeAllocator::New(Transaction& transaction, Inode* parent, int32 mode,
	ino_t& id)
{
	// Apply allocation policy
	uint32 preferredBlockGroup = parent != NULL ? (parent->ID() - 1)
		/ parent->GetVolume()->InodesPerGroup() : 0;
	
	return _Allocate(transaction, preferredBlockGroup, S_ISDIR(mode), id);
}


/*virtual*/ status_t
InodeAllocator::Free(Transaction& transaction, ino_t id, bool isDirectory)
{
	TRACE("InodeAllocator::Free(%d, %c)\n", (int)id, isDirectory ? 't' : 'f');
	MutexLocker lock(fLock);

	uint32 numInodes = fVolume->InodesPerGroup();
	uint32 blockGroup = (id - 1) / numInodes;
	ext2_block_group* group;

	status_t status = fVolume->GetBlockGroup(blockGroup, &group);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (group->Flags() & EXT2_BLOCK_GROUP_INODE_UNINIT) {
		ERROR("InodeAllocator::Free(): no inode of group %" B_PRIu32
			" is in use\n", blockGroup);
		return B_BAD_DATA;
	}
	// SPDX-SnippetEnd

	if (blockGroup == fVolume->NumGroups() - 1)
		numInodes = fVolume->NumInodes() - blockGroup * numInodes;

	TRACE("InodeAllocator::Free(): Updating block group data\n");
	group->SetFreeInodes(group->FreeInodes(fVolume->Has64bitFeature()) + 1,
		fVolume->Has64bitFeature());
	if (isDirectory) {
		group->SetUsedDirectories(
			group->UsedDirectories(fVolume->Has64bitFeature()) - 1,
			fVolume->Has64bitFeature());
	}

	uint32 checksum = 0;
	status = _UnmarkInBitmap(transaction,
		group->InodeBitmap(fVolume->Has64bitFeature()), numInodes, id,
		checksum);
	if (status != B_OK)
		return status;
	_SetInodeBitmapChecksum(group, checksum);
	return fVolume->WriteBlockGroup(transaction, blockGroup);
}


status_t
InodeAllocator::_Allocate(Transaction& transaction, uint32 preferredBlockGroup,
	bool isDirectory, ino_t& id)
{
	MutexLocker lock(fLock);

	uint32 blockGroup = preferredBlockGroup;
	uint32 lastBlockGroup = fVolume->NumGroups() - 1;

	for (int i = 0; i < 2; ++i) {
		for (; blockGroup < lastBlockGroup; ++blockGroup) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t status = _AllocateInGroup(transaction, blockGroup,
				isDirectory, id, fVolume->InodesPerGroup());
			if (status == B_OK)
				return B_OK;
			if (status == kNodeRefused)
				return B_BAD_DATA;
			// SPDX-SnippetEnd
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (i == 0) {
			status_t status = _AllocateInGroup(transaction, blockGroup,
				isDirectory, id, fVolume->NumInodes() - blockGroup
					* fVolume->InodesPerGroup());
			if (status == B_OK)
				return B_OK;
			if (status == kNodeRefused)
				return B_BAD_DATA;
		}
		// SPDX-SnippetEnd

		blockGroup = 0;
		lastBlockGroup = preferredBlockGroup;
	}

	ERROR("InodeAllocator::_Allocate() device is full\n");
	return B_DEVICE_FULL;
}


status_t
InodeAllocator::_AllocateInGroup(Transaction& transaction, uint32 blockGroup,
	bool isDirectory, ino_t& id, uint32 numInodes)
{
	ext2_block_group* group;
	status_t status = fVolume->GetBlockGroup(blockGroup, &group);
	if (status != B_OK) {
		ERROR("InodeAllocator::_Allocate() GetBlockGroup() failed\n");
		return status;
	}

	fsblock_t block = group->InodeBitmap(fVolume->Has64bitFeature());
	if (block == 0) {
		ERROR("_AllocateInGroup(%" B_PRIu32 "): inodeBitmap is zero\n",
			blockGroup);
		return B_BAD_VALUE;
	}

	uint32 freeInodes = group->FreeInodes(fVolume->Has64bitFeature());
	if (freeInodes == 0)
		return B_DEVICE_FULL;
	TRACE("InodeAllocator::_Allocate() freeInodes %" B_PRId32 "\n",
		freeInodes);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = _InitGroup(transaction, group, block, fVolume->InodesPerGroup());
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	uint32 pos = 0;
	uint32 checksum = 0;
	status = _MarkInBitmap(transaction, block, blockGroup, 
		fVolume->InodesPerGroup(), pos, checksum);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	id = pos + blockGroup * fVolume->InodesPerGroup() + 1;
	status = check_unused(fVolume, group, pos, id);
	if (status != B_OK)
		return status;

	// Not before: when the bitmap has no free inode after all, _Allocate() goes
	// on with the next group, and that can write these numbers as well.
	group->SetFreeInodes(freeInodes - 1, fVolume->Has64bitFeature());
	if (isDirectory) {
		group->SetUsedDirectories(group->UsedDirectories(
			fVolume->Has64bitFeature()) + 1,
			fVolume->Has64bitFeature());
	}

	// (all of them can be unused)
	if ((fVolume->HasChecksumFeature() || fVolume->HasMetaGroupChecksumFeature())
		&& pos + group->UnusedInodes(fVolume->Has64bitFeature())
			>= fVolume->InodesPerGroup()) {
		group->SetUnusedInodes(fVolume->InodesPerGroup() - pos - 1,
			fVolume->Has64bitFeature());
	}
	// SPDX-SnippetEnd
	_SetInodeBitmapChecksum(group, checksum);
	status = fVolume->WriteBlockGroup(transaction, blockGroup);
	if (status != B_OK)
		return status;

	return status;
}


status_t
InodeAllocator::_MarkInBitmap(Transaction& transaction, fsblock_t bitmapBlock,
	uint32 blockGroup, uint32 numInodes, uint32& pos, uint32& checksum)
{
	BitmapBlock inodeBitmap(fVolume, numInodes);

	if (!inodeBitmap.SetToWritable(transaction, bitmapBlock)) {
		ERROR("Unable to open inode bitmap (block number: %" B_PRIu64
			") for block group %" B_PRIu32 "\n", bitmapBlock, blockGroup);
		return B_IO_ERROR;
	}

	pos = 0;
	inodeBitmap.FindNextUnmarked(pos);

	if (pos == inodeBitmap.NumBits()) {
		ERROR("Even though the block group %" B_PRIu32 " indicates there are "
			"free inodes, no unmarked bit was found in the inode bitmap at "
			"block %" B_PRIu64 " (numInodes %" B_PRIu32 ").\n", blockGroup,
			bitmapBlock, numInodes);
		return B_ERROR;
	}

	if (!inodeBitmap.Mark(pos, 1)) {
		ERROR("Failed to mark bit %" B_PRIu32 " at bitmap block %" B_PRIu64
			"\n", pos, bitmapBlock);
		return B_BAD_DATA;
	}

	checksum = inodeBitmap.Checksum(fVolume->InodesPerGroup());

	return B_OK;
}


status_t
InodeAllocator::_UnmarkInBitmap(Transaction& transaction, fsblock_t bitmapBlock,
	uint32 numInodes, ino_t id, uint32& checksum)
{
	BitmapBlock inodeBitmap(fVolume, numInodes);

	if (!inodeBitmap.SetToWritable(transaction, bitmapBlock)) {
		ERROR("Unable to open inode bitmap at block %" B_PRIu64 "\n",
			bitmapBlock);
		return B_IO_ERROR;
	}

	uint32 pos = (id - 1) % fVolume->InodesPerGroup();
	if (!inodeBitmap.Unmark(pos, 1)) {
		ERROR("Unable to unmark bit %" B_PRIu32 " in inode bitmap block %" 
			B_PRIu64 "\n", pos, bitmapBlock);
		return B_BAD_DATA;
	}

	checksum = inodeBitmap.Checksum(fVolume->InodesPerGroup());

	return B_OK;
}


status_t
InodeAllocator::_InitGroup(Transaction& transaction, ext2_block_group* group,
	fsblock_t bitmapBlock, uint32 numInodes)
{
	uint16 flags = group->Flags();
	if ((flags & EXT2_BLOCK_GROUP_INODE_UNINIT) == 0)
		return B_OK;

	TRACE("InodeAllocator::_InitGroup() initing group\n");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The bits behind the last inode count as used.
	const uint32 bitsPerBlock = fVolume->BlockSize() * 8;
	BitmapBlock inodeBitmap(fVolume, bitsPerBlock);
	if (!inodeBitmap.SetToWritable(transaction, bitmapBlock))
		return B_IO_ERROR;
	inodeBitmap.Unmark(0, bitsPerBlock, true);
	if (numInodes < bitsPerBlock)
		inodeBitmap.Mark(numInodes, bitsPerBlock - numInodes, true);
	// SPDX-SnippetEnd
	group->SetFlags(flags & ~EXT2_BLOCK_GROUP_INODE_UNINIT);

	return B_OK;
}


void
InodeAllocator::_SetInodeBitmapChecksum(ext2_block_group* group, uint32 checksum)
{
	if (fVolume->HasMetaGroupChecksumFeature()) {
		group->inode_bitmap_csum = checksum & 0xffff;
		if (fVolume->GroupDescriptorSize() >= offsetof(ext2_block_group,
			_reserved)) {
			group->inode_bitmap_csum_high = checksum >> 16;
		}
	}
}

