/*
 * Copyright 2001-2008, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */
#ifndef CACHED_BLOCK_H
#define CACHED_BLOCK_H

//!	interface for the block cache


#include "Volume.h"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The block cache passes on the error of the disk driver, and each driver has
	its own. Only the lack of memory says nothing about the disk.
*/
static inline status_t
exfat_block_status(status_t status)
{
	return status == B_OK || status == B_NO_MEMORY ? status : B_IO_ERROR;
}
// SPDX-SnippetEnd


class CachedBlock {
public:
							CachedBlock(Volume* volume);
							CachedBlock(Volume* volume, off_t block);
							~CachedBlock();

			void			Keep();
			void			Unset();

			const uint8*	SetTo(off_t block);

			const uint8*	Block() const { return fBlock; }
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			//! Why SetTo() returned NULL.
			status_t		Status() const { return fStatus; }
			// SPDX-SnippetEnd
			off_t			BlockNumber() const { return fBlockNumber; }

private:
							CachedBlock(const CachedBlock &);
							CachedBlock &operator=(const CachedBlock &);
								// no implementation
						
protected:
			Volume*			fVolume;
			off_t			fBlockNumber;
			uint8*			fBlock;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		fStatus = B_NO_INIT;
			// SPDX-SnippetEnd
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
CachedBlock::CachedBlock(Volume* volume, off_t block)
	:
	fVolume(volume),
	fBlockNumber(0),
	fBlock(NULL)
{
	SetTo(block);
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


inline const uint8 *
CachedBlock::SetTo(off_t block)
{
	Unset();
	fBlockNumber = block;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const void* data = NULL;
	fVolume->Cached().Add(block);
	fStatus = exfat_block_status(block_cache_get_etc(fVolume->BlockCache(),
		block, &data));
	fBlock = fStatus == B_OK ? (uint8*)data : NULL;
	return fBlock;
	// SPDX-SnippetEnd
}

#endif	// CACHED_BLOCK_H
