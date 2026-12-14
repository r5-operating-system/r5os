/*
 * Copyright 2002-2020, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2012, Andreas Henriksson, sausageboy@gmail.com
 * This file may be used under the terms of the MIT License.
 */


//! File system error checking

/*
 * R5 changes in this file are MIT, like the original work. They are wrapped
 * in SPDX-Snippet markers. The copyright and license notice above still cover
 * the original work.
 */


#include "CheckVisitor.h"

#include "BlockAllocator.h"
#include "BPlusTree.h"
#include "Inode.h"
#include "Volume.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "Index.h"

#include <file_systems/QueryParserUtils.h>
// SPDX-SnippetEnd


struct check_index {
	check_index()
		:
		inode(NULL)
	{
	}

	char				name[B_FILE_NAME_LENGTH];
	block_run			run;
	Inode*				inode;
};


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	An index as the check compares it with the nodes: the bitmap pass looks
	up every node in every index it belongs in, and every entry of an index
	in the node it names. The Index keeps a reference to the index node
	until the check ends.
*/
struct index_check {
	index_check(Volume* volume)
		:
		index(volume),
		keySize(0),
		type(0),
		marked(false)
	{
	}

	char				name[B_FILE_NAME_LENGTH];
	Index				index;
	size_t				keySize;
	uint32				type;
	bool				marked;
		// already queued for a rebuild
};
// SPDX-SnippetEnd


CheckVisitor::CheckVisitor(Volume* volume)
	:
	FileSystemVisitor(volume),
	fCheckBitmap(NULL)
{
}


CheckVisitor::~CheckVisitor()
{
	free(fCheckBitmap);
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	_CloseIndexChecks();
	// SPDX-SnippetEnd
}


status_t
CheckVisitor::StartBitmapPass()
{
	if (!_ControlValid())
		return B_BAD_VALUE;

	// Lock the volume's journal and block allocator
	GetVolume()->GetJournal(0)->Lock(NULL, true);
	recursive_lock_lock(&GetVolume()->Allocator().Lock());

	size_t size = _BitmapSize();
	fCheckBitmap = (uint32*)malloc(size);
	if (fCheckBitmap == NULL) {
		recursive_lock_unlock(&GetVolume()->Allocator().Lock());
		GetVolume()->GetJournal(0)->Unlock(NULL, true);
		return B_NO_MEMORY;
	}

	memset(&Control().stats, 0, sizeof(check_control::stats));

	// initialize bitmap
	memset(fCheckBitmap, 0, size);
	for (off_t block = GetVolume()->ToBlock(GetVolume()->Log())
		+ GetVolume()->Log().Length(); block-- > 0;) {
		_SetCheckBitmapAt(block);
	}

	Control().pass = BFS_CHECK_PASS_BITMAP;
	Control().stats.block_size = GetVolume()->BlockSize();

	// TODO: check reserved area in bitmap!

	uint32 flags = VISIT_REGULAR | VISIT_REMOVED | VISIT_ATTRIBUTE_DIRECTORIES;

	if (!GetVolume()->Indices().IsZero())
		flags |= VISIT_INDICES;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Without the list the check still runs, only without comparing the
	// indices with the nodes, as before.
	if (_OpenIndexChecks() != B_OK)
		_CloseIndexChecks();
	// SPDX-SnippetEnd

	Start(flags);

	return B_OK;
}


status_t
CheckVisitor::WriteBackCheckBitmap()
{
	if (GetVolume()->IsReadOnly())
		return B_OK;

	// calculate the number of used blocks in the check bitmap
	size_t size = _BitmapSize();
	off_t usedBlocks = 0LL;

	// TODO: update the allocation groups used blocks info
	for (uint32 i = size >> 2; i-- > 0;) {
		uint32 compare = 1;
		// Count the number of bits set
		for (int16 j = 0; j < 32; j++, compare <<= 1) {
			if ((compare & fCheckBitmap[i]) != 0)
				usedBlocks++;
		}
	}

	Control().stats.freed = GetVolume()->UsedBlocks() - usedBlocks
		+ Control().stats.missing;
	if (Control().stats.freed < 0)
		Control().stats.freed = 0;

	// Should we fix errors? Were there any errors we can fix?
	if ((Control().flags & BFS_FIX_BITMAP_ERRORS) != 0
		&& (Control().stats.freed != 0 || Control().stats.missing != 0)) {
		// If so, write the check bitmap back over the original one,
		// and use transactions here to play safe - we even use several
		// transactions, so that we don't blow the maximum log size
		// on large disks, since we don't need to make this atomic.
#if 0
		// prints the blocks that differ
		off_t block = 0;
		for (int32 i = 0; i < fNumGroups; i++) {
			AllocationBlock cached(fVolume);
			for (uint32 j = 0; j < fGroups[i].NumBlocks(); j++) {
				cached.SetTo(fGroups[i], j);
				for (uint32 k = 0; k < cached.NumBlockBits(); k++) {
					if (cached.IsUsed(k) != _CheckBitmapIsUsedAt(block)) {
						dprintf("differ block %lld (should be %d)\n", block,
							_CheckBitmapIsUsedAt(block));
					}
					block++;
				}
			}
		}
#endif

		GetVolume()->SuperBlock().used_blocks
			= HOST_ENDIAN_TO_BFS_INT64(usedBlocks);

		size_t blockSize = GetVolume()->BlockSize();
		off_t numBitmapBlocks = GetVolume()->NumBitmapBlocks();

		for (uint32 i = 0; i < numBitmapBlocks; i += 512) {
			Transaction transaction(GetVolume(), 1 + i);

			uint32 blocksToWrite = 512;
			if (blocksToWrite + i > numBitmapBlocks)
				blocksToWrite = numBitmapBlocks - i;

			status_t status = transaction.WriteBlocks(1 + i,
				(uint8*)fCheckBitmap + i * blockSize, blocksToWrite);
			if (status < B_OK) {
				FATAL(("error writing bitmap: %s\n", strerror(status)));
				return status;
			}
			transaction.Done();
		}
	}

	return B_OK;
}


status_t
CheckVisitor::StartIndexPass()
{
	// if we don't have indices to rebuild, this pass is done
	if (indices.IsEmpty())
		return B_ENTRY_NOT_FOUND;

	Control().pass = BFS_CHECK_PASS_INDEX;

	status_t status = _PrepareIndices();
	if (status != B_OK) {
		Control().status = status;
		return status;
	}

	Start(VISIT_REGULAR);
	return Next();
}


status_t
CheckVisitor::StopChecking()
{
	if (GetVolume()->IsReadOnly()) {
		// We can't fix errors on this volume
		Control().flags = 0;
	}

	if (Control().status != B_ENTRY_NOT_FOUND)
		FATAL(("CheckVisitor didn't run through\n"));

	_FreeIndices();
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	_CloseIndexChecks();
	// SPDX-SnippetEnd

	recursive_lock_unlock(&GetVolume()->Allocator().Lock());
	GetVolume()->GetJournal(0)->Unlock(NULL, true);
	return B_OK;
}


status_t
CheckVisitor::VisitDirectoryEntry(Inode* inode, Inode* parent,
	const char* treeName)
{
	Control().inode = inode->ID();
	Control().mode = inode->Mode();

	if (Pass() != BFS_CHECK_PASS_BITMAP)
		return B_OK;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The name is one of the attributes in the inode: they are checked
	// before it is read.
	status_t smallDataStatus = _CheckSmallData(inode);
	if (smallDataStatus != B_OK) {
		Control().status = smallDataStatus;
		return B_OK;
	}
	// SPDX-SnippetEnd

	// check if the inode's name is the same as in the b+tree
	if (inode->IsRegularNode()) {
		RecursiveLocker locker(inode->SmallDataLock());
		NodeGetter node(GetVolume());
		status_t status = node.SetTo(inode);
		if (status != B_OK) {
			Control().errors |= BFS_COULD_NOT_OPEN;
			Control().status = status;
			return B_OK;
		}

		const char* localName = inode->Name(node.Node());
		if (localName == NULL || strcmp(localName, treeName)) {
			Control().errors |= BFS_NAMES_DONT_MATCH;
			FATAL(("Names differ: tree \"%s\", inode \"%s\"\n", treeName,
				localName));

			if ((Control().flags & BFS_FIX_NAME_MISMATCHES) != 0) {
				// Rename the inode
				Transaction transaction(GetVolume(), inode->BlockNumber());

				// Note, this may need extra blocks, but the inode will
				// only be checked afterwards, so that it won't be lost
				status_t status = inode->SetName(transaction, treeName);
				if (status == B_OK)
					status = inode->WriteBack(transaction);
				if (status == B_OK)
					status = transaction.Done();
				if (status != B_OK) {
					Control().status = status;
					return B_OK;
				}
			}
		}
	}

	// Check for the correct mode of the node (if the mode of the
	// file don't fit to its parent, there is a serious problem)
	if (((parent->Mode() & S_ATTR_DIR) != 0
			&& !inode->IsAttribute())
		|| ((parent->Mode() & S_INDEX_DIR) != 0
			&& !inode->IsIndex())
		|| (is_directory(parent->Mode())
			&& !inode->IsRegularNode())) {
		FATAL(("inode at %" B_PRIdOFF " is of wrong type: %o (parent "
			"%o at %" B_PRIdOFF ")!\n", inode->BlockNumber(),
			inode->Mode(), parent->Mode(), parent->BlockNumber()));

		// if we are allowed to fix errors, we should remove the file
		if ((Control().flags & BFS_REMOVE_WRONG_TYPES) != 0
			&& (Control().flags & BFS_FIX_BITMAP_ERRORS) != 0) {
			Control().status = _RemoveInvalidNode(parent, NULL, inode,
				treeName);
		} else
			Control().status = B_ERROR;

		Control().errors |= BFS_WRONG_TYPE;
	}
	return B_OK;
}


status_t
CheckVisitor::VisitInode(Inode* inode, const char* treeName)
{
	Control().inode = inode->ID();
	Control().mode = inode->Mode();
		// (we might have set these in VisitDirectoryEntry already)

	// set name
	if (treeName == NULL) {
		if (inode->GetName(Control().name) < B_OK) {
			if (inode->IsContainer())
				strcpy(Control().name, "(dir has no name)");
			else
				strcpy(Control().name, "(node has no name)");
		}
	} else
		strcpy(Control().name, treeName);

	status_t status = B_OK;

	switch (Pass()) {
		case BFS_CHECK_PASS_BITMAP:
		{
			status = _CheckInodeBlocks(inode, NULL);
			if (status != B_OK)
				return status;

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// Nodes without a directory entry had no VisitDirectoryEntry():
			// the root, the index directory and attribute directories.
			if (treeName == NULL
				&& (inode->BlockRun() == GetVolume()->Root()
					|| !inode->IsRegularNode())) {
				status = _CheckSmallData(inode);
				if (status != B_OK)
					return status;
			}

			if (inode->IsIndex() && treeName != NULL) {
				index_check* check = _FindIndexCheck(treeName);
				if (check != NULL) {
					status = _CheckIndexEntries(check, inode);
					if (status != B_OK)
						return status;
				}
			} else if (inode->IsRegularNode() && !inode->IsDeleted()) {
				status = _CheckIndexMembership(inode);
				if (status != B_OK)
					return status;
			}
			// SPDX-SnippetEnd

			// Check the B+tree as well
			if (inode->IsContainer()) {
				bool repairErrors = (Control().flags & BFS_FIX_BPLUSTREES) != 0;
				bool errorsFound = false;

				status = inode->Tree()->Validate(repairErrors, errorsFound);

				if (errorsFound) {
					Control().errors |= BFS_INVALID_BPLUSTREE;
					if (inode->IsIndex() && treeName != NULL && repairErrors) {
						// We completely rebuild corrupt indices
						// SPDX-SnippetBegin
						// SPDX-License-Identifier: MIT
						// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
						// The index comparison may have queued it already.
						status = _MarkIndexForRebuild(treeName,
							inode->BlockRun());
						if (status != B_OK)
							return status;
						// SPDX-SnippetEnd
					}
				}
			}

			break;
		}

		case BFS_CHECK_PASS_INDEX:
			status = _AddInodeToIndex(inode);
			break;
	}

	Control().status = status;
	return B_OK;
}


status_t
CheckVisitor::OpenInodeFailed(status_t reason, ino_t id, Inode* parent,
		char* treeName, TreeIterator* iterator)
{
	FATAL(("Could not open inode at %" B_PRIdOFF ": %s\n", id,
		strerror(reason)));

	if (treeName != NULL)
		strlcpy(Control().name, treeName, B_FILE_NAME_LENGTH);
	else
		strcpy(Control().name, "(node has no name)");

	Control().inode = id;
	Control().errors = BFS_COULD_NOT_OPEN;

	// TODO: check other error codes; B_IO_ERROR might be a temporary
	// issue, so it should be guarded by a force mode
	if (reason == B_BAD_VALUE || reason == B_BAD_DATA || reason == B_IO_ERROR) {
		// Remove inode from the tree if we can
		if (parent != NULL && iterator != NULL
			&& (Control().flags & BFS_REMOVE_INVALID) != 0) {
			Control().status = _RemoveInvalidNode(parent, iterator->Tree(),
				NULL, treeName);
		} else
			Control().status = B_ERROR;
	} else {
		Control().status = B_OK;
	}

	return B_OK;
}


status_t
CheckVisitor::OpenBPlusTreeFailed(Inode* inode)
{
	FATAL(("Could not open b+tree from inode at %" B_PRIdOFF "\n",
		inode->ID()));
	return B_OK;
}


status_t
CheckVisitor::TreeIterationFailed(status_t reason, Inode* parent)
{
	// Iterating over the B+tree failed - we let the checkfs run
	// fail completely, as we would delete all files we cannot
	// access.
	// TODO: maybe have a force parameter that actually does that.
	// TODO: we also need to be able to repair broken B+trees!
	return reason;
}


status_t
CheckVisitor::_RemoveInvalidNode(Inode* parent, BPlusTree* tree,
	Inode* inode, const char* name)
{
	// It's safe to start a transaction, because Inode::Remove()
	// won't touch the block bitmap (which we hold the lock for)
	// if we set the INODE_DONT_FREE_SPACE flag - since we fix
	// the bitmap anyway.
	Transaction transaction(GetVolume(), parent->BlockNumber());
	status_t status;

	if (inode != NULL) {
		inode->Node().flags |= HOST_ENDIAN_TO_BFS_INT32(INODE_DONT_FREE_SPACE);

		status = parent->Remove(transaction, name, NULL, false, true);
	} else {
		parent->WriteLockInTransaction(transaction);

		// does the file even exist?
		off_t id;
		status = tree->Find((uint8*)name, (uint16)strlen(name), &id);
		if (status == B_OK)
			status = tree->Remove(transaction, name, id);
	}

	if (status == B_OK) {
		entry_cache_remove(GetVolume()->ID(), parent->ID(), name);
		transaction.Done();
	}

	return status;
}


bool
CheckVisitor::_ControlValid()
{
	if (Control().magic != BFS_IOCTL_CHECK_MAGIC) {
		FATAL(("invalid check_control!\n"));
		return false;
	}

	return true;
}


bool
CheckVisitor::_CheckBitmapIsUsedAt(off_t block) const
{
	size_t size = _BitmapSize();
	uint32 index = block / 32;	// 32bit resolution
	if (index > size / 4)
		return false;

	return BFS_ENDIAN_TO_HOST_INT32(fCheckBitmap[index])
		& (1UL << (block & 0x1f));
}


void
CheckVisitor::_SetCheckBitmapAt(off_t block)
{
	size_t size = _BitmapSize();
	uint32 index = block / 32;	// 32bit resolution
	if (index > size / 4)
		return;

	fCheckBitmap[index] |= HOST_ENDIAN_TO_BFS_INT32(1UL << (block & 0x1f));
}


size_t
CheckVisitor::_BitmapSize() const
{
	return GetVolume()->BlockSize() * GetVolume()->NumBitmapBlocks();
}


status_t
CheckVisitor::_CheckInodeBlocks(Inode* inode, const char* name)
{
	status_t status = _CheckAllocated(inode->BlockRun(), "inode");
	if (status != B_OK)
		return status;

	if (inode->IsSymLink() && (inode->Flags() & INODE_LONG_SYMLINK) == 0) {
		// symlinks may not have a valid data stream
		if (strlen(inode->Node().short_symlink) >= SHORT_SYMLINK_NAME_LENGTH)
			return B_BAD_DATA;

		return B_OK;
	}

	data_stream* data = &inode->Node().data;

	// check the direct range

	if (data->max_direct_range) {
		for (int32 i = 0; i < NUM_DIRECT_BLOCKS; i++) {
			if (data->direct[i].IsZero())
				break;

			status = _CheckAllocated(data->direct[i], "direct");
			if (status < B_OK)
				return status;

			Control().stats.direct_block_runs++;
			Control().stats.blocks_in_direct
				+= data->direct[i].Length();
		}
	}

	CachedBlock cached(GetVolume());

	// check the indirect range

	if (data->max_indirect_range) {
		status = _CheckAllocated(data->indirect, "indirect");
		if (status != B_OK)
			return status;

		off_t block = GetVolume()->ToBlock(data->indirect);

		for (int32 i = 0; i < data->indirect.Length(); i++) {
			status = cached.SetTo(block + i);
			if (status != B_OK)
				RETURN_ERROR(status);

			block_run* runs = (block_run*)cached.Block();
			int32 runsPerBlock = GetVolume()->BlockSize() / sizeof(block_run);
			int32 index = 0;
			for (; index < runsPerBlock; index++) {
				if (runs[index].IsZero())
					break;

				status = _CheckAllocated(runs[index], "indirect->run");
				if (status < B_OK)
					return status;

				Control().stats.indirect_block_runs++;
				Control().stats.blocks_in_indirect
					+= runs[index].Length();
			}
			Control().stats.indirect_array_blocks++;

			if (index < runsPerBlock)
				break;
		}
	}

	// check the double indirect range

	if (data->max_double_indirect_range) {
		status = _CheckAllocated(data->double_indirect, "double indirect");
		if (status != B_OK)
			return status;

		int32 runsPerBlock = runs_per_block(GetVolume()->BlockSize());
		int32 runsPerArray = runsPerBlock * data->double_indirect.Length();

		CachedBlock cachedDirect(GetVolume());

		for (int32 indirectIndex = 0; indirectIndex < runsPerArray;
				indirectIndex++) {
			// get the indirect array block
			status = cached.SetTo(GetVolume()->ToBlock(data->double_indirect)
					+ indirectIndex / runsPerBlock);
			if (status != B_OK)
				return status;

			block_run* array = (block_run*)cached.Block();
			block_run indirect = array[indirectIndex % runsPerBlock];
			// are we finished yet?
			if (indirect.IsZero())
				return B_OK;

			status = _CheckAllocated(indirect, "double indirect->runs");
			if (status != B_OK)
				return status;

			int32 maxIndex
				= ((uint32)indirect.Length() << GetVolume()->BlockShift())
					/ sizeof(block_run);

			for (int32 index = 0; index < maxIndex; ) {
				status = cachedDirect.SetTo(GetVolume()->ToBlock(indirect)
						+ index / runsPerBlock);
				if (status != B_OK)
					return status;

				block_run* runs = (block_run*)cachedDirect.Block();

				do {
					// are we finished yet?
					if (runs[index % runsPerBlock].IsZero())
						return B_OK;

					status = _CheckAllocated(runs[index % runsPerBlock],
						"double indirect->runs->run");
					if (status != B_OK)
						return status;

					Control().stats.double_indirect_block_runs++;
					Control().stats.blocks_in_double_indirect
						+= runs[index % runsPerBlock].Length();
				} while ((++index % runsPerBlock) != 0);
			}

			Control().stats.double_indirect_array_blocks++;
		}
	}

	return B_OK;
}


status_t
CheckVisitor::_CheckAllocated(block_run run, const char* type)
{
	BlockAllocator& allocator = GetVolume()->Allocator();

	// make sure the block run is valid
	if (!allocator.IsValidBlockRun(run, type)) {
		Control().errors |= BFS_INVALID_BLOCK_RUN;
		return B_OK;
	}

	status_t status;

	off_t start = GetVolume()->ToBlock(run);
	off_t end = start + run.Length();

	// check if the run is allocated in the block bitmap on disk
	off_t block = start;

	while (block < end) {
		off_t firstMissing;
		status = allocator.CheckBlocks(block, end - block, true, &firstMissing);
		if (status == B_OK)
			break;
		else if (status != B_BAD_DATA)
			return status;

		off_t afterLastMissing;
		status = allocator.CheckBlocks(firstMissing, end - firstMissing, false,
			&afterLastMissing);
		if (status == B_OK)
			afterLastMissing = end;
		else if (status != B_BAD_DATA)
			return status;

		PRINT(("%s: block_run(%" B_PRId32 ", %" B_PRIu16 ", %" B_PRIu16 ")"
			": blocks %" B_PRIdOFF " - %" B_PRIdOFF " are not allocated!\n",
			type, run.AllocationGroup(), run.Start(),
			run.Length(), firstMissing, afterLastMissing - 1));

		Control().stats.missing += afterLastMissing - firstMissing;

		block = afterLastMissing;
	}

	// set bits in check bitmap, while checking if they're already set
	off_t firstSet = -1;

	for (block = start; block < end; block++) {
		if (_CheckBitmapIsUsedAt(block)) {
			if (firstSet == -1) {
				firstSet = block;
				Control().errors |= BFS_BLOCKS_ALREADY_SET;
			}
			Control().stats.already_set++;
		} else {
			if (firstSet != -1) {
				FATAL(("%s: block_run(%d, %u, %u): blocks %" B_PRIdOFF
					" - %" B_PRIdOFF " are already set!\n", type,
					(int)run.AllocationGroup(), run.Start(), run.Length(),
					firstSet, block - 1));
				firstSet = -1;
			}
			_SetCheckBitmapAt(block);
		}
	}

	return B_OK;
}


status_t
CheckVisitor::_PrepareIndices()
{
	int32 count = 0;

	for (int32 i = 0; i < Indices().CountItems(); i++) {
		check_index* index = Indices().Array()[i];
		Vnode vnode(GetVolume(), index->run);
		Inode* inode;
		status_t status = vnode.Get(&inode);
		if (status != B_OK) {
			FATAL(("check: Could not open index at %" B_PRIdOFF "\n",
				GetVolume()->ToBlock(index->run)));
			return status;
		}

		BPlusTree* tree = inode->Tree();
		if (tree == NULL) {
			// TODO: We can't yet repair those
			continue;
		}

		status = tree->MakeEmpty();
		if (status != B_OK)
			return status;

		index->inode = inode;
		vnode.Keep();
		count++;
	}

	return count == 0 ? B_ENTRY_NOT_FOUND : B_OK;
}


void
CheckVisitor::_FreeIndices()
{
	for (int32 i = 0; i < Indices().CountItems(); i++) {
		check_index* index = Indices().Array()[i];
		if (index->inode != NULL) {
			put_vnode(GetVolume()->FSVolume(),
				GetVolume()->ToVnode(index->inode->BlockRun()));
		}
		delete index;
	}
	Indices().MakeEmpty();
}


status_t
CheckVisitor::_AddInodeToIndex(Inode* inode)
{
	Transaction transaction(GetVolume(), inode->BlockNumber());

	for (int32 i = 0; i < Indices().CountItems(); i++) {
		check_index* index = Indices().Array()[i];
		if (index->inode == NULL)
			continue;

		index->inode->WriteLockInTransaction(transaction);

		BPlusTree* tree = index->inode->Tree();
		if (tree == NULL)
			return B_ERROR;

		status_t status = B_OK;

		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// The keys the bitmap pass compared with: the same as Index::Update()
		// writes. The root has no name and is not in the name index (the
		// branch below stops the rebuild there with B_ERROR); the size index
		// holds OldSize() while a file is open; an attribute is indexed by
		// its first MAX_INDEX_KEY_LENGTH bytes, never empty, and with exactly
		// the key size of a number index. Without the comparison list the
		// branches below run as before.
		index_check* check = _FindIndexCheck(index->name);
		if (check != NULL) {
			uint8 key[MAX_INDEX_KEY_LENGTH];
			uint16 keyLength;
			if (_IndexKeyOf(check, inode, key, &keyLength) == B_OK) {
				status = tree->Insert(transaction, key, keyLength,
					inode->ID());
				if (status != B_OK)
					return status;
			}
			continue;
		}
		// SPDX-SnippetEnd

		if (!strcmp(index->name, "name")) {
			if (inode->InNameIndex()) {
				char name[B_FILE_NAME_LENGTH];
				if (inode->GetName(name, B_FILE_NAME_LENGTH) != B_OK)
					return B_ERROR;

				status = tree->Insert(transaction, name, inode->ID());
			}
		} else if (!strcmp(index->name, "last_modified")) {
			if (inode->InLastModifiedIndex()) {
				status = tree->Insert(transaction, inode->OldLastModified(),
					inode->ID());
			}
		} else if (!strcmp(index->name, "size")) {
			if (inode->InSizeIndex())
				status = tree->Insert(transaction, inode->Size(), inode->ID());
		} else {
			uint8 key[MAX_INDEX_KEY_LENGTH];
			size_t keyLength = sizeof(key);
			if (inode->ReadAttribute(index->name, B_ANY_TYPE, 0, key,
					&keyLength) == B_OK) {
				status = tree->Insert(transaction, key, keyLength, inode->ID());
			}
		}

		if (status != B_OK)
			return status;
	}

	return transaction.Done();
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
status_t
CheckVisitor::_OpenIndexChecks()
{
	Inode* indices = GetVolume()->IndicesNode();
	if (indices == NULL || indices->Tree() == NULL)
		return B_OK;

	TreeIterator iterator(indices->Tree());
	char name[B_FILE_NAME_LENGTH];
	uint16 length;
	ino_t id;
	while (iterator.GetNextEntry(name, &length, sizeof(name), &id) == B_OK) {
		if (!strcmp(name, ".") || !strcmp(name, ".."))
			continue;

		index_check* check = new(std::nothrow) index_check(GetVolume());
		if (check == NULL)
			return B_NO_MEMORY;

		strlcpy(check->name, name, sizeof(check->name));
		if (check->index.SetTo(check->name) != B_OK
			|| check->index.Node()->Tree() == NULL) {
			// A broken index is the business of the B+tree check.
			delete check;
			continue;
		}
		check->keySize = check->index.KeySize();
		check->type = check->index.Type();

		if (fIndexChecks.Push(check) != B_OK) {
			delete check;
			return B_NO_MEMORY;
		}
	}

	return B_OK;
}


void
CheckVisitor::_CloseIndexChecks()
{
	index_check* check;
	while (fIndexChecks.Pop(&check))
		delete check;
}


index_check*
CheckVisitor::_FindIndexCheck(const char* name)
{
	for (int32 i = 0; i < fIndexChecks.CountItems(); i++) {
		index_check* check = fIndexChecks.Array()[i];
		if (!strcmp(check->name, name))
			return check;
	}

	return NULL;
}


/*!	The key \a inode has in the index of \a check, as Index::Update(),
	Index::InsertName(), InsertSize() and InsertLastModified() write it.
	Returns B_ENTRY_NOT_FOUND when the node does not belong in that index.
*/
status_t
CheckVisitor::_IndexKeyOf(index_check* check, Inode* inode, uint8* key,
	uint16* _keyLength)
{
	if (!strcmp(check->name, "name")) {
		if (!inode->InNameIndex()
			|| inode->BlockRun() == GetVolume()->Root())
			return B_ENTRY_NOT_FOUND;

		char name[B_FILE_NAME_LENGTH];
		if (inode->GetName(name, sizeof(name)) != B_OK || name[0] == '\0')
			return B_ENTRY_NOT_FOUND;

		size_t length = strlen(name);
		if (length > MAX_INDEX_KEY_LENGTH)
			length = MAX_INDEX_KEY_LENGTH;
		memcpy(key, name, length);
		*_keyLength = length;
		return B_OK;
	}

	if (!strcmp(check->name, "size")) {
		if (!inode->InSizeIndex())
			return B_ENTRY_NOT_FOUND;

		off_t size = inode->OldSize();
		memcpy(key, &size, sizeof(size));
		*_keyLength = sizeof(size);
		return B_OK;
	}

	if (!strcmp(check->name, "last_modified")) {
		if (!inode->InLastModifiedIndex())
			return B_ENTRY_NOT_FOUND;

		off_t modified = inode->OldLastModified();
		memcpy(key, &modified, sizeof(modified));
		*_keyLength = sizeof(modified);
		return B_OK;
	}

	size_t length = MAX_INDEX_KEY_LENGTH;
	if (inode->ReadAttribute(check->name, B_ANY_TYPE, 0, key, &length)
			!= B_OK
		|| length == 0
		|| (check->keySize != 0 && length != check->keySize)) {
		return B_ENTRY_NOT_FOUND;
	}

	*_keyLength = length;
	return B_OK;
}


/*!	Whether the index of \a check holds \a id under \a key. Keys are equal
	when QueryParser::compareKeys() says so, as in Index::Update().
*/
bool
CheckVisitor::_IndexHasEntry(index_check* check, const uint8* key,
	uint16 keyLength, ino_t id)
{
	BPlusTree* tree = check->index.Node()->Tree();
	TreeIterator iterator(tree);
	if (iterator.Find(key, keyLength) != B_OK)
		return false;

	uint8 found[MAX_INDEX_KEY_LENGTH + 1];
	uint16 foundLength;
	off_t value;
	while (iterator.GetNextEntry(found, &foundLength, sizeof(found), &value)
			== B_OK) {
		if (QueryParser::compareKeys(check->type, key, keyLength, found,
				foundLength) != 0) {
			return false;
		}
		if (value == id)
			return true;
	}

	return false;
}


/*!	Every entry of the index must name a node that is there, that belongs in
	the index, and that has the entry's key. An entry that does not is the
	"inode is already deleted" a query runs into.
*/
status_t
CheckVisitor::_CheckIndexEntries(index_check* check, Inode* indexInode)
{
	BPlusTree* tree = indexInode->Tree();
	if (tree == NULL)
		return B_OK;

	TreeIterator iterator(tree);
	uint8 key[MAX_INDEX_KEY_LENGTH + 1];
	uint16 keyLength = 0;
	off_t id;
	uint16 duplicate;
	uint64 stale = 0;

	while (true) {
		uint16 length;
		status_t status = iterator.GetNextEntry(key, &length, sizeof(key),
			&id, &duplicate);
		if (status == B_ENTRY_NOT_FOUND)
			break;
		if (status != B_OK) {
			// The B+tree check of this index reports it.
			return B_OK;
		}
		// For the second and later duplicates, the key stays the one of the
		// first.
		if (duplicate < 2)
			keyLength = length;

		Vnode vnode(GetVolume(), id);
		Inode* inode;
		uint8 nodeKey[MAX_INDEX_KEY_LENGTH];
		uint16 nodeKeyLength;
		if (vnode.Get(&inode) == B_OK && inode->IsDeleted()
			&& strcmp(check->name, "name") != 0
			&& strcmp(check->name, "size") != 0
			&& strcmp(check->name, "last_modified") != 0) {
			// Inode::Remove() takes a node out of these three at once; its
			// attributes leave their indices only when the last user
			// closes it (Inode::Free()).
			continue;
		}
		if (vnode.Get(&inode) != B_OK || inode->IsDeleted()
			|| !inode->IsRegularNode()
			|| _IndexKeyOf(check, inode, nodeKey, &nodeKeyLength) != B_OK
			|| QueryParser::compareKeys(check->type, key, keyLength,
				nodeKey, nodeKeyLength) != 0) {
			stale++;
		}
	}

	if (stale == 0)
		return B_OK;

	FATAL(("index \"%s\": %" B_PRIu64 " entries name a node that is gone or "
		"has another value\n", check->name, stale));
	Control().errors |= BFS_INDEX_STALE_ENTRIES;

	if ((Control().flags & BFS_FIX_BPLUSTREES) != 0)
		return _MarkIndexForRebuild(check->name, indexInode->BlockRun());

	return B_OK;
}


/*!	A node must be in every index it belongs in, under its own key. */
status_t
CheckVisitor::_CheckIndexMembership(Inode* inode)
{
	for (int32 i = 0; i < fIndexChecks.CountItems(); i++) {
		index_check* check = fIndexChecks.Array()[i];

		uint8 key[MAX_INDEX_KEY_LENGTH];
		uint16 keyLength;
		if (_IndexKeyOf(check, inode, key, &keyLength) != B_OK)
			continue;
		if (_IndexHasEntry(check, key, keyLength, inode->ID()))
			continue;

		FATAL(("node %" B_PRIdINO " is missing from index \"%s\"\n",
			inode->ID(), check->name));
		Control().errors |= BFS_INDEX_ENTRY_MISSING;

		if ((Control().flags & BFS_FIX_BPLUSTREES) != 0) {
			status_t status = _MarkIndexForRebuild(check->name,
				check->index.Node()->BlockRun());
			if (status != B_OK)
				return status;
		}
	}

	return B_OK;
}


/*!	Queues an index for the rebuild of the index pass, once. */
status_t
CheckVisitor::_MarkIndexForRebuild(const char* name, block_run run)
{
	for (int32 i = 0; i < Indices().CountItems(); i++) {
		if (!strcmp(Indices().Array()[i]->name, name))
			return B_OK;
	}

	check_index* index = new(std::nothrow) check_index;
	if (index == NULL)
		return B_NO_MEMORY;

	strlcpy(index->name, name, sizeof(index->name));
	index->run = run;
	if (Indices().Push(index) != B_OK) {
		delete index;
		return B_NO_MEMORY;
	}

	index_check* check = _FindIndexCheck(name);
	if (check != NULL)
		check->marked = true;

	return B_OK;
}


/*!	The attributes stored in the inode (small_data) form a list that ends
	with an empty item. An item whose name or data runs past the inode ends
	the list early (small_data::IsLast()); everything from there on is lost
	to the file system. Repairing cuts the list there, so that no driver
	reads past the inode.
*/
status_t
CheckVisitor::_CheckSmallData(Inode* inode)
{
	size_t offset;
	{
		RecursiveLocker locker(inode->SmallDataLock());
		NodeGetter node(GetVolume());
		status_t status = node.SetTo(inode);
		if (status != B_OK)
			return status;

		offset = _BadSmallDataOffset(node.Node());
	}
	if (offset == 0)
		return B_OK;

	FATAL(("inode %" B_PRIdINO ": attribute in the inode at offset %" B_PRIuSIZE
		" runs past the inode\n", inode->ID(), offset));
	Control().errors |= BFS_INVALID_SMALL_DATA;

	if ((Control().flags & BFS_FIX_SMALL_DATA) == 0
		|| GetVolume()->IsReadOnly())
		return B_OK;

	// The transaction comes before the small data lock, as in
	// Inode::WriteAttribute().
	Transaction transaction(GetVolume(), inode->BlockNumber());
	RecursiveLocker locker(inode->SmallDataLock());
	NodeGetter node(GetVolume());
	status_t status = node.SetToWritable(transaction, inode);
	if (status != B_OK)
		return status;

	offset = _BadSmallDataOffset(node.Node());
	if (offset == 0)
		return B_OK;

	uint8* writable = (uint8*)node.WritableNode();
	memset(writable + offset, 0, GetVolume()->InodeSize() - offset);

	return transaction.Done();
}


/*!	The offset in \a node of the first attribute stored in the inode that
	runs past the inode or has a name without a null byte, or 0 when the list
	ends properly: with an empty item, or with no room for one.
*/
size_t
CheckVisitor::_BadSmallDataOffset(const bfs_inode* node)
{
	const addr_t end = (addr_t)node + GetVolume()->InodeSize();

	const small_data* item
		= const_cast<bfs_inode*>(node)->SmallDataStart();
	while (!item->IsLast(node)) {
		if (item->Name()[item->NameSize()] != '\0')
			break;
		item = item->Next();
	}

	if ((addr_t)item > end - sizeof(small_data) || item->NameSize() == 0)
		return 0;

	return (addr_t)item - (addr_t)node;
}
// SPDX-SnippetEnd
