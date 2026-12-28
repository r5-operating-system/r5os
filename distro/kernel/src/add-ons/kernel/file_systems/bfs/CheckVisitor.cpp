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
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	bool				unusable = false;
		// its tree cannot even be opened: it needs a new header first
	bool				done = false;
		// it was made again to its end
	// SPDX-SnippetEnd
};


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
struct stale_entry;


/*!	An index as the check compares it with the nodes. While the index is
	visited (the bitmap pass visits the indices before the files), every
	entry is checked against the node it names; the IDs of the entries that
	match are kept, sorted, so that the visit of a node can look itself up
	in a binary search instead of walking the duplicates of its key. The
	Index keeps a reference to the index node until the check ends.
*/
struct index_check {
	index_check(Volume* volume)
		:
		index(volume),
		keySize(0),
		type(0),
		attribute(false),
		broken(false),
		ids(NULL),
		idCount(0),
		idCapacity(0),
		idsComplete(false),
		missing(NULL),
		missingCount(0),
		missingCapacity(0),
		changed(NULL),
		changedCount(0),
		changedCapacity(0)
	{
	}

	~index_check()
	{
		free(ids);
		free(missing);
		free(changed);
	}

	char				name[B_FILE_NAME_LENGTH];
	Index				index;
	size_t				keySize;
	uint32				type;
	bool				attribute;
		// not name, size or last_modified
	bool				broken;
		// the tree itself is invalid: rebuilt in the index pass, or left
		// alone on a read-only volume
	ino_t*				ids;
	int32				idCount;
	int32				idCapacity;
	bool				idsComplete;
		// false when the list could not be made (no memory): the files are
		// then not looked up in this index
	ino_t*				missing;
		// the files to add once the block bitmap is right, in the order of
		// the walk
	int32				missingCount;
	int32				missingCapacity;
	stale_entry*		changed;
		// the entries with an old value of an attribute, to replace then
	int32				changedCount;
	int32				changedCapacity;
};


static status_t r5_add_id(index_check* check, ino_t id);
static bool r5_node_is_gone(status_t status);
static bool r5_has_other_type(Inode* inode);
static status_t r5_reset_index_tree(Inode* inode);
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
	free(fKnownFiles);
	_CloseIndexChecks();
	// SPDX-SnippetEnd
}


status_t
CheckVisitor::StartBitmapPass()
{
	if (!_ControlValid())
		return B_BAD_VALUE;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Nothing can be repaired on a read-only volume: the check only reports.
	// StopChecking() clears the flags too, but only after the passes.
	if (GetVolume()->IsReadOnly())
		Control().flags = 0;
	fUnreadFolders.MakeEmpty();
	fIncompleteCount = 0;
	fNameFixes.MakeEmpty();
	fBitmapReady = false;
	fRepairFailed = false;
	fKnownFileCount = 0;
	fNextKnownFile = 0;
	fKnownFilesComplete = false;
	fSharedBlocks.MakeEmpty();
	fSharedBlocksComplete = true;
	fNameIndexDamaged = false;
	// SPDX-SnippetEnd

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
	// indices with the nodes, as before. A repair says that it did not.
	if (_OpenIndexChecks() != B_OK) {
		_CloseIndexChecks();
		if (Control().flags != 0)
			fRepairFailed = true;
	}
	// SPDX-SnippetEnd

	Start(flags);

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Writes the check bitmap over the one on the disk, in several
	transactions. Part of it may have been written when this fails; each
	part is right by itself.
*/
status_t
CheckVisitor::_WriteCheckBitmap()
{
	size_t blockSize = GetVolume()->BlockSize();
	off_t numBitmapBlocks = GetVolume()->NumBitmapBlocks();

	for (uint32 i = 0; i < numBitmapBlocks; i += 512) {
		Transaction transaction(GetVolume(), 1 + i);
		if (!transaction.IsStarted())
			return B_NO_MEMORY;

		uint32 blocksToWrite = 512;
		if (blocksToWrite + i > numBitmapBlocks)
			blocksToWrite = numBitmapBlocks - i;

		status_t status = transaction.WriteBlocks(1 + i,
			(uint8*)fCheckBitmap + i * blockSize, blocksToWrite);
		if (status == B_OK)
			status = transaction.Done();
		if (status != B_OK) {
			FATAL(("error writing bitmap: %s\n", strerror(status)));
			return status;
		}
	}

	return B_OK;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Whether there is a name index that was not read to its end. */
bool
CheckVisitor::_NameIndexIsUnread()
{
	if (fNameIndexDamaged)
		return true;

	Inode* indices = GetVolume()->IndicesNode();
	if (fKnownFilesComplete || indices == NULL || indices->Tree() == NULL)
		return false;

	ino_t id;
	return indices->Tree()->Find((const uint8*)"name", strlen("name"), &id)
		!= B_ENTRY_NOT_FOUND;
}


/*!	Adds the blocks that are in use on the disk to the check bitmap. */
status_t
CheckVisitor::_KeepUsedBlocks()
{
	const uint32 words = GetVolume()->BlockSize() / sizeof(uint32);
	CachedBlock cached(GetVolume());
	for (uint32 i = 0; i < GetVolume()->NumBitmapBlocks(); i++) {
		status_t status = cached.SetTo(1 + i);
		if (status != B_OK)
			return status;

		const uint32* used = (const uint32*)cached.Block();
		for (uint32 j = 0; j < words; j++)
			fCheckBitmap[i * words + j] |= used[j];
	}
	return B_OK;
}
// SPDX-SnippetEnd


status_t
CheckVisitor::WriteBackCheckBitmap()
{
	if (GetVolume()->IsReadOnly())
		return B_OK;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The check bitmap lacks the blocks of every node that could not be
	// visited: written back, it would free them.
	if (fIncompleteCount > 0) {
		if ((Control().flags & BFS_FIX_BITMAP_ERRORS) != 0) {
			FATAL(("check: not every node could be visited (%" B_PRId32
				" errors): the block bitmap is not repaired in this run\n",
				fIncompleteCount));
		}
		Control().stats.freed = 0;
		return B_OK;
	}
	// With the name index unread, a file or folder that no folder leads to
	// may be missing here.
	const bool keepUsed = _NameIndexIsUnread();
	// Blocks that are free in the bitmap but in use cannot be told apart from
	// free ones when a repair needs a new block.
	fBitmapReady = Control().stats.missing == 0;
	// SPDX-SnippetEnd

	// calculate the number of used blocks in the check bitmap
	size_t size = _BitmapSize();
	off_t usedBlocks = 0LL;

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

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (Control().stats.freed != 0 && keepUsed) {
		FATAL(("check: %" B_PRIu64 " blocks that nothing uses stay in use in "
			"this run: the index \"name\" is damaged, and only that may lead "
			"to them\n", Control().stats.freed));
		Control().stats.freed = 0;
		if ((Control().flags & BFS_FIX_BITMAP_ERRORS) != 0)
			fRepairFailed = true;
	}
	// SPDX-SnippetEnd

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

		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// The allocator's idea of what is free comes from the old bitmap.
		// It is made anew also when only a part could be written.
		// No freed block may wait for the log anymore: the check bitmap does
		// not know that, and can have such a block in use.
		status_t status = GetVolume()->GetJournal(0)->WriteOutFreedBlocks();
		if (status == B_OK && GetVolume()->Allocator().HasHeldBlocks())
			status = B_BUSY;
		if (status == B_OK && keepUsed)
			status = _KeepUsedBlocks();
		if (status != B_OK) {
			fBitmapReady = false;
			fRepairFailed = true;
			return status;
		}

		status = _WriteCheckBitmap();
		status_t allocatorStatus = GetVolume()->Allocator().BitmapChanged();
		if (status == B_OK)
			status = allocatorStatus;
		if (status != B_OK) {
			fBitmapReady = false;
			fRepairFailed = true;
			return status;
		}
		fBitmapReady = true;
		// SPDX-SnippetEnd
	}

	return B_OK;
}


status_t
CheckVisitor::StartIndexPass()
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// From here on blocks are allocated: the check bitmap does not know them
	// and must not be written any more (the ioctl looks at the pass).
	Control().pass = BFS_CHECK_PASS_INDEX;

	// A rebuild empties the index and adds the files the walk sees: the
	// files that could not be visited would drop out. Marking an index
	// changed nothing on the disk yet.
	if (fIncompleteCount > 0) {
		if (_HasDeferredRepairs() || !indices.IsEmpty()) {
			FATAL(("check: not every node could be visited: names and "
				"indices are not repaired in this run\n"));
		}
		return B_ENTRY_NOT_FOUND;
	}
	// Every repair below may need new blocks.
	if (!fBitmapReady) {
		if (_HasDeferredRepairs() || !indices.IsEmpty()) {
			FATAL(("check: the block bitmap is not repaired, so names and "
				"indices are not repaired in this run\n"));
			fRepairFailed = true;
		}
		return B_ENTRY_NOT_FOUND;
	}
	_RunDeferredRepairs();
	// SPDX-SnippetEnd

	// if we don't have indices to rebuild, this pass is done
	if (indices.IsEmpty())
		return B_ENTRY_NOT_FOUND;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fIndicesFilled = true;
	// From here on it has the nodes that are in the new indices.
	memset(fCheckBitmap, 0, _BitmapSize());
	// SPDX-SnippetEnd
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
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// StartBitmapPass() cleared the flags of a volume that was read-only
		// from the start: this one became so on the way, when its journal
		// was aborted.
		if (Control().flags != 0) {
			FATAL(("check: the volume became read-only during the repair\n"));
			fRepairFailed = true;
		}
		// SPDX-SnippetEnd
		Control().flags = 0;
	}

	if (Control().status != B_ENTRY_NOT_FOUND)
		FATAL(("CheckVisitor didn't run through\n"));
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The check was stopped before it got to _IndicesDone(): files are missing
	// from these, and that is known on the disk already.
	for (int32 i = 0; i < Indices().CountItems(); i++) {
		check_index* index = Indices().Array()[i];
		if (index->inode != NULL && !index->done)
			_LeaveIndex(index, B_CANCELED);
	}
	if (Control().flags != 0) {
		// The repair changed the folder of the indices through its vnode, and
		// the volume has an inode of its own for it.
		status_t indicesStatus = GetVolume()->IndicesMoved();
		if (indicesStatus != B_OK) {
			FATAL(("check: could not read the folder of the indices again: "
				"%s\n", strerror(indicesStatus)));
			fRepairFailed = true;
		}
	}
	if (Control().status == B_ENTRY_NOT_FOUND && fIncompleteCount > 0) {
		FATAL(("CheckVisitor ran through, but could not visit every node (%"
			B_PRId32 " errors): the block bitmap was left as it is\n",
			fIncompleteCount));
	}
	if (fIncompleteCount > 0)
		Control().errors |= BFS_CHECK_INCOMPLETE;
	if (fRepairFailed)
		Control().errors |= BFS_REPAIR_FAILED;
	// SPDX-SnippetEnd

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
	status_t smallDataStatus = _CheckSmallData(inode, true);
	if (smallDataStatus != B_OK) {
		if ((Control().flags & BFS_FIX_SMALL_DATA) != 0)
			fRepairFailed = true;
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
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			if ((Control().flags & BFS_FIX_NAME_MISMATCHES) != 0)
				fRepairFailed = true;
			// SPDX-SnippetEnd
			return B_OK;
		}

		const char* localName = inode->Name(node.Node());
		if (localName == NULL || strcmp(localName, treeName)) {
			Control().errors |= BFS_NAMES_DONT_MATCH;
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// An inode without a name item has no name to print (a null "%s"
			// is undefined).
			FATAL(("Names differ: tree \"%s\", inode \"%s\"\n", treeName,
				localName != NULL ? localName : "(none)"));
			// SPDX-SnippetEnd

			if ((Control().flags & BFS_FIX_NAME_MISMATCHES) != 0) {
				// SPDX-SnippetBegin
				// SPDX-License-Identifier: MIT
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// The new name may need a block, and so may the name index:
				// both wait until the block bitmap is right (_FixName()).
				_DeferNameFix(inode, treeName);
				// SPDX-SnippetEnd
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
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			if (Control().status != B_OK)
				fRepairFailed = true;
			// SPDX-SnippetEnd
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
			// Which blocks an invalid run stands for is not known, so they
			// are missing from the check bitmap.
			if ((Control().errors & BFS_INVALID_BLOCK_RUN) != 0)
				_WalkIncomplete(inode, "it has an invalid block run");

			// Nodes without a directory entry had no VisitDirectoryEntry():
			// the root, the index directory and attribute directories.
			if (treeName == NULL
				&& (inode->BlockRun() == GetVolume()->Root()
					|| !inode->IsRegularNode())) {
				status = _CheckSmallData(inode, true);
				if (status != B_OK)
					return status;
			}
			// SPDX-SnippetEnd

			// Check the B+tree as well
			if (inode->IsContainer()) {
				bool repairErrors = (Control().flags & BFS_FIX_BPLUSTREES) != 0;
				bool errorsFound = false;
				// SPDX-SnippetBegin
				// SPDX-License-Identifier: MIT
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				bool entriesMissed = true;
				status = inode->Tree()->Validate(repairErrors, errorsFound,
					&entriesMissed);
				// Files that changed since the damage was found are not in it,
				// whatever its tree looks like now.
				if (inode->IsIndex() && treeName != NULL
					&& GetVolume()->IsDamagedIndex(inode->ID())) {
					FATAL(("index \"%s\" was left alone since it was found to "
						"be damaged\n", treeName));
					errorsFound = true;
				}
				// SPDX-SnippetEnd

				// SPDX-SnippetBegin
				// SPDX-License-Identifier: MIT
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// The entries of a folder are reached along the links of its
				// leaves. When one of those is wrong, the walk can end early
				// without an error. (The nodes in an index are reached through
				// their folders.) A bad list of free nodes hides no entry.
				if (!inode->IsIndex() || treeName == NULL) {
					if (entriesMissed)
						_WalkIncomplete(inode, "its tree is damaged");
					if (errorsFound && repairErrors) {
						// Only the list of free nodes is wrong when no entry
						// is missed: without it, the folder is whole.
						status_t dropStatus = B_BAD_DATA;
						if (status == B_OK && !entriesMissed)
							dropStatus = inode->Tree()->DropFreeList();
						if (dropStatus != B_OK) {
							FATAL(("check: the tree of node %" B_PRIdINO
								" is not repaired: %s\n", inode->ID(),
								strerror(dropStatus)));
							fRepairFailed = true;
						}
					}
				} else if (status != B_OK && !errorsFound) {
					// An index that could not be read: neither compared nor
					// rebuilt.
					FATAL(("index \"%s\" could not be checked: %s\n", treeName,
						strerror(status)));
					index_check* unreadCheck = _FindIndexCheck(treeName);
					if (unreadCheck != NULL)
						unreadCheck->broken = true;
					if (repairErrors)
						fRepairFailed = true;
				}
				// SPDX-SnippetEnd

				if (errorsFound) {
					Control().errors |= BFS_INVALID_BPLUSTREE;
					// SPDX-SnippetBegin
					// SPDX-License-Identifier: MIT
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// An invalid index is rebuilt as a whole (below), as
					// before; its entries are not compared with the files.
					index_check* brokenCheck = treeName != NULL
						? _FindIndexCheck(treeName) : NULL;
					if (inode->IsIndex() && brokenCheck != NULL)
						brokenCheck->broken = true;
					// SPDX-SnippetEnd
					if (inode->IsIndex() && treeName != NULL && repairErrors) {
						// We completely rebuild corrupt indices
						// SPDX-SnippetBegin
						// SPDX-License-Identifier: MIT
						// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
						// Never on a read-only volume; the files are not compared
						// with a tree that is being rebuilt.
						status = _MarkIndexForRebuild(treeName,
							inode->BlockRun());
						if (status != B_OK)
							return status;
						// SPDX-SnippetEnd
					}
				}
			}

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// The entries of a valid index are compared with the files.
			if (inode->IsIndex() && treeName != NULL && status == B_OK) {
				index_check* check = _FindIndexCheck(treeName);
				bool again = check != NULL && !check->broken;
				for (int32 round = 0; again && round < 16; round++) {
					status = _CheckIndexEntries(check, inode, &again);
					if (status != B_OK)
						return status;
				}
				if (check != NULL && !check->broken && again) {
					FATAL(("index \"%s\" has more wrong entries than one run "
						"removes: run checkfs again\n", check->name));
					fRepairFailed = true;
				}
			}

			if (inode->IsRegularNode() && !inode->IsDeleted()) {
				status = _CheckIndexMembership(inode);
				if (status != B_OK)
					return status;
			}
			// SPDX-SnippetEnd

			break;
		}

		case BFS_CHECK_PASS_INDEX:
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// Two folders, or two entries, can lead to one node.
			if (_CheckBitmapIsUsedAt(inode->BlockNumber()))
				break;
			_SetCheckBitmapAt(inode->BlockNumber());
			status = _AddInodeToIndices(inode);
			if (status != B_OK) {
				FATAL(("check: could not add node %" B_PRIdINO " to the "
					"rebuilt indices: %s\n", inode->ID(), strerror(status)));
				fIndicesFilled = false;
				fRepairFailed = true;
			}
			// SPDX-SnippetEnd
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

	// TODO: check other error codes
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// In the index pass the node is missing from the indices that are being
	// rebuilt. Nothing is removed any more.
	if (Pass() != BFS_CHECK_PASS_BITMAP) {
		fIndicesFilled = false;
		fRepairFailed = true;
		Control().errors |= BFS_COULD_NOT_OPEN;
		Control().status = B_OK;
		return B_OK;
	}

	if (parent != NULL && treeName != NULL
		&& parent->ID() == GetVolume()->ToVnode(GetVolume()->Indices())) {
		// Its entry may go below, and then nothing tells that it was there.
		if (!strcmp(treeName, "name"))
			fNameIndexDamaged = true;
		if (reason == B_BAD_DATA && _VisitUnusableIndex(id, treeName)) {
			Control().status = B_OK;
			return B_OK;
		}
	}

	uint32 errors = BFS_COULD_NOT_OPEN;
	Control().mode = 0;

	// Only an entry that leads to no usable node is removed. A read error,
	// like a node that is busy or for which there is no memory, may pass.
	bool removed = false;
	if (r5_node_is_gone(reason)) {
		Control().status = B_ERROR;
		// Remove inode from the tree if we can
		if (parent != NULL && iterator != NULL && treeName != NULL
			&& (Control().flags & BFS_REMOVE_INVALID) != 0) {
			if (_MayRemoveEntry(id, parent, treeName)) {
				Control().status = _RemoveInvalidNode(parent,
					iterator->Tree(), NULL, treeName);
				removed = Control().status == B_OK;
			} else
				errors |= BFS_ENTRY_KEPT;
		}
	} else
		Control().status = B_OK;

	// A node that stays, but was not visited: its blocks, and those of all
	// that is below it, are missing from the check bitmap.
	if (!removed)
		fIncompleteCount++;

	// The walk goes on to the next node in the same call, which has its own
	// name: this one gets a report of its own (Next()).
	unread_folder report;
	report.id = id;
	report.mode = Control().mode;
	report.errors = errors;
	strlcpy(report.name, Control().name, sizeof(report.name));
	if (fUnreadFolders.Push(report) != B_OK)
		Control().errors |= errors;

	return B_OK;
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	The first block of index \a id is damaged, so its tree cannot be opened, and
	nobody gets its vnode. All that is in it can be read back from the files: its
	blocks are counted here, and the index pass makes the tree anew. Returns
	false when its inode is damaged as well: then it is left alone.
*/
bool
CheckVisitor::_VisitUnusableIndex(ino_t id, const char* name)
{
	Inode* inode;
	if (r5_open_index_inode(GetVolume(), id, name, &inode) != B_OK)
		return false;
	// The files do not tell which of the two is right. The type of these three is
	// known, and the inode has it.
	const bool otherType = r5_has_other_type(inode) && strcmp(name, "name") != 0
		&& strcmp(name, "size") != 0 && strcmp(name, "last_modified") != 0;

	// The walk goes on with the next node, which has its own errors.
	const uint32 previousErrors = Control().errors;
	Control().errors = 0;

	status_t status = _CheckInodeBlocks(inode, name);
	if (status == B_OK && !inode->Attributes().IsZero())
		status = _Push(inode->Attributes());
	const bool isComplete = status == B_OK
		&& (Control().errors & BFS_INVALID_BLOCK_RUN) == 0;
	if (!isComplete)
		_WalkIncomplete(inode, "the index is damaged");

	unread_folder report;
	report.id = id;
	report.mode = inode->Mode();
	report.errors = Control().errors | BFS_INVALID_BPLUSTREE;
	strlcpy(report.name, name, sizeof(report.name));
	Control().errors = previousErrors;
	if (fUnreadFolders.Push(report) != B_OK)
		Control().errors |= report.errors;

	if (otherType) {
		FATAL(("index \"%s\" is left alone: its inode and its tree do not "
			"agree on its type\n", name));
		if ((Control().flags & BFS_FIX_BPLUSTREES) != 0)
			fRepairFailed = true;
	} else if (isComplete && (Control().flags & BFS_FIX_BPLUSTREES) != 0) {
		status = _MarkIndexForRebuild(name, inode->BlockRun(), true);
		if (status != B_OK) {
			FATAL(("index \"%s\" is not repaired: %s\n", name,
				strerror(status)));
			fRepairFailed = true;
		}
	}

	delete inode;
	return true;
}
// SPDX-SnippetEnd


status_t
CheckVisitor::OpenBPlusTreeFailed(Inode* inode)
{
	FATAL(("Could not open b+tree from inode at %" B_PRIdOFF "\n",
		inode->ID()));
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	return TreeIterationFailed(B_BAD_DATA, inode);
	// SPDX-SnippetEnd
}


status_t
CheckVisitor::TreeIterationFailed(status_t reason, Inode* parent)
{
	// Iterating over the B+tree failed - we let the checkfs run
	// fail completely, as we would delete all files we cannot
	// access.
	// TODO: maybe have a force parameter that actually does that.
	// TODO: we also need to be able to repair broken B+trees!
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// In the bitmap pass the folder is reported and the rest of it skipped,
	// and the walk goes on: one broken folder no longer hides every other
	// error. What needs a complete walk (writing the check bitmap back,
	// rebuilding indices) is left out of this run, so nothing is deleted
	// for files that could not be seen. The index pass still stops: it
	// would rebuild an index without them.
	if (Pass() != BFS_CHECK_PASS_BITMAP || parent == NULL)
		return reason;

	unread_folder folder;
	folder.id = parent->ID();
	folder.mode = parent->Mode();
	folder.errors = BFS_INVALID_BPLUSTREE;
	if (parent->GetName(folder.name) != B_OK)
		strcpy(folder.name, "(dir has no name)");
	if (fUnreadFolders.Push(folder) != B_OK)
		return reason;
	fIncompleteCount++;

	FATAL(("check: the tree of folder %" B_PRIdINO " (\"%s\") could not be "
		"read to its end: %s; the rest of it is skipped\n", folder.id,
		folder.name, strerror(reason)));
	return B_OK;
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	FileSystemVisitor::Next(), plus the folders that could not be read and the
	nodes that could not be opened: each one is its own report, handed out
	before the walk goes on, as the visit that follows the failure in the same
	call overwrites the control data. The files that are in no folder follow
	when the walk is done.
*/
status_t
CheckVisitor::Next()
{
	if (fUnreadFolders.IsEmpty()) {
		status_t status = FileSystemVisitor::Next();
		if (status != B_OK && status != B_ENTRY_NOT_FOUND) {
			// The node that failed was not visited in full, whether or not
			// the caller goes on.
			if (Pass() == BFS_CHECK_PASS_BITMAP)
				fIncompleteCount++;
			else {
				fIndicesFilled = false;
				fRepairFailed = true;
			}
			return status;
		}
		if (status == B_ENTRY_NOT_FOUND && fUnreadFolders.IsEmpty()
			&& Pass() == BFS_CHECK_PASS_BITMAP) {
			_FindLostFile();
		}
		if (status == B_ENTRY_NOT_FOUND && Pass() == BFS_CHECK_PASS_INDEX)
			_IndicesDone();
		if (status == B_OK || fUnreadFolders.IsEmpty())
			return status;
		// The walk ended in the call that found the folder or file: report
		// it first; the next call ends the walk again.
	}

	unread_folder folder;
	fUnreadFolders.Pop(&folder);
	Control().inode = folder.id;
	Control().mode = folder.mode;
	strlcpy(Control().name, folder.name, B_FILE_NAME_LENGTH);
	Control().errors |= folder.errors;
	Control().status = B_OK;
	return B_OK;
}


/*!	Whether the entry \a name of \a parent can go, whose node \a id cannot be
	opened. What only that node leads to is not in the check bitmap: its
	blocks would be freed, and a file among them that is cached, or found by
	a query, would share its blocks with the next new file. So a folder
	stays, whatever is wrong with it, and so does an entry when a file that
	is still there says that it is the one meant, or that it is in there.
	Of a block that holds no inode at all, nobody can tell what it was: that
	takes the list of all files, from the name index.
*/
bool
CheckVisitor::_MayRemoveEntry(ino_t id, Inode* parent, const char* name)
{
	Volume* volume = GetVolume();
	bool needsList = false;

	// Outside of the volume there is nothing to look at (bfs_get_vnode()).
	if (id >= volume->ToBlock(volume->Log()) + volume->Log().Length()
		&& id < volume->NumBlocks()) {
		CachedBlock cached(volume);
		if (cached.SetTo(id) != B_OK)
			return false;

		const bfs_inode* node = (const bfs_inode*)cached.Block();
		if (node->Magic1() != INODE_MAGIC1)
			needsList = parent->IsDirectory();
		else if ((node->Flags() & INODE_DELETED) == 0) {
			Control().mode = node->Mode();
			if (S_ISDIR(node->Mode())
				|| (node->Mode() & (S_INDEX_DIR | S_ATTR_DIR)) != 0) {
				FATAL(("check: folder %" B_PRIdINO " (\"%s\") is damaged and "
					"left alone\n", id, name));
				return false;
			}
		}
	}

	if (needsList && !fKnownFilesComplete) {
		FATAL(("check: \"%s\" is left alone: without the name index, nobody "
			"can tell if %" B_PRIdINO " was a folder\n", name, id));
		return false;
	}
	if (_KnowsFile(id, NULL) || _KnowsFile(parent->ID(), name, parent)) {
		FATAL(("check: \"%s\" is left alone: there are files that belong to "
			"it (node %" B_PRIdINO ")\n", name, id));
		return false;
	}
	return true;
}


/*!	Whether a file that is still there names \a parent as its folder, and is
	called \a name, unless that is \c NULL.
	With \a folder, which is \a parent, only a file that no entry in it leads to
	counts: one that is there under another name does not need this one.
*/
bool
CheckVisitor::_KnowsFile(ino_t parent, const char* name, Inode* folder)
{
	_SortKnownFiles();

	known_file wanted;
	wanted.id = 0;
	wanted.parent = parent;
	wanted.hash = name != NULL ? _HashName(name) : 0;

	// the first one that is not smaller
	int32 at = 0;
	for (int32 last = fKnownFileCount; at < last;) {
		int32 middle = at + (last - at) / 2;
		if (_CompareKnownFiles(&fKnownFiles[middle], &wanted) < 0)
			at = middle + 1;
		else
			last = middle;
	}
	for (; at < fKnownFileCount && fKnownFiles[at].parent == parent
			&& (name == NULL || fKnownFiles[at].hash == wanted.hash); at++) {
		if (folder == NULL || !_HasEntryFor(folder, fKnownFiles[at].id))
			return true;
	}
	return false;
}


/*!	Whether an entry in \a folder leads to node \a id. An entry that cannot be
	read says no.
*/
bool
CheckVisitor::_HasEntryFor(Inode* folder, ino_t id)
{
	TreeIterator iterator(folder->Tree());
	char name[B_FILE_NAME_LENGTH];
	uint16 length;
	ino_t entryID;
	CachedNode cached;
	while (iterator.GetNextEntry(cached, name, &length, sizeof(name), &entryID)
			== B_OK) {
		if (entryID == id)
			return true;
	}
	return false;
}


/*!	Notes node \a id, which an index leads to, with the folder and the name
	that \a inode has by itself. That is \c NULL for a node that is there, or
	may be, but could not be read.
*/
void
CheckVisitor::_AddKnownFile(ino_t id, Inode* inode)
{
	if (fKnownFileCount == fKnownFileCapacity) {
		// Most files are in several indices: grow only when the list is
		// still nearly full with every file in it once.
		_SortKnownFiles();
		if (fKnownFileCount >= fKnownFileCapacity - fKnownFileCapacity / 4) {
			int32 capacity = fKnownFileCapacity == 0
				? 1024 : fKnownFileCapacity * 2;
			known_file* files = (known_file*)realloc(fKnownFiles,
				capacity * sizeof(known_file));
			if (files == NULL) {
				// Nobody would notice if no folder leads to this one.
				FATAL(("check: no memory to remember node %" B_PRIdINO "\n",
					id));
				fKnownFilesComplete = false;
				fIncompleteCount++;
				return;
			}
			fKnownFiles = files;
			fKnownFileCapacity = capacity;
		}
	}

	char name[B_FILE_NAME_LENGTH];
	if (inode == NULL || inode->GetName(name, sizeof(name)) != B_OK)
		name[0] = '\0';

	known_file& file = fKnownFiles[fKnownFileCount++];
	file.id = id;
	file.parent = inode != NULL ? inode->ParentID() : -1;
	file.hash = _HashName(name);
	fKnownFilesSorted = false;
}


/*!	Sorts the list of known files, and leaves every file in it once. */
void
CheckVisitor::_SortKnownFiles()
{
	if (fKnownFilesSorted || fKnownFileCount == 0)
		return;

	qsort(fKnownFiles, fKnownFileCount, sizeof(known_file),
		&_CompareKnownFiles);

	int32 count = 1;
	for (int32 i = 1; i < fKnownFileCount; i++) {
		if (_CompareKnownFiles(&fKnownFiles[i], &fKnownFiles[count - 1]) != 0)
			fKnownFiles[count++] = fKnownFiles[i];
	}
	fKnownFileCount = count;
	fKnownFilesSorted = true;
}


/*!	Called when the walk through all folders is done. Looks for the next file
	or folder that an index leads to, but no folder: the walk did not mark its
	inode in the check bitmap. It may be cached, as the index check loaded it,
	so its blocks must not be freed. It is kept and reported like a folder
	that could not be opened.
	An index entry whose node is deleted, or whose block holds something else,
	keeps nothing: _CheckIndexEntries() does not note it, and a block that
	belongs to another file is marked.
*/
void
CheckVisitor::_FindLostFile()
{
	if (fNextKnownFile == 0) {
		// When the walk missed something, a folder that was not seen may
		// lead to the file. Nothing is freed then in any case.
		if (fIncompleteCount > 0)
			fNextKnownFile = fKnownFileCount;
		else
			_SortKnownFiles();
	}

	while (fNextKnownFile < fKnownFileCount) {
		ino_t id = fKnownFiles[fNextKnownFile++].id;
		if (_CheckBitmapIsUsedAt(id))
			continue;

		unread_folder report;
		report.id = id;
		report.mode = 0;
		report.errors = BFS_ENTRY_KEPT;
		strcpy(report.name, "(node has no name)");

		Vnode vnode(GetVolume(), id);
		Inode* inode;
		status_t status = vnode.Get(&inode);
		if (status == B_OK) {
			// removed since, for its wrong type
			if (inode->IsDeleted())
				continue;

			report.mode = inode->Mode();
			char name[B_FILE_NAME_LENGTH];
			if (inode->GetName(name, sizeof(name)) == B_OK)
				strlcpy(report.name, name, sizeof(report.name));
		} else if (r5_node_is_gone(status))
			continue;

		FATAL(("check: node %" B_PRIdINO " (\"%s\") is in an index, but in no "
			"folder: its blocks are kept\n", id, report.name));
		fIncompleteCount++;
		if (fUnreadFolders.Push(report) == B_OK)
			return;
		// No memory for the report: the run still counts as incomplete.
	}
}


/*static*/ uint32
CheckVisitor::_HashName(const char* name)
{
	// FNV-1a. Two names with one hash only keep an entry that could go.
	uint32 hash = 2166136261U;
	while (*name != '\0')
		hash = (hash ^ (uint8)*name++) * 16777619U;
	return hash;
}


/*static*/ int
CheckVisitor::_CompareKnownFiles(const void* _a, const void* _b)
{
	const known_file* a = (const known_file*)_a;
	const known_file* b = (const known_file*)_b;
	if (a->parent != b->parent)
		return a->parent < b->parent ? -1 : 1;
	if (a->hash != b->hash)
		return a->hash < b->hash ? -1 : 1;
	if (a->id != b->id)
		return a->id < b->id ? -1 : 1;
	return 0;
}


/*!	Notes that \a inode was visited, but that something it leads to was not:
	the check bitmap lacks blocks that are in use, and must not be written.
*/
void
CheckVisitor::_WalkIncomplete(Inode* inode, const char* reason)
{
	FATAL(("check: not all of node %" B_PRIdINO " could be visited: %s\n",
		inode->ID(), reason));
	fIncompleteCount++;
}
// SPDX-SnippetEnd


status_t
CheckVisitor::_RemoveInvalidNode(Inode* parent, BPlusTree* tree,
	Inode* inode, const char* name)
{
	// It's safe to start a transaction, because Inode::Remove()
	// won't touch the block bitmap (which we hold the lock for)
	// if we set the INODE_DONT_FREE_SPACE flag - since we fix
	// the bitmap anyway.
	Transaction transaction(GetVolume(), parent->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// WriteLockInTransaction() panics without a running transaction.
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	const int32 foundBefore = GetVolume()->DamagedIndicesFound();
	off_t id = -1;
	// SPDX-SnippetEnd
	status_t status;

	if (inode != NULL) {
		inode->Node().flags |= HOST_ENDIAN_TO_BFS_INT32(INODE_DONT_FREE_SPACE);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status = parent->Remove(transaction, name, &id, false, true);
		// SPDX-SnippetEnd
	} else {
		parent->WriteLockInTransaction(transaction);

		// does the file even exist?
		status = tree->Find((uint8*)name, (uint16)strlen(name), &id);
		if (status == B_OK)
			status = tree->Remove(transaction, name, id);
	}

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (status != B_OK && foundBefore != GetVolume()->DamagedIndicesFound()) {
		// A damaged index is left alone from now on: it goes without that one.
		transaction.Abort();
		return _RemoveInvalidNode(parent, tree, inode, name);
	}
	if (status == B_OK)
		status = transaction.Done();
	if (status == B_OK) {
		entry_cache_remove(GetVolume()->ID(), parent->ID(), name);
		// Another index may get this place.
		if (parent->BlockRun() == GetVolume()->Indices())
			GetVolume()->RemoveDamagedIndex(id);
	}
	// SPDX-SnippetEnd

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

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (fSharedFound != NULL) {
		if (_IsShared(start, end))
			*fSharedFound = true;
		return B_OK;
	}
	// SPDX-SnippetEnd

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
				// SPDX-SnippetBegin
				// SPDX-License-Identifier: MIT
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				_NoteSharedBlocks(firstSet, block);
				// SPDX-SnippetEnd
				firstSet = -1;
			}
			_SetCheckBitmapAt(block);
		}
	}
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (firstSet != -1)
		_NoteSharedBlocks(firstSet, end);
	// SPDX-SnippetEnd

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Notes that more than one node uses the blocks up to, but not \a end. */
void
CheckVisitor::_NoteSharedBlocks(off_t first, off_t end)
{
	shared_blocks blocks;
	blocks.first = first;
	blocks.end = end;
	if (fSharedBlocks.Push(blocks) != B_OK)
		fSharedBlocksComplete = false;
}


bool
CheckVisitor::_IsShared(off_t first, off_t end)
{
	for (int32 i = 0; i < fSharedBlocks.CountItems(); i++) {
		const shared_blocks& blocks = fSharedBlocks.Array()[i];
		if (blocks.first < end && first < blocks.end)
			return true;
	}
	return false;
}


/*!	Whether the index \a inode can be written: every part of its tree has a
	place, and nothing else uses one of its blocks (B_NOT_ALLOWED), also those
	that it only keeps for later.
*/
status_t
CheckVisitor::_CheckIndexBlocks(Inode* inode)
{
	if (!fSharedBlocksComplete)
		return B_NO_MEMORY;

	bool shared = false;
	const check_control previous = Control();
	fSharedFound = &shared;
	status_t status = _CheckInodeBlocks(inode, NULL);
	fSharedFound = NULL;
	Control() = previous;
	if (status != B_OK)
		return status;
	if (shared)
		return B_NOT_ALLOWED;

	for (off_t offset = 0; offset < inode->Size();) {
		block_run run;
		off_t runOffset;
		status = inode->FindBlockRun(offset, run, runOffset);
		if (status != B_OK)
			return status;
		if (run.IsZero())
			return B_BAD_DATA;
		offset = runOffset
			+ ((off_t)run.Length() << GetVolume()->BlockShift());
	}
	return B_OK;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Empties the indices that are to be made again. One for which that fails is
	left alone, and the others go on.
*/
status_t
CheckVisitor::_PrepareIndices()
{
	int32 count = 0;

	for (int32 i = 0; i < Indices().CountItems(); i++) {
		check_index* index = Indices().Array()[i];
		status_t status = _PrepareIndex(index);
		if (status == B_OK)
			count++;
		else
			_LeaveIndex(index, status);
	}

	return count == 0 ? B_ENTRY_NOT_FOUND : B_OK;
}


status_t
CheckVisitor::_PrepareIndex(check_index* index)
{
	// First without writing anything. The damage may well be the contents of a
	// file, which must not be written over.
	Inode* unusable;
	status_t status = r5_open_index_inode(GetVolume(),
		GetVolume()->ToVnode(index->run), index->name, &unusable);
	if (status != B_OK)
		return status;

	status = _CheckIndexBlocks(unusable);
	if (status == B_OK && index->unusable)
		status = r5_reset_index_tree(unusable);
	delete unusable;
	if (status != B_OK)
		return status;

	const ino_t id = GetVolume()->ToVnode(index->run);
	if (index->unusable) {
		// It has a valid header now, only without the magic number.
		GetVolume()->RemoveDamagedIndex(id);
	}
	Vnode vnode(GetVolume(), id);
	Inode* inode;
	status = vnode.Get(&inode);
	if (status != B_OK)
		return status;
	if (inode->Tree() == NULL)
		return B_BAD_DATA;

	if (index->unusable || _FindIndexCheck(index->name) == NULL) {
		// This tells which key a file has in it. (Index::SetTo() does not try to
		// open it when that failed a moment ago.)
		GetVolume()->DamagedIndexOpened(id);
		status = _OpenIndexCheck(index->name);
		if (status != B_OK)
			return status;
		index_check* check = _FindIndexCheck(index->name);
		if (check == NULL)
			return B_ERROR;
		check->broken = true;
	}

	status = inode->Tree()->MakeEmpty();
	if (status != B_OK)
		return status;

	// From here on every change belongs in it again.
	GetVolume()->RemoveDamagedIndex(id);
	index->inode = inode;
	vnode.Keep();
	return B_OK;
}


/*!	This run does not make \a index again, or not to its end. */
void
CheckVisitor::_LeaveIndex(check_index* index, status_t reason)
{
	FATAL(("index \"%s\" is not repaired: %s\n", index->name,
		reason == B_NOT_ALLOWED ? "something else uses its blocks, too"
			: strerror(reason)));
	fRepairFailed = true;
	// Files are missing from it, or it may not be written at all.
	GetVolume()->AddDamagedIndex(GetVolume()->ToVnode(index->run), index->name,
		reason, index->unusable && index->inode == NULL);

	if (index->inode != NULL) {
		// (without memory for the call above, its header still tells it)
		index->inode->Tree()->RebuildStopped();
		put_vnode(GetVolume()->FSVolume(),
			GetVolume()->ToVnode(index->inode->BlockRun()));
		index->inode = NULL;
	}
}


/*!	The walk has seen all files: the indices that got every one are whole. */
void
CheckVisitor::_IndicesDone()
{
	for (int32 i = 0; i < Indices().CountItems(); i++) {
		check_index* index = Indices().Array()[i];
		if (index->inode == NULL)
			continue;

		// The others stay damaged on the disk, for the next run.
		status_t status = fIndicesFilled
			? index->inode->Tree()->RebuildDone() : B_CANCELED;
		if (status != B_OK)
			_LeaveIndex(index, status);
		else
			index->done = true;
	}
}
// SPDX-SnippetEnd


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


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Adds \a inode to all of the indices, in one transaction. An index that
	refuses it is left out from then on.
*/
status_t
CheckVisitor::_AddInodeToIndices(Inode* inode)
{
	while (true) {
		fRefused = NULL;
		status_t status = _AddInodeToIndex(inode);
		if (fRefused == NULL)
			return status;

		// so that a person can replace the file when it can never be read
		char name[B_FILE_NAME_LENGTH];
		if (inode->GetName(name, sizeof(name)) != B_OK)
			strlcpy(name, "?", sizeof(name));
		FATAL(("inode %" B_PRIdINO " (\"%s\") could not be put in the index "
			"\"%s\"\n", inode->ID(), name, fRefused->name));

		// (what the others got was taken back with it)
		_LeaveIndex(fRefused, status);
	}
}
// SPDX-SnippetEnd


status_t
CheckVisitor::_AddInodeToIndex(Inode* inode)
{
	Transaction transaction(GetVolume(), inode->BlockNumber());
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	// SPDX-SnippetEnd

	for (int32 i = 0; i < Indices().CountItems(); i++) {
		check_index* index = Indices().Array()[i];
		if (index->inode == NULL)
			continue;

		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		fRefused = index;
		// SPDX-SnippetEnd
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
			status = _IndexKeyOf(check, inode, key, &keyLength);
			if (status == B_ENTRY_NOT_FOUND)
				continue;
			if (status == B_OK)
				status = tree->Insert(transaction, key, keyLength, inode->ID());
			// Without this file the index is not whole.
			if (status != B_OK)
				return status;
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
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (inode->InSizeIndex()) {
				status = tree->Insert(transaction, inode->OldSize(),
					inode->ID());
			}
			// SPDX-SnippetEnd
		} else {
			uint8 key[MAX_INDEX_KEY_LENGTH];
			size_t keyLength = sizeof(key);
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			const status_t readStatus = inode->ReadAttribute(index->name,
				B_ANY_TYPE, 0, key, &keyLength);
			if (readStatus == B_OK) {
				status = tree->Insert(transaction, key, keyLength, inode->ID());
			} else if (readStatus != B_ENTRY_NOT_FOUND)
				status = readStatus;
			// SPDX-SnippetEnd
		}

		if (status != B_OK)
			return status;
	}
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fRefused = NULL;
	// SPDX-SnippetEnd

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
	CachedNode cached;
	while (iterator.GetNextEntry(cached, name, &length, sizeof(name), &id)
			== B_OK) {
		if (!strcmp(name, ".") || !strcmp(name, ".."))
			continue;

		status_t status = _OpenIndexCheck(name);
		if (status != B_OK)
			return status;
	}

	return B_OK;
}


/*!	Prepares the comparison of index \a name with the files. An index that cannot
	be opened is left out.
*/
status_t
CheckVisitor::_OpenIndexCheck(const char* name)
{
	index_check* check = new(std::nothrow) index_check(GetVolume());
	if (check == NULL)
		return B_NO_MEMORY;

	strlcpy(check->name, name, sizeof(check->name));
	const status_t status = check->index.SetTo(check->name);
	if (r5_error_passes(status)) {
		// The check would say nothing about this index.
		delete check;
		return status;
	}
	if (status != B_OK || check->index.Node()->Tree() == NULL) {
		// A broken index is the business of the B+tree check.
		delete check;
		return B_OK;
	}
	check->keySize = check->index.KeySize();
	check->type = check->index.Type();
	check->attribute = strcmp(check->name, "name") != 0
		&& strcmp(check->name, "size") != 0
		&& strcmp(check->name, "last_modified") != 0;

	if (fIndexChecks.Push(check) != B_OK) {
		delete check;
		return B_NO_MEMORY;
	}

	return B_OK;
}


void
CheckVisitor::_CloseIndexChecks()
{
	index_check* check;
	while (fIndexChecks.Pop(&check))
		delete check;

	ino_t id;
	while (fSmallDataRepaired.Pop(&id))
		;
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


/*!	The key \a inode has in the index of \a check, as Index::InsertName(),
	InsertSize(), InsertLastModified() and Inode::WriteAttribute() write it.
	Returns B_ENTRY_NOT_FOUND when the node does not belong in that index, and
	another error when that cannot be told.
	For an attribute this is the first MAX_INDEX_KEY_LENGTH bytes of its
	data. Before #6340 Inode::WriteAttribute() only indexed a write at
	position 0, so on an older volume an attribute can hold other bytes than
	its key: _ReplaceChangedEntries() puts that right.
*/
status_t
CheckVisitor::_IndexKeyOf(index_check* check, Inode* inode, uint8* key,
	uint16* _keyLength)
{
	// An index of another type has none of them (Index::Update()).
	if (!check->index.HasRightType())
		return B_ENTRY_NOT_FOUND;

	if (!strcmp(check->name, "name")) {
		if (!inode->InNameIndex()
			|| inode->BlockRun() == GetVolume()->Root())
			return B_ENTRY_NOT_FOUND;

		char name[B_FILE_NAME_LENGTH];
		status_t status = inode->GetName(name, sizeof(name));
		if (status != B_OK)
			return status;
		if (name[0] == '\0')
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
	status_t status = inode->ReadAttribute(check->name, B_ANY_TYPE, 0, key,
		&length);
	if (status != B_OK)
		return status;
	if (length == 0 || (check->keySize != 0 && length < check->keySize))
		return B_ENTRY_NOT_FOUND;
	// A number that was made longer later (a write past its first bytes)
	// is in the index with its first keySize bytes.
	if (check->keySize != 0)
		length = check->keySize;

	*_keyLength = length;
	return B_OK;
}


/*!	Whether this check may write: only with the repair flags, and never on a
	read-only volume.
*/
bool
CheckVisitor::_RepairAllowed()
{
	return (Control().flags & BFS_FIX_BPLUSTREES) != 0
		&& !GetVolume()->IsReadOnly();
}


static int
compare_ids(const void* a, const void* b)
{
	ino_t first = *(const ino_t*)a;
	ino_t second = *(const ino_t*)b;
	return first < second ? -1 : (first > second ? 1 : 0);
}


/*!	Adds \a id to the sorted ID list of \a check, once. Without a complete
	list there is nothing to add to.
*/
static status_t
r5_add_id(index_check* check, ino_t id)
{
	if (!check->idsComplete)
		return B_OK;

	int32 at = 0;
	for (int32 last = check->idCount; at < last;) {
		int32 middle = (at + last) / 2;
		if (check->ids[middle] < id)
			at = middle + 1;
		else
			last = middle;
	}
	if (at < check->idCount && check->ids[at] == id)
		return B_OK;

	if (check->idCount == check->idCapacity) {
		int32 capacity = check->idCapacity == 0 ? 1024 : check->idCapacity * 2;
		ino_t* ids = (ino_t*)realloc(check->ids, capacity * sizeof(ino_t));
		if (ids == NULL)
			return B_NO_MEMORY;
		check->ids = ids;
		check->idCapacity = capacity;
	}
	memmove(&check->ids[at + 1], &check->ids[at],
		(check->idCount - at) * sizeof(ino_t));
	check->ids[at] = id;
	check->idCount++;
	return B_OK;
}


/*!	Adds \a id at the end of a list that grows by doubling. */
static bool
r5_append_id(ino_t*& list, int32& count, int32& capacity, ino_t id)
{
	if (count == capacity) {
		int32 newCapacity = capacity == 0 ? 1024 : capacity * 2;
		ino_t* newList = (ino_t*)realloc(list, newCapacity * sizeof(ino_t));
		if (newList == NULL)
			return false;
		list = newList;
		capacity = newCapacity;
	}
	list[count++] = id;
	return true;
}


/*!	The inode of index \a id by itself, without its vnode. Its tree may be
	unusable. When the inode is damaged, too, this fails with B_BAD_DATA.
*/
status_t
r5_open_index_inode(Volume* volume, ino_t id, const char* name, Inode** _inode)
{
	if (id < volume->ToBlock(volume->Log()) + volume->Log().Length()
		|| id >= volume->NumBlocks()) {
		return B_BAD_DATA;
	}

	CachedBlock cached(volume);
	status_t status = cached.SetTo(id);
	if (status != B_OK)
		return status;

	const bfs_inode* node = (const bfs_inode*)cached.Block();
	const uint32 type = node->Mode() & (S_STR_INDEX | S_INT_INDEX | S_UINT_INDEX
		| S_LONG_LONG_INDEX | S_ULONG_LONG_INDEX | S_FLOAT_INDEX
		| S_DOUBLE_INDEX);
	const off_t size = node->data.Size();
	if (node->InitCheck(volume, id) != B_OK
		|| volume->ToBlock(node->inode_num) != id || !is_index(node->Mode())
		|| type == 0 || (type & (type - 1)) != 0
		|| size < 2 * BPLUSTREE_NODE_SIZE || size % BPLUSTREE_NODE_SIZE != 0) {
		return B_BAD_DATA;
	}

	// The type of these is known.
	if ((!strcmp(name, "name") && type != S_STR_INDEX)
		|| ((!strcmp(name, "size") || !strcmp(name, "last_modified"))
			&& type != S_LONG_LONG_INDEX)) {
		return B_BAD_DATA;
	}

	*_inode = new(std::nothrow) Inode(volume, id);
	return *_inode != NULL ? B_OK : B_NO_MEMORY;
}


/*!	Whether the index has a header that is fine, but for another type than its
	inode says.
*/
static bool
r5_has_other_type(Inode* inode)
{
	Volume* volume = inode->GetVolume();
	block_run run;
	off_t runOffset;
	if (inode->FindBlockRun(0, run, runOffset) != B_OK)
		return false;

	CachedBlock cached(volume);
	if (cached.SetTo(volume->ToBlock(run)) != B_OK)
		return false;

	const bplustree_header* header = (const bplustree_header*)cached.Block();
	return header->IsValid() && header->MaximumSize() == inode->Size()
		&& header->DataType() <= BPLUSTREE_DOUBLE_TYPE
		&& (int32)header->DataType() != BPlusTree::ModeToKeyType(inode->Mode());
}


/*!	Gives an index a new header and a root node without keys, so that its tree
	can be opened again (BPlusTree::IsLeftAlone()). BPlusTree::MakeEmpty() does
	the rest.
*/
static status_t
r5_reset_index_tree(Inode* inode)
{
	Volume* volume = inode->GetVolume();
	Transaction transaction(volume, inode->BlockNumber());
	if (!transaction.IsStarted())
		return B_NO_MEMORY;

	for (off_t offset = 0; offset <= BPLUSTREE_NODE_SIZE;
			offset += BPLUSTREE_NODE_SIZE) {
		block_run run;
		off_t runOffset;
		status_t status = inode->FindBlockRun(offset, run, runOffset);
		if (status != B_OK)
			return status;

		const off_t inRun = offset - runOffset;
		CachedBlock cached(volume);
		status = cached.SetToWritable(transaction,
			volume->ToBlock(run) + (inRun >> volume->BlockShift()));
		if (status != B_OK)
			return status;

		uint8* node = cached.WritableBlock() + inRun % volume->BlockSize();
		memset(node, 0, BPLUSTREE_NODE_SIZE);
		if (offset > 0) {
			((bplustree_node*)node)->Initialize();
			continue;
		}

		BPlusTree::FillHeader((bplustree_header*)node, inode);
	}

	return transaction.Done();
}


/*!	Whether a failed get_vnode() means that no node is at that place:
	bfs_get_vnode() returns B_ERROR for a place outside the volume, the
	inode checks B_BAD_DATA, B_BAD_VALUE or B_NOT_ALLOWED (deleted).
	Anything else (B_BUSY, B_NO_MEMORY, B_IO_ERROR) may pass.
*/
static bool
r5_node_is_gone(status_t status)
{
	return status == B_ERROR || status == B_BAD_DATA || status == B_BAD_VALUE
		|| status == B_NOT_ALLOWED || status == B_ENTRY_NOT_FOUND;
}


/*!	A stale index entry, kept to be removed once the walk is over. */
struct stale_entry {
	uint8	key[MAX_INDEX_KEY_LENGTH + 1];
	uint16	length;
	ino_t	id;
};

static const int32 kMaxStaleEntries = 256;
static const int32 kMaxChangedEntries = 4096;


/*!	Notes an entry for _ReplaceChangedEntries(). The caller counts them, and
	sees when there was no room.
*/
static void
r5_add_changed_entry(index_check* check, const uint8* key, uint16 length,
	ino_t id)
{
	if (check->changedCount == kMaxChangedEntries)
		return;
	if (check->changedCount == check->changedCapacity) {
		const int32 capacity = check->changedCapacity == 0
			? 64 : check->changedCapacity * 2;
		stale_entry* changed = (stale_entry*)realloc(check->changed,
			capacity * sizeof(stale_entry));
		if (changed == NULL)
			return;
		check->changed = changed;
		check->changedCapacity = capacity;
	}
	stale_entry& entry = check->changed[check->changedCount++];
	memcpy(entry.key, key, length);
	entry.length = length;
	entry.id = id;
}


/*!	Walks the index once. Every entry must name a node that is there, is not
	deleted, and has the entry's key (_IndexKeyOf()). An entry that does not is
	reported; with repair it is removed in a transaction of its own, so a crash
	leaves the index as it was or one entry shorter, never empty. That is the
	"inode is already deleted" a query runs into (Haiku #19746). The IDs of
	the matching entries are kept for _CheckIndexMembership().
	An entry with another value of an attribute stays for now: nothing would
	find that the node is missing after a crash. _ReplaceChangedEntries() puts
	the right one in its place.
	\a _again is true when more stale entries were found than one walk
	removes; the caller walks again.
*/
status_t
CheckVisitor::_CheckIndexEntries(index_check* check, Inode* indexInode,
	bool* _again)
{
	*_again = false;
	BPlusTree* tree = indexInode->Tree();
	if (tree == NULL)
		return B_OK;

	stale_entry* stale = (stale_entry*)malloc(
		sizeof(stale_entry) * kMaxStaleEntries);
	if (stale == NULL)
		return B_NO_MEMORY;
	MemoryDeleter staleDeleter(stale);
	int32 staleListed = 0;
	uint64 staleCount = 0;

	check->idCount = 0;
	check->idsComplete = true;
	check->changedCount = 0;
	uint64 changedCount = 0;
	bool uncertain = false;

	// The name index holds every file and folder, whether or not a folder
	// still leads there (_MayRemoveEntry()). The other indices add to the
	// same list, for a file that is missing from the name index
	// (_FindLostFile()).
	const bool isNameIndex = strcmp(check->name, "name") == 0;
	if (isNameIndex)
		fKnownFilesComplete = true;

	const bool repair = _RepairAllowed();
	{
		TreeIterator iterator(tree);
		uint8 key[MAX_INDEX_KEY_LENGTH + 1];
		uint16 keyLength = 0;
		off_t id;
		uint16 duplicate;

		while (true) {
			uint16 length;
			status_t status;
			{
				// (not kept: the index can be repaired below)
				CachedNode cached;
				status = iterator.GetNextEntry(cached, key, &length,
					sizeof(key), &id, &duplicate);
			}
			if (status == B_ENTRY_NOT_FOUND)
				break;
			if (status != B_OK) {
				// The tree checked as valid, yet cannot be walked: leave it
				// to the next check, and do not look files up in it.
				FATAL(("index \"%s\" cannot be walked: %s\n", check->name,
					strerror(status)));
				check->broken = true;
				if (isNameIndex)
					fKnownFilesComplete = false;
				if (repair)
					fRepairFailed = true;
				return B_OK;
			}
			// For the second and later duplicates, the key stays the one of
			// the first.
			if (duplicate < 2)
				keyLength = length;

			Vnode vnode(GetVolume(), id);
			Inode* inode;
			bool valid = false;
			bool hasOtherValue = false;
			status_t getStatus = vnode.Get(&inode);
			if (getStatus != B_OK && !r5_node_is_gone(getStatus)) {
				// Busy, out of memory, a read error: the node may well be
				// there. Nothing is removed from this index in this run.
				INFORM(("index \"%s\": node %" B_PRIdOFF " could not be "
					"loaded: %s\n", check->name, id, strerror(getStatus)));
				uncertain = true;
				check->idsComplete = false;
				_AddKnownFile(id, NULL);
				if (isNameIndex)
					fKnownFilesComplete = false;
				continue;
			}
			if (getStatus == B_OK) {
				if (inode->IsDeleted() && check->attribute) {
					// Inode::Remove() takes a node out of name, size and
					// last_modified at once; its attributes leave their
					// indices only when the last user closes it
					// (Inode::Free()). Neither stale nor a match.
					continue;
				}

				// The attributes in the inode are read below: repair them
				// first, so their index entries are judged on what stays.
				if (repair && !inode->IsDeleted()
					&& _CheckSmallData(inode, false) != B_OK) {
					check->broken = true;
					fRepairFailed = true;
					_AddKnownFile(id, NULL);
					if (isNameIndex)
						fKnownFilesComplete = false;
					return B_OK;
				}

				if (!inode->IsDeleted() && inode->IsRegularNode())
					_AddKnownFile(id, inode);

				uint8 nodeKey[MAX_INDEX_KEY_LENGTH];
				uint16 nodeKeyLength;
				if (inode->IsDeleted() || !inode->IsRegularNode()) {
					// stale
				} else {
					status = _IndexKeyOf(check, inode, nodeKey, &nodeKeyLength);
					if (status == B_OK) {
						valid = QueryParser::compareKeys(check->type, key,
							keyLength, nodeKey, nodeKeyLength) == 0;
						hasOtherValue = !valid && check->attribute;
					} else if (status != B_ENTRY_NOT_FOUND) {
						INFORM(("index \"%s\": the value of node %" B_PRIdOFF
							" could not be read: %s\n", check->name, id,
							strerror(status)));
						uncertain = true;
						continue;
					}
				}
			}

			if (valid) {
				if (check->idsComplete && check->idCount == check->idCapacity) {
					int32 capacity = check->idCapacity == 0
						? 1024 : check->idCapacity * 2;
					ino_t* ids = (ino_t*)realloc(check->ids,
						capacity * sizeof(ino_t));
					if (ids == NULL)
						check->idsComplete = false;
					else {
						check->ids = ids;
						check->idCapacity = capacity;
					}
				}
				if (check->idsComplete)
					check->ids[check->idCount++] = id;
				continue;
			}

			if (hasOtherValue) {
				changedCount++;
				if (repair)
					r5_add_changed_entry(check, key, keyLength, id);
				continue;
			}

			staleCount++;
			if (staleListed < kMaxStaleEntries) {
				memcpy(stale[staleListed].key, key, keyLength);
				stale[staleListed].length = keyLength;
				stale[staleListed].id = id;
				staleListed++;
			}
		}
	}

	if (check->idsComplete && check->idCount > 1) {
		qsort(check->ids, check->idCount, sizeof(ino_t), &compare_ids);
	} else if (!check->idsComplete) {
		// Memory ran out or a node could not be loaded (logged above).
		INFORM(("index \"%s\": not compared with the files in this run\n",
			check->name));
	}

	// A stale entry kept because of a passing error may hold a file under
	// another key: adding the right one as well would list it twice.
	if (uncertain)
		check->idsComplete = false;
	if (repair && (uncertain || !check->idsComplete))
		fRepairFailed = true;

	if (changedCount > 0) {
		FATAL(("index \"%s\": %" B_PRIu64 " entries have an old value of the "
			"attribute\n", check->name, changedCount));
		Control().errors |= BFS_INDEX_STALE_ENTRIES;
		if (repair && (uint64)check->changedCount < changedCount) {
			FATAL(("index \"%s\": not all of them are replaced in this run: run "
				"checkfs again\n", check->name));
			fRepairFailed = true;
		}
	}

	if (staleCount == 0)
		return B_OK;

	FATAL(("index \"%s\": %" B_PRIu64 " entries name a node that is gone or "
		"has another value\n", check->name, staleCount));
	Control().errors |= BFS_INDEX_STALE_ENTRIES;

	if (!repair)
		return B_OK;
	if (uncertain) {
		// Some nodes could not be loaded: an error may be passing. Report,
		// and leave the repair to the next run.
		FATAL(("index \"%s\" is not repaired in this run: not every node "
			"could be loaded\n", check->name));
		return B_OK;
	}

	int32 removed = 0;
	for (int32 i = 0; i < staleListed; i++) {
		Transaction transaction(GetVolume(), indexInode->BlockNumber());
		status_t status = B_NO_MEMORY;
		if (transaction.IsStarted()) {
			indexInode->WriteLockInTransaction(transaction);
			status = tree->Remove(transaction, stale[i].key, stale[i].length,
				stale[i].id);
		}
		if (status == B_OK)
			status = transaction.Done();
		if (status == B_OK)
			removed++;
		else {
			FATAL(("index \"%s\": could not remove the entry for %" B_PRIdINO
				": %s\n", check->name, stale[i].id, strerror(status)));
			fRepairFailed = true;
		}
	}

	// The file behind an entry that stays must not get a second one. The next
	// round, if there is one, starts the list again.
	if ((uint64)removed < staleCount)
		check->idsComplete = false;

	*_again = removed > 0 && (uint64)staleListed < staleCount;
	return B_OK;
}


/*!	A node must be in every index it belongs in, under its own key. A missing
	entry is reported and, with repair, noted for _AddMissingEntries().
	Only name, size and last_modified are looked at: an attribute that was
	written before its index was made is not in it, and that is no damage.
*/
status_t
CheckVisitor::_CheckIndexMembership(Inode* inode)
{
	for (int32 i = 0; i < fIndexChecks.CountItems(); i++) {
		index_check* check = fIndexChecks.Array()[i];
		// Only checks that exist are pushed.
		// NOLINTNEXTLINE(clang-analyzer-core.NullDereference)
		if (check->attribute || check->broken || !check->idsComplete)
			continue;

		uint8 key[MAX_INDEX_KEY_LENGTH];
		uint16 keyLength;
		status_t status = _IndexKeyOf(check, inode, key, &keyLength);
		if (status != B_OK) {
			if (status != B_ENTRY_NOT_FOUND && _RepairAllowed()) {
				FATAL(("node %" B_PRIdINO " is not compared with index \"%s\": "
					"%s\n", inode->ID(), check->name, strerror(status)));
				fRepairFailed = true;
			}
			continue;
		}

		ino_t id = inode->ID();
		if (check->idCount > 0 && bsearch(&id, check->ids, check->idCount,
				sizeof(ino_t), &compare_ids) != NULL) {
			continue;
		}

		FATAL(("node %" B_PRIdINO " is missing from index \"%s\"\n",
			inode->ID(), check->name));
		Control().errors |= BFS_INDEX_ENTRY_MISSING;

		if (!_RepairAllowed())
			continue;

		// An insert may need new blocks: it waits until the block bitmap is
		// right (_AddMissingEntries()).
		if (!r5_append_id(check->missing, check->missingCount,
				check->missingCapacity, id)) {
			INFORM(("index \"%s\": no memory to add %" B_PRIdINO "\n",
				check->name, id));
			fRepairFailed = true;
		}
	}

	return B_OK;
}


/*!	Notes that \a inode gets the name its folder has, \a treeName, once the
	walk is over. Its entry in the name index changes with it, so the
	comparison with that index must not call the file missing.
*/
void
CheckVisitor::_DeferNameFix(Inode* inode, const char* treeName)
{
	name_fix fix;
	fix.id = inode->ID();
	strlcpy(fix.name, treeName, sizeof(fix.name));
	if (fNameFixes.Push(fix) != B_OK) {
		INFORM(("node %" B_PRIdINO ": no memory to fix the name\n",
			inode->ID()));
		fRepairFailed = true;
		return;
	}

	index_check* check = _FindIndexCheck("name");
	if (inode->InNameIndex() && check != NULL && !check->broken
		&& r5_add_id(check, inode->ID()) != B_OK) {
		check->idsComplete = false;
	}
}


bool
CheckVisitor::_HasDeferredRepairs()
{
	if (!fNameFixes.IsEmpty())
		return true;

	for (int32 i = 0; i < fIndexChecks.CountItems(); i++) {
		if (fIndexChecks.Array()[i]->missingCount > 0
			|| fIndexChecks.Array()[i]->changedCount > 0)
			return true;
	}
	return false;
}


/*!	The repairs that may allocate blocks. They run after the walk, when the
	block bitmap on the disk is right and the allocator knows it. During the
	walk they could be given a block that is in use but marked as free, and
	their own new blocks would be missing from the check bitmap.
	The names come first: the entries added after them hold the new names.
*/
void
CheckVisitor::_RunDeferredRepairs()
{
	for (int32 i = 0; i < fNameFixes.CountItems(); i++) {
		const name_fix& fix = fNameFixes.Array()[i];
		status_t status = _FixName(fix);
		if (status != B_OK) {
			FATAL(("node %" B_PRIdINO ": could not set the name \"%s\": %s\n",
				fix.id, fix.name, strerror(status)));
			fRepairFailed = true;
		}
	}
	fNameFixes.MakeEmpty();

	for (int32 i = 0; i < fIndexChecks.CountItems(); i++) {
		_AddMissingEntries(fIndexChecks.Array()[i]);
		_ReplaceChangedEntries(fIndexChecks.Array()[i]);
	}
}


status_t
CheckVisitor::_FixName(const name_fix& fix)
{
	Vnode vnode(GetVolume(), fix.id);
	Inode* inode;
	status_t status = vnode.Get(&inode);
	if (status != B_OK) {
		// Removed since, for its wrong type: nothing to name any more.
		return r5_node_is_gone(status) ? B_OK : status;
	}
	if (inode->IsDeleted())
		return B_OK;

	// The name index holds the inode's own name (Index::UpdateName() on a
	// rename; a query reads that name too): it changes with it, as in
	// bfs_rename().
	char oldName[B_FILE_NAME_LENGTH];
	if (inode->GetName(oldName, sizeof(oldName)) != B_OK)
		oldName[0] = '\0';

	Transaction transaction(GetVolume(), inode->BlockNumber());
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	inode->WriteLockInTransaction(transaction);

	status = inode->SetName(transaction, fix.name);
	if (status == B_OK)
		status = inode->WriteBack(transaction);

	// A broken name index is rebuilt from the new name anyway. A volume
	// without a name index (B_BAD_INDEX) or without the old entry is no
	// error, as in bfs_rename() and Inode::Create().
	index_check* check = _FindIndexCheck("name");
	if (status == B_OK && inode->InNameIndex() && check != NULL
		&& !check->broken && !check->idsComplete) {
		// Wrong entries stayed in the index: one of them may hold this file
		// under its new name already.
		Inode* indexInode = check->index.Node();
		indexInode->WriteLockInTransaction(transaction);
		status = indexInode->Tree()->Remove(transaction,
			(const uint8*)fix.name, (uint16)strlen(fix.name), inode->ID());
		if (status == B_ENTRY_NOT_FOUND)
			status = B_OK;
	}
	if (status == B_OK && inode->InNameIndex()
		&& (check == NULL || !check->broken)) {
		Index index(GetVolume());
		status = index.UpdateName(transaction,
			oldName[0] != '\0' ? oldName : NULL, fix.name, inode, false);
		if (status == B_BAD_INDEX || status == B_ENTRY_NOT_FOUND)
			status = B_OK;
	}

	return status == B_OK ? transaction.Done() : status;
}


/*!	Adds the files _CheckIndexMembership() found missing, each in a
	transaction of its own.
*/
void
CheckVisitor::_AddMissingEntries(index_check* check)
{
	if (check->missingCount == 0 || check->broken)
		return;
	if (!check->idsComplete) {
		// Memory ran out on the way: a file whose name was fixed cannot be
		// told from one that is still missing.
		FATAL(("index \"%s\": the missing files are not added in this run\n",
			check->name));
		fRepairFailed = true;
		return;
	}

	qsort(check->missing, check->missingCount, sizeof(ino_t), &compare_ids);

	Inode* indexInode = check->index.Node();
	int32 failed = 0;
	status_t firstError = B_OK;

	for (int32 i = 0; i < check->missingCount; i++) {
		ino_t id = check->missing[i];
		// Two folders can name the same node, and a name that was fixed
		// brought its index entry along.
		if ((i > 0 && check->missing[i - 1] == id)
			|| (check->idCount > 0 && bsearch(&id, check->ids, check->idCount,
				sizeof(ino_t), &compare_ids) != NULL)) {
			continue;
		}

		Vnode vnode(GetVolume(), id);
		Inode* inode;
		status_t status = vnode.Get(&inode);
		if (status == B_OK) {
			uint8 key[MAX_INDEX_KEY_LENGTH];
			uint16 keyLength;
			if (inode->IsDeleted())
				continue;
			status = _IndexKeyOf(check, inode, key, &keyLength);
			if (status == B_ENTRY_NOT_FOUND)
				continue;

			Transaction transaction(GetVolume(), indexInode->BlockNumber());
			if (status != B_OK) {
				// (counted below)
			} else if (transaction.IsStarted()) {
				indexInode->WriteLockInTransaction(transaction);
				status = indexInode->Tree()->Insert(transaction, key,
					keyLength, id);
			} else
				status = B_NO_MEMORY;
			if (status == B_OK)
				status = transaction.Done();
		} else if (r5_node_is_gone(status)) {
			// removed since, for its wrong type
			continue;
		}

		if (status != B_OK) {
			if (failed++ == 0)
				firstError = status;
		}
	}

	if (failed > 0) {
		FATAL(("index \"%s\": %" B_PRId32 " files could not be added: %s\n",
			check->name, failed, strerror(firstError)));
		fRepairFailed = true;
	}
	check->missingCount = 0;
}


/*!	Puts the value that an attribute has now in the place of an old one, each in
	a transaction of its own: before #6340 only a write at position 0 changed
	the index, and before #6360 an error could leave the old value in it.
	A node that is in the index with the right value as well only loses the
	other entry, and so does one that lost the attribute, or went away, by
	another repair of this run.
*/
void
CheckVisitor::_ReplaceChangedEntries(index_check* check)
{
	if (check->changedCount == 0 || check->broken || !_RepairAllowed())
		return;
	if (!check->idsComplete) {
		FATAL(("index \"%s\": the old values are not replaced in this run\n",
			check->name));
		fRepairFailed = true;
		return;
	}

	Inode* indexInode = check->index.Node();
	int32 failed = 0;
	status_t firstError = B_OK;

	for (int32 i = 0; i < check->changedCount; i++) {
		const stale_entry& entry = check->changed[i];
		ino_t id = entry.id;
		const bool isIndexed = check->idCount > 0 && bsearch(&id, check->ids,
			check->idCount, sizeof(ino_t), &compare_ids) != NULL;

		uint8 key[MAX_INDEX_KEY_LENGTH];
		uint16 keyLength;
		Vnode vnode(GetVolume(), id);
		Inode* inode;
		status_t status = vnode.Get(&inode);
		if (status == B_OK) {
			// Inode::Free() only takes out the value that a deleted node has now.
			status = inode->IsDeleted() ? B_ENTRY_NOT_FOUND
				: _IndexKeyOf(check, inode, key, &keyLength);
		} else if (r5_node_is_gone(status))
			status = B_ENTRY_NOT_FOUND;
		const bool hasValue = status == B_OK;
		if (hasValue || status == B_ENTRY_NOT_FOUND) {
			Transaction transaction(GetVolume(), indexInode->BlockNumber());
			if (transaction.IsStarted()) {
				indexInode->WriteLockInTransaction(transaction);
				status = indexInode->Tree()->Remove(transaction, entry.key,
					entry.length, id);
				if (status == B_ENTRY_NOT_FOUND) {
					// The old entry is gone already.
					status = B_OK;
				}
				if (status == B_OK && hasValue && !isIndexed) {
					status = indexInode->Tree()->Insert(transaction, key,
						keyLength, id);
				}
			} else
				status = B_NO_MEMORY;
			if (status == B_OK)
				status = transaction.Done();
		}
		if (status == B_OK && hasValue && r5_add_id(check, id) != B_OK) {
			// The node could get a second entry.
			failed += check->changedCount - i - 1;
			if (failed > 0)
				firstError = B_NO_MEMORY;
			break;
		}

		if (status != B_OK && failed++ == 0)
			firstError = status;
	}

	if (failed > 0) {
		FATAL(("index \"%s\": %" B_PRId32 " old values could not be replaced: "
			"%s\n", check->name, failed, strerror(firstError)));
		fRepairFailed = true;
	}
	check->changedCount = 0;
}


/*!	Queues an index whose tree is invalid for the rebuild of the index pass,
	once, and stops comparing it with the files. Never on a read-only
	volume.
*/
status_t
CheckVisitor::_MarkIndexForRebuild(const char* name, block_run run,
	bool unusable)
{
	index_check* check = _FindIndexCheck(name);
	if (check != NULL)
		check->broken = true;

	if (GetVolume()->IsReadOnly())
		return B_OK;

	for (int32 i = 0; i < Indices().CountItems(); i++) {
		if (!strcmp(Indices().Array()[i]->name, name))
			return B_OK;
	}

	check_index* index = new(std::nothrow) check_index;
	if (index == NULL)
		return B_NO_MEMORY;

	strlcpy(index->name, name, sizeof(index->name));
	index->run = run;
	index->unusable = unusable;
	if (Indices().Push(index) != B_OK) {
		delete index;
		return B_NO_MEMORY;
	}

	return B_OK;
}


/*!	The attributes stored in the inode (small_data) form a list that ends
	with an empty item. An item whose name or data runs past the inode ends
	the list early (small_data::IsLast()): from there on nothing can be
	read, so repair clears the rest of the inode. An item whose name has no
	null byte (Inode::_AddSmallData() writes one with strcpy()) is read by
	strcmp() into its data: repair removes that item alone, with
	Inode::_RemoveSmallData(), which moves the rest up and updates open
	attribute iterators.
	With \a report false (while an index is checked) nothing is reported;
	the node's own visit reports it then.
*/
status_t
CheckVisitor::_CheckSmallData(Inode* inode, bool report)
{
	for (int32 round = 0; round < 32; round++) {
		bool found;
		{
			RecursiveLocker locker(inode->SmallDataLock());
			NodeGetter node(GetVolume());
			status_t status = node.SetTo(inode);
			if (status != B_OK)
				return status;

			small_data* item;
			int32 index;
			bool cut;
			found = _FindBadSmallData(node.Node(), &item, &index, &cut);
		}

		if (!found) {
			if (report) {
				for (int32 i = 0; i < fSmallDataRepaired.CountItems(); i++) {
					if (fSmallDataRepaired.Array()[i] == inode->ID()) {
						// repaired while an index was checked
						Control().errors |= BFS_INVALID_SMALL_DATA;
						break;
					}
				}
			}
			return B_OK;
		}

		if (round == 0 && report) {
			FATAL(("inode %" B_PRIdINO ": attributes in the inode are damaged\n",
				inode->ID()));
			Control().errors |= BFS_INVALID_SMALL_DATA;
		}

		if ((Control().flags & BFS_FIX_SMALL_DATA) == 0
			|| GetVolume()->IsReadOnly())
			return B_OK;

		// The transaction comes before the small data lock, as in
		// Inode::WriteAttribute().
		Transaction transaction(GetVolume(), inode->BlockNumber());
		if (!transaction.IsStarted())
			return B_NO_MEMORY;
		RecursiveLocker locker(inode->SmallDataLock());
		NodeGetter node(GetVolume());
		status_t status = node.SetToWritable(transaction, inode);
		if (status != B_OK)
			return status;

		bfs_inode* diskNode = node.WritableNode();
		small_data* item;
		int32 index;
		bool cut;
		if (!_FindBadSmallData(diskNode, &item, &index, &cut))
			return B_OK;

		if (cut) {
			// Open attribute iterators past this item find the end of the
			// list there (AttributeIterator::GetNext()).
			memset(item, 0,
				(uint8*)diskNode + GetVolume()->InodeSize() - (uint8*)item);
		} else {
			status = inode->RemoveDamagedSmallData(diskNode, item, index);
			if (status != B_OK)
				return status;
		}

		status = transaction.Done();
		if (status != B_OK)
			return status;

		if (!report)
			fSmallDataRepaired.Push(inode->ID());
	}

	// more damaged attributes than one run repairs
	fRepairFailed = true;
	return B_OK;
}


/*!	The first damaged attribute in the inode \a node: \a _cut is true when it
	runs past the inode (nothing after it can be read), false when only its
	name has no null byte (it can be stepped over). \a _index counts the
	items as AttributeIterator does, the name included.
*/
bool
CheckVisitor::_FindBadSmallData(const bfs_inode* node, small_data** _item,
	int32* _index, bool* _cut)
{
	const addr_t end = (addr_t)node + GetVolume()->InodeSize();

	small_data* item = const_cast<bfs_inode*>(node)->SmallDataStart();
	int32 index = 0;
	while (!item->IsLast(node)) {
		// The file name item is found by its one-byte name and its size
		// (Inode::Name()), not by strcmp(): it stays readable without the
		// null byte, and is left alone.
		bool isName = item->NameSize() == FILE_NAME_NAME_LENGTH
			&& *item->Name() == FILE_NAME_NAME;
		if (!isName && item->Name()[item->NameSize()] != '\0') {
			*_item = item;
			*_index = index;
			*_cut = false;
			return true;
		}
		item = item->Next();
		index++;
	}

	// A proper end is an empty item, or no room for one.
	if ((addr_t)item > end - sizeof(small_data) || item->NameSize() == 0)
		return false;

	*_item = item;
	*_index = index;
	*_cut = true;
	return true;
}
// SPDX-SnippetEnd
