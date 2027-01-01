/*
 * Copyright 2001-2011, Haiku Inc. All rights reserved.
 * This file may be used under the terms of the MIT License.
 *
 * Authors:
 *		Jérôme Duval
 */


#include "ExtentStream.h"

#include <string.h>

#include "CachedBlock.h"
#include "Inode.h"
#include "Volume.h"


#undef ASSERT
//#define TRACE_EXT2
#ifdef TRACE_EXT2
#	define TRACE(x...) dprintf("\33[34mext2:\33[0m ExtentStream::" x)
#	define ASSERT(x) { if (!(x)) kernel_debugger("ext2: assert failed: " #x "\n"); }
#else
#	define TRACE(x...) ;
#	define ASSERT(x) ;
#endif
#define ERROR(x...)	dprintf("\33[34mext2:\33[0m ExtentStream::" x)


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const uint16 kMaxDepth = 5;
	// the most that Linux makes
// SPDX-SnippetEnd


ExtentStream::ExtentStream(Volume* volume, Inode* inode,
	ext2_extent_stream* stream, off_t size)
	:
	fVolume(volume),
	fInode(inode),
	fStream(stream),
	fFirstBlock(volume->FirstDataBlock()),
	fAllocatedPos(fFirstBlock),
	fSize(size)
{
	fNumBlocks = size == 0 ? 0 : ((size - 1) >> fVolume->BlockShift()) + 1;
}


ExtentStream::~ExtentStream()
{
}


status_t
ExtentStream::FindBlock(off_t offset, fsblock_t& block, uint32 *_count)
{
	fileblock_t index = offset >> fVolume->BlockShift();
	TRACE("FindBlock(%" B_PRIdOFF ", %" B_PRIu64 ")\n", offset, index);

	if (offset >= fSize) {
		TRACE("FindBlock: offset larger than inode size\n");
		return B_ENTRY_NOT_FOUND;
	}

	ext2_extent_stream *stream = fStream;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!_IsValid(stream)) {
		ERROR("FindBlock(): bad extents in inode %" B_PRIdINO "\n",
			fInode->ID());
		return B_BAD_DATA;
	}

	// A hole at the end of a leaf only reaches to where the next leaf starts.
	fileblock_t logicalEndIndex
		= (fSize + fVolume->BlockSize() - 1) >> fVolume->BlockShift();
	// SPDX-SnippetEnd

	CachedBlock cached(fVolume);
	while (stream->extent_header.Depth() != 0) {
		TRACE("FindBlock() depth %d\n",
			stream->extent_header.Depth());
		int32 i = 1;
		while (i < stream->extent_header.NumEntries()
			&& stream->extent_index[i].LogicalBlock() <= index) {
			i++;
		}
		TRACE("FindBlock() getting index %" B_PRId32 " at %" B_PRIu64 "\n",
			i - 1, stream->extent_index[i - 1].PhysicalBlock());
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (i < stream->extent_header.NumEntries()) {
			logicalEndIndex = min_c(logicalEndIndex,
				(fileblock_t)stream->extent_index[i].LogicalBlock());
		}
		status_t status = _GetChild(cached, stream, i - 1, stream);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
	}

	// find the extend following the one that should contain the logical block
	int32 extentIndex;
	if (stream->extent_header.NumEntries() > 7) {
		// binary search when enough entries
		int32 low = 0;
		int32 high = stream->extent_header.NumEntries() - 1;
		while (low < high) {
			int32 middle = (high + low + 1) / 2;
			if (stream->extent_entries[middle].LogicalBlock() > index)
				high = middle - 1;
			else
				low = middle;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// (the file can start with a hole)
		extentIndex = stream->extent_entries[low].LogicalBlock() > index
			? low : low + 1;
		// SPDX-SnippetEnd
	} else {
		extentIndex = stream->extent_header.NumEntries();
		for (int32 i = 0; i < stream->extent_header.NumEntries(); i++) {
			if (stream->extent_entries[i].LogicalBlock() > index) {
				extentIndex = i;
				break;
			}
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A file can have blocks behind its end. They are not part of the answer:
	// the file map keeps it, also when the file grows.
	if (extentIndex < stream->extent_header.NumEntries()) {
		logicalEndIndex = min_c(logicalEndIndex,
			(fileblock_t)stream->extent_entries[extentIndex].LogicalBlock());
	}
	if (logicalEndIndex <= index)
		return B_BAD_DATA;

	// The answer has 32 bits, and must not be 0 for a hole that is longer.
	logicalEndIndex = min_c(logicalEndIndex, index + UINT32_MAX);
	// SPDX-SnippetEnd

	if (extentIndex == 0) {
		// sparse block at the beginning of the stream
		block = 0;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (_count != NULL)
			*_count = logicalEndIndex - index;
		// SPDX-SnippetEnd
		TRACE("FindBlock() sparse block index %" B_PRIu64 " at beginning of "
			"stream\n", index);
		return B_OK;
	}

	const ext2_extent_entry& extent = stream->extent_entries[extentIndex - 1];
		// the extent supposedly containing the offset
	fileblock_t diff = index - extent.LogicalBlock();
	if (diff >= extent.Length()) {
		// sparse block between extends or at the end of the stream
		TRACE("FindBlock() sparse block index %" B_PRIu64 " at %" B_PRIu32
			"\n", index, extent.LogicalBlock());
		block = 0;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (_count != NULL)
			*_count = logicalEndIndex - index;
		// SPDX-SnippetEnd
		return B_OK;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Blocks without data yet are a hole to the reader.
	block = extent.IsUnwritten() ? 0 : extent.PhysicalBlock() + diff;
	if (_count != NULL) {
		*_count = min_c((fileblock_t)extent.LogicalBlock() + extent.Length(),
			logicalEndIndex) - index;
	}
	// SPDX-SnippetEnd

	TRACE("FindBlock(offset %" B_PRIdOFF "): %" B_PRIu64 " %" B_PRIu32
		"\n", offset, block, _count != NULL ? *_count : 1);

	return B_OK;
}


status_t
ExtentStream::Enlarge(Transaction& transaction, off_t& numBlocks)
{
	TRACE("Enlarge(): current size: %" B_PRIdOFF ", target size: %" B_PRIdOFF
		"\n", fNumBlocks, numBlocks);
	
	off_t targetBlocks = numBlocks;
	numBlocks = targetBlocks - fNumBlocks;
	uint32 allocated = 0;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Linux can have reserved blocks behind the end of the file (fallocate()).
	// They have no data, and the new extents need their place.
	// The blocks that held the extents are freed at the end. They are part of
	// this transaction, so they go into the log, and what the log has must not
	// be a block that gets the data of this file.
	Vector<fsblock_t> freeLater;
	if (fNumBlocks < targetBlocks) {
		off_t freed = 0;
		status_t status = _FreeFrom(transaction, fNumBlocks, freed,
			&freeLater);
		if (status != B_OK)
			return status;
		numBlocks -= freed;
	}
	// SPDX-SnippetEnd

	while (fNumBlocks < targetBlocks) {
		// allocate new blocks
		uint32 blockGroup = (fAllocatedPos - fFirstBlock)
				/ fVolume->BlocksPerGroup();
		
		if (allocated == 0) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (an extent can't be longer)
			status_t status = fVolume->AllocateBlocks(transaction, 1,
				min_c(targetBlocks - fNumBlocks, EXT2_EXTENT_MAX_LENGTH),
				blockGroup, fAllocatedPos, allocated);
			// SPDX-SnippetEnd
			if (status != B_OK) {
				ERROR("Enlarge(): AllocateBlocks() failed()\n");
				return status;
			}
		}

		ASSERT(_CheckBlock(fStream, fAllocatedPos) == B_OK);

		ext2_extent_stream *stream = fStream;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (!_IsValid(stream))
			return B_BAD_DATA;
		fsblock_t path[kMaxDepth];
		// SPDX-SnippetEnd
	
		// search for the leaf
		CachedBlock cached(fVolume);
		int32 level = -1;
		for (; stream->extent_header.Depth() != 0;) {
			int32 lastIndex = stream->extent_header.NumEntries() - 1;
			TRACE("Enlarge() depth %d\n", stream->extent_header.Depth());
			TRACE("Enlarge() getting index %" B_PRId32 " at %" B_PRIu64 "\n",
				lastIndex, stream->extent_index[lastIndex].PhysicalBlock());
			path[++level] = stream->extent_index[lastIndex].PhysicalBlock();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t status = _GetChild(cached, stream, lastIndex, stream);
			if (status != B_OK)
				return status;
			// SPDX-SnippetEnd
		}

		// check if the new extent is adjacent
		if (stream->extent_header.NumEntries() > 0) {
			ext2_extent_entry &last = stream->extent_entries[
				stream->extent_header.NumEntries() - 1];
			TRACE("Enlarge() last %" B_PRIu64 " allocatedPos %" B_PRIu64 "\n",
				last.PhysicalBlock() + last.Length(), fAllocatedPos);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// After a hole, or after blocks that Linux reserved without writing
			// them, the new blocks need an extent of their own.
			const bool extends = !last.IsUnwritten()
				&& last.LogicalBlock() + last.Length() == fNumBlocks;
			if (last.PhysicalBlock() + last.Length() == fAllocatedPos
				&& (last.Length() + allocated) <= EXT2_EXTENT_MAX_LENGTH
				&& extends) {
				if (stream != fStream) {
					stream = (ext2_extent_stream *)cached.SetToWritable(
						transaction, cached.BlockNumber());
					if (stream == NULL)
						return B_IO_ERROR;
				}
				stream->extent_entries[stream->extent_header.NumEntries() - 1]
					.SetLength(last.Length() + allocated);
				fInode->SetExtentChecksum(stream);
				fNumBlocks += allocated;
				allocated = 0;
				TRACE("Enlarge() entry extended\n");
				continue;
			}
			// SPDX-SnippetEnd
		}

		if (stream->extent_header.NumEntries()
			>= stream->extent_header.MaxEntries()) {
			TRACE("Enlarge() adding leaf and indexes at depth %d level %"
				B_PRId32 "\n", stream->extent_header.Depth(), level);
			// try to add a leaf and indexes
			while (--level >= 0) {
				stream = (ext2_extent_stream *)cached.SetTo(path[level]);
				if (stream == NULL)
					return B_IO_ERROR;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				if (stream->extent_header.NumEntries()
					< stream->extent_header.MaxEntries()) {
					// It gets a new entry.
					stream = (ext2_extent_stream*)cached.SetToWritable(
						transaction, path[level]);
					if (stream == NULL)
						return B_IO_ERROR;
					break;
				}
				// SPDX-SnippetEnd
				TRACE("Enlarge() going up from level %" B_PRId32 "\n", level);
			}

			if (level < 0 && fStream->extent_header.NumEntries()
					>= fStream->extent_header.MaxEntries()) {
				TRACE("Enlarge() add a level, increment root depth\n");
				fsblock_t newBlock = fStream->extent_index[0].PhysicalBlock();
				uint32 _allocated;
				status_t status = fVolume->AllocateBlocks(transaction, 1, 1,
					blockGroup, newBlock, _allocated);
				if (status != B_OK) {
					ERROR("Enlarge() AllocateBlocks() failed()\n");
					return status;
				}
				ASSERT(_CheckBlock(fStream, newBlock) == B_OK);
				TRACE("Enlarge() move root to block %" B_PRIu64 "\n",
					newBlock);
				numBlocks++;
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// Cleared: what is behind the entries goes to the disk as well.
				stream = (ext2_extent_stream*)cached.SetToWritable(
					transaction, newBlock, true);
				// SPDX-SnippetEnd
				if (stream == NULL)
					return B_IO_ERROR;
				ASSERT(fStream->extent_header.IsValid());
				memcpy(stream, fStream, sizeof(ext2_extent_stream));
				fStream->extent_header.SetDepth(stream->extent_header.Depth()
					+ 1);
				TRACE("Enlarge() new root depth %d\n",
					fStream->extent_header.Depth());
				fStream->extent_header.SetNumEntries(1);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// not 0 if the file starts with a hole
				fStream->extent_index[0].SetLogicalBlock(
					stream->extent_index[0].LogicalBlock());
				// SPDX-SnippetEnd
				fStream->extent_index[0].SetPhysicalBlock(newBlock);
				stream->extent_header.SetMaxEntries((fVolume->BlockSize()
					- sizeof(ext2_extent_header)) / sizeof(ext2_extent_index));
				fInode->SetExtentChecksum(stream);
				ASSERT(stream->extent_header.IsValid());

				ASSERT(Check());
				continue;
			}

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// "level" is that of "stream" from here on, -1 for the root. The
			// block that is added goes one level below it.
			if (level < 0) {
				level = -1;
				stream = fStream;
			}
			// SPDX-SnippetEnd

			uint16 depth = stream->extent_header.Depth();
			while (depth > 1) {
				TRACE("Enlarge() adding an index block at depth %d\n", depth);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				fsblock_t newBlock = path[level + 1];
				// SPDX-SnippetEnd
				uint32 _allocated;
				status_t status = fVolume->AllocateBlocks(transaction, 1, 1,
					blockGroup, newBlock, _allocated);
				if (status != B_OK) {
					ERROR("Enlarge(): AllocateBlocks() failed()\n");
					return status;
				}
				ASSERT(_CheckBlock(fStream, newBlock) == B_OK);
				numBlocks++;
				int32 index = stream->extent_header.NumEntries();
				stream->extent_index[index].SetLogicalBlock(fNumBlocks);
				stream->extent_index[index].SetPhysicalBlock(newBlock);
				stream->extent_header.SetNumEntries(index + 1);
				fInode->SetExtentChecksum(stream);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				path[++level] = newBlock;
				// SPDX-SnippetEnd

				depth = stream->extent_header.Depth() - 1;
				TRACE("Enlarge() init index block %" B_PRIu64 " at depth %d\n",
					newBlock, depth);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// Cleared: what is behind the entries goes to the disk as well.
				stream = (ext2_extent_stream*)cached.SetToWritable(
					transaction, newBlock, true);
				// SPDX-SnippetEnd
				if (stream == NULL)
					return B_IO_ERROR;
				stream->extent_header.magic = EXT2_EXTENT_MAGIC;
				stream->extent_header.SetNumEntries(0);
				stream->extent_header.SetMaxEntries((fVolume->BlockSize()
					- sizeof(ext2_extent_header)) / sizeof(ext2_extent_index));
				stream->extent_header.SetDepth(depth);
				stream->extent_header.SetGeneration(0);
				fInode->SetExtentChecksum(stream);

				ASSERT(Check());
			}

			TRACE("Enlarge() depth %d level %" B_PRId32 "\n", 
				stream->extent_header.Depth(), level);

			if (stream->extent_header.Depth() == 1) {
				TRACE("Enlarge() adding an entry block at depth %d level %"
					B_PRId32 "\n", depth, level);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				fsblock_t newBlock = path[level + 1];
				// SPDX-SnippetEnd
				uint32 _allocated;
				status_t status = fVolume->AllocateBlocks(transaction, 1, 1,
					blockGroup, newBlock, _allocated);
				if (status != B_OK) {
					ERROR("Enlarge(): AllocateBlocks() failed()\n");
					return status;
				}

				ASSERT(_CheckBlock(fStream, newBlock) == B_OK);
				numBlocks++;
				int32 index = stream->extent_header.NumEntries();
				stream->extent_index[index].SetLogicalBlock(fNumBlocks);
				stream->extent_index[index].SetPhysicalBlock(newBlock);
				stream->extent_header.SetNumEntries(index + 1);
				fInode->SetExtentChecksum(stream);

				TRACE("Enlarge() init entry block %" B_PRIu64
					" at depth %d\n", newBlock, depth);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// Cleared: what is behind the entries goes to the disk as well.
				stream = (ext2_extent_stream*)cached.SetToWritable(
					transaction, newBlock, true);
				// SPDX-SnippetEnd
				if (stream == NULL)
					return B_IO_ERROR;
				stream->extent_header.magic = EXT2_EXTENT_MAGIC;
				stream->extent_header.SetNumEntries(0);
				stream->extent_header.SetMaxEntries((fVolume->BlockSize()
					- sizeof(ext2_extent_header)) / sizeof(ext2_extent_entry));
				stream->extent_header.SetDepth(0);
				stream->extent_header.SetGeneration(0);
				fInode->SetExtentChecksum(stream);
				ASSERT(Check());
			}
		}
		
		// add a new entry
		TRACE("Enlarge() add entry %" B_PRIu64 "\n", fAllocatedPos);
		if (stream != fStream) {
			stream = (ext2_extent_stream *)cached.SetToWritable(
				transaction, cached.BlockNumber());
			if (stream == NULL)
				return B_IO_ERROR;
		}
		int32 index = stream->extent_header.NumEntries();
		stream->extent_entries[index].SetLogicalBlock(fNumBlocks);
		stream->extent_entries[index].SetLength(allocated);
		stream->extent_entries[index].SetPhysicalBlock(fAllocatedPos);
		stream->extent_header.SetNumEntries(index + 1);
		fInode->SetExtentChecksum(stream);
		TRACE("Enlarge() entry added at index %" B_PRId32 "\n", index);
		ASSERT(stream->extent_header.IsValid());

		fNumBlocks += allocated;
		allocated = 0;
	}
	
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	for (int32 i = 0; i < freeLater.Count(); i++) {
		status_t status = fVolume->FreeBlocks(transaction, freeLater[i], 1);
		if (status != B_OK)
			return status;
	}
	// SPDX-SnippetEnd

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
ExtentStream::Shrink(Transaction& transaction, off_t& numBlocks)
{
	TRACE("ExtentStream::Shrink(): current size: %" B_PRIdOFF ", target size: %"
		B_PRIdOFF "\n", fNumBlocks, numBlocks);

	const off_t targetBlocks = numBlocks;
	numBlocks = 0;

	status_t status = _FreeFrom(transaction, targetBlocks, numBlocks);
	if (status == B_OK)
		fNumBlocks = targetBlocks;
	return status;
}


/*!	Frees all blocks from the block \a start of the file on. The file can have
	holes, also at its end, so only the extents tell where its blocks are.

	\param freed The number of freed blocks, with those that held extents, is
		added to this.
	\param freeLater If given, the blocks that held extents are added to this,
		and the caller has to free them.
*/
status_t
ExtentStream::_FreeFrom(Transaction& transaction, fileblock_t start,
	off_t& freed, Vector<fsblock_t>* freeLater)
{
	while (true) {
		ext2_extent_stream* stream = fStream;
		if (!_IsValid(stream))
			return B_BAD_DATA;
		fsblock_t path[kMaxDepth];
		int32 level = -1;

		// search for the last leaf
		CachedBlock cached(fVolume);
		while (stream->extent_header.Depth() != 0) {
			const int32 last = stream->extent_header.NumEntries() - 1;
			path[++level] = stream->extent_index[last].PhysicalBlock();
			status_t status = _GetChild(cached, stream, last, stream);
			if (status != B_OK)
				return status;
		}

		int32 index = stream->extent_header.NumEntries() - 1;
		if (index < 0)
			return stream == fStream ? B_OK : B_BAD_DATA;

		const ext2_extent_entry& lastExtent = stream->extent_entries[index];
		if ((fileblock_t)lastExtent.LogicalBlock() + lastExtent.Length()
				<= start)
			return B_OK;

		if (stream != fStream) {
			stream = (ext2_extent_stream*)cached.SetToWritable(transaction,
				path[level]);
			if (stream == NULL)
				return B_IO_ERROR;
		}

		for (; index >= 0; index--) {
			ext2_extent_entry& extent = stream->extent_entries[index];
			const fileblock_t first = extent.LogicalBlock();
			const uint32 length = extent.Length();
			if (first + length <= start)
				break;

			const uint32 keep = first < start ? start - first : 0;
			status_t status = fVolume->FreeBlocks(transaction,
				extent.PhysicalBlock() + keep, length - keep);
			if (status != B_OK)
				return status;

			freed += length - keep;
			if (keep > 0) {
				extent.SetLength(keep, extent.IsUnwritten());
				break;
			}
		}
		stream->extent_header.SetNumEntries(index + 1);
		fInode->SetExtentChecksum(stream);

		// free the blocks that have no extents any more
		while (stream != fStream && stream->extent_header.NumEntries() == 0) {
			level--;
			if (level >= 0) {
				stream = (ext2_extent_stream*)cached.SetToWritable(transaction,
					path[level]);
				if (stream == NULL)
					return B_IO_ERROR;
			} else
				stream = fStream;

			status_t status = freeLater != NULL
				? freeLater->PushBack(path[level + 1])
				: fVolume->FreeBlocks(transaction, path[level + 1], 1);
			if (status != B_OK)
				return status;

			freed++;
			stream->extent_header.SetNumEntries(
				stream->extent_header.NumEntries() - 1);
			fInode->SetExtentChecksum(stream);
		}
		if (stream == fStream && stream->extent_header.NumEntries() == 0)
			stream->extent_header.SetDepth(0);

		ASSERT(Check());
	}
}


/*!	Tells whether the entries of \a stream, the root or a block, can be used: the
	disk says how many there are.
*/
bool
ExtentStream::_IsValid(const ext2_extent_stream* stream) const
{
	const ext2_extent_header& header = stream->extent_header;
	const uint32 space = stream == fStream ? sizeof(*fStream)
		: fVolume->BlockSize();
	const uint32 capacity = (space - sizeof(ext2_extent_header))
		/ sizeof(ext2_extent_entry);

	// (behind the entries of a block there is always room for the checksum)
	return header.IsValid() && header.Depth() <= kMaxDepth
		&& header.MaxEntries() != 0 && header.MaxEntries() <= capacity
		&& header.NumEntries() <= header.MaxEntries()
		&& (header.NumEntries() != 0 || header.Depth() == 0);
}


/*!	Reads the block that entry \a index of \a parent leads to. It is one level
	below, so whatever the disk says, this comes to an end.

	\param parent Can be in \a cached, which goes on to the new block.
*/
status_t
ExtentStream::_GetChild(CachedBlock& cached, const ext2_extent_stream* parent,
	int32 index, ext2_extent_stream*& _child)
{
	const uint16 depth = parent->extent_header.Depth();
	const fsblock_t block = parent->extent_index[index].PhysicalBlock();
	ext2_extent_stream* child = NULL;
	if (block < fVolume->NumBlocks() && !fVolume->IsSystemBlock(block)) {
		child = (ext2_extent_stream*)cached.SetTo(block);
		if (child == NULL)
			return B_IO_ERROR;
	}

	if (child == NULL || !_IsValid(child)
		|| child->extent_header.Depth() != depth - 1
		|| !fInode->VerifyExtentChecksum(child)) {
		ERROR("bad extents in block %" B_PRIu64 " of inode %" B_PRIdINO "\n",
			block, fInode->ID());
		return B_BAD_DATA;
	}

	_child = child;
	return B_OK;
}
// SPDX-SnippetEnd


void
ExtentStream::Init()
{
	fStream->extent_header.magic = EXT2_EXTENT_MAGIC;
	fStream->extent_header.SetNumEntries(0);
	fStream->extent_header.SetMaxEntries(4);
	fStream->extent_header.SetDepth(0);
	fStream->extent_header.SetGeneration(0);
	fInode->SetExtentChecksum(fStream);
}


status_t
ExtentStream::_Check(ext2_extent_stream *stream, fileblock_t &block)
{
	if (!stream->extent_header.IsValid()) {
		panic("_Check() invalid header\n");
		return B_BAD_VALUE;
	}
	if (stream->extent_header.Depth() == 0) {
		for (int32 i = 0; i < stream->extent_header.NumEntries(); i++) {
			ext2_extent_entry &entry = stream->extent_entries[i];
			if (entry.LogicalBlock() < block) {
				panic("_Check() entry %" B_PRId32 " %" B_PRIu64 " %" B_PRIu32
					"\n", i, block, entry.LogicalBlock());
				return B_BAD_VALUE;
			}
			block = entry.LogicalBlock() + entry.Length();
		}
		return B_OK;
	} 

	CachedBlock cached(fVolume);
	for (int32 i = 0; i < stream->extent_header.NumEntries(); i++) {
		ext2_extent_index &index = stream->extent_index[i];
		if (index.LogicalBlock() < block) {
			panic("_Check() index %" B_PRId32 " %" B_PRIu64 " %" B_PRIu32
				"\n", i, block, index.LogicalBlock());
			return B_BAD_VALUE;
		}
		ext2_extent_stream *child = (ext2_extent_stream *)cached.SetTo(
			index.PhysicalBlock());
		if (child->extent_header.Depth() != (stream->extent_header.Depth() - 1) 
			|| _Check(child, block) != B_OK)
			return B_BAD_VALUE;
	}
	return B_OK;
}


bool
ExtentStream::Check()
{
	fileblock_t block = 0;
	return _Check(fStream, block) == B_OK;
}


status_t
ExtentStream::_CheckBlock(ext2_extent_stream *stream, fsblock_t block)
{
	if (stream->extent_header.Depth() == 0) {
		for (int32 i = 0; i < stream->extent_header.NumEntries(); i++) {
			ext2_extent_entry &entry = stream->extent_entries[i];
			if (entry.PhysicalBlock() <= block
				&& (entry.PhysicalBlock() + entry.Length()) > block) {
				panic("_CheckBlock() entry %" B_PRId32 " %" B_PRIu64 " %"
					B_PRIu64 " %d\n", i, block, entry.PhysicalBlock(),
					entry.Length());
				return B_BAD_VALUE;
			}
		}
		return B_OK;
	}

	CachedBlock cached(fVolume);
	for (int32 i = 0; i < stream->extent_header.NumEntries(); i++) {
		ext2_extent_index &index = stream->extent_index[i];
		if (index.PhysicalBlock() == block) {
			panic("_CheckBlock() index %" B_PRId32 " %" B_PRIu64 "\n", i, block);
			return B_BAD_VALUE;
		}
		ext2_extent_stream *child = (ext2_extent_stream *)cached.SetTo(
			index.PhysicalBlock());
		if (child->extent_header.Depth() != (stream->extent_header.Depth() - 1)
			|| _CheckBlock(child, block) != B_OK)
			return B_BAD_VALUE;
	}
	return B_OK;
}

