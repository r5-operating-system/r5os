/*
 * Copyright 2001-2026, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */
#ifndef BLOCK_ALLOCATOR_H
#define BLOCK_ALLOCATOR_H

/*
 * R5 changes in this file are MIT, like the original work. They are wrapped
 * in SPDX-Snippet markers. The copyright and license notice above still cover
 * the original work.
 */


#include "system_dependencies.h"


class AllocationGroup;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class HeldRuns;
// SPDX-SnippetEnd
class Inode;
class Transaction;
class Volume;
struct disk_super_block;
struct block_run;


//#define DEBUG_ALLOCATION_GROUPS
//#define DEBUG_FRAGMENTER


class BlockAllocator {
public:
							BlockAllocator(Volume* volume);
							~BlockAllocator();

			status_t		Initialize(bool full = true,
								bool alreadyLocked = false);
			status_t		InitializeAndClearBitmap(Transaction& transaction);
			status_t		Reinitialize();
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			status_t		BitmapChanged();
			void			TransactionStarted();
			void			TransactionAborted(bool all);
			void			TransactionLogged(bool detached,
								int64 logEntry);
			bool			HasHeldBlocks();
			status_t		AllocateAnyBlocks(Transaction& transaction,
								int32 group, uint16 start, uint16 numBlocks,
								uint16 minimum, block_run& run);
			status_t		FreeUnused(Transaction& transaction,
								block_run run);
			// SPDX-SnippetEnd

			void			Uninitialize();

			void			SetAllowedRange(off_t beginBlock, off_t endBlock);
			bool			IsCompletelyInsideAllowedRange(block_run run) const;
			bool			IsCompletelyOutsideAllowedRange(block_run run) const;

			status_t		AllocateForInode(Transaction& transaction,
								const block_run* parent, mode_t type,
								block_run& run);
			status_t		Allocate(Transaction& transaction, Inode* inode,
								off_t numBlocks, block_run& run,
								uint16 minimum = 1);

			status_t		AllocateBlocks(Transaction& transaction,
								int32 group, uint16 start, uint16 numBlocks,
								uint16 minimum, block_run& run);
			status_t		AllocateBlockRun(Transaction& transaction,
									  block_run run);
			status_t		AllocateBlocks(Transaction& transaction, off_t start, off_t length);

			status_t		Free(Transaction& transaction, block_run run);
			status_t		Free(Transaction& transaction, off_t start, off_t length);

			status_t		Trim(uint64 offset, uint64 size,
								uint64& trimmedSize);

			status_t		CheckBlocks(off_t start, off_t length,
								bool allocated = true,
								off_t* firstError = NULL);
			status_t		CheckBlockRun(block_run run,
								const char* type = NULL,
								bool allocated = true);
			bool			IsValidBlockRun(block_run run,
								const char* type = NULL);

			recursive_lock&	Lock() { return fLock; }

#ifdef BFS_DEBUGGER_COMMANDS
			void			Dump(int32 index);
#endif
#ifdef DEBUG_FRAGMENTER
			void			Fragment();
#endif

private:
#ifdef DEBUG_ALLOCATION_GROUPS
			void			_CheckGroup(int32 group) const;
#endif
			bool			_AddTrim(fs_trim_data& trimData, uint32 maxRanges,
								uint64 offset, uint64 size);
			status_t		_TrimNext(fs_trim_data& trimData, uint32 maxRanges,
								uint64 offset, uint64 size, bool force,
								uint64& trimmedSize);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void			_ReserveSystemBlocks();
			// SPDX-SnippetEnd
	static	status_t		_Initialize(BlockAllocator* self);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void			_SaveGroup(int32 group);
			bool			_IsAnyHeld(off_t start, off_t length);
			void			_LetGoOfHeldBlocks();
			status_t		_WriteOutHeldBlocks(Transaction& transaction,
								int64 firstHeld);
			status_t		_WaitForHeldBlocks(Transaction& transaction,
								RecursiveLocker& locker, off_t start,
								off_t length);
			void			_DropHeldBlocks(int64 first);
			// SPDX-SnippetEnd

private:
			Volume*			fVolume;
			recursive_lock	fLock;
			AllocationGroup* fGroups;
			int32			fNumGroups;
			uint32			fBlocksPerGroup;
			uint32			fNumBitmapBlocks;

			off_t			fAllowedBeginBlock;
			off_t			fAllowedEndBlock;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			uint32			fTransaction;
				// number of the current transaction
			uint32			fChangedTransaction;
				// the last one that changed a group
			int64			fSavedUsedBlocks;
				// as in the superblock, before that

			// Freed blocks that wait for the log, see HeldRuns. Changed with
			// fLock held; only a thread with the journal locked adds some,
			// and changes these numbers.
			HeldRuns*		fHeldRuns;
			int64			fFirstUnwrittenRun;
				// of the transactions that are not in the log yet
			int64			fFirstCurrentRun;
				// of the current transaction
			// SPDX-SnippetEnd
};

#ifdef BFS_DEBUGGER_COMMANDS
#if BFS_TRACING
int dump_block_allocator_blocks(int argc, char** argv);
#endif
int dump_block_allocator(int argc, char** argv);
#endif

#endif	// BLOCK_ALLOCATOR_H
