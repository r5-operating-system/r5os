/*
 * Copyright 2010, Haiku Inc. All rights reserved.
 * This file may be used under the terms of the MIT License.
 *
 * Authors:
 *		Janito V. Ferreira Filho
 */
#ifndef HTREE_ENTRY_ITERATOR_H
#define HTREE_ENTRY_ITERATOR_H


#include <AutoDeleter.h>

#include "DirectoryIterator.h"


class Volume;


class HTreeEntryIterator {
public:
								HTreeEntryIterator(off_t offset,
									Inode* directory);
								~HTreeEntryIterator();

			status_t			Init();
			
			status_t			Lookup(uint32 hash, int indirections,
									DirectoryIterator**	iterator,
									bool& detachRoot);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t			GetNext(uint32& offset);
			void				Restart();

			status_t			CheckSpaceForNewEntry();
			status_t			InsertEntry(Transaction& transaction,
									uint32 hash, uint32 block);
private:
								HTreeEntryIterator(fsblock_t block,
									uint32 blockSize, Inode* directory,
									HTreeEntryIterator* parent);
			// SPDX-SnippetEnd

			ext2_htree_tail*	_HTreeEntryTail(uint8* block) const;
			uint32				_Checksum(uint8* block) const;
			void				_SetHTreeEntryChecksum(uint8* block);

private:
			Inode*				fDirectory;
			Volume*				fVolume;
			status_t			fInitStatus;

			uint16				fLimit, fCount;
			uint16				fFirstEntry;
			uint16				fCurrentEntry;

			uint32				fBlockSize;
			fsblock_t			fBlockNum;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// where Lookup() found the hash
			fsblock_t			fStartBlockNum;
			uint16				fStartCount;
			uint16				fStartEntry;
			// SPDX-SnippetEnd

			HTreeEntryIterator*	fParent;
			HTreeEntryIterator*	fChild;
};

#endif	// HTREE_ENTRY_ITERATOR_H
