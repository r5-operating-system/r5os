/*
 * Copyright 2001-2011, Haiku Inc. All rights reserved.
 * This file may be used under the terms of the MIT License.
 *
 * Authors:
 *		Jérôme Duval
 */
#ifndef EXTENTSTREAM_H
#define EXTENTSTREAM_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <util/Vector.h>
// SPDX-SnippetEnd

#include "ext2.h"
#include "Transaction.h"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class CachedBlock;
// SPDX-SnippetEnd
class Inode;
class Volume;


class ExtentStream
{
public:
					ExtentStream(Volume* volume, Inode* inode,
						ext2_extent_stream* stream, off_t size);
					~ExtentStream();

	status_t		FindBlock(off_t offset, fsblock_t& block,
						uint32 *_count = NULL);
	status_t		Enlarge(Transaction& transaction, off_t& numBlocks);
	status_t		Shrink(Transaction& transaction, off_t& numBlocks);
	void			Init();
	
	bool			Check();

private:
	status_t		_Check(ext2_extent_stream *stream, fileblock_t &block);
	status_t		_CheckBlock(ext2_extent_stream *stream, fsblock_t block);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t		_FreeFrom(Transaction& transaction, fileblock_t start,
						off_t& freed, Vector<fsblock_t>* freeLater = NULL);
	bool			_IsValid(const ext2_extent_stream* stream) const;
	status_t		_GetChild(CachedBlock& cached,
						const ext2_extent_stream* parent, int32 index,
						ext2_extent_stream*& _child);
	// SPDX-SnippetEnd

	Volume*			fVolume;
	Inode*			fInode;
	ext2_extent_stream* fStream;
	fsblock_t		fFirstBlock;

	fsblock_t		fAllocatedPos;

	off_t			fNumBlocks;
	off_t			fSize;
};

#endif	// EXTENTSTREAM_H

