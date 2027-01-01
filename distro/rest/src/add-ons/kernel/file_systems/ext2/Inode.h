/*
 * Copyright 2011, Jérôme Duval, korli@users.berlios.de.
 * Copyright 2008, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */
#ifndef INODE_H
#define INODE_H


#include <fs_cache.h>
#include <lock.h>
#include <string.h>

#include "ext2.h"
#include "Volume.h"


//#define TRACE_EXT2
#ifdef TRACE_EXT2
#	define TRACEI(x...) dprintf("\33[34mext2:\33[0m " x)
#else
#	define TRACEI(x...) ;
#endif


class Inode : public TransactionListener {
public:
						Inode(Volume* volume, ino_t id);
						~Inode();

			status_t	InitCheck();

			ino_t		ID() const { return fID; }

			rw_lock*	Lock() { return &fLock; }
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			mutex&		SizeLock() { return fSizeLock; }
			// SPDX-SnippetEnd
			void		WriteLockInTransaction(Transaction& transaction);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void		StayLockedInTransaction(Transaction& transaction);
			void		RemoveIfAborted(Transaction& transaction);
			status_t	WaitUntilMade();
			bool		IsAborted() const { return fIsAborted; }
			Inode*&		NextAborted() { return fNextAborted; }
			// SPDX-SnippetEnd

			status_t	UpdateNodeFromDisk();
			status_t	WriteBack(Transaction& transaction);

			recursive_lock&	SmallDataLock() { return fSmallDataLock; }

			bool		IsDirectory() const
							{ return S_ISDIR(Mode()); }
			bool		IsFile() const
							{ return S_ISREG(Mode()); }
			bool		IsSymLink() const
							{ return S_ISLNK(Mode()); }
			status_t	CheckPermissions(int accessMode) const;

			bool		IsDeleted() const { return fUnlinked; }
			bool		HasExtraAttributes() const
							{ return fHasExtraAttributes; }
			bool		IsIndexed() const 
						{ return fVolume->IndexedDirectories()
							&& (Flags() & EXT2_INODE_INDEXED) != 0; }

			mode_t		Mode() const { return fNode.Mode(); }
			int32		Flags() const { return fNode.Flags(); }

			off_t		Size() const { return fNode.Size(); }
			uint64		NumBlocks();
			void		GetChangeTime(struct timespec *timespec) const
						{ fNode.GetChangeTime(timespec, fHasExtraAttributes); }
			void		GetModificationTime(struct timespec *timespec) const
						{ fNode.GetModificationTime(timespec, 
							fHasExtraAttributes); }
			void		GetCreationTime(struct timespec *timespec) const
						{ fNode.GetCreationTime(timespec,
							fHasExtraAttributes); }
			void		GetAccessTime(struct timespec *timespec) const
						{ fNode.GetAccessTime(timespec, fHasExtraAttributes); }
			void		SetChangeTime(const struct timespec *timespec)
						{ fNode.SetChangeTime(timespec, fHasExtraAttributes); }
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void		SetTimesOfNow();
			// SPDX-SnippetEnd
			void		SetModificationTime(const struct timespec *timespec)
						{ fNode.SetModificationTime(timespec,
							fHasExtraAttributes); }
			void		SetCreationTime(const struct timespec *timespec) 
						{ fNode.SetCreationTime(timespec,
							fHasExtraAttributes); }
			void		SetAccessTime(const struct timespec *timespec)
						{ fNode.SetAccessTime(timespec, fHasExtraAttributes); }
			void		IncrementNumLinks(Transaction& transaction);

			//::Volume* _Volume() const { return fVolume; }
			Volume*		GetVolume() const { return fVolume; }

			status_t	FindBlock(off_t offset, fsblock_t& block,
							uint32 *_count = NULL);
			status_t	ReadAt(off_t pos, uint8 *buffer, size_t *length);
			status_t	WriteAt(Transaction& transaction, off_t pos,
							const uint8* buffer, size_t* length);
			status_t	FillGapWithZeros(off_t start, off_t end);

			status_t	Resize(Transaction& transaction, off_t size);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void		WaitForRemovedPages();
			void		RestoreCacheSize(off_t size);
			uint64		AttributesBlock() const;
			status_t	FreeAttributesBlock(Transaction& transaction);
			// SPDX-SnippetEnd

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// for fdatasync(): ext2_fsync()
			void		Opened() { atomic_add(&fOpenCount, 1); }
			void		Closed() { atomic_add(&fOpenCount, -1); }
			bool		IsOpen() { return atomic_get(&fOpenCount) > 0; }
			int32		SizeChanges() { return atomic_get(&fSizeChanges); }
			int32		SyncedSizeChanges()
							{ return atomic_get(&fSyncedSizeChanges); }
			void		SetSyncedSizeChanges(int32 changes)
							{ atomic_set(&fSyncedSizeChanges, changes); }
			// SPDX-SnippetEnd

			ext2_inode&	Node() { return fNode; }

			status_t	InitDirectory(Transaction& transaction, Inode* parent);

			status_t	Unlink(Transaction& transaction);

	static	status_t	Create(Transaction& transaction, Inode* parent,
							const char* name, int32 mode, int openMode,
							uint8 type, bool* _created = NULL,
							ino_t* _id = NULL, Inode** _inode = NULL,
							fs_vnode_ops* vnodeOps = NULL,
							uint32 publishFlags = 0);
	static 	void		_BigtimeToTimespec(bigtime_t time,
							struct timespec *timespec)
						{ timespec->tv_sec = time / 1000000LL; 
							timespec->tv_nsec = (time % 1000000LL) * 1000; }
	
			void*		FileCache() const { return fCache; }
			void*		Map() const { return fMap; }
			status_t	CreateFileCache();
			void		DeleteFileCache();
			bool		HasFileCache() { return fCache != NULL; }
			status_t	EnableFileCache();
			status_t	DisableFileCache();

			status_t	Sync();

			void		SetDirEntryChecksum(uint8* block, uint32 id, uint32 gen);
			void		SetDirEntryChecksum(uint8* block);

			void		SetExtentChecksum(ext2_extent_stream* stream);
			bool		VerifyExtentChecksum(ext2_extent_stream* stream);

protected:
	virtual	void		TransactionDone(bool success);
	virtual	void		RemovedFromTransaction();


private:
						Inode(Volume* volume);
						Inode(const Inode&);
						Inode &operator=(const Inode&);
							// no implementation

			status_t	_EnlargeDataStream(Transaction& transaction,
							off_t size);
			status_t	_ShrinkDataStream(Transaction& transaction,
							off_t size);
	
			status_t	_SetNumBlocks(uint64 numBlocks);

			uint32		_InodeChecksum(ext2_inode* inode);

			ext2_dir_entry_tail*	_DirEntryTail(uint8* block) const;
			uint32		_DirEntryChecksum(uint8* block, uint32 id,
							uint32 gen) const;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Holds a reference to a node that was just created, for as long as
			// its transaction runs. When that is aborted, the node goes.
			class CreationListener : public TransactionListener {
			public:
				virtual	void	TransactionDone(bool success);
				virtual	void	RemovedFromTransaction();

						Inode*	fInode;
			};
			friend class CreationListener;
			// SPDX-SnippetEnd

			uint32		_ExtentLength(ext2_extent_stream* stream) const;
			uint32		_ExtentChecksum(ext2_extent_stream* stream) const;

			rw_lock		fLock;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			mutex		fSizeLock;
				// Held by whoever changes the size of a file, until the pages
				// that the file cache lost are written (SizeLocker). Taken
				// before the transaction and fLock, and not needed to read or
				// write a page.
			int32		fOpenCount;
				// files and folders that are open now
			int32		fSizeChanges;
			int32		fSyncedSizeChanges;
				// While they differ, the size can be in a transaction that is
				// only in memory. That is also so at the start: the node can
				// have been thrown out of memory in between.
			CreationListener fCreationListener;
			bool		fIsUncommitted;
				// The disk has no such node (yet).
			bool		fIsAborted;
				// It will never have one: the transaction that made it failed.
			Inode*		fNextAborted;
				// for the list of the volume
			bool		fClearOnDisk;
				// The first WriteBack() of a new node.
			// SPDX-SnippetEnd
			::Volume*	fVolume;
			ino_t		fID;
			void*		fCache;
			void*		fMap;
			bool		fUnlinked;
			bool		fHasExtraAttributes;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The structure is packed, and DataStream has pointers to the
			// block numbers in it.
			ext2_inode	fNode __attribute__((aligned(8)));
			// SPDX-SnippetEnd
			uint32		fNodeSize;
				// Inodes have a variable size, but the important
				// information is always the same size (except in ext4)
			status_t	fInitStatus;

			mutable recursive_lock fSmallDataLock;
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

	status_t Get(Inode** _inode)
	{
		*_inode = fInode;
		return fStatus;
	}

	void Keep()
	{
		TRACEI("Vnode::Keep()\n");
		fInode = NULL;
	}

	status_t Publish(Transaction& transaction, Inode* inode,
		fs_vnode_ops* vnodeOps, uint32 publishFlags)
	{
		TRACEI("Vnode::Publish()\n");
		Volume* volume = transaction.GetVolume();

		status_t status = B_OK;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Nobody finds the name before the transaction is done: the directory
		// is locked for writing, and ext2_lookup() and ext2_read_dir() lock it
		// for reading. But from here on the vnode can be found by its number,
		// by somebody who has that from a removed file. The caller has the
		// inode locked for writing, and it stays locked until the transaction
		// is over. Inode::WaitUntilMade() waits for that.
		if (volume->ID() >= 0) {
			TRACEI("Vnode::Publish(): Publishing volume: %p, %" B_PRIdINO
				", %p, %p, %" B_PRIu16 ", %" B_PRIx32 "\n", volume->FSVolume(),
				inode->ID(), inode, vnodeOps != NULL ? vnodeOps : &gExt2VnodeOps,
				inode->Mode(), publishFlags);
			status = publish_vnode(volume->FSVolume(), inode->ID(), inode,
				vnodeOps != NULL ? vnodeOps : &gExt2VnodeOps, inode->Mode(),
				publishFlags);
			TRACEI("Vnode::Publish(): Result: %s\n", strerror(status));
		}
		// SPDX-SnippetEnd

		if (status == B_OK) {
			TRACEI("Vnode::Publish(): Preparing internal data\n");
			fInode = inode;
			fStatus = B_OK;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			inode->RemoveIfAborted(transaction);
			// SPDX-SnippetEnd
		}

		return status;
	}

private:
	status_t	fStatus;
	Inode*		fInode;
};

#endif	// INODE_H
