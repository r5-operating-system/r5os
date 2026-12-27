/*
 * Copyright 2001-2012, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */
#ifndef VOLUME_H
#define VOLUME_H


#include "system_dependencies.h"

#include "bfs.h"
#include "BlockAllocator.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifdef FS_SHELL
#	include "OpenHashTable.h"
#else
#	include <util/OpenHashTable.h>
#endif
// SPDX-SnippetEnd


class CheckVisitor;
class Journal;
class Inode;
class Query;
class ResizeVisitor;


enum volume_flags {
	VOLUME_READ_ONLY	= 0x0001
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// (the volume was mounted read-only, so nothing was ever written)
static const uint32 VOLUME_DEVICE_READ_ONLY = 0x0002;
// SPDX-SnippetEnd

enum volume_initialize_flags {
	VOLUME_NO_INDICES	= 0x0001,
};

typedef DoublyLinkedList<Inode> InodeList;


class Volume {
public:
							Volume(fs_volume* volume);
							~Volume();

			status_t		Mount(const char* device, uint32 flags);
			status_t		Unmount();
			status_t		Initialize(int fd, const char* name,
								uint32 blockSize, uint32 flags);

			bool			IsInitializing() const { return fVolume == NULL; }

			bool			IsValidSuperBlock() const;
			bool			IsValidInodeBlock(off_t block) const;
			bool			IsReadOnly() const;
			void			Panic();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void			SetReadOnly();
			bool			IsDeviceReadOnly() const
								{ return (fFlags & VOLUME_DEVICE_READ_ONLY)
									!= 0; }
			// SPDX-SnippetEnd
			mutex&			Lock();

			block_run		Root() const { return fSuperBlock.root_dir; }
			Inode*			RootNode() const { return fRootNode; }
			block_run		Indices() const { return fSuperBlock.indices; }
			Inode*			IndicesNode() const { return fIndicesNode; }
			block_run		Log() const { return fSuperBlock.log_blocks; }
			vint32&			LogStart() { return fLogStart; }
			vint32&			LogEnd() { return fLogEnd; }
			int				Device() const { return fDevice; }

			dev_t			ID() const { return fVolume ? fVolume->id : -1; }
			fs_volume*		FSVolume() const { return fVolume; }
			const char*		Name() const { return fSuperBlock.name; }

			off_t			NumBlocks() const
								{ return fSuperBlock.NumBlocks(); }
			off_t			UsedBlocks() const
								{ return fSuperBlock.UsedBlocks(); }
			off_t			FreeBlocks() const
								{ return NumBlocks() - UsedBlocks(); }
			off_t			NumBitmapBlocks() const
								{ return (NumBlocks() + fBlockSize * 8 - 1)
									/ (fBlockSize * 8); }

			uint32			DeviceBlockSize() const { return fDeviceBlockSize; }
			uint32			BlockSize() const { return fBlockSize; }
			uint32			BlockShift() const { return fBlockShift; }
			uint32			InodeSize() const
								{ return fSuperBlock.InodeSize(); }
			uint32			AllocationGroups() const
								{ return fSuperBlock.AllocationGroups(); }
			uint32			AllocationGroupShift() const
								{ return fAllocationGroupShift; }
			disk_super_block& SuperBlock() { return fSuperBlock; }

			off_t			ToOffset(block_run run) const
								{ return ToBlock(run) << BlockShift(); }
			off_t			ToBlock(block_run run) const
								{ return ((((off_t)run.AllocationGroup())
										<< AllocationGroupShift())
									| (off_t)run.Start()); }
			block_run		ToBlockRun(off_t block) const;
			status_t		ValidateBlockRun(block_run run);

			off_t			ToVnode(block_run run) const
								{ return ToBlock(run); }
			off_t			ToVnode(off_t block) const { return block; }
			off_t			VnodeToBlock(ino_t id) const { return (off_t)id; }

			status_t		CreateIndicesRoot(Transaction& transaction);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		IndicesMoved();
			status_t		UpdateIndicesVnode();
			// SPDX-SnippetEnd

			status_t		CreateVolumeID(Transaction& transaction);

			InodeList&		RemovedInodes();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void			AddAbortedInode(Inode* inode);
			void			RemoveAbortedInode(Inode* inode);
			bool			IsAbortedInode(ino_t id);

			static const int32 kMaxIndexRefusals = 8;
			int32			AddIndexRetry(ino_t id);
			void			RemoveIndexRetry(ino_t id);
			bool			HasIndexRetry(ino_t id);
			status_t		GetIndexRetries(Stack<ino_t>& ids);
			int32			CountIndexRetries();
			uint32&			IndexRetryStart() { return fIndexRetryStart; }
			void			KeepIndexedKeys(Inode* inode);
			void			RestoreIndexedKeys(Inode* inode);

			status_t		AddDamagedIndex(ino_t id, const char* name,
								status_t reason, bool cannotBeOpened = false);
			void			RemoveDamagedIndex(ino_t id);
			bool			IsDamagedIndex(ino_t id,
								bool* _cannotBeOpened = NULL);
			void			DamagedIndexOpened(ino_t id);
			status_t		MarkDamagedIndex(Transaction& transaction,
								Inode* index);
			void			MarkDamagedIndices();
			void			IndicesNotFound(const char* name, status_t reason);
			bool			HasDamagedIndex() const
								{ return fDamagedIndices != NULL; }
			int32			DamagedIndicesFound() const
								{ return fDamagedIndicesFound; }

			void			AddUnsafeSize(Inode* inode, bool failed = false,
								bool again = false);
			void			RemoveUnsafeSize(Inode* inode,
								bool onlyWhenSafe = false);
			void			HurrySizes();
			bigtime_t		SizesDue() const { return fSizesDue; }
			status_t		SaveSizes();
			bool			KeepSize(Inode* inode);
			off_t			KeptSize(ino_t id);
			Inode*			UnmountedSizeIndex() const
								{ return fUnmountedSizeIndex; }
								// there are no vnodes any more
			void			ForgetSize(ino_t id);
			void			AddShorterFile();
			// SPDX-SnippetEnd

			// block bitmap
			BlockAllocator&	Allocator();
			status_t		AllocateForInode(Transaction& transaction,
								const Inode* parent, mode_t type,
								block_run& run);
			status_t		AllocateForInode(Transaction& transaction,
								const block_run* parent, mode_t type,
								block_run& run);
			status_t		Allocate(Transaction& transaction, Inode* inode,
								off_t numBlocks, block_run& run,
								uint16 minimum = 1);
			status_t		Free(Transaction& transaction, block_run run);
			void			SetCheckingThread(thread_id thread)
								{ fCheckingThread = thread; }
			bool			IsCheckingThread() const
								{ return find_thread(NULL) == fCheckingThread; }
			status_t		CreateCheckVisitor();
			void			DeleteCheckVisitor();
			::CheckVisitor*	CheckVisitor() { return fCheckVisitor; }

			// cache access
			status_t		WriteSuperBlock();
			status_t		FlushDevice();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		FlushDriveCache();
			// SPDX-SnippetEnd

			// queries
			void			UpdateLiveQueries(Inode* inode,
								const char* attribute, int32 type,
								const uint8* oldKey, size_t oldLength,
								const uint8* newKey, size_t newLength);
			void			UpdateLiveQueriesRenameMove(Inode* inode,
								ino_t oldDirectoryID, const char* oldName,
								ino_t newDirectoryID, const char* newName);

			bool			CheckForLiveQuery(const char* attribute);
			void			AddQuery(Query* query);
			void			RemoveQuery(Query* query);

			status_t		Sync();
			Journal*		GetJournal(off_t refBlock) const;

			void*			BlockCache() { return fBlockCache; }
			status_t		ResizeBlockCache(off_t numBlocks);

	static	status_t		CheckSuperBlock(const uint8* data,
								uint32* _offset = NULL);
	static	status_t		Identify(int fd, disk_super_block* superBlock);
	static	off_t			CalculateLogSize(off_t numBlocks, off_t deviceSize);

private:
			status_t		_EraseUnusedBootBlock();

protected:
			fs_volume*		fVolume;
			int				fDevice;
			disk_super_block fSuperBlock;

			uint32			fDeviceBlockSize;
			uint32			fBlockSize;
			uint32			fBlockShift;
			uint32			fAllocationGroupShift;

			BlockAllocator	fBlockAllocator;
			mutex			fLock;
			Journal*		fJournal;
			vint32			fLogStart;
			vint32			fLogEnd;

			Inode*			fRootNode;
			Inode*			fIndicesNode;

			vint32			fDirtyCachedBlocks;

			mutex			fQueryLock;
			DoublyLinkedList<Query> fQueries;

			uint32			fFlags;

			void*			fBlockCache;
			thread_id		fCheckingThread;
			::CheckVisitor*	fCheckVisitor;

			InodeList		fRemovedInodes;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			mutex			fAbortedInodesLock;
			mutex			fSuperBlockLock;
				// only held while it is written
			bool			fFlushErrorShown;
			bool			fFlushWorked;
				// both guarded by the lock of Journal::_FlushDriveCache()
			Inode*			fAbortedInodes;
				// see AddAbortedInode()

			struct index_retry {
				index_retry*	next;
				ino_t			id;
				bool			hasKeys;
				off_t			size;
				off_t			lastModified;
				off_t			newLastModified;
					// the disk can have the old one
			};
			struct IndexRetryHash {
				typedef ino_t		KeyType;
				typedef index_retry	ValueType;

				size_t HashKey(ino_t key) const
					{ return (size_t)key; }
				size_t Hash(index_retry* value) const
					{ return HashKey(value->id); }
				bool Compare(ino_t key, index_retry* value) const
					{ return value->id == key; }
				index_retry*& GetLink(index_retry* value) const
					{ return value->next; }
			};
			typedef BOpenHashTable<IndexRetryHash, false> IndexRetryTable;
			mutex			fIndexRetriesLock;
			IndexRetryTable	fIndexRetries;
				// see AddIndexRetry()
			uint32			fIndexRetryStart;
				// where retry_indices() goes on

			struct damaged_index {
				damaged_index*	next;
				ino_t			id;
				bool			cannotBeOpened;
				bigtime_t		nextTry;
					// to open it, or to write the mark
			};
			mutex			fDamagedIndicesLock;
			damaged_index*	fDamagedIndices;
				// see AddDamagedIndex()
			int32			fDamagedIndicesFound;
				// only goes up
			bool			fIndicesNotFound = false;
				// the syslog has it

			struct kept_size : DoublyLinkedListLinkImpl<kept_size> {
				kept_size*		nextInTable;
				ino_t			id;
				off_t			size;
				uint32			round;
					// in fKeptOfRound when this is not fSaveRound
				bool			isShorter;
					// than programs made it: AddShorterFile() was called
			};
			static const bigtime_t kSaveSizesAfter = 3000000;
				// the log is written after 5 s
			static const bigtime_t kSaveSizesAgainAfter = 30000000;
				// after an error
			mutex			fUnsafeSizesLock;
			Inode*			fUnsafeSizes;
				// see AddUnsafeSize()
			Inode*			fSizesOfRound;
				// those that SaveSizes() still has to do. Their SaveRound() is
				// not fSaveRound yet.
			static const int32 kKeptTableSize = 256;
			kept_size*		fKeptTable[kKeptTableSize];
				// by ID, see KeepSize()
			int32			fKeptCount;
			DoublyLinkedList<kept_size> fKeptSizes;
			DoublyLinkedList<kept_size> fKeptOfRound;
				// the same two lists
			bigtime_t		fSizesDue;
				// when _SizeSaver() saves them, 0 without any
			uint32			fSaveRound;
				// of SaveSizes(): what it is done with is marked with it
			int32			fShorterFiles;
			mutex			fSaveSizesLock;
				// held while they are saved, so that a sync also waits for the
				// file that _SizeSaver() is busy with
			thread_id		fSizeSaver;
			sem_id			fSizeSaverSem;

			void			_SetSizesDue(bigtime_t due);
			bool			_WaitsForSize(ino_t id, Inode* inode);
			void			_LinkUnsafeSize(Inode* inode);
			void			_UnlinkUnsafeSize(Inode* inode);
			kept_size*		_FindKeptSize(ino_t id);
			void			_RemoveKeptSize(kept_size* kept);
			ino_t			_NextOfRound();
			void			_StartSizeSaver();
			void			_StopSizeSaver();
			void			_SaveKeptSizes();
			Inode*			fUnmountedSizeIndex;
	static	status_t		_SizeSaver(void* _volume);
			status_t		_WriteMark(Transaction& transaction,
								Inode* index);
			void			_NotMarked(ino_t id, status_t reason);
			// SPDX-SnippetEnd
};


// inline functions

inline bool
Volume::IsReadOnly() const
{
	 return fFlags & VOLUME_READ_ONLY;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	From now on, programs can only read from this volume. */
inline void
Volume::SetReadOnly()
{
	fFlags |= VOLUME_READ_ONLY;
}
// SPDX-SnippetEnd


inline mutex&
Volume::Lock()
{
	 return fLock;
}


inline BlockAllocator&
Volume::Allocator()
{
	 return fBlockAllocator;
}


inline status_t
Volume::AllocateForInode(Transaction& transaction, const block_run* parent,
	mode_t type, block_run& run)
{
	return fBlockAllocator.AllocateForInode(transaction, parent, type, run);
}


inline status_t
Volume::Allocate(Transaction& transaction, Inode* inode, off_t numBlocks,
	block_run& run, uint16 minimum)
{
	return fBlockAllocator.Allocate(transaction, inode, numBlocks, run,
		minimum);
}


inline status_t
Volume::Free(Transaction& transaction, block_run run)
{
	return fBlockAllocator.Free(transaction, run);
}


inline status_t
Volume::FlushDevice()
{
	return block_cache_sync(fBlockCache);
}


inline Journal*
Volume::GetJournal(off_t /*refBlock*/) const
{
	 return fJournal;
}


#endif	// VOLUME_H
