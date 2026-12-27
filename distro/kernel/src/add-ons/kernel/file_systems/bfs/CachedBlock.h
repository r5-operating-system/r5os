/*
 * Copyright 2001-2020, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */
#ifndef CACHED_BLOCK_H
#define CACHED_BLOCK_H


//!	Interface for the block cache


#include "system_dependencies.h"

#include "Volume.h"
#include "Journal.h"
#include "Debug.h"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Errors that say nothing about the disk. B_IO_ERROR is not one of them: a block
	that cannot be read may stay so.
*/
static inline bool
r5_error_passes(status_t status)
{
	return status == B_NO_MEMORY || status == B_BUSY || status == B_INTERRUPTED;
}


/*!	The block cache passes on the error of the disk driver, and each driver has
	its own: B_TIMED_OUT, B_DEV_NOT_READY, B_ERROR. BFS only knows B_IO_ERROR for
	a block that cannot be read; the others look like a damaged node. The cache
	itself returns B_BAD_VALUE for a block that is not on the disk.
*/
static inline status_t
r5_block_status(Volume* volume, off_t block, status_t status)
{
	if (status == B_OK || r5_error_passes(status))
		return status;
	if (status == B_BAD_VALUE && (block < 0 || block >= volume->NumBlocks()))
		return status;
	return B_IO_ERROR;
}
// SPDX-SnippetEnd


// The CachedBlock class is completely implemented as inlines.
// It should be used when cache single blocks to make sure they
// will be properly released after use (and it's also very
// convenient to use them).

class CachedBlock {
public:
								CachedBlock(Volume* volume);
								CachedBlock(CachedBlock* cached);
								~CachedBlock();

	inline	void				Keep();
	inline	void				Unset();

	inline status_t				SetTo(off_t block);
	inline status_t				SetTo(block_run run);
	inline status_t				SetToWritable(Transaction& transaction,
									off_t block, bool empty = false);
	inline status_t				SetToWritable(Transaction& transaction,
									block_run run, bool empty = false);
	inline status_t				MakeWritable(Transaction& transaction);

			const uint8*		Block() const { return fBlock; }
			uint8*				WritableBlock() const { return fBlock; }
			off_t				BlockNumber() const { return fBlockNumber; }
			uint32				BlockSize() const
									{ return fVolume->BlockSize(); }
			uint32				BlockShift() const
									{ return fVolume->BlockShift(); }

private:
	CachedBlock(const CachedBlock& other);
	CachedBlock& operator=(const CachedBlock& other);
		// no implementation

protected:
			Volume*				fVolume;
			off_t				fBlockNumber;
			uint8*				fBlock;
};


// inlines


inline
CachedBlock::CachedBlock(Volume* volume)
	:
	fVolume(volume),
	fBlockNumber(0),
	fBlock(NULL)
{
}


inline
CachedBlock::CachedBlock(CachedBlock* cached)
	:
	fVolume(cached->fVolume),
	fBlockNumber(cached->BlockNumber()),
	fBlock(cached->fBlock)
{
	cached->Keep();
}


inline
CachedBlock::~CachedBlock()
{
	Unset();
}


inline void
CachedBlock::Keep()
{
	fBlock = NULL;
}


inline void
CachedBlock::Unset()
{
	if (fBlock != NULL) {
		block_cache_put(fVolume->BlockCache(), fBlockNumber);
		fBlock = NULL;
	}
}


inline status_t
CachedBlock::SetTo(off_t block)
{
	Unset();
	fBlockNumber = block;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return r5_block_status(fVolume, block, block_cache_get_etc(
		fVolume->BlockCache(), block, (const void**)&fBlock));
	// SPDX-SnippetEnd
}


inline status_t
CachedBlock::SetTo(block_run run)
{
	return SetTo(fVolume->ToBlock(run));
}


inline status_t
CachedBlock::SetToWritable(Transaction& transaction, off_t block, bool empty)
{
	Unset();
	fBlockNumber = block;

	if (empty) {
		fBlock = (uint8*)block_cache_get_empty(fVolume->BlockCache(),
			block, transaction.ID());
		return fBlock != NULL ? B_OK : B_NO_MEMORY;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return r5_block_status(fVolume, block, block_cache_get_writable_etc(
		fVolume->BlockCache(), block, transaction.ID(), (void**)&fBlock));
	// SPDX-SnippetEnd
}


inline status_t
CachedBlock::SetToWritable(Transaction& transaction, block_run run, bool empty)
{
	return SetToWritable(transaction, fVolume->ToBlock(run), empty);
}


inline status_t
CachedBlock::MakeWritable(Transaction& transaction)
{
	if (fBlock == NULL)
		return B_NO_INIT;

	return block_cache_make_writable(fVolume->BlockCache(), fBlockNumber,
		transaction.ID());
}


#endif	// CACHED_BLOCK_H
