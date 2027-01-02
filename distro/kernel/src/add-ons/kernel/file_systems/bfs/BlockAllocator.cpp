/*
 * Copyright 2001-2026, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */


//! Block bitmap handling and allocation policies

/*
 * R5 changes in this file are MIT, like the original work. They are wrapped
 * in SPDX-Snippet markers. The copyright and license notice above still cover
 * the original work.
 */


#include "BlockAllocator.h"

#include "Debug.h"
#include "Inode.h"
#include "Volume.h"


// Things the BlockAllocator should do:

// - find a range of blocks of a certain size nearby a specific position
// - allocating an unsharp range of blocks for pre-allocation
// - free blocks
// - know how to deal with each allocation, special handling for directories,
//   files, symlinks, etc. (type sensitive allocation policies)

// What makes the code complicated is the fact that we are not just reading
// in the whole bitmap and operate on that in memory - e.g. a 13 GB partition
// with a block size of 2048 bytes already has a 800kB bitmap, and the size
// of partitions will grow even more - so that's not an option.
// Instead we are reading in every block when it's used - since an allocation
// group can span several blocks in the block bitmap, the AllocationBlock
// class is there to make handling those easier.

// The current implementation is only slightly optimized and could probably
// be improved a lot. Furthermore, the allocation policies used here should
// have some real world tests.

#if BFS_TRACING && !defined(FS_SHELL)
namespace BFSBlockTracing {


class Allocate : public AbstractTraceEntry {
public:
	Allocate(block_run run)
		:
		fRun(run)
	{
		Initialized();
	}

	virtual void AddDump(TraceOutput& out)
	{
		out.Print("bfs:alloc %" B_PRId32 ".%" B_PRIu16 ".%" B_PRIu16,
			fRun.AllocationGroup(), fRun.Start(), fRun.Length());
	}

	const block_run& Run() const { return fRun; }

private:
			block_run			fRun;
};


class Free : public AbstractTraceEntry {
public:
	Free(block_run run)
		:
		fRun(run)
	{
		Initialized();
	}

	virtual void AddDump(TraceOutput& out)
	{
		out.Print("bfs:free %" B_PRId32 ".%" B_PRIu16 ".%" B_PRIu16,
			fRun.AllocationGroup(), fRun.Start(), fRun.Length());
	}

	const block_run& Run() const { return fRun; }

private:
			block_run			fRun;
};


static uint32
checksum(const uint8* data, size_t size)
{
	const uint32* data4 = (const uint32*)data;
	uint32 sum = 0;
	while (size >= 4) {
		sum += *data4;
		data4++;
		size -= 4;
	}
	return sum;
}


class Block : public AbstractTraceEntry {
public:
	Block(const char* label, off_t blockNumber, const uint8* data,
			size_t size, uint32 start = 0, uint32 length = 0)
		:
		fBlock(blockNumber),
		fData(data),
		fStart(start),
		fLength(length),
		fLabel(label)
	{
		fSum = checksum(data, size);
		Initialized();
	}

	virtual void AddDump(TraceOutput& out)
	{
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2027 R5 Operating System Contributors
		out.Print("bfs:%s: block %" B_PRIdOFF " (%p), sum %" B_PRIu32 ", s/l %" B_PRIu32
			"/%" B_PRIu32, fLabel, fBlock, fData, fSum, fStart, fLength);
		// SPDX-SnippetEnd
	}

private:
			off_t				fBlock;
			const uint8*		fData;
			uint32				fStart;
			uint32				fLength;
			uint32				fSum;
			const char*			fLabel;
};


class BlockChange : public AbstractTraceEntry {
public:
	BlockChange(const char* label, int32 block, uint32 oldData, uint32 newData)
		:
		fBlock(block),
		fOldData(oldData),
		fNewData(newData),
		fLabel(label)
	{
		Initialized();
	}

	virtual void AddDump(TraceOutput& out)
	{
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2027 R5 Operating System Contributors
		out.Print("bfs:%s: block %" B_PRId32 ", %08" B_PRIx32 " -> %08" B_PRIx32, fLabel,
			fBlock, fOldData, fNewData);
		// SPDX-SnippetEnd
	}

private:
			int32				fBlock;
			uint32				fOldData;
			uint32				fNewData;
			const char*			fLabel;
};


}	// namespace BFSBlockTracing

#	define T(x) new(std::nothrow) BFSBlockTracing::x;
#else
#	define T(x) ;
#endif

#ifdef DEBUG_ALLOCATION_GROUPS
#	define CHECK_ALLOCATION_GROUP(group) _CheckGroup(group)
#else
#	define CHECK_ALLOCATION_GROUP(group) ;
#endif


class AllocationBlock : public CachedBlock {
public:
	AllocationBlock(Volume* volume);

	inline void Allocate(uint16 start, uint16 numBlocks);
	inline void Free(uint16 start, uint16 numBlocks);
	inline bool IsUsed(uint16 block) const;
	inline bool AreAnyUsed(uint16 block, uint16 numBlocks) const;
	inline uint32 NextFree(uint16 startBlock);

	status_t SetTo(const AllocationGroup& group, uint16 block);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t SetToAllocatable(const AllocationGroup& group, uint16 block);
	uint32 UnavailableChunk(int32 index) const
		{ return Chunk(index) | (fHeld != NULL ? fHeld[index] : 0); }
	// SPDX-SnippetEnd
	status_t SetToWritable(Transaction& transaction, AllocationGroup& group,
		uint16 block);

	uint32 NumBlockBits() const { return fNumBits; }
	uint32& Chunk(int32 index) { return ((uint32*)fBlock)[index]; }
	uint32 Chunk(int32 index) const { return ((uint32*)fBlock)[index]; }
	uint8* Block() const { return (uint8*)fBlock; }

private:
	uint32	fNumBits;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const uint32* fHeld;
		// see SetToAllocatable()
	// SPDX-SnippetEnd
#ifdef DEBUG
	bool	fWritable;
#endif
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The blocks that were freed, but cannot be used yet, oldest first.

	Until the start of the log on the disk has passed the entry with the
	transaction that freed a block, a crash can bring back two things: the file
	that had the block, and older contents of the block that are still in the log.
	Data is written directly and not to the log, so it would end up in the old
	file, or would be overwritten when the log is replayed.

	A run has a fixed number as long as it is in here, also when older ones go.
*/
class HeldRuns {
public:
	struct held_run {
		int64	log_entry;
			// 0 as long as the transaction is not in the log
		int32	group;
		uint16	start;
		uint16	length;
	};

	HeldRuns() : fRuns(NULL), fSize(0), fFirst(0), fEnd(0) {}
	~HeldRuns() { free(fRuns); }

	bool IsEmpty() const { return fFirst == fEnd; }
	int64 First() const { return fFirst; }
	int64 End() const { return fEnd; }
	held_run& At(int64 index) { return fRuns[index & (fSize - 1)]; }

	status_t Reserve();
	void Add(int32 group, uint16 start, uint16 length, int64 firstMergeable);
	void RemoveFirst() { fFirst++; }
	void RemoveLast() { fEnd--; }
	void TakeBack(uint16 start, uint16 length);
	void FreeUnused();

private:
	held_run*	fRuns;
	int64		fSize;
		// a power of two
	int64		fFirst;
	int64		fEnd;
};
// SPDX-SnippetEnd


class AllocationGroup {
public:
	AllocationGroup();

	void Initialize(uint32 start, uint32 numBits, uint32 numBitmapBlocks);
	void InitializeEmpty(uint32 start, uint32 numBits, uint32 numBitmapBlocks);

	void AddFreeRange(int32 start, int32 blocks);
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	~AllocationGroup();

	void SetFull();
	// SPDX-SnippetEnd
	bool IsFull() const { return fFreeBits == 0; }
	status_t RangeHasUsedBlocks(Volume* volume, uint16 start, int32 length, bool& _used) const;

	status_t Allocate(Transaction& transaction, uint16 start, int32 length);
	status_t Free(Transaction& transaction, uint16 start, int32 length);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t ReserveHeld();
	void Hold(uint16 start, int32 length) { _SetHeld(start, length, true); }
	void DropHeld(uint16 start, int32 length)
		{ _SetHeld(start, length, false); }
	void LetGo(uint16 start, int32 length, uint32 transaction);
	void LetGoOfUnused(uint16 start, int32 length);
	const uint32* HeldBits() const { return fHeld; }
	int32 NumHeldBits() const { return fHeldBits; }
	// SPDX-SnippetEnd

	uint32 NumBits() const { return fNumBits; }
	uint32 NumBitmapBlocks() const { return fNumBitmapBlocks; }
	uint32 Start() const { return fStart; }

	uint32 NumFreeBits() const { return fFreeBits; }
	int32 FirstFree() const { return fFirstFree; }

	bool LargestValid() const { return fLargestValid; }
	int32 LargestStart() const { return fLargestStart; }
	int32 LargestLength() const { return fLargestLength; }

	void SetLargest(int32 start, int32 length);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	void Save(uint32 transaction);
	void Restore(uint32 transaction);
	// SPDX-SnippetEnd

private:
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	void _SetHeld(uint16 start, int32 length, bool held);
	static void _AddToHints(int32 numBits, int32 start, int32 length,
		int32& firstFree, int32& freeBits, int32 largestStart,
		int32 largestLength, bool& largestValid);

	// SPDX-SnippetEnd
	uint32	fNumBits;
	uint32	fNumBitmapBlocks;
	uint32	fStart;
	int32	fFirstFree;
	int32	fFreeBits;

	int32	fLargestStart;
	int32	fLargestLength;
	bool	fLargestValid;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// what the hints were before the transaction with this number
	uint32	fSavedTransaction;
	int32	fSavedFirstFree;
	int32	fSavedFreeBits;
	int32	fSavedLargestStart;
	int32	fSavedLargestLength;
	bool	fSavedLargestValid;

	// The held blocks, like the block bitmap; NULL when there are none. All of
	// them are free there, but do not count in the hints.
	uint32*	fHeld;
	int32	fHeldBits;
	// SPDX-SnippetEnd
};


AllocationBlock::AllocationBlock(Volume* volume)
	:
	CachedBlock(volume)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fHeld = NULL;
	// SPDX-SnippetEnd
}


status_t
AllocationBlock::SetTo(const AllocationGroup& group, uint16 block)
{
	// 8 blocks per byte
	fNumBits = fVolume->BlockSize() << 3;
	// the last group may have less bits than the others
	if ((block + 1) * fNumBits > group.NumBits())
		fNumBits = group.NumBits() % fNumBits;

#ifdef DEBUG
	fWritable = false;
#endif
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fHeld = NULL;
	// SPDX-SnippetEnd
	return CachedBlock::SetTo(group.Start() + block);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Like SetTo(), but held blocks look like used ones. This is for whoever looks
	for blocks to use, or to trim.
*/
status_t
AllocationBlock::SetToAllocatable(const AllocationGroup& group, uint16 block)
{
	status_t status = SetTo(group, block);
	if (status == B_OK && group.HeldBits() != NULL)
		fHeld = group.HeldBits() + block * (fVolume->BlockSize() >> 2);
	return status;
}
// SPDX-SnippetEnd


status_t
AllocationBlock::SetToWritable(Transaction& transaction, AllocationGroup& group,
	uint16 block)
{
	// 8 blocks per byte
	fNumBits = fVolume->BlockSize() << 3;
	// the last group may have less bits in the last block
	if ((block + 1) * fNumBits > group.NumBits())
		fNumBits = group.NumBits() % fNumBits;

#ifdef DEBUG
	fWritable = true;
#endif
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fHeld = NULL;
	// SPDX-SnippetEnd
	return CachedBlock::SetToWritable(transaction, group.Start() + block);
}


uint32
AllocationBlock::NextFree(uint16 startBlock)
{
	// Set all bits below the start block in the current chunk, to ignore them.
	uint32 ignoreNext = (1UL << (startBlock % 32)) - 1;

	for (uint32 offset = ROUNDDOWN(startBlock, 32);
			offset < fNumBits; offset += 32) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		uint32 chunk = UnavailableChunk(offset >> 5);
		// SPDX-SnippetEnd
		chunk |= ignoreNext;
		ignoreNext = 0;

		if (chunk == UINT32_MAX)
			continue;
		uint32 result = offset + ffs(~chunk) - 1;
		if (result >= fNumBits)
			break;
		return result;
	}

	return fNumBits;
}


void
AllocationBlock::Allocate(uint16 start, uint16 numBlocks)
{
	ASSERT(start < fNumBits);
	ASSERT(uint32(start + numBlocks) <= fNumBits);
#ifdef DEBUG
	ASSERT(fWritable);
#endif

	T(Block("b-alloc-in", fBlockNumber, fBlock, fVolume->BlockSize(),
		start, numBlocks));

	int32 block = start >> 5;

	while (numBlocks > 0) {
		uint32 mask = 0;
		for (int32 i = start % 32; i < 32 && numBlocks; i++, numBlocks--)
			mask |= 1UL << i;

		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2027 R5 Operating System Contributors
		T(BlockChange("b-alloc", block, Chunk(block),
			Chunk(block) | HOST_ENDIAN_TO_BFS_INT32(mask)));
		// SPDX-SnippetEnd

#if KDEBUG
		// check for already set blocks
		if (HOST_ENDIAN_TO_BFS_INT32(mask) & ((uint32*)fBlock)[block]) {
			FATAL(("AllocationBlock::Allocate(): some blocks are already "
				"allocated, start = %u, numBlocks = %u\n", start, numBlocks));
			panic("blocks already set!");
		}
#endif

		Chunk(block++) |= HOST_ENDIAN_TO_BFS_INT32(mask);
		start = 0;
	}
	T(Block("b-alloc-out", fBlockNumber, fBlock, fVolume->BlockSize(),
		start, numBlocks));
}


void
AllocationBlock::Free(uint16 start, uint16 numBlocks)
{
	ASSERT(start < fNumBits);
	ASSERT(uint32(start + numBlocks) <= fNumBits);
#ifdef DEBUG
	ASSERT(fWritable);
#endif

	int32 block = start >> 5;

	while (numBlocks > 0) {
		uint32 mask = 0;
		for (int32 i = start % 32; i < 32 && numBlocks; i++, numBlocks--)
			mask |= 1UL << (i % 32);

		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2027 R5 Operating System Contributors
		T(BlockChange("b-free", block, Chunk(block),
			Chunk(block) & HOST_ENDIAN_TO_BFS_INT32(~mask)));
		// SPDX-SnippetEnd

		Chunk(block++) &= HOST_ENDIAN_TO_BFS_INT32(~mask);
		start = 0;
	}
}


bool
AllocationBlock::IsUsed(uint16 block) const
{
	if (block > fNumBits)
		return true;

	// the block bitmap is accessed in 32-bit chunks
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return (UnavailableChunk(block >> 5)
		& HOST_ENDIAN_TO_BFS_INT32(1UL << (block % 32))) != 0;
	// SPDX-SnippetEnd
}


bool
AllocationBlock::AreAnyUsed(uint16 start, uint16 numBlocks) const
{
	ASSERT(start < fNumBits);
	ASSERT(uint32(start + numBlocks) <= fNumBits);

	int32 block = start >> 5;

	while (numBlocks > 0) {
		uint32 mask = 0;
		for (int32 i = start % 32; i < 32 && numBlocks; i++, numBlocks--)
			mask |= 1UL << i;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// check for already set blocks
		if ((HOST_ENDIAN_TO_BFS_INT32(mask) & UnavailableChunk(block)) != 0)
			return true;
		// SPDX-SnippetEnd

		start = 0;
		block++;
	}
	return false;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//	#pragma mark - HeldRuns


/*!	Gets the memory for one more run. */
status_t
HeldRuns::Reserve()
{
	if (fEnd - fFirst < fSize)
		return B_OK;

	int64 size = fSize == 0 ? 64 : fSize * 2;
	held_run* runs = (held_run*)malloc(size * sizeof(held_run));
	if (runs == NULL)
		return B_NO_MEMORY;

	for (int64 i = fFirst; i < fEnd; i++)
		runs[i & (size - 1)] = At(i);

	free(fRuns);
	fRuns = runs;
	fSize = size;
	return B_OK;
}


/*!	Gives the memory back when no run is left. */
void
HeldRuns::FreeUnused()
{
	if (!IsEmpty())
		return;

	free(fRuns);
	fRuns = NULL;
	fSize = 0;
}


/*!	Takes the blocks out again that were the last ones to be added. */
void
HeldRuns::TakeBack(uint16 start, uint16 length)
{
	held_run& last = At(fEnd - 1);
	if (last.length == length) {
		fEnd--;
		return;
	}
	if (last.start == start)
		last.start += length;
	last.length -= length;
}


/*!	Adds a run; Reserve() has to be called before. It can become part of the one
	before it, if that is not older than \a firstMergeable.
*/
void
HeldRuns::Add(int32 group, uint16 start, uint16 length, int64 firstMergeable)
{
	if (fEnd > firstMergeable && fEnd > fFirst) {
		held_run& last = At(fEnd - 1);
		if (last.group == group
			&& (uint32)last.length + length <= MAX_BLOCK_RUN_LENGTH) {
			if ((uint32)last.start + last.length == start) {
				last.length += length;
				return;
			}
			if ((uint32)start + length == last.start) {
				last.start = start;
				last.length += length;
				return;
			}
		}
	}

	held_run& run = At(fEnd++);
	run.log_entry = 0;
	run.group = group;
	run.start = start;
	run.length = length;
}
// SPDX-SnippetEnd


//	#pragma mark -


/*!	The allocation groups are created and initialized in BlockAllocator::Initialize()
	and BlockAllocator::InitializeAndClearBitmap() respectively.

	The constructor will set up the group full, without any free space. You need to
	call Initialize() (or InitializeEmpty()) before using the group.
*/
AllocationGroup::AllocationGroup()
	:
	fFirstFree(-1),
	fFreeBits(0),
	fLargestValid(false)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fSavedTransaction = 0;
	fHeld = NULL;
	fHeldBits = 0;
	// SPDX-SnippetEnd
}


void
AllocationGroup::Initialize(uint32 start, uint32 numBits, uint32 numBitmapBlocks)
{
	fStart = start;
	fNumBits = numBits;
	fNumBitmapBlocks = numBitmapBlocks;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
AllocationGroup::~AllocationGroup()
{
	free(fHeld);
}
// SPDX-SnippetEnd


void
AllocationGroup::InitializeEmpty(uint32 start, uint32 numBits, uint32 numBitmapBlocks)
{
	Initialize(start, numBits, numBitmapBlocks);
	fFirstFree = fLargestStart = 0;
	fFreeBits = fLargestLength = fNumBits;
	fLargestValid = true;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Forgets all free ranges: the state the constructor leaves, in which
	nothing is allocated from the group.
*/
void
AllocationGroup::SetFull()
{
	fFirstFree = -1;
	fFreeBits = 0;
	fLargestValid = false;
}
// SPDX-SnippetEnd


void
AllocationGroup::AddFreeRange(int32 start, int32 blocks)
{
	//D(if (blocks > 512)
	//	PRINT(("range of %ld blocks starting at %ld\n",blocks,start)));

	if (fFirstFree == -1)
		fFirstFree = start;

	if (!fLargestValid || fLargestLength < blocks) {
		fLargestStart = start;
		fLargestLength = blocks;
		fLargestValid = true;
	}

	fFreeBits += blocks;
}


status_t
AllocationGroup::RangeHasUsedBlocks(Volume* volume, uint16 start, int32 length, bool& _used) const
{
	// calculate block in the block bitmap and position within
	uint32 bitsPerBlock = volume->BlockSize() << 3;
	uint32 block = start / bitsPerBlock;
	start = start % bitsPerBlock;

	AllocationBlock cached(volume);

	while (length > 0) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (cached.SetToAllocatable(*this, block) < B_OK)
			RETURN_ERROR(B_IO_ERROR);
		// SPDX-SnippetEnd

		uint32 numBlocks = length;
		if (start + numBlocks > cached.NumBlockBits())
			numBlocks = cached.NumBlockBits() - start;

		if (cached.AreAnyUsed(start, numBlocks)) {
			_used = true;
			return B_OK;
		}

		length -= numBlocks;
		start = 0;
		block++;
	}

	_used = false;
	return B_OK;
}


/*!	Allocates the specified run in the allocation group.
	Doesn't check if the run is valid or already allocated partially, nor
	does it maintain the free ranges hints or the volume's used blocks count.
	It only does the low-level work of allocating some bits in the block bitmap.
	Assumes that the block bitmap lock is hold.
*/
status_t
AllocationGroup::Allocate(Transaction& transaction, uint16 start, int32 length)
{
	ASSERT(start + length <= (int32)fNumBits);

	// Update the allocation group info
	// TODO: this info will be incorrect if something goes wrong later
	// Note, the fFirstFree block doesn't have to be really free
	if (start == fFirstFree)
		fFirstFree = start + length;
	fFreeBits -= length;

	if (fLargestValid) {
		bool cut = false;
		if (fLargestStart == start) {
			// cut from start
			fLargestStart += length;
			fLargestLength -= length;
			cut = true;
		} else if (start > fLargestStart
			&& start < fLargestStart + fLargestLength) {
			// cut from end
			fLargestLength = start - fLargestStart;
			cut = true;
		}
		if (cut && (fLargestLength < fLargestStart
				|| fLargestLength
						< (int32)fNumBits - (fLargestStart + fLargestLength))) {
			// might not be the largest block anymore
			fLargestValid = false;
		}
	}

	Volume* volume = transaction.GetVolume();

	// calculate block in the block bitmap and position within
	uint32 bitsPerBlock = volume->BlockSize() << 3;
	uint32 block = start / bitsPerBlock;
	start = start % bitsPerBlock;

	AllocationBlock cached(volume);

	while (length > 0) {
		if (cached.SetToWritable(transaction, *this, block) < B_OK) {
			fLargestValid = false;
			RETURN_ERROR(B_IO_ERROR);
		}

		uint32 numBlocks = length;
		if (start + numBlocks > cached.NumBlockBits())
			numBlocks = cached.NumBlockBits() - start;

		cached.Allocate(start, numBlocks);

		length -= numBlocks;
		start = 0;
		block++;
	}

	return B_OK;
}


/*!	Frees the specified run in the allocation group.
	Doesn't check if the run is valid or was not completely allocated, nor
	does it maintain the free ranges hints or the volume's used blocks count.
	It only does the low-level work of freeing some bits in the block bitmap.
	Assumes that the block bitmap lock is hold.
*/
status_t
AllocationGroup::Free(Transaction& transaction, uint16 start, int32 length)
{
	ASSERT(start + length <= (int32)fNumBits);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// They cannot be used before LetGo() or DropHeld() is called, so the hints
	// do not change yet. ReserveHeld() has to be called before.
	// TODO: this info will be incorrect if something goes wrong later
	Hold(start, length);
	// SPDX-SnippetEnd

	Volume* volume = transaction.GetVolume();

	// calculate block in the block bitmap and position within
	uint32 bitsPerBlock = volume->BlockSize() << 3;
	uint32 block = start / bitsPerBlock;
	start = start % bitsPerBlock;

	AllocationBlock cached(volume);

	while (length > 0) {
		if (cached.SetToWritable(transaction, *this, block) < B_OK)
			RETURN_ERROR(B_IO_ERROR);

		T(Block("free-1", block, cached.Block(), volume->BlockSize()));
		uint16 freeLength = length;
		if (uint32(start + length) > cached.NumBlockBits())
			freeLength = cached.NumBlockBits() - start;

		cached.Free(start, freeLength);

		length -= freeLength;
		start = 0;
		T(Block("free-2", block, cached.Block(), volume->BlockSize()));
		block++;
	}
	return B_OK;
}


void
AllocationGroup::SetLargest(int32 start, int32 length)
{
	fLargestStart = start;
	fLargestLength = length;
	fLargestValid = true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Remembers the hints before \a transaction changes the group for the first
	time. See BlockAllocator::TransactionAborted().
*/
void
AllocationGroup::Save(uint32 transaction)
{
	if (fSavedTransaction == transaction)
		return;

	fSavedTransaction = transaction;
	fSavedFirstFree = fFirstFree;
	fSavedFreeBits = fFreeBits;
	fSavedLargestStart = fLargestStart;
	fSavedLargestLength = fLargestLength;
	fSavedLargestValid = fLargestValid;
}


void
AllocationGroup::Restore(uint32 transaction)
{
	if (fSavedTransaction != transaction)
		return;

	fSavedTransaction = 0;
	fFirstFree = fSavedFirstFree;
	fFreeBits = fSavedFreeBits;
	fLargestStart = fSavedLargestStart;
	fLargestLength = fSavedLargestLength;
	fLargestValid = fSavedLargestValid;
}


/*!	Gets the memory that Hold() needs. */
status_t
AllocationGroup::ReserveHeld()
{
	if (fHeld == NULL)
		fHeld = (uint32*)calloc((fNumBits + 31) / 32, sizeof(uint32));

	return fHeld != NULL ? B_OK : B_NO_MEMORY;
}


/*!	The held blocks can be used from now on. This stays so when the current
	\a transaction is aborted, as they were freed by an earlier one.
*/
void
AllocationGroup::LetGo(uint16 start, int32 length, uint32 transaction)
{
	DropHeld(start, length);

	_AddToHints(fNumBits, start, length, fFirstFree, fFreeBits, fLargestStart,
		fLargestLength, fLargestValid);
	if (fSavedTransaction == transaction) {
		_AddToHints(fNumBits, start, length, fSavedFirstFree, fSavedFreeBits,
			fSavedLargestStart, fSavedLargestLength, fSavedLargestValid);
	}
}


/*!	The same for blocks that the current transaction has just freed. When it is
	aborted, they are in use again, so the saved hints stay as they are.
*/
void
AllocationGroup::LetGoOfUnused(uint16 start, int32 length)
{
	DropHeld(start, length);
	_AddToHints(fNumBits, start, length, fFirstFree, fFreeBits, fLargestStart,
		fLargestLength, fLargestValid);
}


void
AllocationGroup::_SetHeld(uint16 start, int32 length, bool held)
{
	if (fHeld == NULL)
		return;

	for (uint32 bit = start; length > 0; bit++, length--) {
		uint32& chunk = fHeld[bit >> 5];
		if (bit % 32 == 0 && length >= 32
			&& chunk == (held ? 0 : UINT32_MAX)) {
			chunk = ~chunk;
			fHeldBits += held ? 32 : -32;
			bit += 31;
			length -= 31;
			continue;
		}

		const uint32 mask = HOST_ENDIAN_TO_BFS_INT32(1UL << (bit % 32));
		if (((chunk & mask) != 0) == held)
			continue;
		chunk ^= mask;
		fHeldBits += held ? 1 : -1;
	}

	if (fHeldBits == 0) {
		free(fHeld);
		fHeld = NULL;
	}
}


/*!	Adds blocks that can be used from now on to the hints of a group. */
/*static*/ void
AllocationGroup::_AddToHints(int32 numBits, int32 start, int32 length,
	int32& firstFree, int32& freeBits, int32 largestStart, int32 largestLength,
	bool& largestValid)
{
	if (firstFree > start)
		firstFree = start;
	freeBits += length;

	// The range to be freed cannot be part of the valid largest range
	ASSERT(!largestValid || start + length <= largestStart
		|| start >= largestStart + largestLength);

	if (largestValid
		&& (start + length == largestStart
			|| largestStart + largestLength == start
			|| (start < largestStart && largestStart > largestLength)
			|| (start > largestStart
				&& numBits - (largestStart + largestLength)
						> largestLength))) {
		largestValid = false;
	}
}
// SPDX-SnippetEnd


//	#pragma mark -


BlockAllocator::BlockAllocator(Volume* volume)
	:
	fVolume(volume),
	fGroups(NULL),
	fAllowedBeginBlock(0),
	fAllowedEndBlock(0)
{
	recursive_lock_init(&fLock, "bfs allocator");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fTransaction = 1;
	fChangedTransaction = 0;
	fSavedUsedBlocks = 0;
	fHeldRuns = NULL;
	fFirstUnwrittenRun = 0;
	fFirstCurrentRun = 0;
	// SPDX-SnippetEnd
}


BlockAllocator::~BlockAllocator()
{
	recursive_lock_destroy(&fLock);
	delete[] fGroups;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	delete fHeldRuns;
	// SPDX-SnippetEnd
}


status_t
BlockAllocator::Initialize(bool full, bool alreadyLocked)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fHeldRuns == NULL)
		fHeldRuns = new(std::nothrow) HeldRuns;
	if (fHeldRuns == NULL) {
		if (alreadyLocked)
			recursive_lock_unlock(&fLock);
		return B_NO_MEMORY;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// After an error the old groups stay, for whoever still waits for the lock
	// in a resize.
	const int32 numGroups = fVolume->AllocationGroups();
	AllocationGroup* groups = new(std::nothrow) AllocationGroup[numGroups];
	if (groups == NULL) {
		if (alreadyLocked)
			recursive_lock_unlock(&fLock);
		return B_NO_MEMORY;
	}
	delete[] fGroups;
	fGroups = groups;
	fNumGroups = numGroups;
	// SPDX-SnippetEnd
	fBlocksPerGroup = fVolume->SuperBlock().BlocksPerAllocationGroup();
	fNumBitmapBlocks = fVolume->NumBitmapBlocks();

	if (!full)
		return B_OK;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// With the lock the journal would be out of reach: everybody else takes the
	// journal first (#6125).
	if (!alreadyLocked)
		_ReserveSystemBlocks();
	// SPDX-SnippetEnd

	if (!alreadyLocked) {
		recursive_lock_lock(&fLock);
			// the lock will be released by the _Initialize() method
	}

	thread_id id = spawn_kernel_thread((thread_func)BlockAllocator::_Initialize,
		"bfs block allocator", B_LOW_PRIORITY, this);
	if (id < B_OK)
		return _Initialize(this);

	recursive_lock_transfer_lock(&fLock, id);

	return resume_thread(id);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Makes sure that the block bitmap and the log area are marked as used, before
	anybody can allocate a block, and before _Initialize() reads the bitmap from
	the disk. Only for a volume that is being mounted.
*/
void
BlockAllocator::_ReserveSystemBlocks()
{
	const off_t reserved = fVolume->ToBlock(fVolume->Log())
		+ fVolume->Log().Length();
	const uint32 bitsPerBlock = fVolume->BlockSize() << 3;

	Transaction transaction;
	CachedBlock cached(fVolume);
	status_t status = reserved <= fVolume->NumBlocks() ? B_OK : B_BAD_DATA;

	// (the bitmap starts directly after the superblock)
	for (off_t first = 0; first < reserved && status == B_OK;
			first += bitsPerBlock) {
		const off_t block = 1 + first / bitsPerBlock;
		const uint32 bits = min_c(reserved - first, (off_t)bitsPerBlock);
		status = cached.SetTo(block);

		for (uint32 bit = 0; bit < bits && status == B_OK; bit++) {
			const uint8 mask = 1 << (bit % 8);
			if ((cached.Block()[bit / 8] & mask) != 0)
				continue;

			if (fVolume->IsReadOnly()) {
				FATAL(("Space for block bitmap or log area is not reserved "
					"(volume is mounted read-only)!\n"));
				return;
			}
			if (!transaction.IsStarted())
				status = transaction.Start(fVolume, 0);
			if (status == B_OK)
				status = cached.MakeWritable(transaction);
			if (status == B_OK)
				cached.WritableBlock()[bit / 8] |= mask;
		}
	}
	cached.Unset();

	if (transaction.IsStarted() && status == B_OK) {
		FATAL(("Space for block bitmap or log area was not reserved!\n"));
		status = transaction.Done();
		// _Initialize() reads from the disk itself, so wait for a bitmap block
		// that the block writer is just writing, too. A flush skips that one.
		Journal* journal = fVolume->GetJournal(0);
		if (status == B_OK)
			status = journal->FlushLogAndLockJournal();
		if (status == B_OK) {
			status = journal->EmptyLog();
			journal->Unlock(NULL, true);
		}
	}
	if (status != B_OK) {
		transaction.Abort();
		if (fVolume->IsReadOnly())
			return;
		FATAL(("Could not allocate reserved space for block bitmap/log: %s!\n",
			strerror(status)));
		fVolume->Panic();
	}
}
// SPDX-SnippetEnd


status_t
BlockAllocator::InitializeAndClearBitmap(Transaction& transaction)
{
	status_t status = Initialize(false);
	if (status != B_OK)
		return status;

	uint32 numBits = 8 * fBlocksPerGroup * fVolume->BlockSize();
	uint32 blockShift = fVolume->BlockShift();

	uint32* buffer = (uint32*)malloc(numBits >> 3);
	if (buffer == NULL)
		RETURN_ERROR(B_NO_MEMORY);

	memset(buffer, 0, numBits >> 3);

	off_t offset = 1;
		// the bitmap starts directly after the superblock

	// initialize the AllocationGroup objects and clear the on-disk bitmap

	for (int32 i = 0; i < fNumGroups; i++) {
		if (write_pos(fVolume->Device(), offset << blockShift, buffer,
				fBlocksPerGroup << blockShift) < B_OK) {
			free(buffer);
			return B_ERROR;
		}

		// the last allocation group may contain less blocks than the others
		if (i == fNumGroups - 1) {
			uint32 lastNumBits = fVolume->NumBlocks() - i * numBits;
			uint32 lastNumBitmapBlocks = 1 + ((fGroups[i].NumBits() - 1)
				>> (blockShift + 3));
			fGroups[i].InitializeEmpty((uint32)offset, lastNumBits, lastNumBitmapBlocks);
		} else {
			fGroups[i].InitializeEmpty((uint32)offset, numBits, fBlocksPerGroup);
		}

		offset += fBlocksPerGroup;
	}
	free(buffer);

	// reserve the boot block, the log area, and the block bitmap itself
	uint32 reservedBlocks = fVolume->ToBlock(fVolume->Log()) + fVolume->Log().Length();
	uint32 blocksToReserve = reservedBlocks;
	for (int32 i = 0; i < fNumGroups; i++) {
		int32 reservedBlocksInGroup = min_c(blocksToReserve, numBits);
		if (fGroups[i].Allocate(transaction, 0, reservedBlocksInGroup) < B_OK) {
			FATAL(("could not allocate reserved space for block bitmap/log!\n"));
			return B_ERROR;
		}
		blocksToReserve -= reservedBlocksInGroup;
		if (blocksToReserve == 0)
			break;
	}
	fVolume->SuperBlock().used_blocks
		= HOST_ENDIAN_TO_BFS_INT64(reservedBlocks);

	return B_OK;
}


status_t
BlockAllocator::Reinitialize()
{
	// need to write back any pending changes to the block bitmap
	// TODO: shall we read through the cache in _Initialize instead?
	status_t status = fVolume->GetJournal(0)->FlushLogAndLockJournal();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The superblock has the new size already. With the old groups a file could
	// get blocks after the end of the volume, so an error stops the journal.
	const char* const reason = "the block bitmap does not fit the new size";
	if (status != B_OK)
		fVolume->GetJournal(0)->Abort(status, reason);
	// SPDX-SnippetEnd
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// No block may be held anymore, as nothing would let go of it: the groups
	// are made anew from the bitmap.
	status = fVolume->GetJournal(0)->WriteOutFreedBlocks();
	recursive_lock_lock(&fLock);
		// the lock will be released by the _Initialize() method
	if (status == B_OK && HasHeldBlocks())
		status = B_BUSY;

	fVolume->GetJournal(0)->Unlock(NULL, true);
		// unlock the journal here: we only need to make sure that no one
		// starts a transaction before we get the allocator lock, as that
		// would cause a deadlock

	if (status != B_OK) {
		recursive_lock_unlock(&fLock);
		fVolume->GetJournal(0)->Abort(status, reason);
		return status;
	}

	status = Initialize(true, true);
	if (status != B_OK)
		fVolume->GetJournal(0)->Abort(status, reason);
	return status;
	// SPDX-SnippetEnd
}


status_t
BlockAllocator::_Initialize(BlockAllocator* allocator)
{
	// The lock must already be held at this point
	RecursiveLocker locker(allocator->fLock, true);

	Volume* volume = allocator->fVolume;
	uint32 blocks = allocator->fBlocksPerGroup;
	uint32 blockShift = volume->BlockShift();
	off_t freeBlocks = 0;

	uint32* buffer = (uint32*)malloc(blocks << blockShift);
	if (buffer == NULL)
		RETURN_ERROR(B_NO_MEMORY);

	AllocationGroup* groups = allocator->fGroups;
	off_t offset = 1;
	uint32 bitsPerGroup = 8 * (blocks << blockShift);
	int32 numGroups = allocator->fNumGroups;

	for (int32 i = 0; i < numGroups; i++) {
		if (read_pos(volume->Device(), offset << blockShift, buffer,
				blocks << blockShift) < B_OK)
			break;

		// the last allocation group may contain less blocks than the others
		if (i == numGroups - 1) {
			uint32 lastNumBits = volume->NumBlocks() - i * bitsPerGroup;
			uint32 lastNumBitmapBlocks = 1 + ((groups[i].NumBits() - 1)
				>> (blockShift + 3));
			groups[i].Initialize((uint32)offset, lastNumBits, lastNumBitmapBlocks);
		} else {
			groups[i].Initialize((uint32)offset, bitsPerGroup, blocks);
		}

		// finds all free ranges in this allocation group
		int32 start = -1, range = 0;
		int32 numBits = groups[i].NumBits(), bit = 0;
		int32 count = (numBits + 31) / 32;

		for (int32 k = 0; k < count; k++) {
			for (int32 j = 0; j < 32 && bit < numBits; j++, bit++) {
				if (buffer[k] & (1UL << j)) {
					// block is in use
					if (range > 0) {
						groups[i].AddFreeRange(start, range);
						range = 0;
					}
				} else if (range++ == 0) {
					// block is free, start new free range
					start = bit;
				}
			}
		}
		if (range)
			groups[i].AddFreeRange(start, range);

		freeBlocks += groups[i].NumFreeBits();

		offset += blocks;
	}
	free(buffer);

	off_t usedBlocks = volume->NumBlocks() - freeBlocks;
	if (volume->UsedBlocks() != usedBlocks) {
		// If the disk in a dirty state at mount time, it's
		// normal that the values don't match
		INFORM(("volume reports %" B_PRIdOFF " used blocks, correct is %"
			B_PRIdOFF "\n", volume->UsedBlocks(), usedBlocks));
		volume->SuperBlock().used_blocks = HOST_ENDIAN_TO_BFS_INT64(usedBlocks);
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Has to be called after the block bitmap was written without the
	allocator (CheckVisitor::WriteBackCheckBitmap()): what the groups
	remember about their free ranges is made anew from the bitmap, and the
	number of used blocks with it. AllocateBlocks() takes the largest free
	range of a group without looking at the bits, so an old one would hand
	out blocks that are in use.
	The bitmap is read through the block cache, since the changes may not be
	on the disk yet. Nothing is allocated from a group whose bitmap could not
	be read; the error is returned, the other groups are done all the same.
*/
status_t
BlockAllocator::BitmapChanged()
{
	RecursiveLocker locker(fLock);

	const uint32 bitsPerBlock = fVolume->BlockSize() << 3;
	const uint32 bitsPerGroup = fBlocksPerGroup * bitsPerBlock;
	off_t usedBlocks = 0;
	status_t result = B_OK;

	AllocationBlock cached(fVolume);

	for (int32 i = 0; i < fNumGroups; i++) {
		AllocationGroup& group = fGroups[i];

		// The last group may contain less blocks than the others. The size
		// is set again, as _Initialize() stops at a group it cannot read.
		uint32 numBits = bitsPerGroup;
		uint32 numBitmapBlocks = fBlocksPerGroup;
		if (i == fNumGroups - 1) {
			numBits = fVolume->NumBlocks() - (off_t)i * bitsPerGroup;
			numBitmapBlocks = 1 + (numBits - 1) / bitsPerBlock;
		}
		group.SetFull();
		group.Initialize(1 + (uint32)i * fBlocksPerGroup, numBits,
			numBitmapBlocks);

		int32 start = -1;
		int32 range = 0;
		int32 groupBit = 0;
		status_t status = B_OK;
		for (uint32 block = 0; block < numBitmapBlocks; block++) {
			status = cached.SetToAllocatable(group, block);
			if (status != B_OK)
				break;

			const uint32 numBlockBits = cached.NumBlockBits();
			for (uint32 bit = 0; bit < numBlockBits;) {
				// 32 blocks at once when they are all free or all in use
				uint32 count = 1;
				bool used;
				const uint32 chunk = cached.Chunk(bit >> 5);
				if (bit % 32 == 0 && bit + 32 <= numBlockBits
					&& cached.UnavailableChunk(bit >> 5) == chunk
					&& (chunk == 0 || chunk == UINT32_MAX)) {
					count = 32;
					used = chunk != 0;
				} else
					used = cached.IsUsed(bit);

				// held blocks are not in use, but nobody can have them yet
				if ((chunk & HOST_ENDIAN_TO_BFS_INT32(1UL << (bit % 32))) != 0)
					usedBlocks += count;

				if (!used) {
					if (range == 0)
						start = groupBit;
					range += count;
				} else if (range > 0) {
					group.AddFreeRange(start, range);
					range = 0;
				}
				bit += count;
				groupBit += count;
			}
		}

		if (status != B_OK) {
			FATAL(("could not read the block bitmap of allocation group %"
				B_PRId32 ": %s\n", i, strerror(status)));
			group.SetFull();
			result = status;
			continue;
		}
		if (range > 0)
			group.AddFreeRange(start, range);
	}

	if (result == B_OK) {
		fVolume->SuperBlock().used_blocks
			= HOST_ENDIAN_TO_BFS_INT64(usedBlocks);
	}

	return result;
}


/*!	The journal starts a transaction that can be aborted on its own. What an
	outer one did before it cannot be taken back anymore, the same as in the
	block cache. The journal must be locked.
*/
void
BlockAllocator::TransactionStarted()
{
	// Not under fLock: that is held until the bitmap was read after a mount.
	// Only a thread with the journal locked changes or uses the number.
	if (++fTransaction == 0)
		fTransaction = 1;
	if (fHeldRuns != NULL)
		fFirstCurrentRun = fHeldRuns->End();
}


/*!	The journal has aborted what was done since the last TransactionStarted():
	the bitmap in the block cache is the old one again. The hints of the groups
	and the number of used blocks have to be, too. Hints that say too much is
	in use hide free space until the next mount, and the ones that say too much
	is free hand out blocks twice.
	The journal must be locked.
	\param all The transaction also had finished ones in it, which are gone, too.
*/
void
BlockAllocator::TransactionAborted(bool all)
{
	if (fGroups == NULL)
		return;

	RecursiveLocker locker(fLock);
	// The blocks that it freed are in use again
	_DropHeldBlocks(all ? fFirstUnwrittenRun : fFirstCurrentRun);

	if (all)
		BitmapChanged();
	else if (fChangedTransaction == fTransaction) {
		for (int32 i = 0; i < fNumGroups; i++)
			fGroups[i].Restore(fTransaction);
		fVolume->SuperBlock().used_blocks = fSavedUsedBlocks;
	}

	TransactionStarted();
}


/*!	Has to be called before a transaction changes the group. */
void
BlockAllocator::_SaveGroup(int32 group)
{
	if (fChangedTransaction != fTransaction) {
		fChangedTransaction = fTransaction;
		fSavedUsedBlocks = fVolume->SuperBlock().used_blocks;
	}
	fGroups[group].Save(fTransaction);
}


/*!	The finished transactions are in the log, in the entry with the number
	\a logEntry. With \a detached, the current transaction is not in it.
	The journal must be locked.
*/
void
BlockAllocator::TransactionLogged(bool detached, int64 logEntry)
{
	if (fHeldRuns == NULL)
		return;

	// Not under fLock: that is held until the bitmap was read after a mount, and
	// this is called while the log is written. Whoever has only fLock looks at the runs before
	// fFirstUnwrittenRun, and only a thread with the journal can move the rest.
	const int64 end = detached ? fFirstCurrentRun : fHeldRuns->End();
	for (int64 i = fFirstUnwrittenRun; i < end; i++)
		fHeldRuns->At(i).log_entry = logEntry;
	atomic_set64(&fFirstUnwrittenRun, end);
}


/*!	Returns if there still are freed blocks that cannot be used yet. */
bool
BlockAllocator::HasHeldBlocks()
{
	RecursiveLocker locker(fLock);
	_LetGoOfHeldBlocks();
	return !fHeldRuns->IsEmpty();
}


bool
BlockAllocator::_IsAnyHeld(off_t start, off_t length)
{
	for (int64 i = fHeldRuns->First(); i < fHeldRuns->End(); i++) {
		const HeldRuns::held_run& run = fHeldRuns->At(i);
		const off_t runStart
			= ((off_t)run.group << fVolume->AllocationGroupShift()) + run.start;
		if (runStart < start + length && start < runStart + run.length)
			return true;
	}
	return false;
}


/*!	Makes the held blocks usable that the log on the disk itself does not need
	anymore. The caller holds fLock.
*/
void
BlockAllocator::_LetGoOfHeldBlocks()
{
	const int64 end = atomic_get64(&fFirstUnwrittenRun);
	if (fHeldRuns->First() == end)
		return;

	const int64 passedEntry = fVolume->GetJournal(0)->PassedLogEntry();
	while (fHeldRuns->First() < end) {
		const HeldRuns::held_run& run = fHeldRuns->At(fHeldRuns->First());
		if (run.log_entry > passedEntry)
			break;

		fGroups[run.group].LetGo(run.start, run.length, fTransaction);
		fHeldRuns->RemoveFirst();
	}
	fHeldRuns->FreeUnused();
}


/*!	No block could be found: makes held ones usable, all but those that the
	current transaction has freed. This writes the finished transactions to the
	log, and all blocks to their place.

	The caller holds the journal, and often inodes, but not fLock, unless it is
	checkfs, which holds it all the time. Nobody that this waits for needs one of
	them: the block cache writes directly to the disk, and its notifier only needs
	Journal::fEntriesLock and Volume::fSuperBlockLock. It is the same wait as in
	Journal::_MakeSpaceInLog(), at the end of a transaction. The page writer is
	not involved, and neither are the pages it has reserved.

	Returns \c B_DEVICE_FULL if there is nothing more to use than before.
*/
status_t
BlockAllocator::_WriteOutHeldBlocks(Transaction& transaction, int64 firstHeld)
{
	if (!transaction.IsStarted())
		return B_DEVICE_FULL;

	RecursiveLocker locker(fLock);
	if (fHeldRuns->First() != firstHeld)
		return B_OK;
	if (firstHeld == fFirstCurrentRun)
		return B_DEVICE_FULL;
	locker.Unlock();

	status_t status = fVolume->GetJournal(0)->WriteOutFreedBlocks();
	if (status != B_OK)
		return status;

	locker.Lock();
	_LetGoOfHeldBlocks();
	return fHeldRuns->First() != firstHeld ? B_OK : B_DEVICE_FULL;
}


/*!	Makes sure that none of these blocks is held. \a locker has fLock, and
	gives it up while the log is written.
*/
status_t
BlockAllocator::_WaitForHeldBlocks(Transaction& transaction,
	RecursiveLocker& locker, off_t start, off_t length)
{
	_LetGoOfHeldBlocks();
	while (_IsAnyHeld(start, length)) {
		const int64 firstHeld = fHeldRuns->First();
		locker.Unlock();
		status_t status = _WriteOutHeldBlocks(transaction, firstHeld);
		if (status != B_OK)
			return status;
		locker.Lock();
	}
	return B_OK;
}


/*!	Forgets the held runs from \a first on: their blocks are in use again. */
void
BlockAllocator::_DropHeldBlocks(int64 first)
{
	while (fHeldRuns->End() > first) {
		const HeldRuns::held_run& run = fHeldRuns->At(fHeldRuns->End() - 1);
		fGroups[run.group].DropHeld(run.start, run.length);
		fHeldRuns->RemoveLast();
	}
	if (fFirstUnwrittenRun > first)
		atomic_set64(&fFirstUnwrittenRun, first);
}
// SPDX-SnippetEnd


void
BlockAllocator::Uninitialize()
{
	// We only have to make sure that the initializer thread isn't running
	// anymore.
	recursive_lock_lock(&fLock);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The log flusher still runs. It has the journal, and needs this lock when a
	// write of the log fails: who stops it may not keep it.
	recursive_lock_unlock(&fLock);
	// SPDX-SnippetEnd
}


/*! Specifies the range in which blocks will be allocated, starting from
	\a beginBlock, up to but not including \a endBlock.
	\a beginBlock and \a endBlock values of 0 means that no limits on the
	allowed allocation range are imposed.
*/
void
BlockAllocator::SetAllowedRange(off_t beginBlock, off_t endBlock)
{
	RecursiveLocker lock(fLock);
	fAllowedBeginBlock = beginBlock;
	fAllowedEndBlock = endBlock;
}


bool
BlockAllocator::IsCompletelyInsideAllowedRange(block_run run) const
{
	if (fAllowedBeginBlock == 0 && fAllowedEndBlock == 0)
		return true;
	off_t runStart = fVolume->ToBlock(run);
	return runStart >= fAllowedBeginBlock && runStart + run.Length() <= fAllowedEndBlock;
}


bool
BlockAllocator::IsCompletelyOutsideAllowedRange(block_run run) const
{
	if (fAllowedBeginBlock == 0 && fAllowedEndBlock == 0)
		return false;
	// Note that this is not the opposite of _IsBlockRunInRange, as we only
	// return true if the block run is completely outside the range.
	off_t runStart = fVolume->ToBlock(run);
	return runStart + run.Length() <= fAllowedBeginBlock || runStart >= fAllowedEndBlock;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	As AllocateBlocks(), but when there are only blocks left that are held, the
	log is written so that they can be used.
*/
status_t
BlockAllocator::AllocateAnyBlocks(Transaction& transaction, int32 groupIndex,
	uint16 start, uint16 maximum, uint16 minimum, block_run& run)
{
	while (true) {
		RecursiveLocker locker(fLock);
		status_t status = AllocateBlocks(transaction, groupIndex, start,
			maximum, minimum, run);
		if (status != B_DEVICE_FULL)
			return status;

		const int64 firstHeld = fHeldRuns->First();
		locker.Unlock();

		status = _WriteOutHeldBlocks(transaction, firstHeld);
		if (status != B_OK)
			return status;
	}
}
// SPDX-SnippetEnd


/*!	Tries to allocate between \a minimum, and \a maximum blocks, starting at
	group \a groupIndex with offset \a start. The resulting allocation is put
	into \a run.

	The number of allocated blocks is always a multiple of \a minimum which
	has to be a power of two value.
*/
status_t
BlockAllocator::AllocateBlocks(Transaction& transaction, int32 groupIndex,
	uint16 start, uint16 maximum, uint16 minimum, block_run& run)
{
	if (maximum == 0)
		return B_BAD_VALUE;
	if (fAllowedEndBlock > fVolume->NumBlocks())
		return B_BAD_VALUE;

	FUNCTION_START(("group = %" B_PRId32 ", start = %" B_PRIu16
		", maximum = %" B_PRIu16 ", minimum = %" B_PRIu16 "\n",
		groupIndex, start, maximum, minimum));

	AllocationBlock cached(fVolume);
	RecursiveLocker lock(fLock);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_LetGoOfHeldBlocks();
	// SPDX-SnippetEnd

	uint32 bitsPerFullBlock = fVolume->BlockSize() << 3;

	// Express the allowed allocation range in terms of allocation groups and
	// offsets.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (a group can have several bitmap blocks)
	const off_t blocksPerGroup = (off_t)1 << fVolume->AllocationGroupShift();
	int32 firstAllowedGroup = fAllowedBeginBlock / blocksPerGroup;
	uint16 firstGroupBegin = fAllowedBeginBlock % blocksPerGroup;
	// SPDX-SnippetEnd

	int32 lastAllowedGroup;
	int32 lastGroupEnd;

	if (fAllowedEndBlock == 0) {
		lastAllowedGroup = fNumGroups - 1;
		lastGroupEnd = fGroups[lastAllowedGroup].NumBits();
	} else {
		// If fEndBlock is the first block of an allocation group, the last
		// allowed group is the previous, and the end block offset is
		// the end of that group.
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		lastAllowedGroup = (fAllowedEndBlock - 1) / blocksPerGroup;
		lastGroupEnd = fAllowedEndBlock % blocksPerGroup;
		if (lastGroupEnd == 0)
			lastGroupEnd = blocksPerGroup;
		// SPDX-SnippetEnd
	}

	// Find the block_run that can fulfill the request best
	int32 bestGroup = -1;
	int32 bestStart = -1;
	int32 bestLength = -1;

	for (int32 i = 0; i < fNumGroups + 1; i++, groupIndex++, start = 0) {
		groupIndex = groupIndex % fNumGroups;
		AllocationGroup& group = fGroups[groupIndex];

		CHECK_ALLOCATION_GROUP(groupIndex);

		if (groupIndex < firstAllowedGroup || groupIndex > lastAllowedGroup)
			continue;

		if (groupIndex == firstAllowedGroup && start < firstGroupBegin)
			start = firstGroupBegin;

		uint32 end;
		if (groupIndex == lastAllowedGroup)
			end = lastGroupEnd;
		else
			end = group.NumBits();

		if (start >= end || group.IsFull())
			continue;

		// The wanted maximum is smaller than the largest free block in the
		// group or already smaller than the minimum

		if (start < group.FirstFree())
			start = group.FirstFree();

		if (group.LargestValid()) {
			if (group.LargestLength() < bestLength)
				continue;

			if (group.LargestStart() >= start
				&& group.LargestStart() + group.LargestLength() <= (int32)end) {
				if (group.LargestLength() >= bestLength) {
					bestGroup = groupIndex;
					bestStart = group.LargestStart();
					bestLength = group.LargestLength();

					if (bestLength >= maximum)
						break;
				}

				// We know everything about this group we have to, let's skip
				// to the next
				continue;
			}
		}

		// There may be more than one block per allocation group - and
		// we iterate through it to find a place for the allocation.
		// (one allocation can't exceed one allocation group)

		uint32 block = start / bitsPerFullBlock;
		int32 currentStart = 0, currentLength = 0;
		int32 groupLargestStart = -1;
		int32 groupLargestLength = -1;
		int32 currentBit = start;
		bool canFindGroupLargest = start == 0 && end == group.NumBits();

		// If end is the first bit in a block, the last block considered is the
		// previous one, and the end bit is bitsPerFullBlock.
		uint32 lastBlock = (end - 1) / bitsPerFullBlock;
		uint32 lastBlockEndBit = end % bitsPerFullBlock;
		if (lastBlockEndBit == 0)
			lastBlockEndBit = bitsPerFullBlock;

		for (; block <= lastBlock; block++) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (cached.SetToAllocatable(group, block) < B_OK)
				RETURN_ERROR(B_ERROR);
			// SPDX-SnippetEnd

			T(Block("alloc-in", group.Start() + block, cached.Block(),
				fVolume->BlockSize(), groupIndex, currentStart));

			uint32 endBit;
			if (block == lastBlock)
				endBit = lastBlockEndBit;
			else
				endBit = cached.NumBlockBits();

			// find a block large enough to hold the allocation
			for (uint32 bit = start % bitsPerFullBlock; bit < endBit; bit++) {
				if (!cached.IsUsed(bit)) {
					if (currentLength == 0) {
						// start new range
						currentStart = currentBit;
					}

					// have we found a range large enough to hold numBlocks?
					if (++currentLength >= maximum) {
						bestGroup = groupIndex;
						bestStart = currentStart;
						bestLength = currentLength;
						break;
					}
				} else {
					if (currentLength) {
						// end of a range
						if (currentLength > bestLength) {
							bestGroup = groupIndex;
							bestStart = currentStart;
							bestLength = currentLength;
						}
						if (currentLength > groupLargestLength) {
							groupLargestStart = currentStart;
							groupLargestLength = currentLength;
						}
						currentLength = 0;
					}
					if (((int32)group.NumBits() - currentBit)
							<= groupLargestLength) {
						// We can't find a bigger block in this group anymore,
						// let's skip the rest.
						block = lastBlock + 1;
						break;
					}

					// Advance the current bit to one before the next free (or last) bit,
					// so that the next loop iteration will check the next free bit.
					const uint32 nextFreeOffset = cached.NextFree(bit) - bit;
					bit += nextFreeOffset - 1;
					currentBit += nextFreeOffset - 1;
				}
				currentBit++;
			}

			T(Block("alloc-out", block, cached.Block(),
				fVolume->BlockSize(), groupIndex, currentStart));

			if (bestLength >= maximum) {
				canFindGroupLargest = false;
				break;
			}

			// start from the beginning of the next block
			start = 0;
		}

		if (currentBit == (int32)end) {
			if (currentLength > bestLength) {
				bestGroup = groupIndex;
				bestStart = currentStart;
				bestLength = currentLength;
			}
			if (canFindGroupLargest && currentLength > groupLargestLength) {
				groupLargestStart = currentStart;
				groupLargestLength = currentLength;
			}
		}

		if (canFindGroupLargest && !group.LargestValid() && groupLargestLength >= 0)
			group.SetLargest(groupLargestStart, groupLargestLength);

		if (bestLength >= maximum)
			break;
	}

	// If we found a suitable range, mark the blocks as in use, and
	// write the updated block bitmap back to disk
	if (bestLength < minimum)
		return B_DEVICE_FULL;

	if (bestLength > maximum)
		bestLength = maximum;
	else if (minimum > 1) {
		// make sure bestLength is a multiple of minimum
		bestLength = round_down(bestLength, minimum);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_SaveGroup(bestGroup);
	// SPDX-SnippetEnd
	if (fGroups[bestGroup].Allocate(transaction, bestStart, bestLength) != B_OK)
		RETURN_ERROR(B_IO_ERROR);

	CHECK_ALLOCATION_GROUP(bestGroup);

	run.allocation_group = HOST_ENDIAN_TO_BFS_INT32(bestGroup);
	run.start = HOST_ENDIAN_TO_BFS_INT16(bestStart);
	run.length = HOST_ENDIAN_TO_BFS_INT16(bestLength);

	ASSERT(fVolume->ToBlock(run) >= fAllowedBeginBlock);
	ASSERT(fAllowedEndBlock == 0 || fVolume->ToBlock(run) + run.Length() <= fAllowedEndBlock);

	fVolume->SuperBlock().used_blocks
		= HOST_ENDIAN_TO_BFS_INT64(fVolume->UsedBlocks() + bestLength);
		// We are not writing back the disk's superblock - it's
		// either done by the journaling code, or when the disk
		// is unmounted.
		// If the value is not correct at mount time, it will be
		// fixed anyway.

	// We need to flush any remaining blocks in the new allocation to make sure
	// they won't interfere with the file cache.
	block_cache_discard(fVolume->BlockCache(), fVolume->ToBlock(run),
		run.Length());

	T(Allocate(run));
	return B_OK;
}


status_t
BlockAllocator::AllocateForInode(Transaction& transaction,
	const block_run* parent, mode_t type, block_run& run)
{
	// Apply some allocation policies here (AllocateBlocks() will break them
	// if necessary) - we will start with those described in Dominic Giampaolo's
	// "Practical File System Design", and see how good they work

	// Files are going in the same allocation group as its parent,
	// sub-directories will be inserted 8 allocation groups after
	// the one of the parent
	uint16 group = parent->AllocationGroup();
	if ((type & (S_DIRECTORY | S_INDEX_DIR | S_ATTR_DIR)) == S_DIRECTORY)
		group += 8;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return AllocateAnyBlocks(transaction, group, 0, 1, 1, run);
	// SPDX-SnippetEnd
}


status_t
BlockAllocator::Allocate(Transaction& transaction, Inode* inode,
	off_t numBlocks, block_run& run, uint16 minimum)
{
	if (numBlocks <= 0)
		return B_ERROR;

	// one block_run can't hold more data than there is in one allocation group
	if (numBlocks > fGroups[0].NumBits())
		numBlocks = fGroups[0].NumBits();

	// since block_run.length is uint16, the largest number of blocks that
	// can be covered by a block_run is 65535
	// TODO: if we drop compatibility, couldn't we do this any better?
	// There are basically two possibilities:
	// a) since a length of zero doesn't have any sense, take that for 65536 -
	//    but that could cause many problems (bugs) in other areas
	// b) reduce the maximum amount of blocks per block_run, so that the
	//    remaining number of free blocks can be used in a useful manner
	//    (like 4 blocks) - but that would also reduce the maximum file size
	// c) have BlockRun::Length() return (length + 1).
	if (numBlocks > MAX_BLOCK_RUN_LENGTH)
		numBlocks = MAX_BLOCK_RUN_LENGTH;

	// Apply some allocation policies here (AllocateBlocks() will break them
	// if necessary)
	uint16 group = inode->BlockRun().AllocationGroup();
	uint16 start = 0;

	// Are there already allocated blocks? (then just try to allocate near the
	// last one)
	if (inode->Size() > 0) {
		const data_stream& data = inode->Node().data;
		// TODO: we currently don't care for when the data stream
		// is already grown into the indirect ranges
		if (data.max_double_indirect_range == 0
			&& data.max_indirect_range == 0) {
			// Since size > 0, there must be a valid block run in this stream
			int32 last = 0;
			for (; last < NUM_DIRECT_BLOCKS - 1; last++)
				if (data.direct[last + 1].IsZero())
					break;

			group = data.direct[last].AllocationGroup();
			start = data.direct[last].Start() + data.direct[last].Length();
		}
	} else if (inode->IsContainer() || inode->IsSymLink()) {
		// directory and symbolic link data will go in the same allocation
		// group as the inode is in but after the inode data
		start = inode->BlockRun().Start();
	} else {
		// file data will start in the next allocation group
		group = inode->BlockRun().AllocationGroup() + 1;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return AllocateAnyBlocks(transaction, group, start, numBlocks, minimum,
		run);
	// SPDX-SnippetEnd
}


/*!	Attempts to allocate a specific block run.
*/
status_t
BlockAllocator::AllocateBlockRun(Transaction& transaction, block_run run)
{
	RecursiveLocker lock(fLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The allowed range does not count here: while a volume is made larger, it
	// keeps the blocks for the new log free, and those are asked for here.
	if (run.AllocationGroup() >= fNumGroups)
		return B_BAD_VALUE;
	// SPDX-SnippetEnd

	AllocationGroup& group = fGroups[run.AllocationGroup()];
	bool used;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = _WaitForHeldBlocks(transaction, lock,
		fVolume->ToBlock(run), run.Length());
	if (status == B_OK) {
		status = group.RangeHasUsedBlocks(fVolume, run.Start(), run.Length(),
			used);
	}
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd
	if (used)
		return B_DEVICE_FULL;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_SaveGroup(run.AllocationGroup());
	// SPDX-SnippetEnd
	status = group.Allocate(transaction, run.Start(), run.Length());
	if (status != B_OK)
		return status;

	fVolume->SuperBlock().used_blocks
		= HOST_ENDIAN_TO_BFS_INT64(fVolume->UsedBlocks() + run.Length());

	return B_OK;
}


/*!
	Allocates the specified blocks directly. \c start and \c length are specified
	in blocks, not bytes.
*/
status_t
BlockAllocator::AllocateBlocks(Transaction& transaction, off_t start, off_t length)
{
	if (start < 0 || start + length > fVolume->NumBlocks())
		return B_BAD_VALUE;

	int32 group = start >> fVolume->AllocationGroupShift();
	int32 groupOffset = start & ((1LL << fVolume->AllocationGroupShift()) - 1);

	AllocationBlock cached(fVolume);
	RecursiveLocker locker(fLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t heldStatus = _WaitForHeldBlocks(transaction, locker, start, length);
	if (heldStatus != B_OK)
		return heldStatus;
	// SPDX-SnippetEnd

	while (length > 0) {
		uint32 blocksInGroup = min_c(length, fGroups[group].NumBits());
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		_SaveGroup(group);
		// SPDX-SnippetEnd
		status_t status = fGroups[group].Allocate(transaction, groupOffset, blocksInGroup);
		if (status != B_OK)
			return status;

		length -= blocksInGroup;
		groupOffset = 0;
		group++;
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	As Free(), but the blocks can be used again at once. Only for blocks that
	never were inside the size of a file, and never had anything written to them.
*/
status_t
BlockAllocator::FreeUnused(Transaction& transaction, block_run run)
{
	RecursiveLocker locker(fLock);
	status_t status = Free(transaction, run);
	if (status != B_OK)
		return status;

	fHeldRuns->TakeBack(run.Start(), run.Length());
	fGroups[run.AllocationGroup()].LetGoOfUnused(run.Start(), run.Length());
	return B_OK;
}
// SPDX-SnippetEnd


status_t
BlockAllocator::Free(Transaction& transaction, block_run run)
{
	int32 group = run.AllocationGroup();
	uint16 start = run.Start();
	uint16 length = run.Length();

	FUNCTION_START(("group = %" B_PRId32 ", start = %" B_PRIu16
		", length = %" B_PRIu16 "\n", group, start, length))
	T(Free(run));

	RecursiveLocker lock(fLock);

	// doesn't use Volume::IsValidBlockRun() here because it can check better
	// against the group size (the last group may have a different length)
	if (group < 0 || group >= fNumGroups
		|| start > fGroups[group].NumBits()
		|| uint32(start + length) > fGroups[group].NumBits()
		|| length == 0) {
		FATAL(("tried to free an invalid block_run"
			" (%" B_PRId32 ", %" B_PRIu16 ", %" B_PRIu16")\n",
			group, start, length));
		DEBUGGER(("tried to free invalid block_run"));
		return B_BAD_VALUE;
	}
	// check if someone tries to free reserved areas at the beginning of the
	// drive
	if (group < fVolume->Log().AllocationGroup()
		|| (group == fVolume->Log().AllocationGroup()
			&& start < uint32(fVolume->Log().Start()) + fVolume->Log().Length())) {
		FATAL(("tried to free a reserved block_run"
			" (%" B_PRId32 ", %" B_PRIu16 ", %" B_PRIu16")\n",
			group, start, length));
		DEBUGGER(("tried to free reserved block"));
		return B_BAD_VALUE;
	}
#ifdef DEBUG
	if (CheckBlockRun(run) != B_OK)
		return B_BAD_DATA;
#endif

	CHECK_ALLOCATION_GROUP(group);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The blocks can be used again once the log on the disk does not need them
	// anymore, see HeldRuns.
	// Deleting many files may be all that happens for a long time, and the list
	// would only grow.
	_LetGoOfHeldBlocks();

	// get the memory before anything is changed
	status_t status = fHeldRuns->Reserve();
	if (status == B_OK)
		status = fGroups[group].ReserveHeld();
	if (status != B_OK)
		RETURN_ERROR(status);

	_SaveGroup(group);
	if (fGroups[group].Free(transaction, start, length) != B_OK)
		RETURN_ERROR(B_IO_ERROR);
	fHeldRuns->Add(group, start, length, fFirstCurrentRun);
	// SPDX-SnippetEnd

	CHECK_ALLOCATION_GROUP(group);

#ifdef DEBUG
	if (CheckBlockRun(run, NULL, false) != B_OK) {
		DEBUGGER(("CheckBlockRun() reports allocated blocks (which were just "
			"freed)\n"));
	}
#endif

	fVolume->SuperBlock().used_blocks =
		HOST_ENDIAN_TO_BFS_INT64(fVolume->UsedBlocks() - run.Length());
	return B_OK;
}


status_t
BlockAllocator::Free(Transaction& transaction, off_t start, off_t length)
{
	FUNCTION_START(("start = %" B_PRIdOFF ", length = %" B_PRIdOFF "\n", start, length))

	RecursiveLocker lock(fLock);

	int32 group = start >> fVolume->AllocationGroupShift();
	int32 groupOffset = start & ((1LL << fVolume->AllocationGroupShift()) - 1);

	uint32 maxGroupBlocks = 1UL << fVolume->AllocationGroupShift();
	if (maxGroupBlocks == 65536)
		maxGroupBlocks = 65535;

	while (length > 0) {
		block_run run = block_run::Run(group, groupOffset,
			min_c(fGroups[group].NumBits() - groupOffset, length));
		status_t status = Free(transaction, run);
		if (status != B_OK)
			return status;

		length -= run.Length();
		groupOffset = 0;
		group++;
	}
	return B_OK;
}


#ifdef DEBUG_FRAGMENTER
void
BlockAllocator::Fragment()
{
	AllocationBlock cached(fVolume);
	RecursiveLocker lock(fLock);

	// only leave 4 block holes
	static const uint32 kMask = 0x0f0f0f0f;
	uint32 valuesPerBlock = fVolume->BlockSize() / 4;

	for (int32 i = 0; i < fNumGroups; i++) {
		AllocationGroup& group = fGroups[i];

		for (uint32 block = 0; block < group.NumBlocks(); block++) {
			Transaction transaction(fVolume, 0);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (!transaction.IsStarted())
				return;
			// SPDX-SnippetEnd

			if (cached.SetToWritable(transaction, group, block) != B_OK)
				return;

			for (int32 index = 0; index < valuesPerBlock; index++) {
				cached.Block(index) |= HOST_ENDIAN_TO_BFS_INT32(kMask);
			}

			transaction.Done();
		}
	}
}
#endif	// DEBUG_FRAGMENTER


#ifdef DEBUG_ALLOCATION_GROUPS
void
BlockAllocator::_CheckGroup(int32 groupIndex) const
{
	AllocationBlock cached(fVolume);
	ASSERT_LOCKED_RECURSIVE(&fLock);

	AllocationGroup& group = fGroups[groupIndex];

	int32 currentStart = 0, currentLength = 0;
	int32 firstFree = -1;
	int32 largestStart = -1;
	int32 largestLength = 0;
	int32 currentBit = 0;

	for (uint32 block = 0; block < group.NumBlocks(); block++) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (cached.SetToAllocatable(group, block) < B_OK) {
			panic("setting group block %d failed\n", (int)block);
			return;
		}
		// SPDX-SnippetEnd

		for (uint32 bit = 0; bit < cached.NumBlockBits(); bit++) {
			if (!cached.IsUsed(bit)) {
				if (firstFree < 0) {
					firstFree = currentBit;
					if (!group.fLargestValid) {
						if (firstFree >= 0 && firstFree < group.fFirstFree) {
							// mostly harmless but noteworthy
							dprintf("group %d first free too late: should be "
								"%d, is %d\n", (int)groupIndex, (int)firstFree,
								(int)group.fFirstFree);
						}
						return;
					}
				}

				if (currentLength == 0) {
					// start new range
					currentStart = currentBit;
				}
				currentLength++;
			} else if (currentLength) {
				// end of a range
				if (currentLength > largestLength) {
					largestStart = currentStart;
					largestLength = currentLength;
				}
				currentLength = 0;
			}
			currentBit++;
		}
	}

	if (currentLength > largestLength) {
		largestStart = currentStart;
		largestLength = currentLength;
	}

	if (firstFree >= 0 && firstFree < group.fFirstFree) {
		// mostly harmless but noteworthy
		dprintf("group %d first free too late: should be %d, is %d\n",
			(int)groupIndex, (int)firstFree, (int)group.fFirstFree);
	}
	if (group.fLargestValid
		&& (largestStart != group.fLargestStart
			|| largestLength != group.fLargestLength)) {
		panic("bfs %p: group %d largest differs: %d.%d, checked %d.%d.\n",
			fVolume, (int)groupIndex, (int)group.fLargestStart,
			(int)group.fLargestLength, (int)largestStart, (int)largestLength);
	}
}
#endif	// DEBUG_ALLOCATION_GROUPS


status_t
BlockAllocator::Trim(uint64 offset, uint64 size, uint64& trimmedSize)
{
	// TODO: Remove this check when offset and size handling is implemented
	if (offset != 0
		|| fVolume->NumBlocks() < 0
		|| size < (uint64)fVolume->NumBlocks() * fVolume->BlockSize()) {
		INFORM(("BFS Trim: Ranges smaller than the file system size"
			" are not supported yet.\n"));
		return B_UNSUPPORTED;
	}

	const uint32 kTrimRanges = 128;
	fs_trim_data* trimData = (fs_trim_data*)malloc(sizeof(fs_trim_data)
		+ 2 * sizeof(uint64) * (kTrimRanges - 1));
	if (trimData == NULL)
		return B_NO_MEMORY;

	MemoryDeleter deleter(trimData);
	RecursiveLocker locker(fLock);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_LetGoOfHeldBlocks();
	// SPDX-SnippetEnd

	// TODO: take given offset and size into account!
	int32 lastGroup = fNumGroups - 1;
	uint32 firstBlock = 0;
	uint32 firstBit = 0;
	uint64 currentBlock = 0;
	uint32 blockShift = fVolume->BlockShift();

	uint64 firstFree = 0;
	uint64 freeLength = 0;

	trimData->range_count = 0;
	trimmedSize = 0;

	AllocationBlock cached(fVolume);
	for (int32 groupIndex = 0; groupIndex <= lastGroup; groupIndex++) {
		AllocationGroup& group = fGroups[groupIndex];

		for (uint32 block = firstBlock; block < group.NumBitmapBlocks(); block++) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (a crash can still bring back the files that had the held ones)
			status_t status = cached.SetToAllocatable(group, block);
			if (status != B_OK)
				return status;
			// SPDX-SnippetEnd

			for (uint32 i = firstBit; i < cached.NumBlockBits(); i++) {
				if (cached.IsUsed(i)) {
					// Block is in use
					if (freeLength > 0) {
						// Overflow is unlikely to happen, but check it anyway
						if ((firstFree << blockShift) >> blockShift
								!= firstFree
							|| (freeLength << blockShift) >> blockShift
								!= freeLength) {
							FATAL(("BlockAllocator::Trim:"
								" Overflow detected!\n"));
							return B_ERROR;
						}
						status_t status = _TrimNext(*trimData, kTrimRanges,
							firstFree << blockShift, freeLength << blockShift,
							false, trimmedSize);
						if (status != B_OK)
							return status;

						freeLength = 0;
					}
				} else if (freeLength++ == 0) {
					// Block is free, start new free range
					firstFree = currentBlock;
				}

				currentBlock++;
			}
		}

		firstBlock = 0;
		firstBit = 0;
	}

	return _TrimNext(*trimData, kTrimRanges, firstFree << blockShift,
		freeLength << blockShift, true, trimmedSize);
}


//	#pragma mark -


/*!	Checks whether or not the specified block range is allocated or not,
	depending on the \a allocated argument.
*/
status_t
BlockAllocator::CheckBlocks(off_t start, off_t length, bool allocated,
	off_t* firstError)
{
	if (start < 0 || start + length > fVolume->NumBlocks())
		return B_BAD_VALUE;

	off_t block = start;

	int32 group = start >> fVolume->AllocationGroupShift();
	uint32 bitmapBlock = start / (fVolume->BlockSize() << 3);
	uint32 blockOffset = start % (fVolume->BlockSize() << 3);

	uint32 groupBlock = bitmapBlock % fBlocksPerGroup;

	AllocationBlock cached(fVolume);
	RecursiveLocker locker(fLock);

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The length comes first: after the last blocks of the last group, group
	// is one past the end of fGroups.
	while (length > 0 && groupBlock < fGroups[group].NumBitmapBlocks()) {
		if (cached.SetTo(fGroups[group], groupBlock) != B_OK)
			RETURN_ERROR(B_IO_ERROR);

		for (; blockOffset < cached.NumBlockBits() && length > 0;
				blockOffset++, length--, block++) {
			if (cached.IsUsed(blockOffset) != allocated) {
				PRINT(("CheckBlocks: Erroneous block (group = %" B_PRId32
					", groupBlock = %" B_PRIu32
					", blockOffset = %" B_PRIu32 ")!\n",
					group, groupBlock, blockOffset));

				if (firstError)
					*firstError = block;

				return B_BAD_DATA;
			}
		}

		blockOffset = 0;

		if (++groupBlock >= fGroups[group].NumBitmapBlocks()) {
			groupBlock = 0;
			group++;
		}
	}
	// SPDX-SnippetEnd

	return B_OK;
}


bool
BlockAllocator::IsValidBlockRun(block_run run, const char* type)
{
	if (run.AllocationGroup() < 0 || run.AllocationGroup() >= fNumGroups
		|| run.Start() > fGroups[run.AllocationGroup()].NumBits()
		|| uint32(run.Start() + run.Length())
				> fGroups[run.AllocationGroup()].NumBits()
		|| run.length == 0) {
		PRINT(("%s: block_run(%" B_PRId32 ", %" B_PRIu16 ", %" B_PRIu16")"
			" is invalid!\n", type, run.AllocationGroup(), run.Start(),
			run.Length()));
		return false;
	}
	return true;
}


status_t
BlockAllocator::CheckBlockRun(block_run run, const char* type, bool allocated)
{
	if (!IsValidBlockRun(run, type))
		return B_BAD_DATA;

	status_t status = CheckBlocks(fVolume->ToBlock(run), run.Length(),
		allocated);
	if (status != B_OK) {
		PRINT(("%s: block_run(%" B_PRId32 ", %" B_PRIu16 ", %" B_PRIu16")"
			" is only partially allocated!\n", type, run.AllocationGroup(),
			run.Start(), run.Length()));
	}

	return status;
}


bool
BlockAllocator::_AddTrim(fs_trim_data& trimData, uint32 maxRanges,
	uint64 offset, uint64 size)
{
	ASSERT(trimData.range_count < maxRanges);
	if (size == 0)
		return false;

	trimData.ranges[trimData.range_count].offset = offset;
	trimData.ranges[trimData.range_count].size = size;
	trimData.range_count++;

	return (trimData.range_count == maxRanges);
}


status_t
BlockAllocator::_TrimNext(fs_trim_data& trimData, uint32 maxRanges,
	uint64 offset, uint64 size, bool force, uint64& trimmedSize)
{
	PRINT(("_TrimNext(index %" B_PRIu32 ", offset %" B_PRIu64 ", size %"
		B_PRIu64 ")\n", trimData.range_count, offset, size));

	const bool rangesFilled = _AddTrim(trimData, maxRanges, offset, size);

	if (rangesFilled || force) {
		// Trim now
		trimData.trimmed_size = 0;
#ifdef DEBUG_TRIM
		dprintf("TRIM: BFS: free ranges (bytes):\n");
		for (uint32 i = 0; i < trimData.range_count; i++) {
			dprintf("[%3" B_PRIu32 "] %" B_PRIu64 " : %" B_PRIu64 "\n", i,
				trimData.ranges[i].offset, trimData.ranges[i].size);
		}
#endif
		if (ioctl(fVolume->Device(), B_TRIM_DEVICE, &trimData,
				sizeof(fs_trim_data)
					+ 2 * sizeof(uint64) * (trimData.range_count - 1)) != 0) {
			return errno;
		}

		trimmedSize += trimData.trimmed_size;
		trimData.range_count = 0;
	}

	return B_OK;
}


//	#pragma mark - debugger commands


#ifdef BFS_DEBUGGER_COMMANDS

void
BlockAllocator::Dump(int32 index)
{
	kprintf("allocation groups: %" B_PRId32 " (base %p)\n", fNumGroups, fGroups);
	kprintf("blocks per group: %" B_PRId32 "\n", fBlocksPerGroup);

	for (int32 i = 0; i < fNumGroups; i++) {
		if (index != -1 && i != index)
			continue;

		AllocationGroup& group = fGroups[i];

		kprintf("[%3" B_PRId32 "] num bits:       %" B_PRIu32 "  (%p)\n", i,
			group.NumBits(), &group);
		kprintf("      num blocks:     %" B_PRIu32 "\n", group.NumBitmapBlocks());
		kprintf("      start:          %" B_PRId32 "\n", group.Start());
		kprintf("      first free:     %" B_PRId32 "\n", group.FirstFree());
		kprintf("      largest start:  %" B_PRId32 "%s\n", group.LargestStart(),
			group.LargestValid() ? "" : "  (invalid)");
		kprintf("      largest length: %" B_PRId32 "\n", group.LargestLength());
		kprintf("      free bits:      %" B_PRId32 "\n", group.NumFreeBits());
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		kprintf("      held bits:      %" B_PRId32 "\n", group.NumHeldBits());
		// SPDX-SnippetEnd
	}
}


#if BFS_TRACING
static char kTraceBuffer[256];


int
dump_block_allocator_blocks(int argc, char** argv)
{
	if (argc != 3 || !strcmp(argv[1], "--help")) {
		kprintf("usage: %s <ptr-to-volume> <block>\n", argv[0]);
		return 0;
	}

	Volume* volume = (Volume*)parse_expression(argv[1]);
	off_t block = parse_expression(argv[2]);

	// iterate over all tracing entries to find overlapping actions

	using namespace BFSBlockTracing;

	LazyTraceOutput out(kTraceBuffer, sizeof(kTraceBuffer), 0);
	TraceEntryIterator iterator;
	while (TraceEntry* _entry = iterator.Next()) {
		if (Allocate* entry = dynamic_cast<Allocate*>(_entry)) {
			off_t first = volume->ToBlock(entry->Run());
			off_t last = first - 1 + entry->Run().Length();
			if (block >= first && block <= last) {
				out.Clear();
				const char* dump = out.DumpEntry(entry);
				kprintf("%5ld. %s\n", iterator.Index(), dump);
			}
		} else if (Free* entry = dynamic_cast<Free*>(_entry)) {
			off_t first = volume->ToBlock(entry->Run());
			off_t last = first - 1 + entry->Run().Length();
			if (block >= first && block <= last) {
				out.Clear();
				const char* dump = out.DumpEntry(entry);
				kprintf("%5ld. %s\n", iterator.Index(), dump);
			}
		}
	}

	return 0;
}
#endif


int
dump_block_allocator(int argc, char** argv)
{
	int32 group = -1;
	if (argc == 3) {
		group = parse_expression(argv[2]);
		argc--;
	}

	if (argc != 2 || !strcmp(argv[1], "--help")) {
		kprintf("usage: %s <ptr-to-volume> [group]\n", argv[0]);
		return 0;
	}

	Volume* volume = (Volume*)parse_expression(argv[1]);
	BlockAllocator& allocator = volume->Allocator();

	allocator.Dump(group);
	return 0;
}

#endif	// BFS_DEBUGGER_COMMANDS

