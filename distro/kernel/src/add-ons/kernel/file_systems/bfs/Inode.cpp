/*
 * Copyright 2001-2025, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */


//! Inode access functions


#include "Debug.h"
#include "Inode.h"
#include "BPlusTree.h"
#include "Index.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef FS_SHELL
#include <file_cache.h>
#endif
// SPDX-SnippetEnd


#if BFS_TRACING && !defined(FS_SHELL) && !defined(_BOOT_MODE)
namespace BFSInodeTracing {

class Create : public AbstractTraceEntry {
public:
	Create(Inode* inode, Inode* parent, const char* name, int32 mode,
			int openMode, uint32 type)
		:
		fInode(inode),
		fID(inode->ID()),
		fParent(parent),
		fParentID(parent != NULL ? parent->ID() : 0),
		fMode(mode),
		fOpenMode(openMode),
		fType(type)
	{
		if (name != NULL)
			strlcpy(fName, name, sizeof(fName));
		else
			fName[0] = '\0';

		Initialized();
	}

	virtual void AddDump(TraceOutput& out)
	{
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2027 R5 Operating System Contributors
		out.Print("bfs:Create %" B_PRIdINO " (%p), parent %" B_PRIdINO
			" (%p), \"%s\", mode %" B_PRIx32 ", omode %x, type %" B_PRIx32, fID, fInode,
			fParentID, fParent, fName, fMode, fOpenMode, fType);
		// SPDX-SnippetEnd
	}

private:
	Inode*	fInode;
	ino_t	fID;
	Inode*	fParent;
	ino_t	fParentID;
	char	fName[32];
	int32	fMode;
	int		fOpenMode;
	uint32	fType;
};

class Remove : public AbstractTraceEntry {
public:
	Remove(Inode* inode, const char* name)
		:
		fInode(inode),
		fID(inode->ID())
	{
		strlcpy(fName, name, sizeof(fName));
		Initialized();
	}

	virtual void AddDump(TraceOutput& out)
	{
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2027 R5 Operating System Contributors
		out.Print("bfs:Remove %" B_PRIdINO " (%p), \"%s\"", fID, fInode, fName);
		// SPDX-SnippetEnd
	}

private:
	Inode*	fInode;
	ino_t	fID;
	char	fName[32];
};

class Action : public AbstractTraceEntry {
public:
	Action(const char* action, Inode* inode)
		:
		fInode(inode),
		fID(inode->ID())
	{
		strlcpy(fAction, action, sizeof(fAction));
		Initialized();
	}

	virtual void AddDump(TraceOutput& out)
	{
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2027 R5 Operating System Contributors
		out.Print("bfs:%s %" B_PRIdINO " (%p)\n", fAction, fID, fInode);
		// SPDX-SnippetEnd
	}

private:
	Inode*	fInode;
	ino_t	fID;
	char	fAction[16];
};

class Resize : public AbstractTraceEntry {
public:
	Resize(Inode* inode, off_t oldSize, off_t newSize, bool trim)
		:
		fInode(inode),
		fID(inode->ID()),
		fOldSize(oldSize),
		fNewSize(newSize),
		fTrim(trim)
	{
		Initialized();
	}

	virtual void AddDump(TraceOutput& out)
	{
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2027 R5 Operating System Contributors
		out.Print("bfs:%s %" B_PRIdINO " (%p), %" B_PRIdOFF " -> %" B_PRIdOFF,
			fTrim ? "Trim" : "Resize", fID, fInode, fOldSize, fNewSize);
		// SPDX-SnippetEnd
	}

private:
	Inode*	fInode;
	ino_t	fID;
	off_t	fOldSize;
	off_t	fNewSize;
	bool	fTrim;
};

}	// namespace BFSInodeTracing

#	define T(x) new(std::nothrow) BFSInodeTracing::x;
#else
#	define T(x) ;
#endif


/*!	A helper class used by Inode::Create() to keep track of the belongings
	of an inode creation in progress.
	This class will make sure everything is cleaned up properly.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether a change of an index can be there in part: the old key is gone
	without the new one, or a node of the tree was split and its parent does not
	know. That may not be written. (Without the index nothing was changed,
	and when the old key was not in it, neither.)
*/
static inline bool
is_index_incomplete(status_t status)
{
	return status != B_OK && status != B_BAD_INDEX
		&& status != B_ENTRY_NOT_FOUND;
}


/*!	Puts \a inode in the indices of all files, or takes it out of them, under
	\a name. The live queries are for the caller, when all of it worked: see
	tell_live_queries().
*/
static status_t
update_main_indices(Transaction& transaction, Inode* inode, const char* name,
	bool add)
{
	Index index(inode->GetVolume());
	status_t status = B_OK;
	if (inode->InNameIndex()) {
		status = index.UpdateName(transaction, add ? NULL : name,
			add ? name : NULL, inode, false);
	}
	if (!is_index_incomplete(status) && inode->InSizeIndex()) {
		status = add ? index.InsertSize(transaction, inode, false)
			: index.RemoveSize(transaction, inode, false);
	}
	if (!is_index_incomplete(status) && inode->InLastModifiedIndex()) {
		status = add ? index.InsertLastModified(transaction, inode, false)
			: index.RemoveLastModified(transaction, inode, false);
	}
	return is_index_incomplete(status) ? status : B_OK;
}


static void
tell_live_queries(Inode* inode, const char* name, bool add)
{
	Volume* volume = inode->GetVolume();
	if (inode->InNameIndex()) {
		const size_t length = strlen(name);
		volume->UpdateLiveQueries(inode, "name", B_STRING_TYPE,
			add ? NULL : (const uint8*)name, add ? 0 : length,
			add ? (const uint8*)name : NULL, add ? length : 0);
	}
	if (inode->InSizeIndex()) {
		const off_t size = add ? inode->IndexSize() : inode->OldSize();
		volume->UpdateLiveQueries(inode, "size", B_INT64_TYPE,
			add ? NULL : (const uint8*)&size, add ? 0 : sizeof(size),
			add ? (const uint8*)&size : NULL, add ? sizeof(size) : 0);
	}
	if (inode->InLastModifiedIndex()) {
		const off_t date = add ? inode->LastModified()
			: inode->OldLastModified();
		volume->UpdateLiveQueries(inode, "last_modified", B_INT64_TYPE,
			add ? NULL : (const uint8*)&date, add ? 0 : sizeof(date),
			add ? (const uint8*)&date : NULL, add ? sizeof(date) : 0);
	}
}
// SPDX-SnippetEnd


class InodeAllocator {
public:
							InodeAllocator(Transaction& transaction);
							~InodeAllocator();

			status_t		New(block_run* parentRun, mode_t mode, uint32 flags,
								block_run& run, fs_vnode_ops* vnodeOps,
								Inode** _inode);
			status_t		CreateTree();
			status_t		Keep(fs_vnode_ops* vnodeOps, uint32 publishFlags);

private:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		_AllocateRun(block_run* parentRun, mode_t mode);
			// SPDX-SnippetEnd
			Transaction*	fTransaction;
			block_run		fRun;
			Inode*			fInode;
};


/*! Circular buffer storing block runs, which can be read from disk in
	chunks at a time. Used in MoveStream().
*/
class BlockRunBuffer {
public:
								BlockRunBuffer(Volume* volume,
									bool useBlockCache);
								~BlockRunBuffer();

			const uint8*		GetBlocks(off_t blocksRequested,
									off_t& blocksWritten);
			void				PutRun(block_run run);
			off_t				NumBlocks() const { return fNumBlocks; }
			bool				IsEmpty() const { return fNumBlocks == 0; }
			bool				IsFull() const;

			void				Reset();

			status_t			AllocateBuffers();

private:
			Volume*				fVolume;
			bool				fUseBlockCache;

			// fields to manage the circular buffer of block_run's
			block_run*			fBuffer;
	static const int32			kSize = 512;
									// 512 * sizeof(block_run) == 4 kB

			int32				fHead;
			int32				fTail;

			uint16				fOffset;
			off_t				fNumBlocks;

			// buffer to store block data as we write it to disk
			uint8*				fDataBuffer;
	static const int32			kDataBufferSize = 32 * 1024;
									// == 32 kB
};


InodeAllocator::InodeAllocator(Transaction& transaction)
	:
	fTransaction(&transaction),
	fInode(NULL)
{
}


InodeAllocator::~InodeAllocator()
{
	if (fTransaction != NULL) {
		Volume* volume = fTransaction->GetVolume();

		if (fInode != NULL) {
			fInode->Node().flags &= ~HOST_ENDIAN_TO_BFS_INT32(INODE_IN_USE);
				// this unblocks any pending bfs_read_vnode() calls
			fInode->Free(*fTransaction);

			if (fInode->fTree != NULL)
				fTransaction->RemoveListener(fInode->fTree);
			fTransaction->RemoveListener(fInode);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A volume that is still being made is not mounted: the VFS knows
			// neither the volume nor this inode, see New()
			if (!volume->IsInitializing())
				remove_vnode(volume->FSVolume(), fInode->ID());
			// SPDX-SnippetEnd
		} else
			volume->Free(*fTransaction, fRun);
	}

	delete fInode;
}


status_t
InodeAllocator::New(block_run* parentRun, mode_t mode, uint32 publishFlags,
	block_run& run, fs_vnode_ops* vnodeOps, Inode** _inode)
{
	Volume* volume = fTransaction->GetVolume();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = _AllocateRun(parentRun, mode);
	// SPDX-SnippetEnd
	if (status < B_OK) {
		// don't free the space in the destructor, because
		// the allocation failed
		fTransaction = NULL;
		RETURN_ERROR(status);
	}

	run = fRun;
	fInode = new(std::nothrow) Inode(volume, *fTransaction,
		volume->ToVnode(run), mode, run);
	if (fInode == NULL)
		RETURN_ERROR(B_NO_MEMORY);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = fInode->InitCheckRead();
	if (status != B_OK) {
		delete fInode;
		fInode = NULL;
		RETURN_ERROR(status);
	}
	// SPDX-SnippetEnd

	if (!volume->IsInitializing()
		&& (publishFlags & BFS_DO_NOT_PUBLISH_VNODE) == 0) {
		status = new_vnode(volume->FSVolume(), fInode->ID(), fInode,
			vnodeOps != NULL ? vnodeOps : &gBFSVnodeOps);
		if (status < B_OK) {
			delete fInode;
			fInode = NULL;
			RETURN_ERROR(status);
		}
	}

	fInode->WriteLockInTransaction(*fTransaction);
	*_inode = fInode;
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Allocates the block of the new inode. It may not be the one of an inode that
	still has a vnode although its transaction was aborted, see
	Volume::AddAbortedInode(). Such blocks are allocated here, so that the next
	try gives another one, and are freed at the end.
*/
status_t
InodeAllocator::_AllocateRun(block_run* parentRun, mode_t mode)
{
	Volume* volume = fTransaction->GetVolume();
	Stack<block_run> skippedRuns;
	status_t status;

	while (true) {
		status = volume->AllocateForInode(*fTransaction, parentRun, mode, fRun);
		if (status != B_OK || !volume->IsAbortedInode(volume->ToVnode(fRun)))
			break;

		status = skippedRuns.Push(fRun);
		if (status != B_OK) {
			volume->Free(*fTransaction, fRun);
			break;
		}
	}

	block_run run;
	while (skippedRuns.Pop(&run)) {
		status_t freeStatus = volume->Free(*fTransaction, run);
		if (status == B_OK)
			status = freeStatus;
	}
	return status;
}
// SPDX-SnippetEnd


status_t
InodeAllocator::CreateTree()
{
	Volume* volume = fTransaction->GetVolume();

	// force S_STR_INDEX to be set, if no type is set
	if ((fInode->Mode() & S_INDEX_TYPES) == 0)
		fInode->Node().mode |= HOST_ENDIAN_TO_BFS_INT32(S_STR_INDEX);

	BPlusTree* tree = new(std::nothrow) BPlusTree(*fTransaction, fInode);
	if (tree == NULL)
		return B_ERROR;

	status_t status = tree->InitCheck();
	if (status != B_OK) {
		delete tree;
		return status;
	}

	fInode->fTree = tree;

	if (fInode->IsRegularNode()) {
		if (tree->Insert(*fTransaction, ".", fInode->ID()) < B_OK
			|| tree->Insert(*fTransaction, "..",
					volume->ToVnode(fInode->Parent())) < B_OK)
			return B_ERROR;
	}
	return B_OK;
}


status_t
InodeAllocator::Keep(fs_vnode_ops* vnodeOps, uint32 publishFlags)
{
	ASSERT(fInode != NULL && fTransaction != NULL);
	Volume* volume = fTransaction->GetVolume();

	status_t status = fInode->WriteBack(*fTransaction);
	if (status < B_OK) {
		FATAL(("writing new inode %" B_PRIdINO " failed!\n", fInode->ID()));
		return status;
	}

	// Symbolic links are not published -- the caller needs to do this once
	// the contents have been written.
	if (!fInode->IsSymLink() && !volume->IsInitializing()
		&& (publishFlags & BFS_DO_NOT_PUBLISH_VNODE) == 0) {
		status = publish_vnode(volume->FSVolume(), fInode->ID(), fInode,
			vnodeOps != NULL ? vnodeOps : &gBFSVnodeOps, fInode->Mode(),
			publishFlags);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status == B_OK && !volume->IsInitializing()
		&& (publishFlags & BFS_DO_NOT_PUBLISH_VNODE) == 0) {
		// when the transaction fails after all, Inode::TransactionDone()
		// makes the vnode go away
		fInode->fCreatedInTransaction = true;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Else the destructor cleans up, as after any other error. The VFS can have
	// removed the vnode already, when it could not make a FIFO of it.
	if (status != B_OK) {
		bool removed;
		fInode->fVnodeGone = !volume->IsInitializing()
			&& (publishFlags & BFS_DO_NOT_PUBLISH_VNODE) == 0
			&& get_vnode_removed(volume->FSVolume(), fInode->ID(), &removed)
				!= B_OK;
		return status;
	}

	// SPDX-SnippetEnd
	fTransaction = NULL;
	fInode = NULL;

	return status;
}


//	#pragma mark -


BlockRunBuffer::BlockRunBuffer(Volume* volume, bool useBlockCache)
	:
	fVolume(volume),
	fUseBlockCache(useBlockCache),
	fBuffer(NULL),
	fDataBuffer(NULL)
{
	Reset();
}


BlockRunBuffer::~BlockRunBuffer()
{
	delete[] fBuffer;
	delete[] fDataBuffer;
}


void
BlockRunBuffer::Reset()
{
	fHead = fTail = fOffset = fNumBlocks = 0;
}


bool
BlockRunBuffer::IsFull() const
{
	// The buffer is full when the tail points to the block before the head.
	// The remaining free position is ignored to make it easier to separate
	// the full state from the empty state.
	return fHead == (fTail + 1) % kSize;
}


void
BlockRunBuffer::PutRun(block_run run)
{
	ASSERT(fBuffer != NULL && fDataBuffer != NULL && !IsFull());

	fBuffer[fTail] = run;
	fTail = (fTail + 1) % kSize;

	fNumBlocks += run.Length();
}


const uint8*
BlockRunBuffer::GetBlocks(off_t blocksRequested, off_t& blocksWritten)
{
	ASSERT(fBuffer != NULL && fDataBuffer != NULL);

	uint32 blockShift = fVolume->BlockShift();
	int32 blockSize = fVolume->BlockSize();

	// the amount of blocks we can return is the minimum of the blocks
	// requested, the blocks in the buffer and the size of the data buffer
	blocksWritten = blocksRequested;

	if (blocksWritten > fNumBlocks)
		blocksWritten = fNumBlocks;

	if (blocksWritten > (kDataBufferSize >> blockShift))
		blocksWritten = kDataBufferSize >> blockShift;

	CachedBlock cached(fVolume);

	for (off_t i = 0; i < blocksWritten; i++) {
		off_t blockNumber = fVolume->ToBlock(fBuffer[fHead]) + fOffset;

		if (fUseBlockCache) {
			status_t status = cached.SetTo(blockNumber);
			if (status != B_OK)
				return NULL;
			const void* data = cached.Block();

			memcpy(fDataBuffer + (i << blockShift), data, blockSize);
		} else {
			ssize_t bytesRead = read_pos(fVolume->Device(),
				blockNumber << blockShift, fDataBuffer + (i << blockShift),
				blockSize);

			if (bytesRead != blockSize)
				return NULL;
		}

		if (++fOffset == fBuffer[fHead].Length()) {
			fHead = (fHead + 1) % kSize;
			fOffset = 0;
		}

		fNumBlocks--;
		ASSERT(fNumBlocks >= 0);
	}

	return fDataBuffer;
}


status_t
BlockRunBuffer::AllocateBuffers()
{
	// allocate block run buffer
	fBuffer = new(std::nothrow) block_run[kSize];
	fDataBuffer = new(std::nothrow) uint8[kDataBufferSize];

	if (fBuffer == NULL || fDataBuffer == NULL)
		return B_NO_MEMORY;

	return B_OK;
}


//	#pragma mark -


status_t
bfs_inode::InitCheck(Volume* volume, ino_t expectedID) const
{
	if (Magic1() != INODE_MAGIC1
		|| !(Flags() & INODE_IN_USE)
		|| inode_num != volume->ToBlockRun(expectedID)
		// matches inode size?
		|| (uint32)InodeSize() != volume->InodeSize()
		// parent resides on disk?
		|| parent.AllocationGroup() > int32(volume->AllocationGroups())
		|| parent.AllocationGroup() < 0
		|| parent.Start() > (1L << volume->AllocationGroupShift())
		|| parent.Length() != 1
		// attributes, too?
		|| attributes.AllocationGroup() > int32(volume->AllocationGroups())
		|| attributes.AllocationGroup() < 0
		|| attributes.Start() > (1L << volume->AllocationGroupShift()))
		RETURN_ERROR(B_BAD_DATA);

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Groups count from 0 and blocks in a group from 0: the group count and
	// the group size themselves are already outside the volume, and the
	// checks above let them through.
	if (parent.AllocationGroup() == int32(volume->AllocationGroups())
		|| parent.Start() == (1L << volume->AllocationGroupShift())
		|| attributes.AllocationGroup() == int32(volume->AllocationGroups())
		|| attributes.Start() == (1L << volume->AllocationGroupShift())) {
		RETURN_ERROR(B_BAD_DATA);
	}
	// SPDX-SnippetEnd

	if (Flags() & INODE_DELETED)
		return B_NOT_ALLOWED;

	// TODO: Add some tests to check the integrity of the other stuff here,
	// especially for the data_stream!

	return B_OK;
}


//	#pragma mark - Inode


Inode::Inode(Volume* volume, ino_t id)
	:
	fVolume(volume),
	fID(id),
	fTree(NULL),
	fAttributes(NULL),
	fCache(NULL),
	fMap(NULL)
{
	FUNCTION_START(("Inode::Inode(volume = %p, id = %" B_PRIdINO ") @ %p\n",
		volume, id, this));

	rw_lock_init(&fLock, "bfs inode");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	rw_lock_init(&fGapLock, "bfs inode gap");
	// SPDX-SnippetEnd
	recursive_lock_init(&fSmallDataLock, "bfs inode small data");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fCreatedInTransaction = false;
	fAborted = false;
	fReleasedForPageWriter = false;
	fVnodeGone = false;
	fNextAborted = NULL;
	fRemovedPages = 0;
	fWaitedForRemovedPages = 0;
	fOpenCount = 0;
	_InitSizes();
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fReadStatus = UpdateNodeFromDisk();
	if (fReadStatus != B_OK) {
		// Without this, the destructor and others would use what was in memory.
		memset(&fNode, 0, sizeof(bfs_inode));
		return;
	}
	// SPDX-SnippetEnd

	// these two will help to maintain the indices
	fOldSize = Size();
	fOldLastModified = LastModified();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fVolume->RestoreIndexedKeys(this);
	const off_t keptSize = fVolume->KeptSize(id);
	if (keptSize > Size() && NeedsFileCache())
		RestoreSize(keptSize);
	fKnownSize = Size();
	fToldSize = Size();
	fToldDate = LastModified();
	// SPDX-SnippetEnd

	if (IsContainer())
		fTree = new(std::nothrow) BPlusTree(this);
	if (NeedsFileCache()) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The map comes first: the VFS keeps its own reference to a cache once
		// it is created.
		SetMap(file_map_create(volume->ID(), ID(), Size()));
		if (Map() != NULL)
			SetFileCache(file_cache_create(fVolume->ID(), ID(), Size()));
		// SPDX-SnippetEnd
	}
}


Inode::Inode(Volume* volume, Transaction& transaction, ino_t id, mode_t mode,
		block_run& run)
	:
	fVolume(volume),
	fID(id),
	fTree(NULL),
	fAttributes(NULL),
	fCache(NULL),
	fMap(NULL)
{
	FUNCTION_START(("Inode::Inode(volume = %p, transaction = %p, id = %" B_PRIdINO
		") @ %p\n", volume, &transaction, id, this));

	rw_lock_init(&fLock, "bfs inode");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	rw_lock_init(&fGapLock, "bfs inode gap");
	// SPDX-SnippetEnd
	recursive_lock_init(&fSmallDataLock, "bfs inode small data");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fCreatedInTransaction = false;
	fAborted = false;
	fReleasedForPageWriter = false;
	fVnodeGone = false;
	fNextAborted = NULL;
	fRemovedPages = 0;
	fWaitedForRemovedPages = 0;
	fOpenCount = 0;
	_InitSizes();
	// SPDX-SnippetEnd

	NodeGetter node(volume);
	status_t status = node.SetToWritable(transaction, this, true);
	if (status != B_OK) {
		FATAL(("Could not read inode block %" B_PRId64 ": %s!\n", BlockNumber(),
			strerror(status)));
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		memset(&fNode, 0, sizeof(bfs_inode));
		fReadStatus = status;
		// SPDX-SnippetEnd
		return;
	}

	memset(&fNode, 0, sizeof(bfs_inode));

	// Initialize the bfs_inode structure -- it's not written back to disk
	// here, because it will be done so already when the inode could be
	// created completely.

	Node().magic1 = HOST_ENDIAN_TO_BFS_INT32(INODE_MAGIC1);
	Node().inode_num = run;
	Node().mode = HOST_ENDIAN_TO_BFS_INT32(mode);
	Node().flags = HOST_ENDIAN_TO_BFS_INT32(INODE_IN_USE);

	Node().create_time = Node().last_modified_time = Node().status_change_time
		= HOST_ENDIAN_TO_BFS_INT64(bfs_inode::ToInode(real_time_clock_usecs()));

	Node().inode_size = HOST_ENDIAN_TO_BFS_INT32(volume->InodeSize());

	// these two will help to maintain the indices
	fOldSize = Size();
	fOldLastModified = LastModified();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fToldSize = Size();
	fToldDate = LastModified();
	// SPDX-SnippetEnd
}


Inode::~Inode()
{
	FUNCTION_START(("Inode::~Inode() @ %p\n", this));

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fAborted)
		fVolume->RemoveAbortedInode(this);
	fVolume->RemoveUnsafeSize(this);
	mutex_destroy(&fSizesLock);
	// SPDX-SnippetEnd

	file_cache_delete(FileCache());
	file_map_delete(Map());
	delete fTree;

	rw_lock_destroy(&fLock);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	rw_lock_destroy(&fGapLock);
	// SPDX-SnippetEnd
	recursive_lock_destroy(&fSmallDataLock);
}


status_t
Inode::InitCheck(bool checkNode) const
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fReadStatus != B_OK)
		RETURN_ERROR(fReadStatus);
	// SPDX-SnippetEnd

	// test inode magic and flags
	if (checkNode) {
		status_t status = Node().InitCheck(fVolume, fID);
		if (status == B_BUSY)
			return B_BUSY;

		if (status != B_OK) {
			FATAL(("inode at block %" B_PRIdOFF " corrupt!\n", BlockNumber()));
			RETURN_ERROR(B_BAD_DATA);
		}
	}

	if (IsContainer()) {
		// inodes that have a B+tree
		if (fTree == NULL)
			RETURN_ERROR(B_NO_MEMORY);

		status_t status = fTree->InitCheck();
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A header that could not be read (BPlusTree::SetTo(): B_IO_ERROR)
		// or not set up (B_NO_INIT, B_NO_MEMORY) says nothing about the
		// disk: pass that on, so that checkfs does not take a passing
		// error for a broken node.
		if (status == B_IO_ERROR || status == B_NO_INIT
			|| status == B_NO_MEMORY)
			RETURN_ERROR(status);
		// SPDX-SnippetEnd
		if (status != B_OK) {
			FATAL(("inode tree at block %" B_PRIdOFF " corrupt!\n",
				BlockNumber()));
			RETURN_ERROR(B_BAD_DATA);
		}
	}

	if (NeedsFileCache() && (fCache == NULL || fMap == NULL))
		return B_NO_MEMORY;

	return B_OK;
}


void
Inode::SetID(ino_t ID)
{
	// set parent ID if we are our own parent
	if (Parent() == BlockRun())
		fNode.parent = fVolume->ToBlockRun(ID);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fVolume->RemoveIndexRetry(fID);
	fVolume->ForgetSize(fID);
	// SPDX-SnippetEnd
	fID = ID;
	fNode.inode_num = fVolume->ToBlockRun(ID);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	NoteOldIndices();
	// SPDX-SnippetEnd
}


/*!	Adds this inode to the specified transaction. This means that the inode will
	be write locked until the transaction ended.
	To ensure that the inode will stay valid until that point, an extra reference
	is acquired to it as long as this transaction stays active.
*/
void
Inode::WriteLockInTransaction(Transaction& transaction)
{
	// These flags can only change while holding the transaction lock
	if ((Flags() & INODE_IN_TRANSACTION) != 0)
		return;

	// We share the same list link with the removed list, so we have to remove
	// the inode from that list here (and add it back when we no longer need it)
	if ((Flags() & INODE_DELETED) != 0)
		fVolume->RemovedInodes().Remove(this);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!fVolume->IsInitializing() && this != fVolume->IndicesNode()
		&& !fVnodeGone)
		acquire_vnode(fVolume->FSVolume(), ID());
	// SPDX-SnippetEnd

	rw_lock_write_lock(&Lock());
	Node().flags |= HOST_ENDIAN_TO_BFS_INT32(INODE_IN_TRANSACTION);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fIndexedSize = fOldSize;
	fIndexedLastModified = fOldLastModified;
	fLockedModifiedTime = Node().last_modified_time;
	fLockedStatusTime = Node().status_change_time;
	// SPDX-SnippetEnd

	transaction.AddListener(this);
}


status_t
Inode::WriteBack(Transaction& transaction)
{
	NodeGetter node(fVolume);
	status_t status = node.SetToWritable(transaction, this);
	if (status != B_OK)
		return status;

	memcpy(node.WritableNode(), &Node(), sizeof(bfs_inode));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (IndexSize() < Size()) {
		// not before its contents are there, too
		node.WritableNode()->data.size = HOST_ENDIAN_TO_BFS_INT64(fSafeSize);
	}
	if (InLastModifiedIndex() && OldLastModified() != LastModified()
		&& !fVolume->HasIndexRetry(ID())) {
		// The index gets the new date later, and the disk with it. When the
		// computer stops in between, nothing would take the old date out of
		// the index: the next one who removes the file looks for the date in
		// the inode (#6248). An index that refused it is no reason to wait.
		node.WritableNode()->last_modified_time
			= HOST_ENDIAN_TO_BFS_INT64(OldLastModified());
	}
	// SPDX-SnippetEnd
	return B_OK;
}


status_t
Inode::UpdateNodeFromDisk()
{
	NodeGetter node(fVolume);
	status_t status = node.SetTo(this);
	if (status != B_OK) {
		FATAL(("Failed to read block %" B_PRId64 " from disk: %s!\n",
			BlockNumber(), strerror(status)));
		return status;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const off_t oldSize = Size();
	// SPDX-SnippetEnd
	memcpy(&fNode, node.Node(), sizeof(bfs_inode));
	fNode.flags &= HOST_ENDIAN_TO_BFS_INT32(INODE_PERMANENT_FLAGS);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fSafeSize = Size();
	if (fCutInTransaction) {
		// It cannot get back what was cut: this is what it has, and what it
		// will have after the next mount.
		MutexLocker sizesLocker(fSizesLock);
		// (some may have been filled in that transaction, behind its old end)
		fKnownSize = max_c(min_c(fKnownSize, fFilledSize), fSafeSize);
	}
	if (NeedsFileCache() && fKnownSize > Size())
		fNode.data.size = HOST_ENDIAN_TO_BFS_INT64(fKnownSize);
	if (fCache != NULL && Size() < oldSize)
		fRemovedPages++;
	{
		// What was cut is gone, also when the file is long again: that is
		// zeros now, up to what the disk has.
		MutexLocker sizesLocker(fSizesLock);
		fFilledSize = max_c(min_c(fFilledSize, Size()), fSafeSize);
		fWrittenSize = max_c(min_c(fWrittenSize, Size()), fSafeSize);
	}
	// SPDX-SnippetEnd

	if (fCache != NULL)
		file_cache_set_size(fCache, fNode.data.Size());
	if (fMap != NULL) {
		file_map_set_size(fMap, fNode.data.Size());
		file_map_invalidate(fMap, 0, fNode.data.Size());
	}

	return B_OK;
}


status_t
Inode::CheckPermissions(int accessMode) const
{
	// you never have write access to a read-only volume
	if ((accessMode & W_OK) != 0 && fVolume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	return check_access_permissions(accessMode, Mode(), (gid_t)fNode.GroupID(),
		(uid_t)fNode.UserID());
}


//	#pragma mark - attributes


void
Inode::_AddIterator(AttributeIterator* iterator)
{
	RecursiveLocker _(fSmallDataLock);
	fIterators.Add(iterator);
}


void
Inode::_RemoveIterator(AttributeIterator* iterator)
{
	RecursiveLocker _(fSmallDataLock);
	fIterators.Remove(iterator);
}


/*!	Tries to free up "bytes" space in the small_data section by moving
	attributes to real files. Used for system attributes like the name.
	You need to hold the fSmallDataLock when you call this method
*/
status_t
Inode::_MakeSpaceForSmallData(Transaction& transaction, bfs_inode* node,
	const char* name, int32 bytes)
{
	ASSERT_LOCKED_RECURSIVE(&fSmallDataLock);

	while (bytes > 0) {
		small_data* max = NULL;
		int32 index = 0, maxIndex = 0, removableSize = 0;
		for (small_data* item = node->SmallDataStart();
				!item->IsLast(node); item = item->Next(), index++) {
			// should not remove those
			if (*item->Name() == FILE_NAME_NAME || strcmp(name, item->Name()) == 0)
				continue;

			removableSize += item->Size();

			if (max == NULL || max->Size() < item->Size()) {
				maxIndex = index;
				max = item;
			}

			// Remove the first one large enough to free the needed space.
			if (bytes < (int32)item->Size())
				break;
		}

		if (max == NULL || removableSize < bytes)
			return B_DEVICE_FULL;

		bytes -= max->Size();

		// Move the attribute to a real attribute file
		// Luckily, this doesn't cause any index updates

		Inode* attribute;
		status_t status = CreateAttribute(transaction, max->Name(),
			max->Type(), &attribute);
		if (status != B_OK)
			RETURN_ERROR(status);

		size_t length = max->DataSize();
		status = attribute->WriteAt(transaction, 0, max->Data(), &length);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The small_data item goes below, so all of it must be in the file.
		if (status == B_OK && length != max->DataSize())
			status = B_IO_ERROR;
		// SPDX-SnippetEnd

		ReleaseAttribute(attribute);

		if (status != B_OK) {
			Vnode vnode(fVolume, Attributes());
			Inode* attributes;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (the one created above, not the one that needs the space)
			if (vnode.Get(&attributes) < B_OK
				|| attributes->Remove(transaction, max->Name()) < B_OK) {
				FATAL(("Could not remove newly created attribute!\n"));
			}
			// SPDX-SnippetEnd

			RETURN_ERROR(status);
		}

		_RemoveSmallData(node, max, maxIndex);
	}
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Removes an attribute stored in the inode that checkfs found damaged
	(its name has no null byte), as _RemoveSmallData() removes any other:
	the items after it move up and open attribute iterators are updated.
	You need to hold the fSmallDataLock, and \a node must be writable.
*/
status_t
Inode::RemoveDamagedSmallData(bfs_inode* node, small_data* item, int32 index)
{
	return _RemoveSmallData(node, item, index);
}
// SPDX-SnippetEnd


/*!	Private function which removes the given attribute from the small_data
	section.
	You need to hold the fSmallDataLock when you call this method
*/
status_t
Inode::_RemoveSmallData(bfs_inode* node, small_data* item, int32 index)
{
	ASSERT_LOCKED_RECURSIVE(&fSmallDataLock);

	small_data* next = item->Next();
	if (!next->IsLast(node)) {
		// find the last attribute
		small_data* last = next;
		while (!last->IsLast(node))
			last = last->Next();

		int32 size = (uint8*)last - (uint8*)next;
		if (size < 0
			|| size > (uint8*)node + fVolume->BlockSize() - (uint8*)next)
			return B_BAD_DATA;

		memmove(item, next, size);

		// Move the "last" one to its new location and
		// correctly terminate the small_data section
		last = (small_data*)((uint8*)last - ((uint8*)next - (uint8*)item));
		memset(last, 0, (uint8*)node + fVolume->BlockSize() - (uint8*)last);
	} else
		memset(item, 0, item->Size());

	// update all current iterators
	SinglyLinkedList<AttributeIterator>::ConstIterator iterator
		= fIterators.GetIterator();
	while (iterator.HasNext()) {
		iterator.Next()->Update(index, -1);
	}

	return B_OK;
}


//!	Removes the given attribute from the small_data section.
status_t
Inode::_RemoveSmallData(Transaction& transaction, NodeGetter& nodeGetter,
	const char* name)
{
	if (name == NULL)
		return B_BAD_VALUE;

	bfs_inode* node = nodeGetter.WritableNode();
	RecursiveLocker locker(fSmallDataLock);

	// search for the small_data item

	small_data* item = node->SmallDataStart();
	int32 index = 0;
	while (!item->IsLast(node) && strcmp(item->Name(), name)) {
		item = item->Next();
		index++;
	}

	if (item->IsLast(node))
		return B_ENTRY_NOT_FOUND;

	status_t status = nodeGetter.MakeWritable(transaction);
	if (status != B_OK)
		return status;

	status = _RemoveSmallData(node, item, index);
	if (status == B_OK) {
		Node().status_change_time = HOST_ENDIAN_TO_BFS_INT64(
			bfs_inode::ToInode(real_time_clock_usecs()));

		status = WriteBack(transaction);
	}

	return status;
}


/*!	Try to place the given attribute in the small_data section - if the
	new attribute is too big to fit in that section, it returns B_DEVICE_FULL.
	In that case, the attribute should be written to a real attribute file;
	it's the caller's responsibility to remove any existing attributes in the
	small data section if that's the case.

	Note that you need to write back the inode yourself after having called that
	method - it's a bad API decision that it needs a transaction but enforces
	you to write back the inode all by yourself, but it's just more efficient
	in most cases...
*/
status_t
Inode::_AddSmallData(Transaction& transaction, NodeGetter& nodeGetter,
	const char* name, uint32 type, off_t pos, const uint8* data, size_t length,
	bool force)
{
	bfs_inode* node = nodeGetter.WritableNode();

	if (node == NULL || name == NULL || data == NULL)
		return B_BAD_VALUE;

	// reject any requests that can't fit into the small_data section
	uint32 nameLength = strlen(name);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (each by itself first: the sum below has 32 bits only)
	if (pos > (off_t)fVolume->InodeSize() || length > fVolume->InodeSize())
		return B_DEVICE_FULL;
	// SPDX-SnippetEnd
	uint32 spaceNeeded = sizeof(small_data) + nameLength + 3 + pos + length + 1;
	if (spaceNeeded > fVolume->InodeSize() - sizeof(bfs_inode))
		return B_DEVICE_FULL;

	status_t status = nodeGetter.MakeWritable(transaction);
	if (status != B_OK)
		return status;

	RecursiveLocker locker(fSmallDataLock);

	// Find the last item or one with the same name we have to add
	small_data* item = node->SmallDataStart();
	int32 index = 0;
	while (!item->IsLast(node) && strcmp(item->Name(), name)) {
		item = item->Next();
		index++;
	}

	// is the attribute already in the small_data section?
	// then just replace the data part of that one
	if (!item->IsLast(node)) {
		// find last attribute
		small_data* last = item;
		while (!last->IsLast(node))
			last = last->Next();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		// A write at the start replaces the attribute, others only change a
		// part of it.
		size_t newDataSize = pos + length;
		if (pos > 0 && newDataSize < item->DataSize())
			newDataSize = item->DataSize();
		// SPDX-SnippetEnd

		// try to change the attributes value
		if (item->data_size > pos + length
			|| force
			|| ((uint8*)last + pos + length - item->DataSize())
					<= ((uint8*)node + fVolume->InodeSize())) {
			// Make room for the new attribute if needed (and we are forced
			// to do so)
			if (force && ((uint8*)last + pos + length - item->DataSize())
					> ((uint8*)node + fVolume->InodeSize())) {
				// We also take the free space at the end of the small_data
				// section into account, and request only what's really needed
				uint32 needed = pos + length - item->DataSize() -
					(uint32)((uint8*)node + fVolume->InodeSize()
						- (uint8*)last);

				status = _MakeSpaceForSmallData(transaction, node, name, needed);
				if (status != B_OK)
					return status;

				// reset our pointers
				item = node->SmallDataStart();
				index = 0;
				while (!item->IsLast(node) && strcmp(item->Name(), name)) {
					item = item->Next();
					index++;
				}

				last = item;
				while (!last->IsLast(node))
					last = last->Next();
			}

			size_t oldDataSize = item->DataSize();

			// Normally, we can just overwrite the attribute data as the size
			// is specified by the type and does not change that often
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			if (newDataSize != item->DataSize()) {
				// move the attributes after the current one
				small_data* next = item->Next();
				if (!next->IsLast(node)) {
					memmove((uint8*)item + spaceNeeded, next,
						(uint8*)last - (uint8*)next);
				}

				// Move the "last" one to its new location and
				// correctly terminate the small_data section
				last = (small_data*)((uint8*)last
					- ((uint8*)next - ((uint8*)item + spaceNeeded)));
				if ((uint8*)last < (uint8*)node + fVolume->BlockSize()) {
					memset(last, 0, (uint8*)node + fVolume->BlockSize()
						- (uint8*)last);
				}

				item->data_size = HOST_ENDIAN_TO_BFS_INT16(newDataSize);
			}
			// SPDX-SnippetEnd

			item->type = HOST_ENDIAN_TO_BFS_INT32(type);

			if ((uint64)oldDataSize < (uint64)pos) {
				// Fill gap with zeros
				memset(item->Data() + oldDataSize, 0, pos - oldDataSize);
			}
			if (user_memcpy(item->Data() + pos, data, length) < B_OK)
				return B_BAD_ADDRESS;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			item->Data()[newDataSize] = '\0';
			// SPDX-SnippetEnd

			return B_OK;
		}

		return B_DEVICE_FULL;
	}

	// try to add the new attribute!

	if ((uint8*)item + spaceNeeded > (uint8*)node + fVolume->InodeSize()) {
		// there is not enough space for it!
		if (!force)
			return B_DEVICE_FULL;

		// make room for the new attribute
		status = _MakeSpaceForSmallData(transaction, node, name, spaceNeeded);
		if (status != B_OK)
			return status;

		// get new last item!
		item = node->SmallDataStart();
		index = 0;
		while (!item->IsLast(node)) {
			item = item->Next();
			index++;
		}
	}

	memset(item, 0, spaceNeeded);
	item->type = HOST_ENDIAN_TO_BFS_INT32(type);
	item->name_size = HOST_ENDIAN_TO_BFS_INT16(nameLength);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	item->data_size = HOST_ENDIAN_TO_BFS_INT16(pos + length);
	// SPDX-SnippetEnd
	strcpy(item->Name(), name);
	if (user_memcpy(item->Data() + pos, data, length) < B_OK)
		return B_BAD_ADDRESS;

	// correctly terminate the small_data section
	item = item->Next();
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// IsLast() also ends the list at an item that runs past the inode;
	// that leftover must be cleared as well, or an older driver reads it.
	if ((uint8*)item < (uint8*)node + fVolume->InodeSize())
		memset(item, 0, (uint8*)node + fVolume->InodeSize() - (uint8*)item);
	// SPDX-SnippetEnd

	// update all current iterators
	SinglyLinkedList<AttributeIterator>::ConstIterator iterator
		= fIterators.GetIterator();
	while (iterator.HasNext())
		iterator.Next()->Update(index, 1);

	return B_OK;
}


/*!	Iterates through the small_data section of an inode.
	To start at the beginning of this section, you let smallData
	point to NULL, like:
		small_data* data = NULL;
		while (inode->GetNextSmallData(&data) { ... }

	This function is reentrant and doesn't allocate any memory;
	you can safely stop calling it at any point (you don't need
	to iterate through the whole list).
	You need to hold the fSmallDataLock when you call this method
*/
status_t
Inode::_GetNextSmallData(bfs_inode* node, small_data** _smallData) const
{
	if (node == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	ASSERT_LOCKED_RECURSIVE(&fSmallDataLock);

	small_data* data = *_smallData;

	// begin from the start?
	if (data == NULL)
		data = node->SmallDataStart();
	else
		data = data->Next();

	// is already last item?
	if (data->IsLast(node))
		return B_ENTRY_NOT_FOUND;

	*_smallData = data;

	return B_OK;
}


/*!	Finds the attribute "name" in the small data section, and
	returns a pointer to it (or NULL if it doesn't exist).
	You need to hold the fSmallDataLock when you call this method
*/
small_data*
Inode::FindSmallData(const bfs_inode* node, const char* name) const
{
	ASSERT_LOCKED_RECURSIVE(&fSmallDataLock);

	small_data* smallData = NULL;
	while (_GetNextSmallData(const_cast<bfs_inode*>(node), &smallData)
			== B_OK) {
		if (!strcmp(smallData->Name(), name))
			return smallData;
	}
	return NULL;
}


/*!	Returns a pointer to the node's name if present in the small data
	section, NULL otherwise.
	You need to hold the fSmallDataLock when you call this method
*/
const char*
Inode::Name(const bfs_inode* node) const
{
	ASSERT_LOCKED_RECURSIVE(&fSmallDataLock);

	small_data* smallData = NULL;
	while (_GetNextSmallData((bfs_inode*)node, &smallData) == B_OK) {
		if (*smallData->Name() == FILE_NAME_NAME
			&& smallData->NameSize() == FILE_NAME_NAME_LENGTH)
			return (const char*)smallData->Data();
	}
	return NULL;
}


/*!	Copies the node's name into the provided buffer.
	The buffer should be B_FILE_NAME_LENGTH bytes large.
*/
status_t
Inode::GetName(char* buffer, size_t size) const
{
	NodeGetter node(fVolume);
	status_t status = node.SetTo(this);
	if (status != B_OK)
		return status;

	RecursiveLocker locker(fSmallDataLock);

	const char* name = Name(node.Node());
	if (name == NULL)
		return B_ENTRY_NOT_FOUND;

	strlcpy(buffer, name, size);
	return B_OK;
}


/*!	Changes or set the name of a file: in the inode small_data section only, it
	doesn't change it in the parent directory's b+tree.
	Note that you need to write back the inode yourself after having called
	that method. It suffers from the same API decision as AddSmallData() does
	(and for the same reason).
*/
status_t
Inode::SetName(Transaction& transaction, const char* name)
{
	if (name == NULL || *name == '\0')
		return B_BAD_VALUE;

	NodeGetter node(fVolume);
	status_t status = node.SetToWritable(transaction, this);
	if (status != B_OK)
		return status;

	const char nameTag[2] = {FILE_NAME_NAME, 0};

	return _AddSmallData(transaction, node, nameTag, FILE_NAME_TYPE, 0,
		(uint8*)name, strlen(name), true);
}


status_t
Inode::_RemoveAttribute(Transaction& transaction, const char* name,
	bool hasIndex, Index* index)
{
	// remove the attribute file if it exists
	Vnode vnode(fVolume, Attributes());
	Inode* attributes;
	status_t status = vnode.Get(&attributes);
	if (status < B_OK)
		return status;

	// update index
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool valueKnown = true;
	if (index != NULL) {
		Inode* attribute;
		status_t attributeStatus = B_ENTRY_NOT_FOUND;
		if (hasIndex || fVolume->CheckForLiveQuery(name))
			attributeStatus = GetAttribute(name, &attribute);
		if (r5_error_passes(attributeStatus)) {
			// Its value would stay in the index.
			return attributeStatus;
		}
		valueKnown = attributeStatus == B_OK
			|| attributeStatus == B_ENTRY_NOT_FOUND;
		if (attributeStatus == B_OK) {
			uint8 data[MAX_INDEX_KEY_LENGTH];
			size_t length = MAX_INDEX_KEY_LENGTH;
			attributeStatus = attribute->ReadAt(0, data, &length);
			valueKnown = attributeStatus == B_OK;
			if (r5_error_passes(attributeStatus))
				status = attributeStatus;
			if (attributeStatus == B_OK) {
				status = index->Update(transaction, name, attribute->Type(),
					data, length, NULL, 0, this);
			}

			ReleaseAttribute(attribute);
			// (the length of an empty value is not one)
			if (is_index_incomplete(status) && status != B_BAD_VALUE)
				return status;
		}
	}
	// SPDX-SnippetEnd

	if ((status = attributes->Remove(transaction, name)) < B_OK)
		return status;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (hasIndex && !valueKnown) {
		// The value cannot be read, and stays in the index.
		status = fVolume->AddDamagedIndex(index->Node()->ID(), name, B_BAD_DATA);
		if (status != B_NO_MEMORY) {
			// (B_ERROR: it was known already)
			status = fVolume->MarkDamagedIndex(transaction, index->Node());
		}
		if (status != B_OK)
			return status;
	}
	// SPDX-SnippetEnd

	if (attributes->IsEmpty()) {
		attributes->WriteLockInTransaction(transaction);

		// remove attribute directory (don't fail if that can't be done)
		if (remove_vnode(fVolume->FSVolume(), attributes->ID()) == B_OK) {
			// update the inode, so that no one will ever doubt it's deleted :-)
			attributes->Node().flags |= HOST_ENDIAN_TO_BFS_INT32(INODE_DELETED);
			if (attributes->WriteBack(transaction) == B_OK) {
				Attributes().SetTo(0, 0, 0);
				WriteBack(transaction);
			} else {
				unremove_vnode(fVolume->FSVolume(), attributes->ID());
				attributes->Node().flags
					&= ~HOST_ENDIAN_TO_BFS_INT32(INODE_DELETED);
			}
		}
	}

	return status;
}


/*!	Reads data from the specified attribute.
	This is a high-level attribute function that understands attributes
	in the small_data section as well as real attribute files.
*/
status_t
Inode::ReadAttribute(const char* name, int32 type, off_t pos, uint8* buffer,
	size_t* _length)
{
	if (pos < 0)
		pos = 0;

	// search in the small_data section (which has to be locked first)
	{
		NodeGetter node(fVolume);
		status_t status = node.SetTo(this);
		if (status != B_OK)
			return status;

		RecursiveLocker locker(fSmallDataLock);

		small_data* smallData = FindSmallData(node.Node(), name);
		if (smallData != NULL) {
			size_t length = *_length;
			if (pos >= smallData->data_size) {
				*_length = 0;
				return B_OK;
			}
			if (length + pos > smallData->DataSize())
				length = smallData->DataSize() - pos;

			status_t error = user_memcpy(buffer, smallData->Data() + pos,
				length);
			*_length = length;
			return error;
		}
	}

	// search in the attribute directory
	Inode* attribute;
	status_t status = GetAttribute(name, &attribute);
	if (status == B_OK) {
		status = attribute->ReadAt(pos, (uint8*)buffer, _length);

		ReleaseAttribute(attribute);
	}

	return status;
}


/*!	Writes data to the specified attribute.
	This is a high-level attribute function that understands attributes
	in the small_data section as well as real attribute files.
*/
status_t
Inode::WriteAttribute(Transaction& transaction, const char* name, int32 type,
	off_t pos, const uint8* buffer, size_t* _length, bool* _created)
{
	if (pos < 0)
		RETURN_ERROR(B_BAD_VALUE);

	// needed to maintain the index
	uint8 oldBuffer[MAX_INDEX_KEY_LENGTH];
	uint8* oldData = NULL;
	size_t oldLength = 0;
	bool created = false;

	// TODO: we actually depend on that the contents of "buffer" are constant.
	// If they get changed during the write (hey, user programs), we may mess
	// up our index trees!
	// TODO: for attribute files, we need to log the first
	// MAX_INDEX_KEY_LENGTH bytes of the data stream, or the same as above
	// might happen.

	Index index(fVolume);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const status_t openStatus = index.SetTo(name);
	if (openStatus != B_OK && openStatus != B_ENTRY_NOT_FOUND
		&& openStatus != B_BAD_INDEX)
		return openStatus;
	bool hasIndex = openStatus == B_OK;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// What the index needs of the buffer. This inode is not locked yet: the
	// buffer can be a mapped part of this very file, and reading a page of that
	// needs fLock, also for another thread that we would have to wait for.
	uint8 newKey[MAX_INDEX_KEY_LENGTH];
	if (pos < MAX_INDEX_KEY_LENGTH && *_length > 0
		&& user_memcpy(newKey, buffer, min_c(*_length,
			(size_t)(MAX_INDEX_KEY_LENGTH - pos))) != B_OK)
		return B_BAD_ADDRESS;
	// SPDX-SnippetEnd

	Inode* attribute = NULL;
	status_t status = B_OK;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// A write at the start replaces the attribute, others only change a part of
	// it, and what is there already has to stay.
	const bool replace = pos == 0;
	bool wasMoved = false;
		// whether it got its file just now, with what it had in the inode
	bool knowsOldKey = true;
		// whether oldBuffer has the start of what was there
	bool keepsRest = !replace;
		// whether what the write does not reach stays
	bool isWritten = false;
		// whether the file it had already may have new data

	const status_t attributeStatus = GetAttribute(name, &attribute);
	if (attributeStatus == B_IO_ERROR || r5_error_passes(attributeStatus)) {
		// There may be one, and then the attribute would be there twice.
		return attributeStatus;
	}
	if (attributeStatus != B_OK) {
		// No attribute inode exists yet

		// save the old attribute data
		NodeGetter node(fVolume);
		status = node.SetToWritable(transaction, this);
		if (status != B_OK)
			RETURN_ERROR(status);

		uint8* keptData = NULL;
		size_t keptLength = 0;

		recursive_lock_lock(&fSmallDataLock);

		small_data* smallData = FindSmallData(node.Node(), name);
		if (smallData != NULL) {
			oldLength = smallData->DataSize();
			if (!replace && oldLength > 0) {
				// needed if it gets a file below
				keptLength = oldLength;
				keptData = (uint8*)malloc(keptLength);
				if (keptData == NULL) {
					recursive_lock_unlock(&fSmallDataLock);
					return B_NO_MEMORY;
				}
				memcpy(keptData, smallData->Data(), keptLength);
			}
			if (oldLength > 0) {
				if (oldLength > MAX_INDEX_KEY_LENGTH)
					oldLength = MAX_INDEX_KEY_LENGTH;
				memcpy(oldData = oldBuffer, smallData->Data(), oldLength);
			}
		} else
			created = true;

		recursive_lock_unlock(&fSmallDataLock);

		MemoryDeleter keptDataDeleter(keptData);

		// if the attribute doesn't exist yet (as a file), try to put it in the
		// small_data section first - if that fails (due to insufficent space),
		// create a real attribute file
		status = _AddSmallData(transaction, node, name, type, pos, buffer,
			*_length);
		if (status == B_DEVICE_FULL) {
			if (smallData != NULL) {
				// remove the old attribute from the small data section - there
				// is no space left for the new data
				status = _RemoveSmallData(transaction, node, name);
			} else
				status = B_OK;

			if (status == B_OK)
				status = CreateAttribute(transaction, name, type, &attribute);
			if (status != B_OK)
				RETURN_ERROR(status);

			if (keptLength > 0) {
				size_t length = keptLength;
				status = attribute->WriteAt(transaction, 0, keptData, &length);
				if (status == B_OK && length < keptLength)
					status = B_IO_ERROR;
				if (status != B_OK) {
					ReleaseAttribute(attribute);
					RETURN_ERROR(status);
				}
				wasMoved = true;
			}
		} else if (status == B_OK) {
			// Update status time on attribute write
			Node().status_change_time = HOST_ENDIAN_TO_BFS_INT64(
				bfs_inode::ToInode(real_time_clock_usecs()));

			status = WriteBack(transaction);
		}
	}
	// SPDX-SnippetEnd

	if (attribute != NULL) {
		WriteLocker writeLocker(attribute->fLock);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// An attribute that was moved here has its old data already. Reading it
		// could wait for a page that the page writer has, which waits for this
		// inode, and this transaction holds that.
		if (!wasMoved)
			knowsOldKey = hasIndex || fVolume->CheckForLiveQuery(name);
		if (!wasMoved && knowsOldKey) {
			// Save the old attribute data (if this fails, oldLength will
			// reflect it)
			while (attribute->Size() > 0) {
				bigtime_t oldModified = attribute->LastModified();
				writeLocker.Unlock();

				oldLength = MAX_INDEX_KEY_LENGTH;
				const status_t readStatus = attribute->ReadAt(0, oldBuffer,
					&oldLength);
				if (readStatus != B_OK) {
					// It would stay in the index.
					ReleaseAttribute(attribute);
					return readStatus;
				}
				oldData = oldBuffer;

				writeLocker.Lock();

				// Read until the data hasn't changed in between
				if (oldModified == attribute->LastModified())
					break;

				oldLength = 0;
			}
		}
		// SPDX-SnippetEnd

		// check if the data fits into the small_data section again
		NodeGetter node(fVolume);
		status = node.SetToWritable(transaction, this);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status != B_OK) {
			// (else the volume could not be unmounted any more)
			writeLocker.Unlock();
			ReleaseAttribute(attribute);
			RETURN_ERROR(status);
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		status = B_DEVICE_FULL;
		if (replace) {
			status = _AddSmallData(transaction, node, name, type, pos, buffer,
				*_length);
		}
		// SPDX-SnippetEnd

		if (status == B_OK) {
			// it does - remove its file
			writeLocker.Unlock();
			status = _RemoveAttribute(transaction, name, false, NULL);
		} else {
			// The attribute type might have been changed - we need to
			// adopt the new one
			attribute->Node().type = HOST_ENDIAN_TO_BFS_INT32(type);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (attribute->Size() > 0)
				keepsRest = true;
			isWritten = !wasMoved;
			// SPDX-SnippetEnd
			status = attribute->WriteBack(transaction);
			writeLocker.Unlock();

			if (status == B_OK) {
				status = attribute->WriteAt(transaction, pos, buffer,
					_length);
			}
		}

		if (status == B_OK) {
			// Update status time on attribute write
			Node().status_change_time = HOST_ENDIAN_TO_BFS_INT64(
				bfs_inode::ToInode(real_time_clock_usecs()));

			status = WriteBack(transaction);
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status == B_OK && (knowsOldKey || replace)
		&& pos < MAX_INDEX_KEY_LENGTH) {
		// Index only the first MAX_INDEX_KEY_LENGTH bytes
		uint16 length = min_c(*_length, (size_t)(MAX_INDEX_KEY_LENGTH - pos));

		uint8 indexBuffer[MAX_INDEX_KEY_LENGTH];
		if (keepsRest) {
			// The key is what was there, with the new part in it. A gap before
			// that part has zeros.
			memset(indexBuffer, 0, sizeof(indexBuffer));
			memcpy(indexBuffer, oldBuffer, oldLength);
		}
		memcpy(indexBuffer + pos, newKey, length);
		length += pos;
		if (keepsRest && length < oldLength)
			length = oldLength;
		const size_t keySize = hasIndex ? index.KeySize() : 0;
		if (keepsRest && keySize != 0 && length > keySize) {
			// A number that was made longer is in the index with its first
			// bytes, see CheckVisitor::_IndexKeyOf().
			length = keySize;
		}

		// Update index. Note, Index::Update() may be called even if
		// initializing the index failed - it will just update the live
		// queries in this case
		if (length > 0 || oldLength > 0) {
			status_t indexStatus = index.Update(transaction, name, type,
				oldData, oldLength, indexBuffer, length, this);
			if (indexStatus == B_BAD_VALUE) {
				// Just remove the key instead.
				indexStatus = index.Update(transaction, name, type,
					oldData, oldLength, NULL, 0, this);
			}
			if (is_index_incomplete(indexStatus) && indexStatus != B_BAD_VALUE)
				status = indexStatus;
		}
	}

	if (attribute != NULL) {
		if (status != B_OK && isWritten && (uint64)pos < (uint64)oldLength) {
			// The caller takes the transaction back, and with it the index. The
			// data is not in it: put back what the index has (#6360).
			size_t length = oldLength - pos;
			const status_t restoreStatus = attribute->WriteAt(transaction, pos,
				oldBuffer + pos, &length);
			if (restoreStatus != B_OK || length < oldLength - pos) {
				INFORM(("attribute \"%s\" of node %" B_PRIdINO " does not have "
					"its old value back: %s\n", name, ID(),
					strerror(restoreStatus)));
			}
		}
		attribute->WriteLockInTransaction(transaction);
		ReleaseAttribute(attribute);
	}
	// SPDX-SnippetEnd

	if (_created != NULL)
		*_created = created;

	return status;
}


/*!	Removes the specified attribute from the inode.
	This is a high-level attribute function that understands attributes
	in the small_data section as well as real attribute files.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	\a _indexFailed tells whether an error is one of the index: the attribute can
	be left in it then.
*/
status_t
Inode::RemoveAttribute(Transaction& transaction, const char* name,
	bool* _indexFailed)
// SPDX-SnippetEnd
{
	Index index(fVolume);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (_indexFailed != NULL)
		*_indexFailed = false;
	const status_t openStatus = index.SetTo(name);
	if (openStatus != B_OK && openStatus != B_ENTRY_NOT_FOUND
		&& openStatus != B_BAD_INDEX) {
		if (_indexFailed != NULL)
			*_indexFailed = true;
		return openStatus;
	}
	bool hasIndex = openStatus == B_OK;
	// SPDX-SnippetEnd
	NodeGetter node(fVolume);
	status_t status = node.SetTo(this);
	if (status != B_OK)
		return status;

	// update index for attributes in the small_data section
	{
		RecursiveLocker _(fSmallDataLock);

		small_data* smallData = FindSmallData(node.Node(), name);
		if (smallData != NULL) {
			uint32 length = smallData->DataSize();
			if (length > MAX_INDEX_KEY_LENGTH)
				length = MAX_INDEX_KEY_LENGTH;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (an empty value is not in the index: B_BAD_VALUE)
			status = index.Update(transaction, name, smallData->Type(),
				smallData->Data(), length, NULL, 0, this);
			if (is_index_incomplete(status) && status != B_BAD_VALUE)
				return status;
			// SPDX-SnippetEnd
		}
	}

	status = _RemoveSmallData(transaction, node, name);
	if (status == B_ENTRY_NOT_FOUND && !Attributes().IsZero()) {
		// remove the attribute file if it exists
		status = _RemoveAttribute(transaction, name, hasIndex, &index);
		if (status == B_OK) {
			Node().status_change_time = HOST_ENDIAN_TO_BFS_INT64(
				bfs_inode::ToInode(real_time_clock_usecs()));
			WriteBack(transaction);
		}
	}

	return status;
}


/*!	Returns the attribute inode with the specified \a name, in case it exists.
	This method can only return real attribute files; the attributes in the
	small data section are ignored.
*/
status_t
Inode::GetAttribute(const char* name, Inode** _attribute)
{
	// does this inode even have attributes?
	if (Attributes().IsZero())
		return B_ENTRY_NOT_FOUND;

	Vnode vnode(fVolume, Attributes());
	Inode* attributes;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t vnodeStatus = vnode.Get(&attributes);
	if (vnodeStatus != B_OK) {
		FATAL(("get_vnode() failed in Inode::GetAttribute(name = \"%s\")\n",
			name));
		// (there are attributes)
		return vnodeStatus == B_ENTRY_NOT_FOUND ? B_BUSY : vnodeStatus;
	}
	// SPDX-SnippetEnd

	BPlusTree* tree = attributes->Tree();
	if (tree == NULL)
		return B_BAD_VALUE;

	InodeReadLocker locker(attributes);

	ino_t id;
	status_t status = tree->Find((uint8*)name, (uint16)strlen(name), &id);
	if (status == B_OK) {
		Vnode vnode(fVolume, id);
		Inode* inode;
		// Check if the attribute is really an attribute
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status = vnode.Get(&inode);
		if (status != B_OK)
			return status == B_ENTRY_NOT_FOUND ? B_BUSY : status;
		if (!inode->IsAttribute())
			return B_ERROR;
		// SPDX-SnippetEnd

		*_attribute = inode;
		vnode.Keep();
		return B_OK;
	}

	return status;
}


void
Inode::ReleaseAttribute(Inode* attribute)
{
	if (attribute == NULL)
		return;

	put_vnode(fVolume->FSVolume(), attribute->ID());
}


status_t
Inode::CreateAttribute(Transaction& transaction, const char* name, uint32 type,
	Inode** attribute)
{
	// do we need to create the attribute directory first?
	if (Attributes().IsZero()) {
		status_t status = Inode::Create(transaction, this, NULL,
			S_ATTR_DIR | S_DIRECTORY | 0666, 0, 0, NULL);
		if (status < B_OK)
			RETURN_ERROR(status);
	}
	Vnode vnode(fVolume, Attributes());
	Inode* attributes;
	if (vnode.Get(&attributes) < B_OK)
		return B_ERROR;

	// Inode::Create() locks the inode for us
	return Inode::Create(transaction, attributes, name,
		S_ATTR | S_FILE | 0666, 0, type, NULL, NULL, attribute);
}


//	#pragma mark - directory tree


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
Inode::IsEmpty(status_t* _status)
// SPDX-SnippetEnd
{
	TreeIterator iterator(fTree);

	uint32 count = 0;
	char name[MAX_INDEX_KEY_LENGTH + 1];
	uint16 length;
	ino_t id;
	CachedNode cached;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status;
	while ((status = iterator.GetNextEntry(cached, name, &length,
			MAX_INDEX_KEY_LENGTH + 1, &id)) == B_OK) {
		if ((Mode() & (S_ATTR_DIR | S_INDEX_DIR)) != 0)
			return false;

		// Unlike index and attribute directories, directories
		// for standard files always contain ".", and "..", so
		// we need to ignore those two
		if (++count > 2 || (strcmp(".", name) != 0 && strcmp("..", name) != 0))
			return false;
	}
	// What cannot be read may have files: they would be lost with the folder.
	if (status != B_ENTRY_NOT_FOUND && _status != NULL)
		*_status = status;
	return status == B_ENTRY_NOT_FOUND;
	// SPDX-SnippetEnd
}


status_t
Inode::ContainerContentsChanged(Transaction& transaction)
{
	ASSERT(!InLastModifiedIndex());

	Node().last_modified_time = Node().status_change_time
		= HOST_ENDIAN_TO_BFS_INT64(bfs_inode::ToInode(real_time_clock_usecs()));

	return WriteBack(transaction);
}


//	#pragma mark - data stream


/*!	Computes the number of bytes this inode occupies in the file system.
	This includes the file meta blocks used for maintaining its data stream.

	TODO: However, the attributes in extra files are not really accounted for;
	depending on the speed penalty, this should be changed, though (the value
	could be cached in the inode structure or Inode object, though).
*/
off_t
Inode::AllocatedSize() const
{
	if (IsSymLink() && (Flags() & INODE_LONG_SYMLINK) == 0) {
		// This symlink does not have a data stream
		return Node().InodeSize();
	}

	const data_stream& data = Node().data;
	uint32 blockSize = fVolume->BlockSize();
	off_t size = blockSize;

	if (data.MaxDoubleIndirectRange() != 0) {
		off_t doubleIndirectSize = data.MaxDoubleIndirectRange()
			- data.MaxIndirectRange();
		int32 indirectSize = double_indirect_max_indirect_size(
			data.double_indirect.Length(), fVolume->BlockSize());

		size += (2 * data.double_indirect.Length()
				+ doubleIndirectSize / indirectSize)
			* blockSize + data.MaxDoubleIndirectRange();
	} else if (data.MaxIndirectRange() != 0)
		size += data.indirect.Length() + data.MaxIndirectRange();
	else
		size += data.MaxDirectRange();

	if (!Node().attributes.IsZero()) {
		// TODO: to make this exact, we'd had to count all attributes
		size += 2 * blockSize;
			// 2 blocks, one for the attributes inode, one for its B+tree
	}

	return size;
}


/*!	Finds the block_run where "pos" is located in the data_stream of
	the inode.
	If successful, "offset" will then be set to the file offset
	of the block_run returned; so "pos - offset" is for the block_run
	what "pos" is for the whole stream.
	The caller has to make sure that "pos" is inside the stream.
*/
status_t
Inode::FindBlockRun(off_t pos, block_run& run, off_t& offset) const
{
	const data_stream* data = &Node().data;

	// find matching block run

	if (data->MaxIndirectRange() > 0 && pos >= data->MaxDirectRange()) {
		if (data->MaxDoubleIndirectRange() > 0
			&& pos >= data->MaxIndirectRange()) {
			// access to double indirect blocks

			CachedBlock cached(fVolume);

			int32 runsPerBlock;
			int32 directSize;
			int32 indirectSize;
			get_double_indirect_sizes(data->double_indirect.Length(),
				fVolume->BlockSize(), runsPerBlock, directSize, indirectSize);
			if (directSize <= 0 || indirectSize <= 0)
				RETURN_ERROR(B_BAD_DATA);

			off_t start = pos - data->MaxIndirectRange();
			int32 index = start / indirectSize;

			status_t status = cached.SetTo(fVolume->ToBlock(
				data->double_indirect) + index / runsPerBlock);
			if (status != B_OK)
				RETURN_ERROR(status);

			block_run* indirect = (block_run*)cached.Block();
			int32 current = (start % indirectSize) / directSize;

			status = cached.SetTo(fVolume->ToBlock(indirect[
				index % runsPerBlock]) + current / runsPerBlock);
			if (status != B_OK)
				RETURN_ERROR(status);

			indirect = (block_run*)cached.Block();
			run = indirect[current % runsPerBlock];
			if (run.Length() != data->double_indirect.Length())
				RETURN_ERROR(B_BAD_DATA);

			offset = data->MaxIndirectRange() + (index * indirectSize)
				+ (current * directSize);
		} else {
			// access to indirect blocks

			int32 runsPerBlock = fVolume->BlockSize() / sizeof(block_run);
			off_t runBlockEnd = data->MaxDirectRange();

			CachedBlock cached(fVolume);
			off_t block = fVolume->ToBlock(data->indirect);

			for (int32 i = 0; i < data->indirect.Length(); i++) {
				status_t status = cached.SetTo(block + i);
				if (status != B_OK)
					RETURN_ERROR(status);

				block_run* indirect = (block_run*)cached.Block();
				int32 current = -1;
				while (++current < runsPerBlock) {
					if (indirect[current].IsZero())
						break;

					runBlockEnd += (uint32)indirect[current].Length()
						<< cached.BlockShift();
					if (runBlockEnd > pos) {
						run = indirect[current];
						offset = runBlockEnd - ((uint32)run.Length()
							<< cached.BlockShift());
						return fVolume->ValidateBlockRun(run);
					}
				}
			}
			RETURN_ERROR(B_ERROR);
		}
	} else {
		// access from direct blocks

		off_t runBlockEnd = 0LL;
		int32 current = -1;

		while (++current < NUM_DIRECT_BLOCKS) {
			if (data->direct[current].IsZero())
				break;

			runBlockEnd += (uint32)data->direct[current].Length()
				<< fVolume->BlockShift();
			if (runBlockEnd > pos) {
				run = data->direct[current];
				offset = runBlockEnd
					- ((uint32)run.Length() << fVolume->BlockShift());
				return fVolume->ValidateBlockRun(run);
			}
		}

		RETURN_ERROR(B_ENTRY_NOT_FOUND);
	}
	return fVolume->ValidateBlockRun(run);
}


status_t
Inode::ReadAt(off_t pos, uint8* buffer, size_t* _length)
{
	return file_cache_read(FileCache(), pos, buffer, _length);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	With \a append, the data goes to the end of the file, and \a pos is not
	used.
*/
status_t
Inode::WriteAt(Transaction& transaction, off_t pos, const uint8* buffer,
	size_t* _length, bool append)
// SPDX-SnippetEnd
{
	InodeReadLocker locker(this);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (IsAborted()) {
		*_length = 0;
		return B_ENTRY_NOT_FOUND;
	}
	if (append)
		pos = Size();
	// SPDX-SnippetEnd

	// update the last modification time in memory, it will be written
	// back to the inode, and the index when the file is closed
	// TODO: should update the internal last modified time only at this point!
	Node().last_modified_time = Node().status_change_time
		= HOST_ENDIAN_TO_BFS_INT64(bfs_inode::ToInode(real_time_clock_usecs()));

	// TODO: support INODE_LOGGED!

	size_t length = *_length;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const bool behindContents
		= (uint64)pos + (uint64)length > (uint64)fFilledSize;
		// usually the same as behind the end, see FillGapWithZeros()
	// SPDX-SnippetEnd
	bool changeSize = (uint64)pos + (uint64)length > (uint64)Size();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	bool ownTransaction = !transaction.IsStarted();
		// a transaction started in here is one that only grows this file
	// SPDX-SnippetEnd

	// set/check boundaries for pos/length
	if (pos < 0)
		return B_BAD_VALUE;

	locker.Unlock();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A write that grows the file zeroes the gap between the old end and
	// its position after it has released fLock (the file cache's I/O takes
	// fLock itself). Another write that sees the new size must not land in
	// that gap before it is zeroed, or the zeroes overwrite it (concurrent
	// writers, like QEMU's I/O threads on a growing disk image, lost data
	// that way). fGapLock keeps them apart: exclusive for a growing write,
	// shared for the others, and always taken before fLock.
	bool gapLockedExclusively = changeSize || behindContents || append;
	if (gapLockedExclusively)
		rw_lock_write_lock(&fGapLock);
	else
		rw_lock_read_lock(&fGapLock);

	// the transaction doesn't have to be started already
	bool locked = false;
		// whether fLock was write locked along with the journal
	if (changeSize && !transaction.IsStarted()) {
		locked = _LockWithJournal(transaction);
		if (!locked)
			transaction.Start(fVolume, BlockNumber());
	}

	WriteLocker writeLocker(fLock, locked);

	if (append) {
		// Another program can have written there while this one waited. With
		// fGapLock the end stays where it is.
		pos = Size();
	}

	// Work around possible race condition: Someone might have shrunken the file
	// while we had no lock.
	if ((uint64)pos + (uint64)length > (uint64)fFilledSize) {
		if (!gapLockedExclusively) {
			// this write grows the file after all: it needs fGapLock
			// exclusively, which comes before fLock
			writeLocker.Unlock();
			rw_lock_read_unlock(&fGapLock);
			rw_lock_write_lock(&fGapLock);
			gapLockedExclusively = true;
			writeLocker.Lock();
		}
		if (!transaction.IsStarted()
			&& (uint64)pos + (uint64)length > (uint64)Size()) {
			writeLocker.Unlock();
			transaction.Start(fVolume, BlockNumber());
			writeLocker.Lock();
		}
	}

	// It had no lock for a while.
	const bool aborted = IsAborted();
	if (aborted || (!transaction.IsStarted()
			&& (uint64)pos + (uint64)length > (uint64)Size())) {
		// (without memory, the transaction cannot start)
		writeLocker.Unlock();
		if (gapLockedExclusively)
			rw_lock_write_unlock(&fGapLock);
		else
			rw_lock_read_unlock(&fGapLock);
		*_length = 0;
		return aborted ? B_ENTRY_NOT_FOUND : B_NO_MEMORY;
	}

	off_t oldSize = Size();
	off_t newSize = pos + length;
	status_t status = B_OK;
	bool grown = false;

	if ((uint64)pos + (uint64)length > (uint64)oldSize) {
		// let's grow the data stream to the size needed
		status = SetFileSize(transaction, newSize);
		if (status != B_OK) {
			*_length = 0;
			writeLocker.Unlock();
		} else {
			// TODO: In theory we would need to update the file size
			// index here as part of the current transaction - this might
			// just be a bit too expensive, but worth a try.

			// we need to write back the inode here because it has to
			// go into this transaction (we cannot wait until the file
			// is closed)
			status = WriteBack(transaction);
			grown = status == B_OK;

			if (status == B_OK && ownTransaction && transaction.IsStarted()) {
				// The new size is all this transaction has to do: the data
				// is not logged. Ending it here keeps the journal free
				// while the data is copied, which can wait for the page
				// writer (the modified page quota) and for its requests on
				// this file at the end; nothing else on the volume could
				// create, delete or extend a file meanwhile. fLock stays
				// with the transaction until then.
				WriteLockInTransaction(transaction);
				writeLocker.Unlock();
				status = transaction.Done();
				grown = status == B_OK;
					// (if not, the caller aborts the transaction)
			} else
				writeLocker.Unlock();
		}
	} else
		writeLocker.Unlock();

	if (status == B_OK) {
		// This can wait for the page writer. Most files get here without a
		// transaction. A new attribute or symbolic link has one, which has
		// locked it, and possibly the file that gets its first attribute and
		// a file that a rename replaces.
		if (transaction.IsStarted())
			transaction.ReleaseForPageWriter();

		if (fFilledSize < pos && gapLockedExclusively)
			status = FillGapWithZeros(fFilledSize, pos);

		// If we don't want to write anything, we can now return (we may
		// just have changed the file size using the position parameter)
		if (status == B_OK && length != 0) {
			status = gapLockedExclusively ? _Fill(pos, buffer, _length)
				: file_cache_write(FileCache(), pos, buffer, _length);
		}

		if (transaction.IsStarted())
			transaction.RegainFromPageWriter();
	}

	if (grown && (status != B_OK || *_length < length)) {
		// The file has its new size, but the data did not get there: take
		// back what holds none, or reading it would show what the blocks held
		// before. The write can also have stopped before the old end: what
		// the file had already stays. fGapLock keeps other writers out until
		// here.
		off_t keepSize = oldSize;
		if (status == B_OK && *_length > 0)
			keepSize = max_c(oldSize, pos + (off_t)*_length);

		status_t undoStatus = UndoGrowth(transaction, newSize, keepSize);
		if (!transaction.IsStarted())
			WaitForRemovedPages();
			// (else this is an attribute or a new symbolic link, and the
			// transaction can have locked other inodes, which the page writer
			// may need: see StartAttributeWrite())
		if (undoStatus != B_OK) {
			FATAL(("Could not take back the size of inode %" B_PRIdINO
				": %s!\n", ID(), strerror(undoStatus)));
			if (status == B_OK)
				status = undoStatus;
		}
	}

	if (gapLockedExclusively)
		rw_lock_write_unlock(&fGapLock);
	else
		rw_lock_read_unlock(&fGapLock);
	// SPDX-SnippetEnd

	if (transaction.IsStarted())
		WriteLockInTransaction(transaction);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status != B_OK) {
		// the file cache leaves the length alone when it fails
		*_length = 0;
		RETURN_ERROR(status);
	}
	return B_OK;
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Which pages behind fFilledSize were written to the disk, while a write fills
	them. Such a page can leave the memory and be read again before all of the
	write is there. Only the ones that _Fill() writes at once.
*/
struct Inode::FilledPages {
	static const off_t kCount = 256;

	off_t	first;
	bool	written[kCount];

	void SetTo(off_t size)
	{
		first = size / B_PAGE_SIZE;
		memset(written, 0, sizeof(written));
	}

	bool Has(off_t page) const
	{
		return page >= first && page < first + kCount && written[page - first];
	}
};


void
Inode::_InitSizes()
{
	mutex_init(&fSizesLock, "bfs inode sizes");
	fSafeSize = 0;
	fKnownSize = 0;
	fFilledSize = 0;
	fWrittenSize = 0;
	fContentsWriters = NULL;
	fCutInTransaction = false;
	fWasCut = false;
	fFilledPages = NULL;
	fNextUnsafe = NULL;
	fUnsafeLink = NULL;
	fSaveRound = 0;
}


/*!	Somebody writes the contents of the file, up to \a end. */
struct Inode::ContentsWriter {
	ContentsWriter*	next;
	off_t			end;
};


/*!	The file got shorter, in a transaction. */
void
Inode::_CutSizes(off_t size)
{
	fSafeSize = min_c(fSafeSize, size);

	MutexLocker _(fSizesLock);
	fFilledSize = min_c(fFilledSize, size);
	fWrittenSize = min_c(fWrittenSize, size);
	// There can be new blocks from here on before all of it is written. What is
	// before it stays where it was.
	for (ContentsWriter* writer = fContentsWriters; writer != NULL;
			writer = writer->next)
		writer->end = min_c(writer->end, size);
	fCutInTransaction = true;
	if (size == 0)
		fWasCut = true;
}


/*!	For what may have old contents in it (the swap file). In a transaction. */
void
Inode::SetSizeSafe()
{
	fSafeSize = Size();

	MutexLocker _(fSizesLock);
	fFilledSize = Size();
	fWrittenSize = Size();
}


/*!	The inode was not in memory for a while, and its size is not on the disk yet:
	Volume::KeepSize(). The contents are.
*/
void
Inode::RestoreSize(off_t size)
{
	fNode.data.size = HOST_ENDIAN_TO_BFS_INT64(size);
	fFilledSize = size;
	fWrittenSize = size;
	fVolume->AddUnsafeSize(this);
}


void
Inode::_SetFilled(off_t size)
{
	MutexLocker _(fSizesLock);
	if (size > fFilledSize) {
		fFilledSize = size;
		if (fFilledPages != NULL)
			fFilledPages->SetTo(size);
	}
}


/*!	Writes what makes the file longer (zeros without a \a buffer), from anywhere
	up to fFilledSize on. With fGapLock held exclusively. When it fails, a part
	can be there already.
*/
status_t
Inode::_Fill(off_t pos, const uint8* buffer, size_t* _length)
{
	FilledPages pages;
	{
		MutexLocker _(fSizesLock);
		pages.SetTo(fFilledSize);
		fFilledPages = &pages;
	}

	size_t left = *_length;
	status_t status = B_OK;
	while (left > 0) {
		// up to the end of a page
		size_t length = min_c((off_t)left,
			FilledPages::kCount * B_PAGE_SIZE - pos % B_PAGE_SIZE);
		size_t written = length;
		status = file_cache_write(FileCache(), pos, buffer, &written);
		if (status != B_OK)
			break;

		pos += written;
		left -= written;
		if (buffer != NULL)
			buffer += written;
		_SetFilled(pos);
		if (written < length)
			break;
	}

	{
		MutexLocker _(fSizesLock);
		fFilledPages = NULL;
	}
	if (IsSizeBehind())
		fVolume->AddUnsafeSize(this);
	if (status == B_OK)
		*_length -= left;
	return status;
}


/*!	Returns how many bytes from \a offset on, up to \a length, are the same:
	either to be read from the disk, or without contents, as the write that made
	the file longer has not been there yet. Such a part is zeros, whatever its
	blocks held before. The inode must be locked.
*/
off_t
Inode::ContentsAt(off_t offset, off_t length, bool* _hasContents)
{
	*_hasContents = true;
	if (offset + length <= fFilledSize || fFilledSize >= Size()
		|| offset >= Size())
		return length;

	MutexLocker _(fSizesLock);

	// The rest of the page at the end was written with it, but only as many
	// blocks as the file had.
	const off_t filled = round_up(fFilledSize,
		min_c((off_t)fVolume->BlockSize(), (off_t)B_PAGE_SIZE));
	if (offset < filled)
		return min_c(length, filled - offset);

	off_t page = offset / B_PAGE_SIZE;
	*_hasContents = fFilledPages != NULL && fFilledPages->Has(page);
	const off_t end = min_c(offset + length,
		round_up(Size(), fVolume->BlockSize()));
	do {
		page++;
	} while (page * B_PAGE_SIZE < end
		&& (fFilledPages != NULL && fFilledPages->Has(page)) == *_hasContents);
	return min_c(page * B_PAGE_SIZE, end) - offset;
}


/*!	These pages are on their way to the disk, so there are contents in them. */
void
Inode::PagesWritten(off_t offset, off_t length)
{
	if (offset + length <= fFilledSize || fFilledPages == NULL)
		return;

	MutexLocker _(fSizesLock);
	if (fFilledPages == NULL)
		return;
	const off_t first = fFilledPages->first;
	const off_t end = min_c((offset + length + B_PAGE_SIZE - 1) / B_PAGE_SIZE,
		first + FilledPages::kCount);
	for (off_t page = max_c(offset / B_PAGE_SIZE, first); page < end; page++)
		fFilledPages->written[page - first] = true;
}


/*!	Writes the contents of the file. Without a lock or a transaction: whoever
	writes the pages needs the lock of the inode. For \a failures see
	file_cache_write_back().
*/
status_t
Inode::WriteContents(class PageWriteFailures* failures)
{
	ContentsWriter writer;
	{
		MutexLocker _(fSizesLock);
		writer.end = fFilledSize;
		writer.next = fContentsWriters;
		fContentsWriters = &writer;
	}

	status_t status = file_cache_write_back(FileCache(), failures);

	MutexLocker _(fSizesLock);
	ContentsWriter** link = &fContentsWriters;
	while (*link != &writer)
		link = &(*link)->next;
	*link = writer.next;
	if (status == B_OK && fWrittenSize < writer.end)
		fWrittenSize = writer.end;
	return status;
}


status_t
Inode::_SaveSize(Transaction& transaction, bool updateIndex)
{
	mutex_lock(&fSizesLock);
	fSafeSize = max_c(fSafeSize, min_c(fWrittenSize, Size()));
	mutex_unlock(&fSizesLock);

	// (and the date, or the disk had the new contents with the old one)
	status_t status = updateIndex ? UpdateIndices(transaction, true, true)
		: B_OK;
	return status == B_OK ? WriteBack(transaction) : status;
}


// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Locks fLock and starts the \a transaction. Returns \c false when neither
	was done, as others kept the journal busy.
	The page writer's requests for this file hold fLock until they are on the
	disk, and it starts the next one as soon as fLock is free. Wait for them
	before the journal is locked, not with it: no other transaction on the volume
	could start meanwhile. Keeping fLock, the journal can only be tried (whoever
	has it may wait for fLock); if it is busy, wait for it without fLock and try
	again.
*/
bool
Inode::_LockWithJournal(Transaction& transaction)
{
	for (int32 tries = 0; tries < 4; tries++) {
		rw_lock_write_lock(&fLock);
		if (transaction.Start(fVolume, BlockNumber(), false) == B_OK)
			return true;
		rw_lock_write_unlock(&fLock);

		Journal* journal = fVolume->GetJournal(BlockNumber());
		if (journal == NULL)
			break;
		journal->WaitForLock();
	}
	return false;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Lets the disk know the size up to which the contents are there. An inode
	that is \a leaving the memory cannot be locked: nobody has it any more.
	Not within another transaction. Only when it is \a leaving, this does not
	always wait: canWait.
*/
status_t
Inode::SaveSize(bool canWait, bool leaving)
{
	if (!NeedsFileCache() || fSafeSize >= fWrittenSize)
		return B_OK;
	if (fVolume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	bool updateIndex = true;
	while (true) {
		Transaction transaction;
		WriteLocker locker(fLock, !leaving && _LockWithJournal(transaction),
			false);
		if (transaction.Start(fVolume, BlockNumber(), canWait) != B_OK)
			return canWait ? B_NO_MEMORY : B_WOULD_BLOCK;

		const off_t safeSize = fSafeSize;
		const off_t oldSize = OldSize();
		const off_t oldDate = OldLastModified();
		if (!leaving)
			WriteLockInTransaction(transaction);
		else if (!transaction.IsSeparate())
			return B_WOULD_BLOCK;
		locker.Unlock();
			// (the transaction has it now)

		if (IsDeleted() || IsAborted()) {
			transaction.Abort();
			return B_OK;
		}

		status_t status = _SaveSize(transaction, updateIndex);
		if (status == B_OK)
			status = transaction.Done();
		if (status == B_OK) {
			// UpdateIndices() notes it itself, but not when Done() failed.
			if (!updateIndex)
				NoteOldIndices();
			return B_OK;
		}

		transaction.Abort();
		if (leaving) {
			fSafeSize = safeSize;
			SetIndexedKeys(oldSize, oldDate);
		}
		if (!updateIndex)
			return status;
		// The index gets the size later (Volume::AddIndexRetry()). A damaged
		// one is left alone the next time.
		updateIndex = status == B_BAD_DATA;
	}
}


/*!	Writes the contents of a file that got longer, and then its size. After that
	a power cut leaves all of it. Without a lock or a transaction.
	What is written to the file meanwhile is for the next time.
*/
status_t
Inode::MakeSizeSafe(class PageWriteFailures* failures)
{
	const bool isBehind = IsSizeBehind() && FileCache() != NULL && !IsDeleted();
	return SaveWrittenSize(isBehind ? WriteContents(failures) : B_OK);
}


/*!	The second half of MakeSizeSafe(). \a written is what WriteContents()
	returned.
*/
status_t
Inode::SaveWrittenSize(status_t written)
{
	status_t status = written;
	if (status == B_OK && !IsDeleted())
		status = SaveSize(true);

	if (IsDeleted() || IsAborted()) {
		fVolume->RemoveUnsafeSize(this);
		return B_OK;
	}
	// (another write can make it longer at any time)
	fVolume->RemoveUnsafeSize(this, true);
	if (IsSizeBehind()) {
		// (also when it waits already: this was its turn, and it needs another)
		fVolume->AddUnsafeSize(this, status != B_OK, true);
	} else {
		fVolume->ForgetSize(ID());
		fWasCut = false;
	}
	return status;
}


/*!	Takes back a size that was set for data (or zeros) that did not all get
	into the file: \a grownSize is the size that was set, \a size what the file
	keeps. When the file has another size by now, someone cut it meanwhile, and
	it is left alone.

	Uses \a transaction if it is started, and one of its own otherwise. The
	caller must hold fGapLock exclusively, and not fLock.

	The size index follows in another transaction. It may fail (there may be
	no such index), and that must not keep the file at the wrong size. A
	change that got only half way into the index is not written either: the
	index keeps the size it had, and gets the new one later
	(Volume::AddIndexRetry()).
*/
status_t
Inode::UndoGrowth(Transaction& transaction, off_t grownSize, off_t size)
{
	Transaction ownTransaction;
	const bool useOwn = !transaction.IsStarted();
	Transaction& undo = useOwn ? ownTransaction : transaction;

	status_t status = undo.Start(fVolume, BlockNumber());
	if (status != B_OK)
		return status;

	WriteLockInTransaction(undo);
	if (Size() == grownSize)
		status = SetFileSize(undo, size);

	// If this fails, the end of the transaction restores the inode.
	if (status == B_OK && useOwn)
		status = undo.Done();

	// (files don't get here with a transaction, and only they are in the
	// index)
	if (status != B_OK || !useOwn || !InSizeIndex())
		return status;

	Transaction indexTransaction;
	if (indexTransaction.Start(fVolume, BlockNumber()) != B_OK) {
		NoteOldIndices();
		return B_OK;
	}

	// bfs_write_stat(), or closing the file elsewhere, may have put the size
	// that was taken back in the index already
	WriteLockInTransaction(indexTransaction);
	if (OldSize() == grownSize && Size() != grownSize && !IsDeleted()) {
		status = UpdateIndices(indexTransaction, true, false);
		if (status == B_OK)
			status = indexTransaction.Done();
		if (status != B_OK) {
			indexTransaction.Abort();
			NoteOldIndices();
		}
	}
	return B_OK;
}


/*!	Puts the size and/or the date of the inode in the indices. When both are in,
	it tells the live queries. Otherwise they hear nothing, and an error is
	returned: the caller has to abort the transaction then, and
	Volume::AddIndexRetry() has the inode. After B_BAD_DATA the caller can do it
	again at once: the index that is damaged is left alone from then on. When the transaction fails later, the
	caller has to call NoteOldIndices() after its end.
*/
status_t
Inode::UpdateIndices(Transaction& transaction, bool size, bool date)
{
	const off_t oldSize = OldSize();
	const off_t newSize = IndexSize();
	const off_t oldDate = OldLastModified();
	const off_t newDate = LastModified();
	size = size && InSizeIndex() && oldSize != newSize;
	date = date && InLastModifiedIndex() && oldDate != newDate;

	Index index(fVolume);
	status_t status = B_OK;
	if (size) {
		status = index.Update(transaction, "size", B_INT64_TYPE,
			(const uint8*)&oldSize, sizeof(oldSize), (const uint8*)&newSize,
			sizeof(newSize), this, false);
		// (also when checkfs has to make the index again: it asks for this)
		if (!is_index_incomplete(status))
			fOldSize = newSize;
	}
	if (date && !is_index_incomplete(status)) {
		status = index.Update(transaction, "last_modified", B_INT64_TYPE,
			(const uint8*)&oldDate, sizeof(oldDate), (const uint8*)&newDate,
			sizeof(newDate), this, false);
		// (also without the index, see Index::UpdateLastModified())
		if (!is_index_incomplete(status))
			UpdateOldLastModified();
	}
	if (status == B_BAD_DATA) {
		// the caller does it again, and then without that index
		return status;
	}
	if (is_index_incomplete(status)) {
		// a damaged index can refuse every file: see retry_indices()
		if (fVolume->AddIndexRetry(ID()) <= Volume::kMaxIndexRefusals) {
			FATAL(("Could not update the indices for inode %" B_PRIdINO
				": %s!\n", ID(), strerror(status)));
		}
		return status;
	}

	if (size) {
		fVolume->UpdateLiveQueries(this, "size", B_INT64_TYPE,
			(const uint8*)&oldSize, sizeof(oldSize), (const uint8*)&newSize,
			sizeof(newSize));
	}
	if (date) {
		fVolume->UpdateLiveQueries(this, "last_modified", B_INT64_TYPE,
			(const uint8*)&oldDate, sizeof(oldDate), (const uint8*)&newDate,
			sizeof(newDate));
	}
	if (!_HasOldIndices())
		fVolume->RemoveIndexRetry(ID());
	return B_OK;
}


/*!	What changed since this was called last, as B_STAT_* flags: programs that
	watch the file have to be told. The indices cannot say that, they can have
	the new size long before the file is closed.
*/
uint32
Inode::TakeStatChanges()
{
	const off_t size = Size();
	const off_t date = LastModified();

	MutexLocker _(fSizesLock);
	const uint32 changes = (fToldSize != size ? B_STAT_SIZE : 0)
		| (fToldDate != date ? B_STAT_MODIFICATION_TIME : 0);
	fToldSize = size;
	fToldDate = date;
	return changes;
}


/*!	After a transaction with UpdateIndices() failed, or did not start: when the
	indices have another size or date than the inode, they are tried again later.
	The caller may not have a transaction.
*/
void
Inode::NoteOldIndices()
{
	InodeReadLocker locker(this);
	if (_HasOldIndices() && !IsDeleted() && !IsAborted())
		fVolume->AddIndexRetry(ID());
}


bool
Inode::_HasOldIndices()
{
	return (InSizeIndex() && OldSize() != IndexSize())
		|| (InLastModifiedIndex() && OldLastModified() != LastModified());
}
// SPDX-SnippetEnd


/*!	Fills the gap between the old file size and the new file size
	with zeros.
	It's more or less a copy of Inode::WriteAt() but it can handle
	length differences of more than just 4 GB, and it never uses
	the log, even if the INODE_LOGGED flag is set.
*/
status_t
Inode::FillGapWithZeros(off_t pos, off_t newSize)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// When a file could not be cut again after a failed write, there is a part
	// before pos without contents.
	pos = min_c(pos, fFilledSize);
	// SPDX-SnippetEnd

	while (pos < newSize) {
		size_t size;
		if (newSize > pos + 1024 * 1024 * 1024)
			size = 1024 * 1024 * 1024;
		else
			size = newSize - pos;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t status = _Fill(pos, NULL, &size);
		// SPDX-SnippetEnd
		if (status < B_OK)
			return status;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Nothing is written when the file was cut meanwhile: don't try that
		// forever.
		if (size == 0)
			return B_IO_ERROR;
		// SPDX-SnippetEnd

		pos += size;
	}

	return B_OK;
}


/*!	Allocates \a length blocks, and clears their contents. Growing
	the indirect and double indirect range uses this method.
	The allocated block_run is saved in "run"
*/
status_t
Inode::_AllocateBlockArray(Transaction& transaction, block_run& run,
	size_t length, bool variableSize)
{
	if (!run.IsZero())
		return B_BAD_VALUE;

	status_t status = fVolume->Allocate(transaction, this, length, run,
		variableSize ? 1 : length);
	if (status != B_OK)
		return status;

	// make sure those blocks are empty
	CachedBlock cached(fVolume);
	off_t block = fVolume->ToBlock(run);

	for (int32 i = 0; i < run.Length(); i++) {
		status = cached.SetToWritable(transaction, block + i, true);
		if (status != B_OK)
			return status;
	}
	return B_OK;
}


/*! Adds \a run to \a dataStream, allocating indirection blocks if necessary.
	If the block run cannot be added as is, due to constraints on block run
	size in the double indirect range, \a rest is set to the number of blocks
	that need to be shaved off the run and the function returns.

	If the physical stream size ends up larger than \a targetSize, the stream
	size is set to the target file size.
*/
status_t
Inode::_AddBlockRun(Transaction& transaction, data_stream* dataStream,
	block_run run, off_t targetSize, int32* rest)
{
	status_t status;

	if (rest)
		*rest = 0;

	bool cutSize = targetSize < dataStream->Size()
		+ (run.Length() << fVolume->BlockShift());
		// if adding this block_run means overshooting the target stream size,
		// we need to set dataStream->size to targetSize.

	// Direct block range

	if (dataStream->Size() <= dataStream->MaxDirectRange()) {
		// let's try to put them into the direct block range
		int32 free = 0;
		for (; free < NUM_DIRECT_BLOCKS; free++) {
			if (dataStream->direct[free].IsZero())
				break;
		}

		if (free < NUM_DIRECT_BLOCKS) {
			// can we merge the last allocated run with the new one?
			int32 last = free - 1;
			if (free > 0 && dataStream->direct[last].MergeableWith(run)) {
				dataStream->direct[last].length = HOST_ENDIAN_TO_BFS_INT16(
					dataStream->direct[last].Length() + run.Length());
			} else
				dataStream->direct[free] = run;

			dataStream->max_direct_range = HOST_ENDIAN_TO_BFS_INT64(
				dataStream->MaxDirectRange()
				+ run.Length() * fVolume->BlockSize());
			dataStream->size = cutSize ? HOST_ENDIAN_TO_BFS_INT64(targetSize)
				: dataStream->max_direct_range;
			return B_OK;
		}
	}

	// Indirect block range

	if (dataStream->Size() <= dataStream->MaxIndirectRange()
		|| !dataStream->MaxIndirectRange()) {
		CachedBlock cached(fVolume);
		block_run* runs = NULL;
		uint32 free = 0;
		off_t block;

		// if there is no indirect block yet, create one
		if (dataStream->indirect.IsZero()) {
			status = _AllocateBlockArray(transaction, dataStream->indirect,
				NUM_ARRAY_BLOCKS, true);
			if (status != B_OK)
				return status;

			dataStream->max_indirect_range = dataStream->max_direct_range;
			// insert the block_run in the first block
			status = cached.SetTo(dataStream->indirect);
			if (status != B_OK)
				return status;

			runs = (block_run*)cached.Block();
		} else {
			uint32 numberOfRuns = fVolume->BlockSize() / sizeof(block_run);
			block = fVolume->ToBlock(dataStream->indirect);

			// search first empty entry
			int32 i = 0;
			for (; i < dataStream->indirect.Length(); i++) {
				status = cached.SetTo(block + i);
				if (status != B_OK)
					return status;

				runs = (block_run*)cached.Block();
				for (free = 0; free < numberOfRuns; free++)
					if (runs[free].IsZero())
						break;

				if (free < numberOfRuns)
					break;
			}
			if (i == dataStream->indirect.Length())
				runs = NULL;
		}

		if (runs != NULL) {
			// try to insert the run to the last one - note that this
			// doesn't take block borders into account, so it could be
			// further optimized
			cached.MakeWritable(transaction);

			int32 last = free - 1;
			if (free > 0 && runs[last].MergeableWith(run)) {
				runs[last].length = HOST_ENDIAN_TO_BFS_INT16(
					runs[last].Length() + run.Length());
			} else
				runs[free] = run;

			dataStream->max_indirect_range = HOST_ENDIAN_TO_BFS_INT64(
				dataStream->MaxIndirectRange()
				+ (run.Length() << fVolume->BlockShift()));
			dataStream->size = cutSize ? HOST_ENDIAN_TO_BFS_INT64(targetSize)
				: dataStream->max_indirect_range;
			return B_OK;
		}
	}

	// Double indirect block range

	if (dataStream->Size() <= dataStream->MaxDoubleIndirectRange()
		|| !dataStream->max_double_indirect_range) {
		// We make sure here that we have this minimum allocated, so if
		// the allocation succeeds, we don't run into an endless loop.
		uint16 doubleIndirectBlockLength;
		if (!dataStream->max_double_indirect_range)
			doubleIndirectBlockLength = _DoubleIndirectBlockLength();
		else
			doubleIndirectBlockLength = dataStream->double_indirect.Length();

		if ((run.Length() % doubleIndirectBlockLength) != 0) {
			// The number of allocated blocks isn't a multiple of
			// 'doubleIndirectBlockLength', so we return and let the caller
			// change this. This can happen the first time the stream grows
			// into the double indirect range.
			if (rest) {
				*rest = run.Length() % doubleIndirectBlockLength;
				return B_OK;
			}

			// the caller didn't expect rest
			return B_BAD_VALUE;
		}

		// if there is no double indirect block yet, create one
		if (dataStream->double_indirect.IsZero()) {
			status = _AllocateBlockArray(transaction,
				dataStream->double_indirect, _DoubleIndirectBlockLength(),
				false);
			if (status != B_OK)
				return status;

			dataStream->max_double_indirect_range =
				dataStream->max_indirect_range;
		}

		// calculate the index where to insert the new blocks

		int32 runsPerBlock;
		int32 directSize;
		int32 indirectSize;
		get_double_indirect_sizes(dataStream->double_indirect.Length(),
			fVolume->BlockSize(), runsPerBlock, directSize, indirectSize);
		if (directSize <= 0 || indirectSize <= 0)
			return B_BAD_DATA;

		off_t start = dataStream->MaxDoubleIndirectRange()
			- dataStream->MaxIndirectRange();
		int32 indirectIndex = start / indirectSize;
		int32 index = (start % indirectSize) / directSize;
		int32 runsPerArray = runsPerBlock * doubleIndirectBlockLength;

		// distribute the blocks to the array and allocate
		// new array blocks when needed

		CachedBlock cached(fVolume);
		CachedBlock cachedDirect(fVolume);
		block_run* array = NULL;
		uint32 runLength = run.Length();

		while (run.length != 0) {
			// get the indirect array block
			if (array == NULL) {
				uint32 block = indirectIndex / runsPerBlock;
				if (block >= doubleIndirectBlockLength)
					return EFBIG;

				status = cached.SetTo(fVolume->ToBlock(
					dataStream->double_indirect) + block);
				if (status != B_OK)
					return status;

				array = (block_run*)cached.Block();
			}

			do {
				// do we need a new array block?
				if (array[indirectIndex % runsPerBlock].IsZero()) {
					cached.MakeWritable(transaction);

					status = _AllocateBlockArray(transaction,
						array[indirectIndex % runsPerBlock],
						dataStream->double_indirect.Length(), false);
					if (status != B_OK)
						return status;
				}

				status = cachedDirect.SetToWritable(transaction,
					fVolume->ToBlock(array[indirectIndex
						% runsPerBlock]) + index / runsPerBlock);
				if (status != B_OK)
					return status;

				block_run* runs = (block_run*)cachedDirect.Block();

				do {
					// insert the block_run into the array
					runs[index % runsPerBlock] = run;
					runs[index % runsPerBlock].length
						= HOST_ENDIAN_TO_BFS_INT16(doubleIndirectBlockLength);

					// alter the remaining block_run
					run.start = HOST_ENDIAN_TO_BFS_INT16(run.Start()
						+ doubleIndirectBlockLength);
					run.length = HOST_ENDIAN_TO_BFS_INT16(run.Length()
						- doubleIndirectBlockLength);
				} while ((++index % runsPerBlock) != 0 && run.length);
			} while ((index % runsPerArray) != 0 && run.length);

			if (index == runsPerArray)
				index = 0;
			if (++indirectIndex % runsPerBlock == 0) {
				array = NULL;
				index = 0;
			}
		}

		dataStream->max_double_indirect_range = HOST_ENDIAN_TO_BFS_INT64(
			dataStream->MaxDoubleIndirectRange()
			+ (runLength << fVolume->BlockShift()));
		dataStream->size = cutSize ? HOST_ENDIAN_TO_BFS_INT64(targetSize)
			: dataStream->max_double_indirect_range;

		return B_OK;
	}

	RETURN_ERROR(EFBIG);
}


/*!	Grows the stream to \a size, and fills the direct/indirect/double indirect
	ranges with the runs.
	This method will also determine the size of the preallocation, if any.
*/
status_t
Inode::_GrowStream(Transaction& transaction, off_t size)
{
	data_stream* data = &Node().data;

	// is the data stream already large enough to hold the new size?
	// (can be the case with preallocated blocks)
	if (size < data->MaxDirectRange()
		|| size < data->MaxIndirectRange()
		|| size < data->MaxDoubleIndirectRange()) {
		data->size = HOST_ENDIAN_TO_BFS_INT64(size);
		return B_OK;
	}

	// how many bytes are still needed? (unused ranges are always zero)
	uint16 minimum = 1;
	off_t bytes;
	if (data->Size() < data->MaxDoubleIndirectRange()) {
		bytes = size - data->MaxDoubleIndirectRange();
		// The double indirect range can only handle multiples of
		// its base length
		minimum = data->double_indirect.Length();
	} else if (data->Size() < data->MaxIndirectRange())
		bytes = size - data->MaxIndirectRange();
	else if (data->Size() < data->MaxDirectRange())
		bytes = size - data->MaxDirectRange();
	else {
		// no preallocation left to be used
		bytes = size - data->Size();
		if (data->MaxDoubleIndirectRange() > 0)
			minimum = data->double_indirect.Length();
	}

	// do we have enough free blocks on the disk?
	off_t blocksNeeded = (bytes + fVolume->BlockSize() - 1)
		>> fVolume->BlockShift();
	if (blocksNeeded > fVolume->FreeBlocks())
		return B_DEVICE_FULL;

	off_t blocksRequested = blocksNeeded;
		// because of preallocations and partial allocations, the number of
		// blocks we need to allocate may be different from the one we request
		// from the block allocator

	// Should we preallocate some blocks?
	// Attributes, attribute directories, and long symlinks usually won't get
	// that big, and should stay close to the inode - preallocating could be
	// counterproductive.
	// Also, if free disk space is tight, don't preallocate.
	if (!IsAttribute() && !IsAttributeDirectory() && !IsSymLink()
		&& fVolume->FreeBlocks() > 128) {
		off_t roundTo = 0;
		if (IsFile()) {
			// Request preallocated blocks depending on the file size and growth
			if (size < 1 * 1024 * 1024 && bytes < 512 * 1024) {
				// Preallocate 64 KB for file sizes <1 MB and grow rates <512 KB
				roundTo = 65536 >> fVolume->BlockShift();
			} else if (size < 32 * 1024 * 1024 && bytes <= 1 * 1024 * 1024) {
				// Preallocate 512 KB for file sizes between 1 MB and 32 MB, and
				// grow rates smaller than 1 MB
				roundTo = (512 * 1024) >> fVolume->BlockShift();
			} else {
				// Preallocate 1/16 of the file size (ie. 4 MB for 64 MB,
				// 64 MB for 1 GB)
				roundTo = size >> (fVolume->BlockShift() + 4);
			}
		} else if (IsIndex()) {
			// Always preallocate 64 KB for index directories
			roundTo = 65536 >> fVolume->BlockShift();
		} else {
			// Preallocate only 4 KB - directories only get trimmed when their
			// vnode is flushed, which might not happen very often.
			roundTo = 4096 >> fVolume->BlockShift();
		}
		if (roundTo > 1) {
			// Round to next "roundTo" block count
			blocksRequested = ((blocksNeeded + roundTo) / roundTo) * roundTo;
		}
	}

	while (blocksNeeded > 0) {
		// the requested blocks do not need to be returned with a
		// single allocation, so we need to iterate until we have
		// enough blocks allocated

		// If data has a double_indirect block, we're adding block_run:s to
		// the double indirect range.
		if (!data->double_indirect.IsZero())
			minimum = data->double_indirect.Length();

		if (minimum > 1) {
			// make sure that "blocks" is a multiple of minimum
			blocksRequested = round_up(blocksRequested, minimum);
		}

		block_run run;
		status_t status = fVolume->Allocate(transaction, this, blocksRequested,
			run, minimum);
		if (status != B_OK)
			return status;

		// okay, we have the needed blocks, so just distribute them to the
		// different ranges of the stream (direct, indirect & double indirect)

		blocksNeeded -= run.Length();
		// don't preallocate if the first allocation was already too small
		blocksRequested = blocksNeeded;

		int32 rest;
		status = _AddBlockRun(transaction, data, run, size, &rest);
		if (status != B_OK)
			return status;

		if (rest != 0) {
			// We've entered the double indirect range, and the number of
			// allocated blocks isn't a multiple of 'doubleIndirectBlockLength'

			minimum = _DoubleIndirectBlockLength();

			// Free the remaining blocks that don't fit into this multiple.
			run.length = HOST_ENDIAN_TO_BFS_INT16(run.Length() - rest);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (nothing was written to them)
			status = fVolume->Allocator().FreeUnused(transaction,
				block_run::Run(run.AllocationGroup(),
				run.Start() + run.Length(), rest));
			// SPDX-SnippetEnd
			if (status != B_OK)
				return status;

			blocksNeeded += rest;
			blocksRequested = round_up(blocksNeeded, minimum);

			// Are there any blocks left in the run? If not, allocate
			// a new one
			if (run.length == 0)
				continue;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			// Add what is left of the run: blocksNeeded already counts it
			// as added, and nothing else would know about its blocks.
			status = _AddBlockRun(transaction, data, run, size, NULL);
			if (status != B_OK)
				return status;
			// SPDX-SnippetEnd
		}
	}
	// update the size of the data stream
	data->size = HOST_ENDIAN_TO_BFS_INT64(size);

	return B_OK;
}


size_t
Inode::_DoubleIndirectBlockLength() const
{
	if (fVolume->BlockSize() > DOUBLE_INDIRECT_ARRAY_SIZE)
		return 1;

	return DOUBLE_INDIRECT_ARRAY_SIZE / fVolume->BlockSize();
}


/*!	Frees the statically sized array of the double indirect part of a data
	stream.
*/
status_t
Inode::_FreeStaticStreamArray(Transaction& transaction, int32 level,
	block_run run, off_t size, off_t offset, off_t& max)
{
	int32 indirectSize;
	if (level == 0) {
		indirectSize = double_indirect_max_indirect_size(run.Length(),
			fVolume->BlockSize());
	} else {
		indirectSize = double_indirect_max_direct_size(run.Length(),
			fVolume->BlockSize());
	}
	if (indirectSize <= 0)
		return B_BAD_DATA;

	off_t start;
	if (size > offset)
		start = size - offset;
	else
		start = 0;

	int32 index = start / indirectSize;
	int32 runsPerBlock = fVolume->BlockSize() / sizeof(block_run);

	CachedBlock cached(fVolume);
	off_t blockNumber = fVolume->ToBlock(run);

	// set the file offset to the current block run
	offset += (off_t)index * indirectSize;

	for (int32 i = index / runsPerBlock; i < run.Length(); i++) {
		status_t status = cached.SetToWritable(transaction, blockNumber + i);
		if (status != B_OK)
			RETURN_ERROR(status);

		block_run* array = (block_run*)cached.WritableBlock();

		for (index = index % runsPerBlock; index < runsPerBlock; index++) {
			if (array[index].IsZero()) {
				// we also want to break out of the outer loop
				i = run.Length();
				break;
			}

			status_t status = B_OK;
			if (level == 0) {
				status = _FreeStaticStreamArray(transaction, 1, array[index],
					size, offset, max);
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 jmgasper
				// SPDX-License-Identifier: MIT
				if (status == B_OK && offset >= size) {
					// nothing of this array is used anymore: free its blocks
					// as well, not only the runs it pointed to
					status = fVolume->Free(transaction, array[index]);
				}
				// SPDX-SnippetEnd
			} else if (offset >= size)
				status = fVolume->Free(transaction, array[index]);
			else
				max = HOST_ENDIAN_TO_BFS_INT64(offset + indirectSize);

			if (status < B_OK)
				RETURN_ERROR(status);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			if (offset >= size) {
				array[index].SetTo(0, 0, 0);

				// The stream now ends before this run. When the new size
				// is on a run boundary, no run is kept to set "max" above,
				// and the stream claimed the freed runs as preallocated.
				if ((off_t)BFS_ENDIAN_TO_HOST_INT64(max) > offset)
					max = HOST_ENDIAN_TO_BFS_INT64(offset);
			}
			// SPDX-SnippetEnd

			offset += indirectSize;
		}
		index = 0;
	}
	return B_OK;
}


/*!	Frees all block_runs in the array which come after the specified size.
	It also trims the last block_run that contain the size.
	"offset" and "max" are maintained until the last block_run that doesn't
	have to be freed - after this, the values won't be correct anymore, but
	will still assure correct function for all subsequent calls.
	"max" is considered to be in file system byte order.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
Inode::_FreeStreamArray(Transaction& transaction, block_run* array,
	uint32 arrayLength, off_t size, off_t& offset, off_t& max, bool hold)
// SPDX-SnippetEnd
{
	PRINT(("FreeStreamArray: arrayLength %" B_PRId32 ", size %" B_PRIdOFF
		", offset %" B_PRIdOFF ", max %" B_PRIdOFF "\n", arrayLength, size,
		offset, max));

	off_t newOffset = offset;
	uint32 i = 0;
	for (; i < arrayLength; i++, offset = newOffset) {
		if (array[i].IsZero())
			break;

		newOffset += (off_t)array[i].Length() << fVolume->BlockShift();
		if (newOffset <= size)
			continue;

		block_run run = array[i];

		// determine the block_run to be freed
		if (newOffset > size && offset < size) {
			// free partial block_run (and update the original block_run)
			run.start = HOST_ENDIAN_TO_BFS_INT16(array[i].Start()
				+ ((size + fVolume->BlockSize() - 1 - offset)
					>> fVolume->BlockShift()));
				// round to next block
			array[i].length = HOST_ENDIAN_TO_BFS_INT16(run.Start()
				- array[i].Start());
			run.length = HOST_ENDIAN_TO_BFS_INT16(run.Length()
				- array[i].Length());

			if (run.length == 0)
				continue;

			// update maximum range
			max = HOST_ENDIAN_TO_BFS_INT64(offset + ((off_t)array[i].Length()
				<< fVolume->BlockShift()));
		} else {
			// free the whole block_run
			array[i].SetTo(0, 0, 0);

			if ((off_t)BFS_ENDIAN_TO_HOST_INT64(max) > offset)
				max = HOST_ENDIAN_TO_BFS_INT64(offset);
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t status = hold ? fVolume->Free(transaction, run)
			: fVolume->Allocator().FreeUnused(transaction, run);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
	}
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Frees everything after \a size. \a hold may only be \c false when these are
	preallocated blocks: they were found by the allocator, so the log does not
	have older contents of them, and nobody wrote to them, as they never were
	inside the size of the file: what is cut off when a file gets shorter is freed
	at once. The blocks with the arrays of runs are always held, and so is all of
	the double indirect range.
*/
status_t
Inode::_ShrinkStream(Transaction& transaction, off_t size, bool hold)
// SPDX-SnippetEnd
{
	data_stream* data = &Node().data;
	status_t status;

	if (data->MaxDoubleIndirectRange() > size) {
		off_t maxDoubleIndirect = data->max_double_indirect_range;
			// gcc 4 work-around: "error: cannot bind packed field
			// 'data->data_stream::max_double_indirect_range' to 'off_t&'"
		status = _FreeStaticStreamArray(transaction, 0, data->double_indirect,
			size, data->MaxIndirectRange(), maxDoubleIndirect);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// (also after an error: the runs before it are gone)
		data->max_double_indirect_range = maxDoubleIndirect;
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd

		if (size <= data->MaxIndirectRange()) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status = fVolume->Free(transaction, data->double_indirect);
			if (status != B_OK)
				return status;
			// SPDX-SnippetEnd
			data->double_indirect.SetTo(0, 0, 0);
			data->max_double_indirect_range = 0;
		}
	}

	if (data->MaxIndirectRange() > size) {
		CachedBlock cached(fVolume);
		off_t block = fVolume->ToBlock(data->indirect);
		off_t offset = data->MaxDirectRange();

		for (int32 i = 0; i < data->indirect.Length(); i++) {
			status = cached.SetToWritable(transaction, block + i);
			if (status != B_OK)
				return status;

			block_run* array = (block_run*)cached.WritableBlock();

			off_t maxIndirect = data->max_indirect_range;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status = _FreeStreamArray(transaction, array, fVolume->BlockSize()
				/ sizeof(block_run), size, offset, maxIndirect, hold);
			data->max_indirect_range = maxIndirect;
			if (status != B_OK)
				return status;
			// SPDX-SnippetEnd
		}
		if (data->max_direct_range == data->max_indirect_range) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status = fVolume->Free(transaction, data->indirect);
			if (status != B_OK)
				return status;
			// SPDX-SnippetEnd
			data->indirect.SetTo(0, 0, 0);
			data->max_indirect_range = 0;
		}
	}

	if (data->MaxDirectRange() > size) {
		off_t offset = 0;
		off_t maxDirect = data->max_direct_range;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status = _FreeStreamArray(transaction, data->direct, NUM_DIRECT_BLOCKS,
			size, offset, maxDirect, hold);
		data->max_direct_range = maxDirect;
		// SPDX-SnippetEnd
		if (status != B_OK)
			return status;
	}

	data->size = HOST_ENDIAN_TO_BFS_INT64(size);
	return B_OK;
}


status_t
Inode::SetFileSize(Transaction& transaction, off_t size)
{
	if (size < 0)
		return B_BAD_VALUE;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The number of its blocks is rounded up below.
	if (size > INT64_MAX - (off_t)fVolume->BlockSize())
		return B_FILE_TOO_LARGE;
	// It has its target where a file has its data stream, so what looks like
	// block runs and a size is text.
	if (IsSymLink() && (Flags() & INODE_LONG_SYMLINK) == 0)
		return B_BAD_VALUE;
	// It is not on the disk, so blocks that it gets would never be freed, or be
	// freed when they belong to another file.
	if (IsAborted())
		return B_ENTRY_NOT_FOUND;
	// SPDX-SnippetEnd

	off_t oldSize = Size();

	if (size == oldSize)
		return B_OK;

	T(Resize(this, oldSize, size, false));

	// should the data stream grow or shrink?
	status_t status;
	if (size > oldSize) {
		status = _GrowStream(transaction, size);
		if (status < B_OK) {
			// if the growing of the stream fails, the whole operation
			// fails, so we should shrink the stream to its former size
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (nothing was written to what it got)
			_ShrinkStream(transaction, oldSize, false);
			// SPDX-SnippetEnd
		}
	} else
		status = _ShrinkStream(transaction, size);

	if (status < B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (size < oldSize) {
		fRemovedPages++;
		_CutSizes(size);
	}
	// SPDX-SnippetEnd
	file_cache_set_size(FileCache(), size);
	file_map_set_size(Map(), size);

	return WriteBack(transaction);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Waits until the page writer is done with the pages that SetFileSize() took
	out of the file cache when it made the file shorter. It has marked all pages
	of a run as busy before it calls bfs_io() for each part of them. Without this
	it can call bfs_io() for an old page after the file was cut, has grown again
	and got new data at that place.

	The run can have pages of any file of the volume, and bfs_io() needs the
	fLock of each. So nobody may wait here with the fLock of a file or attribute
	held, also not one that is only locked in the transaction. bfs_io() needs
	neither fGapLock nor the journal, and nobody waits for one of these two with
	the fLock of an inode with pages held (WriteAt() only tries the journal).

	This is for files. The caller holds fGapLock exclusively, which a write needs
	to make the file larger, and no transaction.

	A write to an attribute can have locked the inode it belongs to, to give it
	an attribute directory. It must not call this: see StartAttributeWrite().
	While it copies its data, it waits for the page writer as well: see
	Transaction::ReleaseForPageWriter().
*/
void
Inode::WaitForRemovedPages()
{
	if (FileCache() != NULL)
		file_cache_wait_for_removed_pages(FileCache());
}


/*!	Starts the transaction for a write to the attribute \a name of this inode.
	When the attribute got shorter before, this first waits for the pages it lost
	(see WaitForRemovedPages()), and does that without any lock: the transaction
	is ended for it, and has changed nothing yet.

	An attribute only gets shorter, and only grows, in a transaction. There is
	one at a time, and fRemovedPages counts how often it got shorter. So when the
	number is still the same after the wait, with the new transaction started,
	there are no old pages left, and the caller can make the attribute longer in
	this transaction. An attribute that is created in the transaction is a new
	inode and has no old pages.
*/
status_t
Inode::StartAttributeWrite(Transaction& transaction, const char* name)
{
	Inode* waitedFor = NULL;
	uint32 removedPages = 0;
	status_t status;

	while (true) {
		status = transaction.Start(fVolume, BlockNumber());
		if (status != B_OK)
			break;

		Inode* attribute;
		if (GetAttribute(name, &attribute) != B_OK)
			break;

		if (attribute == waitedFor)
			attribute->fWaitedForRemovedPages = removedPages;
		if (attribute->fRemovedPages == attribute->fWaitedForRemovedPages) {
			ReleaseAttribute(attribute);
			break;
		}

		// The reference is kept, so that it is the same inode the next time.
		if (waitedFor != NULL)
			ReleaseAttribute(waitedFor);
		waitedFor = attribute;
		removedPages = attribute->fRemovedPages;

		status = transaction.Done();
		if (status != B_OK)
			break;
		file_cache_wait_for_removed_pages(waitedFor->FileCache());
	}

	if (waitedFor != NULL)
		ReleaseAttribute(waitedFor);
	return status;
}
// SPDX-SnippetEnd


status_t
Inode::Append(Transaction& transaction, off_t bytes)
{
	return SetFileSize(transaction, Size() + bytes);
}


/*!	Checks whether or not this inode's data stream needs to be trimmed
	because of an earlier preallocation.
	Returns true if there are any blocks to be trimmed.
*/
bool
Inode::NeedsTrimming() const
{
	// We never trim preallocated index blocks to make them grow as smooth as
	// possible. There are only few indices anyway, so this doesn't hurt.
	// Also, if an inode is already in deleted state, we don't bother trimming
	// it.
	if (IsIndex() || IsDeleted()
		|| (IsSymLink() && (Flags() & INODE_LONG_SYMLINK) == 0))
		return false;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (IsAborted())
		return false;

	// Volume::IndicesNode() is another inode of the same folder, and would not
	// know that these blocks are free.
	if (BlockRun() == fVolume->Indices())
		return false;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	const data_stream& data = Node().data;
	off_t roundedSize = round_up(Size(), fVolume->BlockSize());

	if (data.MaxDoubleIndirectRange() > 0
		&& Size() > data.MaxIndirectRange()) {
		// Runs in the double indirect range are not cut: the end of the
		// stream can be up to one run past the size without anything to
		// trim (or every close of the file would trim nothing).
		off_t runSize = (off_t)data.double_indirect.Length()
			<< fVolume->BlockShift();
		roundedSize = data.MaxIndirectRange()
			+ round_up(Size() - data.MaxIndirectRange(), runSize);
	}

	return data.MaxDirectRange() > roundedSize
		|| data.MaxIndirectRange() > roundedSize
		|| data.MaxDoubleIndirectRange() > roundedSize;
	// SPDX-SnippetEnd
}


status_t
Inode::TrimPreallocation(Transaction& transaction)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (IsAborted())
		return B_ENTRY_NOT_FOUND;
	// SPDX-SnippetEnd

	T(Resize(this, max_c(Node().data.MaxDirectRange(),
		Node().data.MaxIndirectRange()), Size(), true));

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Written also after an error: a caller with a parent transaction keeps what
	// was freed so far.
	status_t status = _ShrinkStream(transaction, Size(), false);
	status_t writeStatus = WriteBack(transaction);
	return status != B_OK ? status : writeStatus;
	// SPDX-SnippetEnd
}


//!	Frees the file's data stream and removes all attributes
status_t
Inode::Free(Transaction& transaction)
{
	FUNCTION();

	// Perhaps there should be an implementation of Inode::ShrinkStream() that
	// just frees the data_stream, but doesn't change the inode (since it is
	// freed anyway) - that would make an undelete command possible
	if (!IsSymLink() || (Flags() & INODE_LONG_SYMLINK) != 0) {
		status_t status = SetFileSize(transaction, 0);
		if (status < B_OK)
			return status;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// After a power cut a new file has blocks, and still the size 0.
		status = _ShrinkStream(transaction, 0);
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd
	}

	// Free all attributes, and remove their indices
	{
		// We have to limit the scope of AttributeIterator, so that its
		// destructor is not called after the inode is deleted
		AttributeIterator iterator(this);

		char name[B_FILE_NAME_LENGTH];
		uint32 type;
		size_t length;
		ino_t id;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		while (true) {
			status_t nextStatus;
			{
				// Not kept for the next round: the removal below changes and
				// frees nodes of this tree.
				CachedNode cached;
				nextStatus = iterator.GetNext(cached, name, &length, &type,
					&id);
			}
			if (nextStatus == B_ENTRY_NOT_FOUND)
				break;
			if (nextStatus != B_OK) {
				// The indices still name this inode for what was not read. Its
				// number must not go to another file then: it stays as it is
				// until checkfs.
				if (transaction.IsSeparate())
					return nextStatus;
				break;
			}
			// An index can have a part of the change: all of it is taken
			// back then, and bfs_remove_vnode() does it again when the index
			// is damaged. Within another transaction it cannot be taken back;
			// the damaged index is left alone, and the attribute still goes.
			while (true) {
				const int32 found = fVolume->DamagedIndicesFound();
				bool indexFailed;
				const status_t status = RemoveAttribute(transaction, name,
					&indexFailed);
				if (status == B_OK)
					break;
					// (also when its index cannot be opened)
				const bool damaged = found != fVolume->DamagedIndicesFound();
				if (transaction.IsSeparate() && (status != B_ENTRY_NOT_FOUND
						|| indexFailed || damaged))
					return status;
				if (!damaged)
					break;
			}
		}
		// SPDX-SnippetEnd
	}

	if (WriteBack(transaction) < B_OK)
		return B_IO_ERROR;

	return fVolume->Free(transaction, BlockRun());
}


//!	Synchronizes (writes back to disk) the file stream of the inode.
status_t
Inode::Sync()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (FileCache() != NULL && IsSizeBehind())
		return WriteContents();
	// SPDX-SnippetEnd
	if (FileCache())
		return file_cache_sync(FileCache());

	// We may also want to flush the attribute's data stream to
	// disk here... (do we?)

	if (IsSymLink() && (Flags() & INODE_LONG_SYMLINK) == 0)
		return B_OK;

	InodeReadLocker locker(this);

	data_stream* data = &Node().data;
	status_t status = B_OK;

	// flush direct range

	for (int32 i = 0; i < NUM_DIRECT_BLOCKS; i++) {
		if (data->direct[i].IsZero())
			return B_OK;

		status = block_cache_sync_etc(fVolume->BlockCache(),
			fVolume->ToBlock(data->direct[i]), data->direct[i].Length());
		if (status != B_OK)
			return status;
	}

	// flush indirect range

	if (data->max_indirect_range == 0)
		return B_OK;

	CachedBlock cached(fVolume);
	off_t block = fVolume->ToBlock(data->indirect);
	int32 count = fVolume->BlockSize() / sizeof(block_run);

	for (int32 j = 0; j < data->indirect.Length(); j++) {
		status = cached.SetTo(block + j);
		if (status != B_OK)
			return status;

		block_run* runs = (block_run*)cached.Block();

		for (int32 i = 0; i < count; i++) {
			if (runs[i].IsZero())
				return B_OK;

			status = block_cache_sync_etc(fVolume->BlockCache(),
				fVolume->ToBlock(runs[i]), runs[i].Length());
			if (status != B_OK)
				return status;
		}
	}

	// flush double indirect range

	if (data->max_double_indirect_range == 0)
		return B_OK;

	off_t indirectBlock = fVolume->ToBlock(data->double_indirect);

	for (int32 l = 0; l < data->double_indirect.Length(); l++) {
		status = cached.SetTo(indirectBlock + l);
		if (status != B_OK)
			return status;

		block_run* indirectRuns = (block_run*)cached.Block();
		CachedBlock directCached(fVolume);

		for (int32 k = 0; k < count; k++) {
			if (indirectRuns[k].IsZero())
				return B_OK;

			block = fVolume->ToBlock(indirectRuns[k]);
			for (int32 j = 0; j < indirectRuns[k].Length(); j++) {
				status = directCached.SetTo(block + j);
				if (status != B_OK)
					return status;

				block_run* runs = (block_run*)directCached.Block();

				for (int32 i = 0; i < count; i++) {
					if (runs[i].IsZero())
						return B_OK;

					// TODO: combine single block_runs to bigger ones when
					// they are adjacent
					status = block_cache_sync_etc(fVolume->BlockCache(),
						fVolume->ToBlock(runs[i]), runs[i].Length());
					if (status != B_OK)
						return status;
				}
			}
		}
	}
	return B_OK;
}


/*! Write the block runs in \a buffer to \a dataStream.
	If \a flush is set, we always empty the buffer even if it means
	allocating a block run which is larger than the available blocks.
*/
status_t
Inode::_WriteBufferedRuns(Transaction& transaction, BlockRunBuffer& buffer,
	data_stream* dataStream, off_t targetSize, bool flush)
{
	// TODO: Apply allocation policies!
	status_t status;
	off_t doubleIndirectBlockLength = _DoubleIndirectBlockLength();
	uint32 blockShift = fVolume->BlockShift();


	bool inDoubleIndirect = dataStream->MaxIndirectRange() != 0
		&& dataStream->Size() > dataStream->MaxIndirectRange();
		// we might be about to add a block_run to the double indirect range
		// even if this is false, we'll discover that case when we try

	while (buffer.NumBlocks() > 0) {
		block_run run;
		off_t blocksToWrite;

		// allocate a block_run
		if (inDoubleIndirect) {
			// stop if we can't fill a double indirect file-data block_run,
			// unless we're flushing out all of the buffer
			if (buffer.NumBlocks() < doubleIndirectBlockLength
				&& flush == false) {
				break;
			}

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The allocator can give all of the maximum, so that has to fit in
			// this range, too. Only the end of the file fills a run in part.
			const off_t blocks = flush
				? round_up(buffer.NumBlocks(), doubleIndirectBlockLength)
				: round_down(buffer.NumBlocks(), doubleIndirectBlockLength);
			const uint16 maximum = min_c(blocks,
				round_down(MAX_BLOCK_RUN_LENGTH, doubleIndirectBlockLength));
			status = fVolume->Allocator().AllocateAnyBlocks(transaction, 0, 0,
				maximum, doubleIndirectBlockLength, run);
			// SPDX-SnippetEnd
			if (status != B_OK)
				return status;

			// if we're flushing the buffer while writing to the double
			// indirect section, the amount of blocks to write can be smaller
			// than the allocated run
			if (buffer.NumBlocks() < run.Length())
				blocksToWrite = buffer.NumBlocks();
			else
				blocksToWrite = run.Length();
		} else {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (one run is never longer)
			const uint16 maximum = min_c(buffer.NumBlocks(),
				MAX_BLOCK_RUN_LENGTH);
			status = fVolume->Allocator().AllocateAnyBlocks(transaction, 0, 0,
				maximum, 1, run);
			// SPDX-SnippetEnd
			if (status != B_OK)
				return status;

			blocksToWrite = run.Length();
		}

		// add the run to the data stream
		int32 rest;
		status = _AddBlockRun(transaction, dataStream, run, targetSize, &rest);
		if (status != B_OK)
			return status;

		if (rest != 0) {
			// oh no, we tried to add a misshaped block_run to the double
			// indirect range, free it and try again.
			ASSERT(inDoubleIndirect == false);
			inDoubleIndirect = true;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (nothing was written to it)
			status = fVolume->Allocator().FreeUnused(transaction, run);
			// SPDX-SnippetEnd
			if (status != B_OK)
				return status;

			continue;
		}

		// copy the stream data to our run
		for (off_t blocksWritten = 0; blocksWritten < blocksToWrite; ) {
			off_t blocksRead;

			const uint8* sourceData
				= buffer.GetBlocks(blocksToWrite - blocksWritten, blocksRead);
			if (sourceData == NULL)
				return B_IO_ERROR;

			// Don't use the journal to copy file data. These blocks are
			// currently not referenced by the file system in any way, so
			// we'll be in a valid state even if the transaction fails.
			off_t targetBlock = fVolume->ToBlock(run) + blocksWritten;

			ssize_t written = write_pos(fVolume->Device(),
				targetBlock << blockShift, sourceData,
				blocksRead << blockShift);

			if (written != blocksRead << blockShift)
				return B_IO_ERROR;

			blocksWritten += blocksRead;
		}
	}
	return B_OK;
}


status_t
Inode::_FreeIndirectBlocks(Transaction& transaction, data_stream *dataStream)
{
	if (dataStream->indirect.IsZero())
		return B_OK;

	// free single indirect run
	status_t status = fVolume->Free(transaction, dataStream->indirect);
	if (status != B_OK)
		return status;

	if (dataStream->double_indirect.IsZero())
		return B_OK;

	int32 runsPerBlock = fVolume->BlockSize() / sizeof(block_run);
	bool endOfStream = false;
	CachedBlock cached(fVolume);

	for (uint16 blockIndex = 0;
			blockIndex < dataStream->double_indirect.Length(); blockIndex++) {
		// get the double indirect array runs in this block
		off_t block = fVolume->ToBlock(dataStream->double_indirect)
			+ blockIndex;
		status = cached.SetTo(block);
		// FIXME error handling missing
		const block_run* runArray = (const block_run*)cached.Block();

		for (int32 i = 0; i < runsPerBlock; i++) {
			if (runArray[i].IsZero()) {
				endOfStream = true;
				break;
			}

			// free double indirect array run
			status = fVolume->Free(transaction, runArray[i]);
			if (status != B_OK)
				return status;
		}

		if (endOfStream)
			break;
	}

	// free double indirect run
	return fVolume->Free(transaction, dataStream->double_indirect);
}


/*! Get the block run that covers the file position \a position.
	\a position is updated to point at the first position covered by
	the following run.
*/
status_t
Inode::_GetNextBlockRun(off_t& position, block_run& run) const
{
	if (position >= Size())
		return B_ENTRY_NOT_FOUND;

	off_t offset;
	status_t status = FindBlockRun(position, run, offset);
	if (status != B_OK)
		return status;

	position = offset + (run.Length() << fVolume->BlockShift());
	return B_OK;
}


/*! Move the file stream to lie completely in the allocation range specified
	in the block allocator.
*/
status_t
Inode::MoveStream()
{
	// We move the stream by rebuilding it from scratch. block_runs which
	// can be reused are simply added to the result stream (newStream) as
	// they are. Runs which can't, are added to a buffer, and the stream
	// data is copied to newly allocated block_runs when necessary.
	//
	// This is complicated by the fact that the length of block_runs in the
	// double indirect range needs to be a multiple of a certain length.
	// Two problems result from this:
	//
	//   1. We can't reuse a block_run from the original stream if it has
	//      the wrong length, even though it's inside the allowed range.
	//
	//   2. The number of blocks in the BlockRunBuffer might not be a
	//      multiple of this base length. When that happens, we can't write
	//      all the blocks to disk, so we can't reuse the block_run from
	//      the original stream even if it has a valid size and location.
	//
	// Note that this only applies when we're adding block_runs to the
	// double indirect range of newStream.

	status_t status;
	data_stream newStream = {};

	BlockRunBuffer buffer(fVolume, IsDirectory());
	status = buffer.AllocateBuffers();
	if (status != B_OK)
		return status;

	BlockAllocator& allocator = fVolume->Allocator();

	Stack<block_run> runsToFree;
		// no particular reason for using a stack, we just need something to
		// store block_run's in

	Transaction transaction(fVolume, 0);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		return B_NO_MEMORY;
	// SPDX-SnippetEnd
	WriteLockInTransaction(transaction);

	off_t position = 0;
	while (true) {
		block_run run;

		status = _GetNextBlockRun(position, run);
		if (status == B_ENTRY_NOT_FOUND)
			break;

		if (status != B_OK)
			return status;

		if (allocator.IsCompletelyInsideAllowedRange(run)) {
			status = _WriteBufferedRuns(transaction, buffer, &newStream,
				Size(), false);
			if (status != B_OK)
				return status;

			// If we're writing to the double indirect range, we might not have
			// cleared the buffer. Before we add this block_run to the stream,
			// make sure that this is not the case.
			if (buffer.IsEmpty()) {
				int32 rest;
				status = _AddBlockRun(transaction, &newStream, run, Size(),
					&rest);
				if (status != B_OK)
					return status;

				// if there's no rest, we've managed to add this run to the
				// output stream, and can move on to the next
				if (rest == 0)
					continue;

				// we failed to add the block_run as it doesn't fulfill the
				// constraints in the double indirect section.
			}
		}

		// We can't reuse this block_run, add it to the block_run buffer.
		if (buffer.IsFull()) {
			status = _WriteBufferedRuns(transaction, buffer, &newStream,
				Size(), false);
			if (status != B_OK)
				return status;
		}
		buffer.PutRun(run);

		if (allocator.IsCompletelyOutsideAllowedRange(run)) {
			// The block run was outside of the allowed range, which means
			// that we can free it now without running the risk of
			// reallocating it and overwriting its content.
			status = fVolume->Free(transaction, run);
			if (status != B_OK)
				return status;
		} else {
			// free the run later
			status = runsToFree.Push(run);
			if (status != B_OK)
				return status;
		}
	}

	// write all blocks remaining in the buffer to disk
	status = _WriteBufferedRuns(transaction, buffer, &newStream, Size(), true);
	if (status != B_OK)
		return status;

	ASSERT(newStream.Size() == Size());

	// free the blocks we didn't end up reusing
	block_run toFree;
	while (runsToFree.Pop(&toFree)) {
		status = fVolume->Free(transaction, toFree);
		if (status != B_OK)
			return status;
	}

	_FreeIndirectBlocks(transaction, &fNode.data);

	fNode.data = newStream;
	status = WriteBack(transaction);
	if (status != B_OK)
		return status;

	return transaction.Done();
}


/*! Check if the file stream is in the allocation range specified in the
	block allocator.
*/
status_t
Inode::StreamCompletelyInsideAllowedRange(bool& inRange) const
{
	inRange = false;
		// now we can simply return if we find a run which is not in the range

	BlockAllocator& allocator = fVolume->Allocator();

	// check that the indirection blocks are in the allowed range
	const data_stream* data = &fNode.data;

	if (!data->indirect.IsZero()
		&& !allocator.IsCompletelyInsideAllowedRange(data->indirect)) {
		return B_OK;
	}

	if (!data->double_indirect.IsZero()) {
		if (!allocator.IsCompletelyInsideAllowedRange(data->double_indirect))
			return B_OK;

		int32 runsPerBlock = fVolume->BlockSize() / sizeof(block_run);
		bool endOfStream = false;
		CachedBlock cached(fVolume);

		for (uint16 blockIndex = 0; blockIndex < data->double_indirect.Length(); blockIndex++) {
			// get the double indirect array runs in this block
			off_t block = fVolume->ToBlock(data->double_indirect) + blockIndex;
			status_t status = cached.SetTo(block);
			if (status != B_OK)
				return status;

			const block_run* runArray = (const block_run*)cached.Block();

			for (int32 i = 0; i < runsPerBlock; i++) {
				if (runArray[i].IsZero()) {
					endOfStream = true;
					break;
				}

				if (!allocator.IsCompletelyInsideAllowedRange(runArray[i]))
					return B_OK;
			}

			if (endOfStream)
				break;
		}
	}

	// check that the block_run's with file data are in the range
	off_t position = 0;
	while (true) {
		block_run run;
		status_t status = _GetNextBlockRun(position, run);
		if (status == B_ENTRY_NOT_FOUND)
			break;

		if (status != B_OK)
			return status;

		if (!allocator.IsCompletelyInsideAllowedRange(run))
			return B_OK;
	}

	// all stream blocks were in the range

	inRange = true;
	return B_OK;
}


//	#pragma mark - TransactionListener implementation


void
Inode::TransactionDone(bool success)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (Tree() != NULL)
		Tree()->IteratorsDone(success);

	bool created = fCreatedInTransaction;
	fCreatedInTransaction = false;

	if (success) {
		fCutInTransaction = false;
		fKnownSize = Size();
		return;
	}

	if (created || fAborted) {
		_AbortCreation();
		return;
	}

	// The indices have the old keys again.
	fOldSize = fIndexedSize;
	fOldLastModified = fIndexedLastModified;

	bool wasDeleted = IsDeleted();

	// Revert any changes made to the cached bfs_inode
	if (UpdateNodeFromDisk() != B_OK && UpdateNodeFromDisk() != B_OK
		&& this != fVolume->RootNode() && this != fVolume->IndicesNode()) {
		// What is in memory is not on the disk: the file can look deleted, and
		// have blocks that are free. This inode goes without touching the disk,
		// and the next one reads it again.
		_AbortCreation();
		return;
	}
	fCutInTransaction = false;
	Node().last_modified_time = fLockedModifiedTime;
	Node().status_change_time = fLockedStatusTime;

	if (wasDeleted && !IsDeleted()) {
		// The removal failed, so the last reference must not free the blocks
		unremove_vnode(fVolume->FSVolume(), ID());
		if (IsSizeBehind())
			fVolume->AddUnsafeSize(this);
	}
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The transaction that created this inode was aborted, or a later one that it
	was in after that. It does not exist, and its blocks are free. (Or it could
	not be read again after an abort: it is on the disk, but not like this.) Others may
	still have the vnode: it goes with the last reference, and must not free any
	blocks then. What they do with it fails: see the callers of IsAborted().
*/
void
Inode::_AbortCreation()
{
	const bool first = !fAborted;
	if (first) {
		// The journal is still locked, so nobody could allocate its block yet.
		// From here on, no other inode gets it while the vnode is there.
		fAborted = true;
		fVolume->AddAbortedInode(this);
	}

	// If it was removed again in the same transaction, that is undone, too: it
	// must not get into the list of removed inodes, which are still on the disk.
	Node().flags &= ~HOST_ENDIAN_TO_BFS_INT32(INODE_DELETED);

	// The other blocks can get new data at once: nothing may lead there. (This
	// has fLock, so bfs_io() is not using them now.) The file cache is left
	// alone: making it smaller can wait for a page that a program is reading or
	// writing.
	memset(&Node().data, 0, sizeof(data_stream));
	Node().attributes.SetTo(0, 0, 0);
	if (fMap != NULL)
		file_map_set_size(fMap, 0);

	if (first)
		remove_vnode(fVolume->FSVolume(), ID());
}


void
Inode::ReleaseForPageWriter()
{
	// only what has pages: nobody may see the directories
	if (fCache == NULL || fReleasedForPageWriter)
		return;

	fReleasedForPageWriter = true;
	rw_lock_write_unlock(&fLock);
}


void
Inode::RegainFromPageWriter()
{
	// (an inode can have joined the transaction meanwhile)
	if (!fReleasedForPageWriter)
		return;

	rw_lock_write_lock(&fLock);
	fReleasedForPageWriter = false;
}
// SPDX-SnippetEnd


void
Inode::RemovedFromTransaction()
{
	Node().flags &= ~HOST_ENDIAN_TO_BFS_INT32(INODE_IN_TRANSACTION);

	// See AddInode() why we do this here
	if ((Flags() & INODE_DELETED) != 0)
		fVolume->RemovedInodes().Add(this);

	rw_lock_write_unlock(&Lock());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!fVolume->IsInitializing() && this != fVolume->IndicesNode()
		&& !fVnodeGone)
		put_vnode(fVolume->FSVolume(), ID());
	// SPDX-SnippetEnd
}


//	#pragma mark - creation/deletion


status_t
Inode::Remove(Transaction& transaction, const char* name, ino_t* _id,
	bool isDirectory, bool force)
{
	if (fTree == NULL)
		RETURN_ERROR(B_BAD_VALUE);

	WriteLockInTransaction(transaction);

	// does the file even exist?
	off_t id;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = fTree->Find((uint8*)name, (uint16)strlen(name), &id);
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	if (_id)
		*_id = id;

	Vnode vnode(fVolume, id);
	Inode* inode;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = vnode.Get(&inode);
	if (status != B_OK && status != B_BAD_DATA && status != B_BAD_VALUE
		&& status != B_ERROR && status != B_NOT_ALLOWED) {
		// Those four say that there is no usable node. After any other error
		// it may be there: with only its entry removed, all files in a folder
		// would be lost. (B_ENTRY_NOT_FOUND: a forced unmount)
		return status == B_ENTRY_NOT_FOUND ? B_BUSY : status;
	}
	// SPDX-SnippetEnd
	if (status < B_OK) {
		REPORT_ERROR(status);
		return fTree->Remove(transaction, name, id);
	}

	T(Remove(inode, name));
	inode->WriteLockInTransaction(transaction);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// POSIX sticky bit (S_ISVTX) on directories: only root, the directory
	// owner, or the entry owner may unlink or remove an entry.
	if (!inode->IsIndex() && !force && (Mode() & S_ISVTX) != 0) {
		uid_t uid = geteuid();
		if (uid != 0 && uid != (uid_t)fNode.UserID()
			&& uid != (uid_t)inode->Node().UserID()) {
			return B_PERMISSION_DENIED;
		}
	}
// SPDX-SnippetEnd

	// Inode::IsContainer() is true also for indices (furthermore, the S_IFDIR
	// bit is set for indices in BFS, not for attribute directories) - but you
	// should really be able to do whatever you want with your indices
	// without having to remove all files first :)
	if (!inode->IsIndex() && !force) {
		// if it's not of the correct type, don't delete it!
		if (inode->IsContainer() != isDirectory)
			return isDirectory ? B_NOT_A_DIRECTORY : B_IS_A_DIRECTORY;

		// only delete empty directories
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status = B_DIRECTORY_NOT_EMPTY;
		if (isDirectory && !inode->IsEmpty(&status))
			return status;
		// SPDX-SnippetEnd
	}

	// remove_vnode() allows the inode to be accessed until the last put_vnode()
	status = remove_vnode(fVolume->FSVolume(), id);
	if (status != B_OK)
		return status;

	if (fTree->Remove(transaction, name, id) != B_OK && !force) {
		unremove_vnode(fVolume->FSVolume(), id);
		RETURN_ERROR(B_ERROR);
	}

#ifdef DEBUG
	if (fTree->Find((uint8*)name, (uint16)strlen(name), &id) == B_OK) {
		DIE(("deleted entry still there"));
	}
#endif

	ContainerContentsChanged(transaction);

	// update the inode, so that no one will ever doubt it's deleted :-)
	inode->Node().flags |= HOST_ENDIAN_TO_BFS_INT32(INODE_DELETED);
	inode->Node().flags &= ~HOST_ENDIAN_TO_BFS_INT32(INODE_IN_USE);

	// In balance to the Inode::Create() method, the main indices
	// are updated here (name, size, & last_modified)

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// When that fails, a part of it can be there, and the caller takes all of
	// it back. A damaged index does not stop it when the caller tries again.
	status = update_main_indices(transaction, inode, name, false);
	if (status != B_OK)
		return status;
	tell_live_queries(inode, name, false);
	// SPDX-SnippetEnd

	return inode->WriteBack(transaction);
}


/*!	Creates the inode with the specified \a parent directory, and automatically
	adds the created inode to that parent directory. If an attribute directory
	is created, it will also automatically  be added to the \a parent inode as
	such. However, the indices root node, and the regular root node won't be
	added to the superblock.
	It will also create the initial B+tree for the inode if it's a directory
	of any kind.
	\a name may be \c NULL, but only if no \a parent is given.
	If the "_id" or "_inode" variable is given and non-NULL to store the
	inode's ID, the inode stays locked - you have to call put_vnode() if you
	don't use it anymore.
	If the node already exists, this method will fail if \c O_EXCL is set, or
	it's a directory or a symlink. Otherwise, it will just be returned.
	If \c O_TRUNC has been specified, bfs_create() truncates the file.
*/
status_t
Inode::Create(Transaction& transaction, Inode* parent, const char* name,
	int32 mode, int openMode, uint32 type, bool* _created, ino_t* _id,
	Inode** _inode, fs_vnode_ops* vnodeOps, uint32 publishFlags)
{
	FUNCTION_START(("name = %s, mode = %" B_PRId32 "\n", name, mode));

	block_run parentRun = parent ? parent->BlockRun() : block_run::Run(0, 0, 0);
	Volume* volume = transaction.GetVolume();
	BPlusTree* tree = NULL;

	if (parent != NULL && (mode & S_ATTR_DIR) == 0 && parent->IsContainer()) {
		// check if the file already exists in the directory
		tree = parent->Tree();
	}

	if (parent != NULL) {
		// the parent directory is locked during the whole inode creation
		parent->WriteLockInTransaction(transaction);
	}

	if (parent != NULL && !volume->IsInitializing() && parent->IsContainer()) {
		// don't create anything in removed directories
		bool removed;
		if (get_vnode_removed(volume->FSVolume(), parent->ID(), &removed)
				== B_OK && removed) {
			RETURN_ERROR(B_ENTRY_NOT_FOUND);
		}
	}

	if (tree != NULL) {
		// Does the file already exist?
		off_t offset;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		const status_t findStatus = tree->Find((uint8*)name,
			(uint16)strlen(name), &offset);
		if (findStatus == B_IO_ERROR || r5_error_passes(findStatus))
			return findStatus;
		if (findStatus == B_OK) {
			// Return if the file should be a directory/link or opened in
			// exclusive mode
			if (S_ISDIR(mode) || S_ISLNK(mode) || (openMode & O_EXCL) != 0)
				return B_FILE_EXISTS;

			Vnode vnode(volume, offset);
			Inode* inode;
			status_t status = vnode.Get(&inode);
			if (status != B_OK) {
				REPORT_ERROR(status);
				return B_ENTRY_NOT_FOUND;
			}

			if (inode->IsDirectory() && (openMode & O_RWMASK) != O_RDONLY)
				return B_IS_A_DIRECTORY;
			if ((openMode & O_DIRECTORY) != 0 && !inode->IsDirectory())
				return B_NOT_A_DIRECTORY;

			// we want to open the file, so we should have the rights to do so
			if (inode->CheckPermissions(open_mode_to_access(openMode)) != B_OK)
				return B_NOT_ALLOWED;

			if ((openMode & O_TRUNC) != 0 && inode->IsSymLink())
				return B_BAD_VALUE;

			if (_created)
				*_created = false;
			if (_id)
				*_id = inode->ID();
			if (_inode)
				*_inode = inode;

			// Only keep the vnode in memory if the _id or _inode pointer is
			// provided
			if (_id != NULL || _inode != NULL)
				vnode.Keep();

			return B_OK;
		}
		// SPDX-SnippetEnd
	} else if (parent != NULL && (mode & S_ATTR_DIR) == 0) {
		return B_BAD_VALUE;
	} else if ((openMode & O_DIRECTORY) != 0) {
		// TODO: we might need to return B_NOT_A_DIRECTORY here
		return B_ENTRY_NOT_FOUND;
	}

	status_t status;

	// do we have the power to create new files at all?
	if (parent != NULL && (status = parent->CheckPermissions(W_OK)) != B_OK)
		RETURN_ERROR(status);

	// allocate space for the new inode
	InodeAllocator allocator(transaction);
	block_run run;
	Inode* inode;
	status = allocator.New(&parentRun, mode, publishFlags, run, vnodeOps,
		&inode);
	if (status < B_OK)
		return status;

	T(Create(inode, parent, name, mode, openMode, type));

	// Initialize the parts of the bfs_inode structure that
	// InodeAllocator::New() hasn't touched yet

	bfs_inode* node = &inode->Node();

	if (parent == NULL) {
		// we set the parent to itself in this case
		// (only happens for the root and indices node)
		node->parent = run;
	} else
		node->parent = parentRun;

	node->uid = HOST_ENDIAN_TO_BFS_INT32(geteuid());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Issue #5085: a file or folder gets the group of the program that
	// makes it, as on Linux. Only a folder with the set-group-ID bit hands
	// its own group on, and a folder made in it gets that bit too. An
	// attribute directory, an attribute or an index still takes the group
	// of the node it belongs to.
	gid_t group = getegid();
	if (parent != NULL) {
		if (!parent->IsDirectory())
			group = parent->Node().GroupID();
		else if ((parent->Mode() & S_ISGID) != 0) {
			group = parent->Node().GroupID();
			if (S_ISDIR(mode) && (mode & S_EXTENDED_TYPES) == 0)
				node->mode |= HOST_ENDIAN_TO_BFS_INT32(S_ISGID);
		}
	}
	node->gid = HOST_ENDIAN_TO_BFS_INT32(group);
// SPDX-SnippetEnd

	node->type = HOST_ENDIAN_TO_BFS_INT32(type);

	inode->WriteBack(transaction);
		// make sure the initialized node is available to others

	// only add the name to regular files, directories, or symlinks
	// don't add it to attributes, or indices
	if (tree && inode->IsRegularNode()
		&& inode->SetName(transaction, name) != B_OK)
		return B_ERROR;

	// Initialize b+tree if it's a directory (and add "." & ".." if it's
	// a standard directory for files - not for attributes or indices)
	if (inode->IsContainer()) {
		status = allocator.CreateTree();
		if (status != B_OK)
			return status;
	}

	// Add a link to the inode from the parent, depending on its type
	// (the vnode is not published yet, so it is safe to make the inode
	// accessable to the file system here)
	if (tree != NULL) {
		status = tree->Insert(transaction, name, inode->ID());
	} else if (parent != NULL && (mode & S_ATTR_DIR) != 0) {
		parent->Attributes() = run;
		status = parent->WriteBack(transaction);
	}

	// Note, we only care if the inode could be made accessable for the
	// two cases above; the root node or the indices root node must
	// handle this case on their own (or other cases where "parent" is
	// NULL)
	if (status != B_OK)
		RETURN_ERROR(status);

	// Update the main indices (name, size & last_modified)
	// (live queries might want to access us after this)

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inode->UpdateOldLastModified();

	if (inode->IsRegularNode() && name != NULL) {
		// the indices only contain regular files
		// (but not the root node where name == NULL)
		status = update_main_indices(transaction, inode, name, true);
		if (status != B_OK) {
			// We have to remove the node from the parent at this point,
			// because the InodeAllocator destructor can't handle this
			// case (and if it fails, we can't do anything about it...)
			if (tree)
				tree->Remove(transaction, name, inode->ID());

			RETURN_ERROR(status);
		}
	}
	// SPDX-SnippetEnd

	if (parent != NULL && parent->IsContainer())
		parent->ContainerContentsChanged(transaction);

	if (inode->NeedsFileCache()) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The map comes first: the VFS keeps its own reference to a cache once
		// it is created.
		inode->SetMap(file_map_create(volume->ID(), inode->ID(),
			inode->Size()));
		if (inode->Map() != NULL) {
			inode->SetFileCache(file_cache_create(volume->ID(), inode->ID(),
				inode->Size()));
		}
		// SPDX-SnippetEnd

		if (inode->FileCache() == NULL || inode->Map() == NULL)
			return B_NO_MEMORY;
	}

	// Everything worked well until this point, we have a fully
	// initialized inode, and we want to keep it
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = allocator.Keep(vnodeOps, publishFlags);
	if (status != B_OK) {
		// the inode will be gone when this returns
		RETURN_ERROR(status);
	}
	if (inode->IsRegularNode() && name != NULL)
		tell_live_queries(inode, name, true);
	// SPDX-SnippetEnd

	if (_created)
		*_created = true;
	if (_id != NULL)
		*_id = inode->ID();
	if (_inode != NULL)
		*_inode = inode;

	// if either _id or _inode is passed, we will keep the inode locked
	if (_id == NULL && _inode == NULL)
		put_vnode(volume->FSVolume(), inode->ID());

	return B_OK;
}


status_t
Inode::CopyBlockTo(Transaction& transaction, off_t targetBlock)
{
	CachedBlock target(fVolume);
	status_t status = target.SetToWritable(transaction, targetBlock, true);
	if (status != B_OK)
		RETURN_ERROR(status);

	CachedBlock source(fVolume);
	status = source.SetTo(fID);
	if (status != B_OK)
		return status;

	uint8* targetData = (uint8*)target.WritableBlock();
	const uint8* sourceData = source.Block();
	memcpy(targetData, sourceData, fVolume->BlockSize());

	// update inode ID in target block
	bfs_inode* targetNode = (bfs_inode*)target.Block();
	block_run targetRun = fVolume->ToBlockRun(targetBlock);
	targetNode->inode_num = targetRun;

	// also update parent reference in the rare case of us being our
	// own parent
	if (Parent() == BlockRun())
		targetNode->parent = targetRun;

	return B_OK;
}


//	#pragma mark - AttributeIterator


AttributeIterator::AttributeIterator(Inode* inode)
	:
	fCurrentSmallData(0),
	fInode(inode),
	fAttributes(NULL),
	fIterator(NULL),
	fBuffer(NULL)
{
	inode->_AddIterator(this);
}


AttributeIterator::~AttributeIterator()
{
	if (fAttributes)
		put_vnode(fAttributes->GetVolume()->FSVolume(), fAttributes->ID());

	delete fIterator;
	fInode->_RemoveIterator(this);
}


status_t
AttributeIterator::Rewind(CachedNode& cached)
{
	fCurrentSmallData = 0;

	if (fIterator != NULL)
		fIterator->Rewind(cached);

	return B_OK;
}


status_t
AttributeIterator::GetNext(CachedNode& cached, char* name, size_t* _length, uint32* _type,
	ino_t* _id)
{
	// read attributes out of the small data section

	if (fCurrentSmallData >= 0) {
		NodeGetter nodeGetter(fInode->GetVolume());
		status_t status = nodeGetter.SetTo(fInode);
		if (status != B_OK)
			return status;

		const bfs_inode* node = nodeGetter.Node();
		const small_data* item = ((bfs_inode*)node)->SmallDataStart();

		RecursiveLocker _(&fInode->SmallDataLock());

		int32 index = 0;
		for (; !item->IsLast(node); item = item->Next(), index++) {
			if (item->NameSize() == FILE_NAME_NAME_LENGTH
				&& *item->Name() == FILE_NAME_NAME)
				continue;

			if (index >= fCurrentSmallData)
				break;
		}

		if (!item->IsLast(node)) {
			strncpy(name, item->Name(), B_FILE_NAME_LENGTH);
			*_type = item->Type();
			*_length = item->NameSize();
			*_id = (ino_t)index;

			fCurrentSmallData = index + 1;
			return B_OK;
		}

		// stop traversing the small_data section
		fCurrentSmallData = -1;
	}

	// read attributes out of the attribute directory

	if (fInode->Attributes().IsZero())
		return B_ENTRY_NOT_FOUND;

	Volume* volume = fInode->GetVolume();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// if you haven't yet access to the attributes directory, get it
	if (fAttributes == NULL) {
		// (B_ENTRY_NOT_FOUND would say that there are no more attributes, and
		// what was found may be no folder of attributes)
		status_t status = get_vnode(volume->FSVolume(),
			volume->ToVnode(fInode->Attributes()), (void**)&fAttributes);
		if (status != B_OK) {
			fAttributes = NULL;
			// (the last one can have been removed meanwhile, and the folder)
			if (fInode->Attributes().IsZero())
				return B_ENTRY_NOT_FOUND;
			FATAL(("The attributes of inode %" B_PRIdINO " cannot be opened: "
				"%s\n", fInode->ID(), strerror(status)));
			return status == B_ENTRY_NOT_FOUND ? B_BAD_DATA : status;
		}
	}
	if (fIterator == NULL) {
		BPlusTree* tree = fAttributes->Tree();
		if (tree == NULL) {
			FATAL(("The attributes of inode %" B_PRIdINO " have no tree\n",
				fInode->ID()));
			return B_BAD_DATA;
		}
		fIterator = new(std::nothrow) TreeIterator(tree);
		if (fIterator == NULL)
			return B_NO_MEMORY;
	}
	// SPDX-SnippetEnd

	uint16 length;
	ino_t id;
	status_t status = fIterator->GetNextEntry(cached, name, &length,
		B_FILE_NAME_LENGTH, &id);
	if (status != B_OK)
		return status;

	Vnode vnode(volume, id);
	Inode* attribute;
	if ((status = vnode.Get(&attribute)) == B_OK) {
		*_type = attribute->Type();
		*_length = length;
		*_id = id;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (B_ENTRY_NOT_FOUND would say that there are no more; the VFS returns it
	// for what is not in memory while the volume is unmounted by force)
	return status == B_ENTRY_NOT_FOUND ? B_BAD_DATA : status;
	// SPDX-SnippetEnd
}


void
AttributeIterator::Update(uint16 index, int8 change)
{
	// fCurrentSmallData points already to the next item
	if (index < fCurrentSmallData)
		fCurrentSmallData += change;
}

