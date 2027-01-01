/*
 * Copyright 2001-2011, Haiku Inc. All rights reserved.
 * This file may be used under the terms of the MIT License.
 *
 * Authors:
 *		Janito V. Ferreira Filho
 *		Jérôme Duval
 */


#include "BlockAllocator.h"

#include <util/AutoLock.h>

#include "BitmapBlock.h"
#include "Inode.h"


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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// what _GetMetadata() finds: the copies at the start of the group, the two
// bitmaps and the inode table
static const int32 kMetadataRanges = 4;

struct block_range {
	uint32	start;
	uint32	end;
};
// SPDX-SnippetEnd


class AllocationBlockGroup : public TransactionListener {
public:
						AllocationBlockGroup();
						~AllocationBlockGroup();

			status_t	Initialize(Volume* volume, uint32 blockGroup,
							uint32 numBits);

			bool		IsFull() const;

			status_t	Allocate(Transaction& transaction, fsblock_t start,
							uint32 length);
			status_t	Free(Transaction& transaction, uint32 start,
							uint32 length);
			status_t	FreeAll(Transaction& transaction);
			status_t	Check(uint32 start, uint32 length);

			uint32		NumBits() const;
			uint32		FreeBits() const;
			fsblock_t	Start() const;

			fsblock_t	LargestStart() const;
			uint32		LargestLength() const;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void		GetMetadataBlocks(fsblock_t* starts,
							uint32* lengths);
			// SPDX-SnippetEnd

			// TransactionListener implementation
			void		TransactionDone(bool success);
			void		RemovedFromTransaction();

private:
			status_t	_ScanFreeRanges(bool verify = false);
			void		_AddFreeRange(uint32 start, uint32 length);
			void		_LockInTransaction(Transaction& transaction);
			status_t	_InitGroup(Transaction& transaction);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			bool		_HasSuperBlockCopy();
			uint32		_NumDescriptorBlocks();
			void		_GetMetadata(block_range* ranges);
			void		_FindUninitRanges();
			// SPDX-SnippetEnd
			void		_SetBlockBitmapChecksum(BitmapBlock& block);
			bool		_VerifyBlockBitmapChecksum(BitmapBlock& block);

			Volume*		fVolume;
			uint32		fBlockGroup;
			ext2_block_group* fGroupDescriptor;

			mutex		fLock;
			mutex		fTransactionLock;
			int32		fCurrentTransaction;

			fsblock_t	fStart;
			uint32		fNumBits;
			fsblock_t	fBitmapBlock;

			uint32		fFreeBits;
			uint32		fFirstFree;
			uint32		fLargestStart;
			uint32		fLargestLength;
			
			uint32		fPreviousFreeBits;
			uint32		fPreviousFirstFree;
			uint32		fPreviousLargestStart;
			uint32		fPreviousLargestLength;
};


AllocationBlockGroup::AllocationBlockGroup()
	:
	fVolume(NULL),
	fBlockGroup(0),
	fGroupDescriptor(NULL),
	fCurrentTransaction(-1),
	fStart(0),
	fNumBits(0),
	fBitmapBlock(0),
	fFreeBits(0),
	fFirstFree(0),
	fLargestStart(0),
	fLargestLength(0),
	fPreviousFreeBits(0),
	fPreviousFirstFree(0),
	fPreviousLargestStart(0),
	fPreviousLargestLength(0)
{
	mutex_init(&fLock, "ext2 allocation block group");
	mutex_init(&fTransactionLock, "ext2 allocation block group transaction");
}


AllocationBlockGroup::~AllocationBlockGroup()
{
	mutex_destroy(&fLock);
	mutex_destroy(&fTransactionLock);
}


status_t
AllocationBlockGroup::Initialize(Volume* volume, uint32 blockGroup,
	uint32 numBits)
{
	fVolume = volume;
	fBlockGroup = blockGroup;
	fNumBits = numBits;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fStart = (fsblock_t)blockGroup * fVolume->BlocksPerGroup()
		+ fVolume->FirstDataBlock();
	// SPDX-SnippetEnd

	status_t status = fVolume->GetBlockGroup(blockGroup, &fGroupDescriptor);
	if (status != B_OK)
		return status;

	fBitmapBlock = fGroupDescriptor->BlockBitmap(fVolume->Has64bitFeature());
	if (fBitmapBlock == 0) {
		ERROR("AllocationBlockGroup(%" B_PRIu32 ")::Initialize(): "
			"blockBitmap is zero\n", fBlockGroup);
		return B_BAD_VALUE;
	}

	if (fGroupDescriptor->Flags() & EXT2_BLOCK_GROUP_BLOCK_UNINIT) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		_FindUninitRanges();
		// what a failed transaction goes back to
		fPreviousFreeBits = fFreeBits;
		fPreviousFirstFree = fFirstFree;
		fPreviousLargestStart = fLargestStart;
		fPreviousLargestLength = fLargestLength;
		// SPDX-SnippetEnd
		TRACE("Group %" B_PRIu32 " is uninit\n", fBlockGroup);
		return B_OK;
	}
	
	status = _ScanFreeRanges(true);
	if (status != B_OK)
		return status;

	if (fGroupDescriptor->FreeBlocks(fVolume->Has64bitFeature())
		!= fFreeBits) {
		ERROR("AllocationBlockGroup(%" B_PRIu32 ",%" B_PRIu64 ")::Initialize()"
			": Mismatch between counted free blocks (%" B_PRIu32 "/%" B_PRIu32
			") and what is set on the group descriptor (%" B_PRIu32 ")\n",
			fBlockGroup, fBitmapBlock, fFreeBits, fNumBits,
			fGroupDescriptor->FreeBlocks(fVolume->Has64bitFeature()));
		return B_BAD_DATA;
	}

	fPreviousFreeBits = fFreeBits;
	fPreviousFirstFree = fFirstFree;
	fPreviousLargestStart = fLargestStart;
	fPreviousLargestLength = fLargestLength;
	
	return status;
}


status_t
AllocationBlockGroup::_ScanFreeRanges(bool verify)
{
	TRACE("AllocationBlockGroup::_ScanFreeRanges() for group %" B_PRIu32 "\n",
		fBlockGroup);
	BitmapBlock block(fVolume, fNumBits);

	if (!block.SetTo(fBitmapBlock))
		return B_ERROR;

	if (verify && !_VerifyBlockBitmapChecksum(block)) {
		ERROR("AllocationBlockGroup(%" B_PRIu32 ")::_ScanFreeRanges(): "
			"blockGroup verification failed\n", fBlockGroup);
		return B_BAD_DATA;
	}

	fFreeBits = 0;
	uint32 start = 0;
	uint32 end = 0;

	while (end < fNumBits) {
		block.FindNextUnmarked(start);
		ASSERT(block.CheckMarked(end, start - end));
		end = start;

		if (start != block.NumBits()) {
			block.FindNextMarked(end);
			_AddFreeRange(start, end - start);
			ASSERT(block.CheckUnmarked(fLargestStart, fLargestLength));
			start = end;
		}
	}

	return B_OK;
}


bool
AllocationBlockGroup::IsFull() const
{
	return fFreeBits == 0;
}


status_t
AllocationBlockGroup::Allocate(Transaction& transaction, fsblock_t _start,
	uint32 length)
{
	uint32 start = _start - fStart;
	TRACE("AllocationBlockGroup::Allocate(%" B_PRIu32 ",%" B_PRIu32 ")\n",
		start, length);
	if (length == 0)
		return B_OK;

	uint32 end = start + length;
	if (end > fNumBits)
		return B_BAD_VALUE;

	_LockInTransaction(transaction);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = _InitGroup(transaction);
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	BitmapBlock block(fVolume, fNumBits);

	if (!block.SetToWritable(transaction, fBitmapBlock))
		return B_ERROR;

	TRACE("AllocationBlockGroup::Allocate(): Largest range in %" B_PRIu32 "-%"
		B_PRIu32 "\n", fLargestStart, fLargestStart + fLargestLength);
	ASSERT(block.CheckUnmarked(fLargestStart, fLargestLength));
	
	if (!block.Mark(start, length)) {
		ERROR("Failed to allocate blocks from %" B_PRIu32 " to %" B_PRIu32
			". Some were already allocated.\n", start, start + length);
		return B_ERROR;
	}

	fFreeBits -= length;
	fGroupDescriptor->SetFreeBlocks(fFreeBits, fVolume->Has64bitFeature());
	_SetBlockBitmapChecksum(block);
	fVolume->WriteBlockGroup(transaction, fBlockGroup);

	if (start == fLargestStart) {
		if (fFirstFree == fLargestStart)
			fFirstFree += length;

		fLargestStart += length;
		fLargestLength -= length;
	} else if (start + length == fLargestStart + fLargestLength) {
		fLargestLength -= length;
	} else if (start < fLargestStart + fLargestLength
			&& start > fLargestStart) {
		uint32 firstLength = start - fLargestStart;
		uint32 secondLength = fLargestStart + fLargestLength
			- (start + length);

		if (firstLength >= secondLength) {
			fLargestLength = firstLength;
		} else {
			fLargestLength = secondLength;
			fLargestStart = start + length;
		}
	} else {
		// No need to revalidate the largest free range
		return B_OK;
	}

	TRACE("AllocationBlockGroup::Allocate(): Largest range in %" B_PRIu32 "-%"
		B_PRIu32 "\n", fLargestStart, fLargestStart + fLargestLength);
	ASSERT(block.CheckUnmarked(fLargestStart, fLargestLength));

	if (fLargestLength < fNumBits / 2)
		block.FindLargestUnmarkedRange(fLargestStart, fLargestLength);
	ASSERT(block.CheckUnmarked(fLargestStart, fLargestLength));

	return B_OK;
}


status_t
AllocationBlockGroup::Free(Transaction& transaction, uint32 start,
	uint32 length)
{
	TRACE("AllocationBlockGroup::Free(): start: %" B_PRIu32 ", length %"
		B_PRIu32 "\n", start, length);

	if (length == 0)
		return B_OK;

	uint32 end = start + length;
	if (end > fNumBits)
		return B_BAD_VALUE;

	_LockInTransaction(transaction);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fGroupDescriptor->Flags() & EXT2_BLOCK_GROUP_BLOCK_UNINIT) {
		ERROR("AllocationBlockGroup::Free(): no block of group %" B_PRIu32
			" is in use\n", fBlockGroup);
		return B_BAD_DATA;
	}
	// SPDX-SnippetEnd

	BitmapBlock block(fVolume, fNumBits);

	if (!block.SetToWritable(transaction, fBitmapBlock))
		return B_ERROR;

	TRACE("AllocationBlockGroup::Free(): Largest range in %" B_PRIu32 "-%"
		B_PRIu32 "\n", fLargestStart, fLargestStart + fLargestLength);
	ASSERT(block.CheckUnmarked(fLargestStart, fLargestLength));

	if (!block.Unmark(start, length)) {
		ERROR("Failed to free blocks from %" B_PRIu32 " to %" B_PRIu32
			". Some were already freed.\n", start, start + length);
		return B_ERROR;
	}

	TRACE("AllocationGroup::Free(): Unmarked bits in bitmap\n");

	if (fFirstFree > start)
		fFirstFree = start;

	if (start + length == fLargestStart) {
		fLargestStart = start;
		fLargestLength += length;
	} else if (start == fLargestStart + fLargestLength) {
		fLargestLength += length;
	} else if (fLargestLength <= fNumBits / 2) {
		// May have merged with some free blocks, becoming the largest
		uint32 newEnd = start + length;
		block.FindNextMarked(newEnd);

		uint32 newStart = start;
		block.FindPreviousMarked(newStart);
		newStart++;

		if (newEnd - newStart > fLargestLength) {
			fLargestLength = newEnd - newStart;
			fLargestStart = newStart;
		}
	}

	TRACE("AllocationBlockGroup::Free(): Largest range in %" B_PRIu32 "-%"
		B_PRIu32 "\n", fLargestStart, fLargestStart + fLargestLength);
	ASSERT(block.CheckUnmarked(fLargestStart, fLargestLength));

	fFreeBits += length;
	fGroupDescriptor->SetFreeBlocks(fFreeBits, fVolume->Has64bitFeature());
	_SetBlockBitmapChecksum(block);
	fVolume->WriteBlockGroup(transaction, fBlockGroup);

	return B_OK;
}


status_t
AllocationBlockGroup::FreeAll(Transaction& transaction)
{
	return Free(transaction, 0, fNumBits);
}


uint32
AllocationBlockGroup::NumBits() const
{
	return fNumBits;
}


uint32
AllocationBlockGroup::FreeBits() const
{
	return fFreeBits;
}


fsblock_t
AllocationBlockGroup::Start() const
{
	return fStart;
}


fsblock_t
AllocationBlockGroup::LargestStart() const
{
	return fStart + fLargestStart;
}


uint32
AllocationBlockGroup::LargestLength() const
{
	return fLargestLength;
}


void
AllocationBlockGroup::_AddFreeRange(uint32 start, uint32 length)
{
	if (IsFull()) {
		fFirstFree = start;
		fLargestStart = start;
		fLargestLength = length;
	} else if (length > fLargestLength) {
		fLargestStart = start;
		fLargestLength = length;
	}

	fFreeBits += length;
}


void
AllocationBlockGroup::_LockInTransaction(Transaction& transaction)
{
	mutex_lock(&fLock);

	if (transaction.ID() != fCurrentTransaction) {
		mutex_unlock(&fLock);

		mutex_lock(&fTransactionLock);
		mutex_lock(&fLock);

		fCurrentTransaction = transaction.ID();
		transaction.AddListener(this);
	}

	mutex_unlock(&fLock);
}


status_t
AllocationBlockGroup::_InitGroup(Transaction& transaction)
{
	TRACE("AllocationBlockGroup::_InitGroup()\n");
	uint16 flags = fGroupDescriptor->Flags();
	if ((flags & EXT2_BLOCK_GROUP_BLOCK_UNINIT) == 0)
		return B_OK;

	TRACE("AllocationBlockGroup::_InitGroup() initing\n");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The last group can be shorter: what is behind it counts as used.
	const uint32 bitsPerBlock = fVolume->BlockSize() * 8;
	BitmapBlock blockBitmap(fVolume, bitsPerBlock);
	if (!blockBitmap.SetToWritable(transaction, fBitmapBlock))
		return B_ERROR;

	blockBitmap.Unmark(0, bitsPerBlock, true);
	if (fNumBits < bitsPerBlock)
		blockBitmap.Mark(fNumBits, bitsPerBlock - fNumBits, true);

	block_range ranges[kMetadataRanges];
	_GetMetadata(ranges);
	for (int32 i = 0; i < kMetadataRanges; i++) {
		if (ranges[i].start < ranges[i].end) {
			blockBitmap.Mark(ranges[i].start, ranges[i].end - ranges[i].start,
				true);
		}
	}
	// SPDX-SnippetEnd

	fGroupDescriptor->SetFlags(flags & ~EXT2_BLOCK_GROUP_BLOCK_UNINIT);
	_SetBlockBitmapChecksum(blockBitmap);
	fVolume->WriteBlockGroup(transaction, fBlockGroup);

	status_t status = _ScanFreeRanges();
	if (status != B_OK)
		return status;

	if (fGroupDescriptor->FreeBlocks(fVolume->Has64bitFeature())
		!= fFreeBits) {
		ERROR("AllocationBlockGroup(%" B_PRIu32 ",%" B_PRIu64 ")::_InitGroup()"
			": Mismatch between counted free blocks (%" B_PRIu32 "/%" B_PRIu32
			") and what is set on the group descriptor (%" B_PRIu32 ")\n",
			fBlockGroup, fBitmapBlock, fFreeBits, fNumBits,
			fGroupDescriptor->FreeBlocks(fVolume->Has64bitFeature()));
		return B_BAD_DATA;
	}

	TRACE("AllocationBlockGroup::_InitGroup() init OK\n");

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether the group starts with a copy of the super block, and of the group
	descriptors.
*/
bool
AllocationBlockGroup::_HasSuperBlockCopy()
{
	if (fBlockGroup == 0)
		return true;

	const ext2_super_block& superBlock = fVolume->SuperBlock();
	if ((superBlock.CompatibleFeatures() & EXT2_FEATURE_SPARSESUPER2) != 0) {
		return fBlockGroup == superBlock.BackupGroup(0)
			|| fBlockGroup == superBlock.BackupGroup(1);
	}
	if ((superBlock.ReadOnlyFeatures()
			& EXT2_READ_ONLY_FEATURE_SPARSE_SUPER) == 0) {
		return true;
	}

	// Only group 1 and the powers of 3, 5 and 7 have one.
	const uint32 kBases[] = { 3, 5, 7 };
	for (int32 i = 0; i < 3; i++) {
		uint32 rest = fBlockGroup;
		while (rest % kBases[i] == 0)
			rest /= kBases[i];
		if (rest == 1)
			return true;
	}
	return false;
}


/*!	The number of blocks with group descriptors at the start of the group, those
	reserved for more of them included.
*/
uint32
AllocationBlockGroup::_NumDescriptorBlocks()
{
	const ext2_super_block& superBlock = fVolume->SuperBlock();
	const uint32 perBlock
		= fVolume->BlockSize() / fVolume->GroupDescriptorSize();

	if (fVolume->HasMetaGroupFeature()) {
		// The descriptors of "perBlock" groups are in the first of them, with
		// copies in the second and the last one.
		if (fBlockGroup / perBlock >= superBlock.FirstMetaBlockGroup()) {
			const uint32 index = fBlockGroup % perBlock;
			return index <= 1 || index == perBlock - 1 ? 1 : 0;
		}
		return _HasSuperBlockCopy() ? superBlock.FirstMetaBlockGroup() : 0;
	}

	if (!_HasSuperBlockCopy())
		return 0;
	return (fVolume->NumGroups() + perBlock - 1) / perBlock
		+ superBlock.ReservedGDTBlocks();
}


/*!	The blocks that the file system itself has for this group: kMetadataRanges
	of them. The bitmaps and the inode table may be in another group.
*/
void
AllocationBlockGroup::GetMetadataBlocks(fsblock_t* starts, uint32* lengths)
{
	const bool has64bits = fVolume->Has64bitFeature();
	const uint32 inodesPerBlock = fVolume->BlockSize() / fVolume->InodeSize();

	starts[0] = fStart;
	lengths[0] = (_HasSuperBlockCopy() ? 1 : 0) + _NumDescriptorBlocks();
	starts[1] = fBitmapBlock;
	lengths[1] = 1;
	starts[2] = fGroupDescriptor->InodeBitmap(has64bits);
	lengths[2] = 1;
	starts[3] = fGroupDescriptor->InodeTable(has64bits);
	lengths[3]
		= (fVolume->InodesPerGroup() + inodesPerBlock - 1) / inodesPerBlock;
}


/*!	Where the file system itself uses blocks of this group, when nothing else
	does yet. A range can be empty.
*/
void
AllocationBlockGroup::_GetMetadata(block_range* ranges)
{
	fsblock_t starts[kMetadataRanges];
	uint32 lengths[kMetadataRanges];
	GetMetadataBlocks(starts, lengths);

	const fsblock_t groupEnd = fStart + fNumBits;
	for (int32 i = 0; i < kMetadataRanges; i++) {
		// The bitmaps and the inode table may be in another group.
		const fsblock_t start = max_c(starts[i], fStart);
		const fsblock_t end = min_c(starts[i] + lengths[i], groupEnd);
		ranges[i].start = start < end ? start - fStart : 0;
		ranges[i].end = start < end ? end - fStart : 0;
	}
}


/*!	Finds the free blocks of a group that has no bitmap yet. */
void
AllocationBlockGroup::_FindUninitRanges()
{
	block_range ranges[kMetadataRanges];
	_GetMetadata(ranges);

	fFreeBits = 0;
	uint32 position = 0;
	while (position < fNumBits) {
		uint32 end = fNumBits;
		uint32 usedEnd = position;
		for (int32 i = 0; i < kMetadataRanges; i++) {
			if (ranges[i].start > position)
				end = min_c(end, ranges[i].start);
			else
				usedEnd = max_c(usedEnd, ranges[i].end);
		}
		if (usedEnd > position) {
			position = usedEnd;
			continue;
		}
		_AddFreeRange(position, end - position);
		position = end;
	}

	const uint32 freeBlocks
		= fGroupDescriptor->FreeBlocks(fVolume->Has64bitFeature());
	if (fFreeBits != freeBlocks) {
		ERROR("AllocationBlockGroup(%" B_PRIu32 "): %" B_PRIu32 " free blocks "
			"in a group without a bitmap, not %" B_PRIu32 ". It is not used.\n",
			fBlockGroup, freeBlocks, fFreeBits);
		fFreeBits = freeBlocks;
		fLargestLength = 0;
	}
}
// SPDX-SnippetEnd


void
AllocationBlockGroup::_SetBlockBitmapChecksum(BitmapBlock& block)
{
	if (fVolume->HasMetaGroupChecksumFeature()) {
		uint32 checksum = block.Checksum(fVolume->BlocksPerGroup());
		fGroupDescriptor->block_bitmap_csum = checksum & 0xffff;
		if (fVolume->GroupDescriptorSize() >= offsetof(ext2_block_group,
			inode_bitmap_high)) {
			fGroupDescriptor->block_bitmap_csum_high = checksum >> 16;
		}
	}
}


bool
AllocationBlockGroup::_VerifyBlockBitmapChecksum(BitmapBlock& block) {
	if (fVolume->HasMetaGroupChecksumFeature()) {
		uint32 checksum = block.Checksum(fVolume->BlocksPerGroup());
		uint32 provided = fGroupDescriptor->block_bitmap_csum;
		if (fVolume->GroupDescriptorSize() >= offsetof(ext2_block_group,
			inode_bitmap_high)) {
			provided |= (fGroupDescriptor->block_bitmap_csum_high << 16);
		} else
			checksum &= 0xffff;
		return provided == checksum;
	}
	return true;
}


void
AllocationBlockGroup::TransactionDone(bool success)
{
	if (success) {
		TRACE("AllocationBlockGroup::TransactionDone(): The transaction "
			"succeeded, discarding previous state\n");
		fPreviousFreeBits = fFreeBits;
		fPreviousFirstFree = fFirstFree;
		fPreviousLargestStart = fLargestStart;
		fPreviousLargestLength = fLargestLength;
	} else {
		TRACE("AllocationBlockGroup::TransactionDone(): The transaction "
			"failed, restoring to previous state\n");
		fFreeBits = fPreviousFreeBits;
		fFirstFree = fPreviousFirstFree;
		fLargestStart = fPreviousLargestStart;
		fLargestLength = fPreviousLargestLength;
	}
}


void
AllocationBlockGroup::RemovedFromTransaction()
{
	mutex_unlock(&fTransactionLock);
	fCurrentTransaction = -1;
}


BlockAllocator::BlockAllocator(Volume* volume)
	:
	fVolume(volume),
	fGroups(NULL),
	fBlocksPerGroup(0),
	fNumBlocks(0),
	fNumGroups(0),
	fFirstBlock(0)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fSystemRanges = NULL;
	fSystemRangeCount = 0;
	fSystemRangeMax = 0;
	// SPDX-SnippetEnd
	mutex_init(&fLock, "ext2 block allocator");
}


BlockAllocator::~BlockAllocator()
{
	mutex_destroy(&fLock);

	if (fGroups != NULL)
		delete [] fGroups;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	free(fSystemRanges);
	// SPDX-SnippetEnd
}


status_t
BlockAllocator::Initialize()
{
	fBlocksPerGroup = fVolume->BlocksPerGroup();
	fNumGroups = fVolume->NumGroups();
	fFirstBlock = fVolume->FirstDataBlock();
	fNumBlocks = fVolume->NumBlocks();
	
	TRACE("BlockAllocator::Initialize(): blocks per group: %" B_PRIu32
		", block groups: %" B_PRIu32 ", first block: %" B_PRIu64
		", num blocks: %" B_PRIu64 "\n", fBlocksPerGroup, fNumGroups,
		fFirstBlock, fNumBlocks);

	fGroups = new(std::nothrow) AllocationBlockGroup[fNumGroups];
	if (fGroups == NULL)
		return B_NO_MEMORY;

	TRACE("BlockAllocator::Initialize(): allocated allocation block groups\n");

	mutex_lock(&fLock);
		// Released by _Initialize

#if 0
	thread_id id = spawn_kernel_thread(
		(thread_func)BlockAllocator::_Initialize, "ext2 block allocator",
		B_LOW_PRIORITY, this);
	if (id < B_OK)
		return _Initialize(this);

	mutex_transfer_lock(&fLock, id);

	return resume_thread(id);
#else
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = _Initialize(this);
	if (status == B_OK)
		status = _FindSystemBlocks();
	return status;
	// SPDX-SnippetEnd
#endif
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Collects where the file system keeps its own things, the journal included.
	A damaged file can have such a number. Writing to that file, or giving its
	blocks back, would spoil the rest of the volume.
*/
status_t
BlockAllocator::_FindSystemBlocks()
{
	for (uint32 i = 0; i < fNumGroups; i++) {
		fsblock_t starts[kMetadataRanges];
		uint32 lengths[kMetadataRanges];
		fGroups[i].GetMetadataBlocks(starts, lengths);

		for (int32 j = 0; j < kMetadataRanges; j++) {
			status_t status = _AddSystemBlocks(starts[j], lengths[j]);
			if (status != B_OK)
				return status;
		}
	}

	Inode* journal = fVolume->JournalInode();
	const off_t journalSize = journal != NULL ? journal->Size() : 0;
	off_t offset = 0;
	while (offset < journalSize) {
		fsblock_t block;
		uint32 count = 1;
		status_t status = journal->FindBlock(offset, block, &count);
		if (status != B_OK)
			return status;
		if (count == 0)
			return B_BAD_DATA;
		if (block != 0) {
			status = _AddSystemBlocks(block, count);
			if (status != B_OK)
				return status;
		}
		offset += (off_t)count << fVolume->BlockShift();
	}

	qsort(fSystemRanges, fSystemRangeCount, sizeof(system_range),
		&_CompareRanges);

	uint32 last = 0;
	for (uint32 i = 1; i < fSystemRangeCount; i++) {
		if (fSystemRanges[i].start <= fSystemRanges[last].end) {
			fSystemRanges[last].end
				= max_c(fSystemRanges[last].end, fSystemRanges[i].end);
		} else
			fSystemRanges[++last] = fSystemRanges[i];
	}
	fSystemRangeCount = last + 1;

	// most volumes have all of this in a few places
	system_range* ranges = (system_range*)realloc(fSystemRanges,
		fSystemRangeCount * sizeof(system_range));
	if (ranges != NULL)
		fSystemRanges = ranges;
	return B_OK;
}


status_t
BlockAllocator::_AddSystemBlocks(fsblock_t start, uint32 length)
{
	if (length == 0)
		return B_OK;

	// the next part of the same thing, as the inode tables of many groups are
	if (fSystemRangeCount > 0
		&& fSystemRanges[fSystemRangeCount - 1].end == start) {
		fSystemRanges[fSystemRangeCount - 1].end += length;
		return B_OK;
	}

	if (fSystemRangeCount == fSystemRangeMax) {
		const uint32 newMax = max_c(fSystemRangeMax * 2, (uint32)64);
		system_range* ranges = (system_range*)realloc(fSystemRanges,
			newMax * sizeof(system_range));
		if (ranges == NULL)
			return B_NO_MEMORY;
		fSystemRanges = ranges;
		fSystemRangeMax = newMax;
	}

	fSystemRanges[fSystemRangeCount].start = start;
	fSystemRanges[fSystemRangeCount].end = start + length;
	fSystemRangeCount++;
	return B_OK;
}


/*static*/ int
BlockAllocator::_CompareRanges(const void* _a, const void* _b)
{
	const system_range* a = (const system_range*)_a;
	const system_range* b = (const system_range*)_b;
	if (a->start == b->start)
		return 0;
	return a->start < b->start ? -1 : 1;
}


/*!	Whether one of these blocks belongs to the file system itself. */
bool
BlockAllocator::IsSystemBlock(fsblock_t start, uint32 length) const
{
	// the first range that ends behind the start
	uint32 low = 0;
	uint32 high = fSystemRangeCount;
	while (low < high) {
		const uint32 middle = low + (high - low) / 2;
		if (fSystemRanges[middle].end > start)
			high = middle;
		else
			low = middle + 1;
	}
	return low < fSystemRangeCount
		&& fSystemRanges[low].start < start + length;
}
// SPDX-SnippetEnd


status_t
BlockAllocator::AllocateBlocks(Transaction& transaction, uint32 minimum,
	uint32 maximum, uint32& blockGroup, fsblock_t& start, uint32& length)
{
	TRACE("BlockAllocator::AllocateBlocks()\n");
	MutexLocker lock(fLock);
	TRACE("BlockAllocator::AllocateBlocks(): Acquired lock\n");

	TRACE("BlockAllocator::AllocateBlocks(): transaction: %" B_PRId32 ", min: "
		"%" B_PRIu32 ", max: %" B_PRIu32 ", block group: %" B_PRIu32 ", start:"
		" %" B_PRIu64 ", num groups: %" B_PRIu32 "\n", transaction.ID(),
		minimum, maximum, blockGroup, start, fNumGroups);

	fsblock_t bestStart = 0;
	uint32 bestLength = 0;
	uint32 bestGroup = 0;

	uint32 groupNum = blockGroup;

	AllocationBlockGroup* last = &fGroups[fNumGroups];
	AllocationBlockGroup* group = &fGroups[blockGroup];

	for (int32 iterations = 0; iterations < 2; iterations++) {
		for (; group < last; ++group, ++groupNum) {
			TRACE("BlockAllocator::AllocateBlocks(): Group %" B_PRIu32
				" has largest length of %" B_PRIu32 "\n", groupNum,
				group->LargestLength());

			if (group->LargestLength() > bestLength) {
				if (start <= group->LargestStart()) {
					bestStart = group->LargestStart();
					bestLength = group->LargestLength();
					bestGroup = groupNum;

					TRACE("BlockAllocator::AllocateBlocks(): Found a better "
						"range: block group: %" B_PRIu32 ", %" B_PRIu64 "-%"
						B_PRIu64 "\n", groupNum, bestStart,
						bestStart + bestLength);

					if (bestLength >= maximum)
						break;
				}
			}

			start = 0;
		}

		if (bestLength >= maximum)
			break;

		groupNum = 0;

		group = &fGroups[0];
		last = &fGroups[blockGroup + 1];
	}

	if (bestLength < minimum) {
		TRACE("BlockAllocator::AllocateBlocks(): best range (length %" B_PRIu32
			") doesn't have minimum length of %" B_PRIu32 "\n", bestLength,
			minimum);
		return B_DEVICE_FULL;
	}

	if (bestLength > maximum)
		bestLength = maximum;

	TRACE("BlockAllocator::AllocateBlocks(): Selected range: block group %"
		B_PRIu32 ", %" B_PRIu64 "-%" B_PRIu64 "\n", bestGroup, bestStart,
		bestStart + bestLength);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The bitmap of a damaged volume can call these free.
	if (IsSystemBlock(bestStart, bestLength)) {
		ERROR("BlockAllocator::AllocateBlocks(): the blocks from %" B_PRIu64
			" on, %" B_PRIu32 " of them, are marked free, but belong to the "
			"file system itself\n", bestStart, bestLength);
		return B_BAD_DATA;
	}
	// SPDX-SnippetEnd

	status_t status = fGroups[bestGroup].Allocate(transaction, bestStart,
		bestLength);
	if (status != B_OK) {
		TRACE("BlockAllocator::AllocateBlocks(): Failed to allocate %" B_PRIu32
		" blocks inside block group %" B_PRIu32 ".\n", bestLength, bestGroup);
		return status;
	}

	start = bestStart;
	length = bestLength;
	blockGroup = bestGroup;

	return B_OK;
}


status_t
BlockAllocator::Allocate(Transaction& transaction, Inode* inode,
	off_t numBlocks, uint32 minimum, fsblock_t& start, uint32& allocated)
{
	if (numBlocks <= 0)
		return B_ERROR;
	if (start > fNumBlocks)
		return B_BAD_VALUE;

	uint32 group = inode->ID() / fVolume->InodesPerGroup();

	if (inode->Size() > 0) {
		// Try to allocate near it's last blocks
		ext2_data_stream* dataStream = &inode->Node().stream;
		uint32 numBlocks = inode->Size() / fVolume->BlockSize() + 1;
		uint32 lastBlock = 0;

		// DANGER! What happens with sparse files?
		if (numBlocks < EXT2_DIRECT_BLOCKS) {
			// Only direct blocks
			lastBlock = dataStream->direct[numBlocks];
		} else {
			numBlocks -= EXT2_DIRECT_BLOCKS - 1;
			uint32 numIndexes = fVolume->BlockSize() / 4;
				// block size / sizeof(int32)
			uint32 numIndexes2 = numIndexes * numIndexes;
			uint32 numIndexes3 = numIndexes2 * numIndexes;
			uint32 indexesInIndirect = numIndexes;
			uint32 indexesInDoubleIndirect = indexesInIndirect
				+ numIndexes2;
			// uint32 indexesInTripleIndirect = indexesInDoubleIndirect
				// + numIndexes3;

			uint32 doubleIndirectBlock = EXT2_DIRECT_BLOCKS + 1;
			uint32 indirectBlock = EXT2_DIRECT_BLOCKS;

			CachedBlock cached(fVolume);
			uint32* indirectData;

			if (numBlocks > indexesInDoubleIndirect) {
				// Triple indirect blocks
				indirectData = (uint32*)cached.SetTo(EXT2_DIRECT_BLOCKS + 2);
				if (indirectData == NULL)
					return B_IO_ERROR;

				uint32 index = (numBlocks - indexesInDoubleIndirect)
					/ numIndexes3;
				doubleIndirectBlock = indirectData[index];
			}

			if (numBlocks > indexesInIndirect) {
				// Double indirect blocks
				indirectData = (uint32*)cached.SetTo(doubleIndirectBlock);
				if (indirectData == NULL)
					return B_IO_ERROR;

				uint32 index = (numBlocks - indexesInIndirect) / numIndexes2;
				indirectBlock = indirectData[index];
			}

			indirectData = (uint32*)cached.SetTo(indirectBlock);
				if (indirectData == NULL)
					return B_IO_ERROR;

			uint32 index = numBlocks / numIndexes;
			lastBlock = indirectData[index];
		}

		group = (lastBlock - fFirstBlock) / fBlocksPerGroup;
	}

	// TODO: Apply some more policies

	return AllocateBlocks(transaction, minimum, minimum + 8, group, start,
		allocated);
}


status_t
BlockAllocator::Free(Transaction& transaction, fsblock_t start, uint32 length)
{
	TRACE("BlockAllocator::Free(%" B_PRIu64 ", %" B_PRIu32 ")\n", start,
		length);
	MutexLocker lock(fLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (length == 0)
		return B_OK;

	// The numbers come from the disk. (the first block has the super block)
	if (start <= fFirstBlock || start >= fNumBlocks
		|| length > fNumBlocks - start) {
		ERROR("BlockAllocator::Free(): the blocks from %" B_PRIu64 " on, %"
			B_PRIu32 " of them, are not all on the volume\n", start, length);
		return B_BAD_DATA;
	}
	if (IsSystemBlock(start, length)) {
		ERROR("BlockAllocator::Free(): the blocks from %" B_PRIu64 " on, %"
			B_PRIu32 " of them, belong to the file system itself\n", start,
			length);
		return B_BAD_DATA;
	}
	// SPDX-SnippetEnd

	TRACE("BlockAllocator::Free(): first block: %" B_PRIu64
		", blocks per group: %" B_PRIu32 "\n", fFirstBlock, fBlocksPerGroup);

	start -= fFirstBlock;
	off_t end = start + length - 1;

	uint32 group = start / fBlocksPerGroup;
	uint32 lastGroup = end / fBlocksPerGroup;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (lastGroup >= fNumGroups)
		return B_BAD_DATA;
	// SPDX-SnippetEnd
	start = start % fBlocksPerGroup;

	if (group == lastGroup)
		return fGroups[group].Free(transaction, start, length);

	TRACE("BlockAllocator::Free(): Freeing from group %" B_PRIu32 ": %"
		B_PRIu64 ", %" B_PRIu64 "\n", group,
		start, fGroups[group].NumBits() - start);

	status_t status = fGroups[group].Free(transaction, start,
		fGroups[group].NumBits() - start);
	if (status != B_OK)
		return status;

	for (++group; group < lastGroup; ++group) {
		TRACE("BlockAllocator::Free(): Freeing all from group %" B_PRIu32 "\n",
			group);
		status = fGroups[group].FreeAll(transaction);
		if (status != B_OK)
			return status;
	}

	TRACE("BlockAllocator::Free(): Freeing from group %" B_PRIu32 ": 0-%"
		B_PRIu64 " \n", group, end % fBlocksPerGroup);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return fGroups[group].Free(transaction, 0, end % fBlocksPerGroup + 1);
	// SPDX-SnippetEnd
}


/*static*/ status_t
BlockAllocator::_Initialize(BlockAllocator* allocator)
{
	TRACE("BlockAllocator::_Initialize()\n");
	// fLock is already heald
	Volume* volume = allocator->fVolume;

	AllocationBlockGroup* groups = allocator->fGroups;
	uint32 numGroups = allocator->fNumGroups - 1;

	off_t freeBlocks = 0;
	TRACE("BlockAllocator::_Initialize(): free blocks: %" B_PRIdOFF "\n",
		freeBlocks);

	for (uint32 i = 0; i < numGroups; ++i) {
		status_t status = groups[i].Initialize(volume, i, 
			allocator->fBlocksPerGroup);
		if (status != B_OK) {
			mutex_unlock(&allocator->fLock);
			return status;
		}

		freeBlocks += groups[i].FreeBits();
		TRACE("BlockAllocator::_Initialize(): free blocks: %" B_PRIdOFF "\n",
			freeBlocks);
	}
	
	// Last block group may have less blocks
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = groups[numGroups].Initialize(volume, numGroups,
		allocator->fNumBlocks
			- (fsblock_t)allocator->fBlocksPerGroup * numGroups
			- allocator->fFirstBlock);
	// SPDX-SnippetEnd
	if (status != B_OK) {
		mutex_unlock(&allocator->fLock);
		return status;
	}
	
	freeBlocks += groups[numGroups].FreeBits();

	TRACE("BlockAllocator::_Initialize(): free blocks: %" B_PRIdOFF "\n",
		freeBlocks);

	mutex_unlock(&allocator->fLock);

	if (freeBlocks != volume->NumFreeBlocks()) {
		TRACE("Counted free blocks (%" B_PRIdOFF ") doesn't match value in the"
			" superblock (%" B_PRIdOFF ").\n", freeBlocks,
			volume->NumFreeBlocks());
		return B_BAD_DATA;
	}

	return B_OK;
}

