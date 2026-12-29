/*
 * Copyright 2001-2025, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */
#ifndef INODE_H
#define INODE_H


#include "system_dependencies.h"

#include "CachedBlock.h"
#include "Debug.h"
#include "Journal.h"
#include "Volume.h"


class CachedNode;
class BPlusTree;
class TreeIterator;
class AttributeIterator;
class Index;
class InodeAllocator;
class NodeGetter;
class Transaction;
class BlockRunBuffer;




// To be used in Inode::Create() as publishFlags
#define BFS_DO_NOT_PUBLISH_VNODE	0x80000000


class Inode : public TransactionListener {
	typedef DoublyLinkedListLink<Inode> Link;

public:
								Inode(Volume* volume, ino_t id);
								Inode(Volume* volume, Transaction& transaction,
									ino_t id, mode_t mode, block_run& run);
								~Inode();

			status_t			InitCheck(bool checkNode = true) const;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t			InitCheckRead() const { return fReadStatus; }
			// SPDX-SnippetEnd

			ino_t				ID() const { return fID; }
			off_t				BlockNumber() const
									{ return fVolume->VnodeToBlock(fID); }
			void				SetID(ino_t ID);

			rw_lock&			Lock() { return fLock; }
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			rw_lock&			GapLock() { return fGapLock; }
			// SPDX-SnippetEnd
			ReadLocker			ReadLock() { return ReadLocker(fLock); }
			void				WriteLockInTransaction(Transaction& transaction);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			bool				IsAborted() const { return fAborted; }
				// The transaction that created it was aborted. With fLock held this
				// does not change any more, with one exception: while the creator
				// lets go of the lock for the page writer, the transaction can still
				// fail afterwards. (Blocks need the journal, which it keeps.)
			bool				IsVnodeGone() const { return fVnodeGone; }
			void				SetVnodeGone() { fVnodeGone = true; }
			Inode*&				NextAborted() { return fNextAborted; }
				// only for the list of the volume
			void				Opened() { atomic_add(&fOpenCount, 1); }
			void				Closed() { atomic_add(&fOpenCount, -1); }
			bool				IsOpen() { return atomic_get(&fOpenCount) != 0; }
			// SPDX-SnippetEnd

			recursive_lock&		SmallDataLock() { return fSmallDataLock; }
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			status_t			RemoveDamagedSmallData(bfs_inode* node,
									small_data* item, int32 index);
									// for checkfs
			// SPDX-SnippetEnd

			status_t			WriteBack(Transaction& transaction);
			status_t			UpdateNodeFromDisk();

			bool				IsContainer() const
									{ return S_ISDIR(Mode()); }
			bool				IsDirectory() const
									{ return is_directory(Mode()); }
			bool				IsIndex() const
									{ return is_index(Mode()); }

			bool				IsAttributeDirectory() const
									{ return (Mode() & S_EXTENDED_TYPES)
										== S_ATTR_DIR; }
			bool				IsAttribute() const
									{ return (Mode() & S_EXTENDED_TYPES)
										== S_ATTR; }
			bool				IsFile() const
									{ return (Mode() & (S_IFMT
											| S_EXTENDED_TYPES)) == S_FILE; }
			bool				IsRegularNode() const
									{ return (Mode() & S_EXTENDED_TYPES) == 0; }
									// a regular node in the standard namespace
									// (i.e. not an index or attribute)
			bool				IsSymLink() const { return S_ISLNK(Mode()); }
			bool				IsLongSymLink() const
									{ return (Flags() & INODE_LONG_SYMLINK)
										!= 0; }

			bool				HasUserAccessableStream() const
									{ return IsFile(); }
									// currently only files can be accessed with
									// bfs_read()/bfs_write()
			bool				NeedsFileCache() const
									{ return IsFile() || IsAttribute()
										|| IsLongSymLink(); }

			bool				IsDeleted() const
									{ return (Flags() & INODE_DELETED) != 0; }

			mode_t				Mode() const { return fNode.Mode(); }
			uint32				Type() const { return fNode.Type(); }
			int32				Flags() const { return fNode.Flags(); }

			off_t				Size() const { return fNode.data.Size(); }
			off_t				AllocatedSize() const;
			off_t				LastModified() const
									{ return fNode.LastModifiedTime(); }

			const block_run&	BlockRun() const
									{ return fNode.inode_num; }
			block_run&			Parent() { return fNode.parent; }
			const block_run&	Parent() const { return fNode.parent; }
			ino_t				ParentID() const
									{ return fVolume->ToVnode(Parent()); }
			block_run&			Attributes() { return fNode.attributes; }

			Volume*				GetVolume() const { return fVolume; }

			status_t			CheckPermissions(int accessMode) const;

			// small_data access methods
			small_data*			FindSmallData(const bfs_inode* node,
									const char* name) const;
			const char*			Name(const bfs_inode* node) const;
			status_t			GetName(char* buffer, size_t bufferSize
										= B_FILE_NAME_LENGTH) const;
			status_t			SetName(Transaction& transaction,
									const char* name);

			// high-level attribute methods
			status_t			ReadAttribute(const char* name, int32 type,
									off_t pos, uint8* buffer, size_t* _length);
			status_t			WriteAttribute(Transaction& transaction,
									const char* name, int32 type, off_t pos,
									const uint8* buffer, size_t* _length,
									bool* _created);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t			RemoveAttribute(Transaction& transaction,
									const char* name,
									bool* _indexFailed = NULL);
			// SPDX-SnippetEnd

			// attribute methods
			status_t			GetAttribute(const char* name,
									Inode** _attribute);
			void				ReleaseAttribute(Inode* attribute);
			status_t			CreateAttribute(Transaction& transaction,
									const char* name, uint32 type,
									Inode** attribute);

			// for directories only:
			BPlusTree*			Tree() const { return fTree; }
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
			bool				IsEmpty(status_t* _status = NULL);
									// (_status: why it could not be read)
	// SPDX-SnippetEnd
			status_t			ContainerContentsChanged(
									Transaction& transaction);

			// manipulating the data stream
			status_t			FindBlockRun(off_t pos, block_run& run,
									off_t& offset) const;

			status_t			ReadAt(off_t pos, uint8* buffer, size_t* length);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t			WriteAt(Transaction& transaction, off_t pos,
									const uint8* buffer, size_t* length,
									bool append = false);
			// SPDX-SnippetEnd
			status_t			FillGapWithZeros(off_t oldSize, off_t newSize);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t			UndoGrowth(Transaction& transaction,
									off_t grownSize, off_t size);
			// SPDX-SnippetEnd

			status_t			SetFileSize(Transaction& transaction,
									off_t size);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void				WaitForRemovedPages();

			// what the disk may say about the size, see fSafeSize
			off_t				IndexSize() const
									{ return NeedsFileCache()
										? fSafeSize : Size(); }
			bool				IsSizeBehind() const
									{ return NeedsFileCache()
										&& fSafeSize < fFilledSize; }
			void				SetSizeSafe();
			void				RestoreSize(off_t size);
			status_t			MakeSizeSafe(
									class PageWriteFailures* failures = NULL);
			status_t			WriteContents(
									class PageWriteFailures* failures = NULL);
			status_t			SaveWrittenSize(status_t written);
			status_t			SaveSize(bool canWait, bool leaving = false);
			off_t				WrittenSize() const { return fWrittenSize; }
			bool				WasCut() const { return fWasCut; }

			// for reading and writing pages
			off_t				ContentsAt(off_t offset, off_t length,
									bool* _hasContents);
			void				PagesWritten(off_t offset, off_t length);

			// for the volume, with its lock
			Inode*&				NextUnsafe() { return fNextUnsafe; }
			Inode**&			UnsafeLink() { return fUnsafeLink; }
			uint32&				SaveRound() { return fSaveRound; }
			status_t			StartAttributeWrite(Transaction& transaction,
									const char* name);
			// SPDX-SnippetEnd
			status_t			Append(Transaction& transaction, off_t bytes);
			status_t			TrimPreallocation(Transaction& transaction);
			bool				NeedsTrimming() const;

			status_t			MoveStream();
			status_t			StreamCompletelyInsideAllowedRange(bool& inRange) const;

			status_t			Free(Transaction& transaction);
			status_t			Sync();

			bfs_inode&			Node() { return fNode; }
			const bfs_inode&	Node() const { return fNode; }

			// create/remove inodes
			status_t			Remove(Transaction& transaction,
									const char* name, ino_t* _id = NULL,
									bool isDirectory = false,
									bool force = false);
	static	status_t			Create(Transaction& transaction, Inode* parent,
									const char* name, int32 mode, int openMode,
									uint32 type, bool* _created = NULL,
									ino_t* _id = NULL, Inode** _inode = NULL,
									fs_vnode_ops* vnodeOps = NULL,
									uint32 publishFlags = 0);

			// index maintaining helper
			void				UpdateOldSize() { fOldSize = Size(); }
			void				UpdateOldLastModified()
									{ fOldLastModified
										= Node().LastModifiedTime(); }
			off_t				OldSize() { return fOldSize; }
			off_t				OldLastModified() { return fOldLastModified; }
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			uint32				TakeStatChanges();
			void				SetIndexedKeys(off_t size, off_t lastModified)
									{ fOldSize = size;
										fOldLastModified = lastModified; }
			status_t			UpdateIndices(Transaction& transaction,
									bool size, bool date);
			void				NoteOldIndices();
			// SPDX-SnippetEnd

			bool				InNameIndex() const;
			bool				InSizeIndex() const;
			bool				InLastModifiedIndex() const;

			// file cache
			void*				FileCache() const { return fCache; }
			void				SetFileCache(void* cache) { fCache = cache; }
			void*				Map() const { return fMap; }
			void				SetMap(void* map) { fMap = map; }

			// resize support
			status_t			CopyBlockTo(Transaction& transaction, off_t targetBlock);

#if _KERNEL_MODE && KDEBUG
			void				AssertReadLocked()
									{ ASSERT_READ_LOCKED_RW_LOCK(&fLock); }
			void				AssertWriteLocked()
									{ ASSERT_WRITE_LOCKED_RW_LOCK(&fLock); }
#endif

			Link*				GetDoublyLinkedListLink()
									{ return (Link*)TransactionListener
										::GetDoublyLinkedListLink(); }
			const Link*			GetDoublyLinkedListLink() const
									{ return (Link*)TransactionListener
										::GetDoublyLinkedListLink(); }

protected:
	virtual void				TransactionDone(bool success);
	virtual void				RemovedFromTransaction();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	virtual void				ReleaseForPageWriter();
	virtual void				RegainFromPageWriter();
	// SPDX-SnippetEnd

private:
								Inode(const Inode& other);
								Inode& operator=(const Inode& other);
									// no implementation

	friend class AttributeIterator;
	friend class InodeAllocator;

			// small_data access methods
			status_t			_MakeSpaceForSmallData(Transaction& transaction,
									bfs_inode* node, const char* name,
									int32 length);
			status_t			_RemoveSmallData(Transaction& transaction,
									NodeGetter& node, const char* name);
			status_t			_AddSmallData(Transaction& transaction,
									NodeGetter& node, const char* name,
									uint32 type, off_t pos, const uint8* data,
									size_t length, bool force = false);
			status_t			_GetNextSmallData(bfs_inode* node,
									small_data** _smallData) const;
			status_t			_RemoveSmallData(bfs_inode* node,
									small_data* item, int32 index);
			status_t			_RemoveAttribute(Transaction& transaction,
									const char* name, bool hasIndex,
									Index* index);

			void				_AddIterator(AttributeIterator* iterator);
			void				_RemoveIterator(AttributeIterator* iterator);

			size_t				_DoubleIndirectBlockLength() const;
			status_t			_FreeStaticStreamArray(Transaction& transaction,
									int32 level, block_run run, off_t size,
									off_t offset, off_t& max);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t			_FreeStreamArray(Transaction& transaction,
									block_run* array, uint32 arrayLength,
									off_t size, off_t& offset, off_t& max,
									bool hold);
			// SPDX-SnippetEnd
			status_t			_AllocateBlockArray(Transaction& transaction,
									block_run& run, size_t length,
									bool variableSize = false);
			status_t			_GrowStream(Transaction& transaction,
									off_t size);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t			_ShrinkStream(Transaction& transaction,
									off_t size, bool hold = true);
			// SPDX-SnippetEnd
			status_t			_AddBlockRun(Transaction& transaction,
									data_stream* dataStream, block_run run,
									off_t targetSize, int32* rest = NULL);

			// moving the data stream
			status_t			_WriteBufferedRuns(Transaction& transaction,
									BlockRunBuffer& buffer,
									data_stream* dataStream, off_t targetSize,
									bool flush = false);
			status_t			_FreeIndirectBlocks(Transaction& transaction,
									data_stream *dataStream);

			status_t			_GetNextBlockRun(off_t& position,
									block_run& run) const;

private:
			rw_lock				fLock;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			rw_lock				fGapLock;
				// WriteAt(): held exclusively by a write that grows the file
				// (across the growth, zeroing the gap and its own data),
				// shared by all others; bfs_write_stat(): held exclusively
				// across a change of the size and zeroing the new blocks;
				// bfs_open(): held exclusively while it cuts the file to 0;
				// always taken before the transaction and fLock
			// SPDX-SnippetEnd
			Volume*				fVolume;
			ino_t				fID;
			BPlusTree*			fTree;
			Inode*				fAttributes;
			void*				fCache;
			void*				fMap;
			bfs_inode			fNode;

			off_t				fOldSize;
			off_t				fOldLastModified;
				// we need those values to ensure we will remove
				// the correct keys from the indices

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			off_t				fIndexedSize;
			off_t				fToldSize;
			off_t				fToldDate;
				// see TakeStatChanges()
			off_t				fIndexedLastModified;
				// fOldSize and fOldLastModified when the transaction locked
				// it: what the indices have again when it is aborted
			int64				fLockedModifiedTime;
			int64				fLockedStatusTime;
				// the times of that moment (as in fNode): they can be only in
				// memory, and an aborted transaction reads the inode from the
				// disk
			bool				fCreatedInTransaction;
				// by the transaction that has it locked now
			void				_AbortCreation();
			bool				_HasOldIndices();
			bool				fAborted;
			bool				fReleasedForPageWriter;
			bool				fVnodeGone;
				// the VFS removed it when it could not be published
			Inode*				fNextAborted;
			uint32				fRemovedPages;
			uint32				fWaitedForRemovedPages;
				// how often the inode got shorter, and the number up to which
				// StartAttributeWrite() has waited; only with the journal
				// locked
			int32				fOpenCount;

			// The disk may not say that a file has contents that it does not
			// have yet: after a power cut the file would show what its blocks
			// held before. So WriteBack() writes fSafeSize as the size. Only
			// for what has a file cache, and never larger than Size().
			off_t				fSafeSize;
				// Up to here the contents are on the disk. Changes only in a
				// transaction, and the size index has this one, too.
			off_t				fKnownSize;
				// Size() at the end of the last transaction: an aborted one
				// reads the inode from the disk, which has only fSafeSize
			mutex				fSizesLock;
				// guards what follows, taken last
			off_t				fFilledSize;
				// up to here there are contents, in the file cache or on the
				// disk; what is read behind it is zeros
			off_t				fWrittenSize;
				// up to here they are on the disk
			struct ContentsWriter;
			ContentsWriter*		fContentsWriters;
				// see WriteContents()
			bool				fCutInTransaction;
				// the one that has it locked now
			bool				fWasCut;
				// to nothing, and there are new contents to save
			struct FilledPages;
			FilledPages*		fFilledPages;
				// of the write that grows the file now
			Inode*				fNextUnsafe;
			Inode**				fUnsafeLink;
			uint32				fSaveRound;
				// see Volume::AddUnsafeSize()

			void				_InitSizes();
			void				_CutSizes(off_t size);
			void				_SetFilled(off_t size);
			status_t			_Fill(off_t pos, const uint8* buffer,
									size_t* _length);
			bool				_LockWithJournal(Transaction& transaction);
			status_t			_SaveSize(Transaction& transaction,
									bool updateIndex);
			status_t			fReadStatus = B_OK;
				// of the constructor
			// SPDX-SnippetEnd

			mutable recursive_lock fSmallDataLock;
			SinglyLinkedList<AttributeIterator> fIterators;
};


/*!	Checks whether or not this node should be part of the name index */
inline bool
Inode::InNameIndex() const
{
	return IsRegularNode();
}


/*!	Checks whether or not this node should be part of the size index */
inline bool
Inode::InSizeIndex() const
{
	return IsFile();
}


/*!	Checks whether or not this node should be part of the last modified index */
inline bool
Inode::InLastModifiedIndex() const
{
	return IsFile() || IsSymLink();
}


#if _KERNEL_MODE && KDEBUG
#	define ASSERT_READ_LOCKED_INODE(inode) inode->AssertReadLocked()
#	define ASSERT_WRITE_LOCKED_INODE(inode) inode->AssertWriteLocked()
#else
#	define ASSERT_READ_LOCKED_INODE(inode)
#	define ASSERT_WRITE_LOCKED_INODE(inode)
#endif


class InodeReadLocker {
public:
	InodeReadLocker(Inode* inode)
		:
		fLock(&inode->Lock())
	{
		rw_lock_read_lock(fLock);
	}

	~InodeReadLocker()
	{
		if (fLock != NULL)
			rw_lock_read_unlock(fLock);
	}

	void Unlock()
	{
		if (fLock != NULL) {
			rw_lock_read_unlock(fLock);
			fLock = NULL;
		}
	}

private:
	rw_lock*	fLock;
};


class NodeGetter : public CachedBlock {
public:
	NodeGetter(Volume* volume = NULL)
		:
		CachedBlock(volume)
	{
	}

	~NodeGetter()
	{
	}

	status_t SetTo(const Inode* inode)
	{
		Unset();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// its block can belong to something else
		if (inode->IsAborted())
			return B_ENTRY_NOT_FOUND;
		// SPDX-SnippetEnd
		fVolume = inode->GetVolume();
		return CachedBlock::SetTo(fVolume->VnodeToBlock(inode->ID()));
	}

	status_t SetToWritable(Transaction& transaction, const Inode* inode, bool empty = false)
	{
		Unset();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (inode->IsAborted())
			return B_ENTRY_NOT_FOUND;
		// SPDX-SnippetEnd
		fVolume = inode->GetVolume();
		return CachedBlock::SetToWritable(transaction, fVolume->VnodeToBlock(inode->ID()), empty);
	}

	const bfs_inode* Node() const { return (const bfs_inode*)Block(); }
	bfs_inode* WritableNode() const { return (bfs_inode*)Block();  }
};


// The Vnode class provides a convenience layer upon get_vnode(), so that
// you don't have to call put_vnode() anymore, which may make code more
// readable in some cases

class Vnode {
public:
	Vnode(Volume* volume, ino_t id)
		:
		fInode(NULL)
	{
		SetTo(volume, id);
	}

	Vnode(Volume* volume, block_run run)
		:
		fInode(NULL)
	{
		SetTo(volume, run);
	}

	Vnode()
		:
		fStatus(B_NO_INIT),
		fInode(NULL)
	{
	}

	~Vnode()
	{
		Unset();
	}

	status_t InitCheck()
	{
		return fStatus;
	}

	void Unset()
	{
		if (fInode != NULL) {
			put_vnode(fInode->GetVolume()->FSVolume(), fInode->ID());
			fInode = NULL;
			fStatus = B_NO_INIT;
		}
	}

	status_t SetTo(Volume* volume, ino_t id)
	{
		Unset();

		return fStatus = get_vnode(volume->FSVolume(), id, (void**)&fInode);
	}

	status_t SetTo(Volume* volume, block_run run)
	{
		return SetTo(volume, volume->ToVnode(run));
	}

	status_t Get(Inode** _inode)
	{
		*_inode = fInode;
		return fStatus;
	}

	void Keep()
	{
		fInode = NULL;
	}

private:
	status_t	fStatus;
	Inode*		fInode;
};


class AttributeIterator : public SinglyLinkedListLinkImpl<AttributeIterator> {
public:
							AttributeIterator(Inode* inode);
							~AttributeIterator();

			status_t		Rewind(CachedNode& cached);
			status_t		GetNext(CachedNode& cached, char* name,
								size_t* length, uint32* type, ino_t* id);

private:
	friend class Inode;

			void			Update(uint16 index, int8 change);

private:
			int32			fCurrentSmallData;
			Inode*			fInode;
			Inode*			fAttributes;
			TreeIterator*	fIterator;
			void*			fBuffer;
};

#endif	// INODE_H
