/*
 * Copyright 2001-2019, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*
 * The R5 change in this file is the SPDX snippet. It is haiku-pi
 * 9799738757 (star row 50), copyright 2026 Witold Bołt. The Haiku copyright
 * and the license above still cover the original work. The snippet is
 * MIT.
 */
// SPDX-SnippetEnd


//! superblock, mounting, etc.


#include "Attribute.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "BPlusTree.h"
// SPDX-SnippetEnd
#include "CheckVisitor.h"
#include "Debug.h"
#include "file_systems/DeviceOpener.h"
#include "Inode.h"
#include "Journal.h"
#include "Query.h"
#include "ResizeVisitor.h"
#include "Volume.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef FS_SHELL
#	include <vm/PageWriteFailures.h>
#endif
// SPDX-SnippetEnd


static const int32 kDesiredAllocationGroups = 56;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const bigtime_t kDamagedIndexRetryTime = 10000000;
// SPDX-SnippetEnd
	// This is the number of allocation groups that will be tried
	// to be given for newly initialized disks.
	// That's only relevant for smaller disks, though, since any
	// of today's disk sizes already reach the maximum length
	// of an allocation group (65536 blocks).
	// It seems to create appropriate numbers for smaller disks
	// with this setting, though (i.e. you can create a 400 MB
	// file on a 1 GB disk without the need for double indirect
	// blocks).


//	#pragma mark -


bool
disk_super_block::IsMagicValid() const
{
	return Magic1() == (int32)SUPER_BLOCK_MAGIC1
		&& Magic2() == (int32)SUPER_BLOCK_MAGIC2
		&& Magic3() == (int32)SUPER_BLOCK_MAGIC3;
}


bool
disk_super_block::IsValid() const
{
	if (!IsMagicValid()
		|| (int32)block_size != inode_size
		|| ByteOrder() != SUPER_BLOCK_FS_LENDIAN
		|| (1UL << BlockShift()) != BlockSize()
		|| AllocationGroups() < 1
		|| AllocationGroupShift() < 1
		|| AllocationGroupShift() > 16
		|| BlocksPerAllocationGroup() < 1
		|| NumBlocks() < 10
		|| AllocationGroups() != divide_roundup(NumBlocks(),
			1L << AllocationGroupShift()))
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
		return false;

	// The log is read (replayed) at mount, from where its run says, and its
	// length divides the positions in it: a run outside the volume or without
	// blocks is not something to find out about in the block cache.
	// (log_start and log_end are not bounded by the log's length: the journal
	// takes them modulo the length, Initialize() sets both to the log's
	// absolute block number, and a transaction that ends at the end of the
	// log leaves log_end at the length itself.)
	off_t logBlock = ((off_t)log_blocks.AllocationGroup()
		<< AllocationGroupShift()) + log_blocks.Start();
	if (log_blocks.AllocationGroup() < 0
		|| log_blocks.AllocationGroup() >= AllocationGroups()
		|| log_blocks.Length() == 0
		|| logBlock + log_blocks.Length() > NumBlocks()
		|| LogStart() < 0 || LogEnd() < 0)
		return false;

	// so is the root directory's inode
	if (root_dir.AllocationGroup() < 0
		|| root_dir.AllocationGroup() >= AllocationGroups()
		|| ((off_t)root_dir.AllocationGroup() << AllocationGroupShift())
			+ root_dir.Start() >= NumBlocks())
	// SPDX-SnippetEnd
		return false;

	return true;
}


void
disk_super_block::Initialize(const char* diskName, off_t numBlocks,
	uint32 blockSize)
{
	memset(this, 0, sizeof(disk_super_block));

	magic1 = HOST_ENDIAN_TO_BFS_INT32(SUPER_BLOCK_MAGIC1);
	magic2 = HOST_ENDIAN_TO_BFS_INT32(SUPER_BLOCK_MAGIC2);
	magic3 = HOST_ENDIAN_TO_BFS_INT32(SUPER_BLOCK_MAGIC3);
	fs_byte_order = HOST_ENDIAN_TO_BFS_INT32(SUPER_BLOCK_FS_LENDIAN);
	flags = HOST_ENDIAN_TO_BFS_INT32(SUPER_BLOCK_DISK_CLEAN);

	strlcpy(name, diskName, sizeof(name));

	int32 blockShift = 9;
	while ((1UL << blockShift) < blockSize) {
		blockShift++;
	}

	block_size = inode_size = HOST_ENDIAN_TO_BFS_INT32(blockSize);
	block_shift = HOST_ENDIAN_TO_BFS_INT32(blockShift);

	num_blocks = HOST_ENDIAN_TO_BFS_INT64(numBlocks);
	used_blocks = 0;

	// Get the minimum ag_shift (that's determined by the block size)

	int32 bitsPerBlock = blockSize << 3;
	off_t bitmapBlocks = (numBlocks + bitsPerBlock - 1) / bitsPerBlock;
	int32 bitmapBlocksPerGroup = 1;
	int32 groupShift = 13;

	for (int32 i = 8192; i < bitsPerBlock; i *= 2) {
		groupShift++;
	}

	// Many allocation groups help applying allocation policies, but if
	// they are too small, we will need to many block_runs to cover large
	// files (see above to get an explanation of the kDesiredAllocationGroups
	// constant).

	int32 numGroups;

	while (true) {
		numGroups = (bitmapBlocks + bitmapBlocksPerGroup - 1) / bitmapBlocksPerGroup;
		if (numGroups > kDesiredAllocationGroups) {
			if (groupShift == 16)
				break;

			groupShift++;
			bitmapBlocksPerGroup *= 2;
		} else
			break;
	}

	num_ags = HOST_ENDIAN_TO_BFS_INT32(numGroups);
	// blocks_per_ag holds the number of bitmap blocks that are in each allocation group
	blocks_per_ag = HOST_ENDIAN_TO_BFS_INT32(bitmapBlocksPerGroup);
	ag_shift = HOST_ENDIAN_TO_BFS_INT32(groupShift);
}


//	#pragma mark -


Volume::Volume(fs_volume* volume)
	:
	fVolume(volume),
	fBlockAllocator(this),
	fRootNode(NULL),
	fIndicesNode(NULL),
	fDirtyCachedBlocks(0),
	fFlags(0),
	fCheckingThread(-1),
	fCheckVisitor(NULL)
{
	mutex_init(&fLock, "bfs volume");
	mutex_init(&fQueryLock, "bfs queries");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_init(&fAbortedInodesLock, "bfs aborted inodes");
	mutex_init(&fSuperBlockLock, "bfs superblock");
	fFlushErrorShown = false;
	fFlushWorked = false;
	fAbortedInodes = NULL;
	mutex_init(&fIndexRetriesLock, "bfs index retries");
	fIndexRetries.Init();
		// (without memory, AddIndexRetry() tries again)
	fIndexRetryStart = 0;
	mutex_init(&fDamagedIndicesLock, "bfs damaged indices");
	fDamagedIndices = NULL;
	fDamagedIndicesFound = 0;
	mutex_init(&fUnsafeSizesLock, "bfs unsafe sizes");
	mutex_init(&fSaveSizesLock, "bfs save sizes");
	fUnsafeSizes = NULL;
	fSizesOfRound = NULL;
	memset(fKeptTable, 0, sizeof(fKeptTable));
	fKeptCount = 0;
	fSizesDue = 0;
	fSaveRound = 0;
	fShorterFiles = 0;
	fSizeSaver = -1;
	fSizeSaverSem = -1;
	fUnmountedSizeIndex = NULL;
	// SPDX-SnippetEnd
}


Volume::~Volume()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_destroy(&fAbortedInodesLock);
	mutex_destroy(&fSuperBlockLock);
	if (!fIndexRetries.IsEmpty()) {
		FATAL(("The indices still have the old size or date of %" B_PRId32
			" files, checkfs repairs that\n",
			(int32)fIndexRetries.CountElements()));
	}
	index_retry* retry = fIndexRetries.Clear(true);
	while (retry != NULL) {
		index_retry* next = retry->next;
		delete retry;
		retry = next;
	}
	mutex_destroy(&fIndexRetriesLock);
	while (fDamagedIndices != NULL) {
		damaged_index* next = fDamagedIndices->next;
		delete fDamagedIndices;
		fDamagedIndices = next;
	}
	mutex_destroy(&fDamagedIndicesLock);
	mutex_destroy(&fUnsafeSizesLock);
	mutex_destroy(&fSaveSizesLock);
	// SPDX-SnippetEnd
	mutex_destroy(&fQueryLock);
	mutex_destroy(&fLock);
}


bool
Volume::IsValidSuperBlock() const
{
	return fSuperBlock.IsValid();
}


/*!	Checks whether the given block number may be the location of an inode block.
*/
bool
Volume::IsValidInodeBlock(off_t block) const
{
	return block > fSuperBlock.LogEnd() && block < NumBlocks();
}


void
Volume::Panic()
{
	FATAL(("Disk corrupted... switch to read-only mode!\n"));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// What is not in the log yet is lost, so fsync() and others have to know.
	// (On a volume that is read-only already nothing can be lost.)
	if (!IsReadOnly() && fJournal != NULL)
		fJournal->Abort(B_BAD_DATA, "the volume is damaged");
	// SPDX-SnippetEnd
	fFlags |= VOLUME_READ_ONLY;
#if KDEBUG
	kernel_debugger("BFS panics!");
#endif
}


status_t
Volume::Mount(const char* deviceName, uint32 flags)
{
	// TODO: validate the FS in write mode as well!
#if (B_HOST_IS_LENDIAN && defined(BFS_BIG_ENDIAN_ONLY)) \
	|| (B_HOST_IS_BENDIAN && defined(BFS_LITTLE_ENDIAN_ONLY))
	// in big endian mode, we only mount read-only for now
	flags |= B_MOUNT_READ_ONLY;
#endif

	DeviceOpener opener(deviceName, (flags & B_MOUNT_READ_ONLY) != 0
		? O_RDONLY : O_RDWR);
	fDevice = opener.Device();
	if (fDevice < B_OK)
		RETURN_ERROR(fDevice);

	if (opener.IsReadOnly())
		fFlags |= VOLUME_READ_ONLY;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (opener.IsReadOnly())
		fFlags |= VOLUME_DEVICE_READ_ONLY;
	// SPDX-SnippetEnd

	// read the superblock
	if (Identify(fDevice, &fSuperBlock) != B_OK) {
		FATAL(("invalid superblock!\n"));
		return B_BAD_VALUE;
	}

	// initialize short hands to the superblock (to save byte swapping)
	fBlockSize = fSuperBlock.BlockSize();
	fBlockShift = fSuperBlock.BlockShift();
	fAllocationGroupShift = fSuperBlock.AllocationGroupShift();

	// check if the device size is large enough to hold the file system
	off_t diskSize;
	if (opener.GetSize(&diskSize, &fDeviceBlockSize) != B_OK)
		RETURN_ERROR(B_ERROR);
	if (diskSize < (NumBlocks() << BlockShift())) {
		FATAL(("Disk size (%" B_PRIdOFF " bytes) < file system size (%"
			B_PRIdOFF " bytes)!\n", diskSize, NumBlocks() << BlockShift()));
		RETURN_ERROR(B_BAD_VALUE);
	}

	// set the current log pointers, so that journaling will work correctly
	fLogStart = fSuperBlock.LogStart();
	fLogEnd = fSuperBlock.LogEnd();

	if ((fBlockCache = opener.InitCache(NumBlocks(), fBlockSize)) == NULL)
		return B_ERROR;

	fJournal = new(std::nothrow) Journal(this);
	if (fJournal == NULL)
		return B_NO_MEMORY;

	status_t status = fJournal->InitCheck();
	if (status < B_OK) {
		FATAL(("could not initialize journal: %s!\n", strerror(status)));
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 Witold Bołt
		delete fJournal;
		fJournal = NULL;
		// SPDX-SnippetEnd
		return status;
	}

	// replaying the log is the first thing we will do on this disk
	status = fJournal->ReplayLog();
	if (status != B_OK) {
		FATAL(("Replaying log failed, data may be corrupted, volume "
			"read-only.\n"));
		fFlags |= VOLUME_READ_ONLY;
			// TODO: if this is the boot volume, Bootscript will assume this
			// is a CD...
			// TODO: it would be nice to have a user visible alert instead
			// of letting him just find this in the syslog.
	}

	status = fBlockAllocator.Initialize();
	if (status != B_OK) {
		FATAL(("could not initialize block bitmap allocator!\n"));
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 Witold Bołt
		delete fJournal;
		fJournal = NULL;
		// SPDX-SnippetEnd
		return status;
	}

	fRootNode = new(std::nothrow) Inode(this, ToVnode(Root()));
	if (fRootNode != NULL && fRootNode->InitCheck() == B_OK) {
		status = publish_vnode(fVolume, ToVnode(Root()), (void*)fRootNode,
			&gBFSVnodeOps, fRootNode->Mode(), 0);
		if (status == B_OK) {
			// try to get indices root dir

			if (!Indices().IsZero()) {
				fIndicesNode = new(std::nothrow) Inode(this,
					ToVnode(Indices()));
			}

			if (fIndicesNode == NULL
				|| fIndicesNode->InitCheck() < B_OK
				|| !fIndicesNode->IsContainer()) {
				INFORM(("bfs: volume doesn't have indices!\n"));

				if (fIndicesNode) {
					// if this is the case, the index root node is gone bad,
					// and BFS switch to read-only mode
					fFlags |= VOLUME_READ_ONLY;
					delete fIndicesNode;
					fIndicesNode = NULL;
				}
			} else {
				// we don't use the vnode layer to access the indices node
			}
		} else {
			FATAL(("could not create root node: publish_vnode() failed!\n"));
		}
	} else {
		status = B_BAD_VALUE;
		FATAL(("could not create root node!\n"));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
	// SPDX-License-Identifier: MIT
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 Witold Bołt
	if (status != B_OK) {
		// The block allocator may still read the block bitmap. Wait for it, then
		// drop the root node and the journal
		// before the block cache goes away with the device opener.
		fBlockAllocator.Uninitialize();

		delete fRootNode;
		fRootNode = NULL;

		delete fJournal;
		fJournal = NULL;
		return status;
	}
	// SPDX-SnippetEnd

	// all went fine
	opener.Keep();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_StartSizeSaver();
	// SPDX-SnippetEnd
	return B_OK;
}


status_t
Volume::Unmount()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// (it can have a file, too)
	_StopSizeSaver();
	// SPDX-SnippetEnd
	put_vnode(fVolume, ToVnode(Root()));

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_SaveKeptSizes();
	// SPDX-SnippetEnd
	fBlockAllocator.Uninitialize();

	// This will also flush the log & all blocks to disk
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = fJournal->Stop();
	// SPDX-SnippetEnd
	delete fJournal;
	fJournal = NULL;

	delete fIndicesNode;

	block_cache_delete(fBlockCache, !IsReadOnly());
	close(fDevice);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return status;
	// SPDX-SnippetEnd
}


status_t
Volume::Sync()
{
	return fJournal->FlushLogAndBlocks();
}


status_t
Volume::ResizeBlockCache(off_t numBlocks)
{
	status_t status = fJournal->FlushLogAndLockJournal();
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The old cache still tells the journal what it has written, and the held
	// blocks wait for that. The new one never would, and the allocator could not
	// be made anew after the new size is in the superblock.
	status = fJournal->EmptyLog();
	if (status == B_OK && fBlockAllocator.HasHeldBlocks())
		status = B_BUSY;
	if (status != B_OK) {
		fJournal->Unlock(NULL, true);
		return status;
	}
	// SPDX-SnippetEnd

	void* newBlockCache = block_cache_create(fDevice, numBlocks, fBlockSize,
		IsReadOnly());

	if (newBlockCache != NULL) {
		block_cache_delete(fBlockCache, false);
			// we have the journal flushed and locked, so there can't be
			// any unwritten blocks in this cache

		fBlockCache = newBlockCache;
		status = B_OK;
	} else
		status = B_ERROR;

	fJournal->Unlock(NULL, true);
	return status;
}


status_t
Volume::ValidateBlockRun(block_run run)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	// The last allocation group is usually not a whole one, so the run is
	// compared with the volume's size as well.
	if (run.AllocationGroup() < 0
		|| run.AllocationGroup() >= (int32)AllocationGroups()
		|| run.Start() > (1UL << AllocationGroupShift())
		|| run.length == 0
		|| uint32(run.Length() + run.Start())
				> (1UL << AllocationGroupShift())
		|| ToBlock(run) + run.Length() > NumBlocks()) {
	// SPDX-SnippetEnd
		Panic();
		FATAL(("*** invalid run(%d,%d,%d)\n", (int)run.AllocationGroup(),
			run.Start(), run.Length()));
		return B_BAD_DATA;
	}
	return B_OK;
}


block_run
Volume::ToBlockRun(off_t block) const
{
	block_run run;
	run.allocation_group = HOST_ENDIAN_TO_BFS_INT32(
		block >> AllocationGroupShift());
	run.start = HOST_ENDIAN_TO_BFS_INT16(
		block & ((1LL << AllocationGroupShift()) - 1));
	run.length = HOST_ENDIAN_TO_BFS_INT16(1);
	return run;
}


status_t
Volume::CreateIndicesRoot(Transaction& transaction)
{
	off_t id;
	status_t status = Inode::Create(transaction, NULL, NULL,
		S_INDEX_DIR | S_STR_INDEX | S_DIRECTORY | 0700, 0, 0, NULL, &id,
		&fIndicesNode, NULL, BFS_DO_NOT_PUBLISH_VNODE);
	if (status < B_OK)
		RETURN_ERROR(status);

	fSuperBlock.indices = ToBlockRun(id);
	return WriteSuperBlock();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A resize moved the folder of the indices, or its contents. The volume has an
	inode of its own for it, not the one of the VFS: it is read again.
*/
status_t
Volume::IndicesMoved()
{
	if (fIndicesNode == NULL)
		return B_OK;

	WriteLocker locker(fIndicesNode->Lock());
	const ino_t id = ToVnode(Indices());
	if (fIndicesNode->ID() != id)
		fIndicesNode->SetID(id);

	status_t status = fIndicesNode->UpdateNodeFromDisk();
	if (status == B_OK)
		status = fIndicesNode->Tree()->SetTo(fIndicesNode);
	return status;
}


/*!	The other way round: a new index changes fIndicesNode, and the vnode of the
	same folder, if there is one, does not hear of it.
*/
status_t
Volume::UpdateIndicesVnode()
{
	Vnode vnode(this, Indices());
	Inode* inode;
	if (vnode.Get(&inode) != B_OK || inode->Tree() == NULL) {
		// (who needs it finds that out)
		return B_OK;
	}

	WriteLocker locker(inode->Lock());
	status_t status = inode->UpdateNodeFromDisk();
	if (status == B_OK)
		status = inode->Tree()->SetTo(inode);
	return status;
}
// SPDX-SnippetEnd


status_t
Volume::CreateVolumeID(Transaction& transaction)
{
	Attribute attr(fRootNode);
	status_t status;
	attr_cookie* cookie;
	status = attr.Create("be:volume_id", B_UINT64_TYPE, O_RDWR, &cookie);
	if (status == B_OK) {
		static bool seeded = false;
		if (!seeded) {
			// seed the random number generator for the be:volume_id attribute.
			srand(time(NULL));
			seeded = true;
		}
		uint64_t id;
		size_t length = sizeof(id);
		id = ((uint64_t)rand() << 32) | rand();
		attr.Write(transaction, cookie, 0, (uint8_t *)&id, &length, NULL);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		delete cookie;
		// SPDX-SnippetEnd
	}
	return status;
}



status_t
Volume::AllocateForInode(Transaction& transaction, const Inode* parent,
	mode_t type, block_run& run)
{
	return fBlockAllocator.AllocateForInode(transaction, &parent->BlockRun(),
		type, run);
}


status_t
Volume::WriteSuperBlock()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The journal and the block notifier both write it. Without the lock an
	// older copy, with an old log end, could reach the disk last.
	MutexLocker locker(fSuperBlockLock);
	// SPDX-SnippetEnd

	if (write_pos(fDevice, 512, &fSuperBlock, sizeof(disk_super_block))
			!= sizeof(disk_super_block))
		return B_IO_ERROR;

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Tells the drive to write its own cache. Many drives do not know this, and
	that is no error. The SCSI layer says B_ERROR for a command that the drive
	refuses, and a USB drive can have an answer of its own. So as long as no flush
	worked on this volume, only what surely means that the disk failed is an
	error; another answer is shown once. After one that worked every error counts,
	also "not supported": the drive does know it.
	Only one thread at a time may call this.
*/
status_t
Volume::FlushDriveCache()
{
	status_t status = B_OK;
	for (int32 tries = 0; tries < 3; tries++) {
		if (tries > 0)
			snooze(100000);

		if (ioctl(fDevice, B_FLUSH_DRIVE_CACHE) == 0) {
			fFlushWorked = true;
			return B_OK;
		}

		// The flush was not done, and can be a moment later. Not after a
		// time-out or "not ready": the drive may have been reset, and then the
		// next one works without what was in its cache. The drivers know the
		// difference, and try again themselves.
		status = errno;
		if (status != B_NO_MEMORY && status != B_BUSY
			&& status != B_INTERRUPTED) {
			break;
		}
	}

	if (status == B_OK)
		status = B_IO_ERROR;
	if (fFlushWorked)
		return status;

	switch (status) {
		case B_IO_ERROR:
		case B_NO_MEMORY:
		case B_DEV_NOT_READY:
		case B_DEV_BAD_DRIVE_NUM:
		case B_DEV_NO_MEDIA:
		case B_DEV_UNREADABLE:
		case B_DEV_RECALIBRATE_ERROR:
		case B_DEV_SEEK_ERROR:
		case B_DEV_READ_ERROR:
		case B_DEV_WRITE_ERROR:
		case B_DEV_CRC_ERROR:
			return status;

		case ENOTTY:
		case B_DEV_INVALID_IOCTL:
		case B_UNSUPPORTED:
		case B_NOT_SUPPORTED:
			break;

		default:
			if (!fFlushErrorShown) {
				fFlushErrorShown = true;
				INFORM(("volume \"%s\": the drive does not flush its cache: "
					"%s\n", Name(), strerror(status)));
			}
			break;
	}
	return B_OK;
}
// SPDX-SnippetEnd


InodeList&
Volume::RemovedInodes()
{
	// This list is guarded by the transaction lock.
	fJournal->AssertLocked();
	return fRemovedInodes;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Adds an inode whose transaction was aborted after it was created. On the disk
	it does not exist, and its block is free, but others can still have its vnode:
	the page writer keeps a reference for each page that it is writing. The number
	of the vnode is the block, so no other inode can be made there before the
	vnode is gone. InodeAllocator::New() asks IsAbortedInode() for that.

	This list has a lock of its own, because bfs_remove_vnode() has to remove the
	inode without waiting for the journal: new_vnode() waits for a vnode that is
	being removed, with the journal locked.
*/
void
Volume::AddAbortedInode(Inode* inode)
{
	MutexLocker _(fAbortedInodesLock);
	inode->NextAborted() = fAbortedInodes;
	fAbortedInodes = inode;
}


void
Volume::RemoveAbortedInode(Inode* inode)
{
	MutexLocker _(fAbortedInodesLock);
	Inode** link = &fAbortedInodes;
	while (*link != NULL && *link != inode)
		link = &(*link)->NextAborted();
	if (*link != NULL)
		*link = inode->NextAborted();
}


bool
Volume::IsAbortedInode(ino_t id)
{
	MutexLocker _(fAbortedInodesLock);
	for (Inode* inode = fAbortedInodes; inode != NULL;
			inode = inode->NextAborted()) {
		if (inode->ID() == id)
			return true;
	}
	return false;
}


/*!	Remembers that an index has the old size or date of this inode, because it
	refused the new one. bfs_sync() tries again, also before an unmount, and so
	does closing the file. The old key is only known in the inode, and is needed
	to take it out of the index. So it is kept here when the inode leaves memory
	(KeepIndexedKeys()), and given to the inode when it comes back
	(RestoreIndexedKeys()).
	Returns how many inodes there are now.
*/
int32
Volume::AddIndexRetry(ino_t id)
{
	// Memory is allocated without the lock: bfs_put_vnode() needs that when the
	// system wants its memory back.
	mutex_lock(&fIndexRetriesLock);
	if (fIndexRetries.Lookup(id) != NULL) {
		const int32 count = fIndexRetries.CountElements();
		mutex_unlock(&fIndexRetriesLock);
		return count;
	}
	const size_t size = fIndexRetries.ResizeNeeded();
	mutex_unlock(&fIndexRetriesLock);

	void* table = size > 0 ? malloc(size) : NULL;
	index_retry* retry = new(std::nothrow) index_retry;

	MutexLocker _(fIndexRetriesLock);
	if (table != NULL)
		fIndexRetries.Resize(table, size);
	if (retry == NULL || fIndexRetries.TableSize() == 0) {
		// closing it tries again as long as it stays in memory
		FATAL(("inode %" B_PRIdINO ": no memory to remember what the indices "
			"have\n", id));
		delete retry;
	} else if (fIndexRetries.Lookup(id) != NULL)
		delete retry;
	else {
		retry->id = id;
		retry->hasKeys = false;
		fIndexRetries.InsertUnchecked(retry);
	}
	return fIndexRetries.CountElements();
}


/*!	The indices are right, or the inode is gone. */
void
Volume::RemoveIndexRetry(ino_t id)
{
	MutexLocker _(fIndexRetriesLock);
	index_retry* retry = fIndexRetries.Lookup(id);
	if (retry != NULL) {
		fIndexRetries.RemoveUnchecked(retry);
		delete retry;
	}
}


bool
Volume::HasIndexRetry(ino_t id)
{
	MutexLocker _(fIndexRetriesLock);
	return fIndexRetries.Lookup(id) != NULL;
}


status_t
Volume::GetIndexRetries(Stack<ino_t>& ids)
{
	MutexLocker _(fIndexRetriesLock);
	IndexRetryTable::Iterator iterator = fIndexRetries.GetIterator();
	while (iterator.HasNext()) {
		status_t status = ids.Push(iterator.Next()->id);
		if (status != B_OK)
			return status;
	}
	return B_OK;
}


int32
Volume::CountIndexRetries()
{
	MutexLocker _(fIndexRetriesLock);
	return fIndexRetries.CountElements();
}


void
Volume::KeepIndexedKeys(Inode* inode)
{
	MutexLocker _(fIndexRetriesLock);
	index_retry* retry = fIndexRetries.Lookup(inode->ID());
	if (retry != NULL) {
		retry->size = inode->OldSize();
		retry->lastModified = inode->OldLastModified();
		retry->newLastModified = inode->LastModified();
		retry->hasKeys = true;
	}
}


void
Volume::RestoreIndexedKeys(Inode* inode)
{
	MutexLocker _(fIndexRetriesLock);
	index_retry* retry = fIndexRetries.Lookup(inode->ID());
	if (retry != NULL && retry->hasKeys) {
		inode->SetIndexedKeys(retry->size, retry->lastModified);
		inode->Node().last_modified_time
			= HOST_ENDIAN_TO_BFS_INT64(retry->newLastModified);
	}
}


/*!	From now on, this index is left alone: Index::Update() returns B_BAD_INDEX,
	as if there was none. A change that found the damage is taken back, and made
	again (DamagedIndicesFound()). The files that change from here on are not in
	the index, so it cannot be used again when its tree can be read later: only
	checkfs, which makes it again from the files, ends this. The next mount knows
	it from the disk (MarkDamagedIndex()).
	Its vnode is not kept, or the volume could not be unmounted.
*/
status_t
Volume::AddDamagedIndex(ino_t id, const char* name, status_t reason,
	bool cannotBeOpened)
{
	// Memory is allocated without the lock, as in AddIndexRetry().
	damaged_index* index = new(std::nothrow) damaged_index;
	if (index == NULL)
		return B_NO_MEMORY;
	index->id = id;
	index->cannotBeOpened = cannotBeOpened;
	// What is wrong on the disk stays wrong, and a mount sees it by itself. A
	// block that was not read may be there later, but a disk can need long to say
	// that it is not. B_NOT_ALLOWED: a file uses the same blocks, and nothing may
	// be written in them.
	const bool stays = reason == B_BAD_DATA || reason == B_BAD_VALUE
		|| reason == B_ERROR;
	if (reason == B_NOT_ALLOWED || (cannotBeOpened && stays))
		index->nextTry = INT64_MAX;
	else if (cannotBeOpened)
		index->nextTry = system_time() + kDamagedIndexRetryTime;
	else
		index->nextTry = 0;

	{
		MutexLocker _(fDamagedIndicesLock);
		for (damaged_index* other = fDamagedIndices; other != NULL;
				other = other->next) {
			if (other->id == id) {
				// Nobody changes a marked index. Without this error a caller
				// would make its change again and again if that went wrong.
				if (cannotBeOpened)
					other->cannotBeOpened = true;
				if (index->nextTry != 0 && other->nextTry != INT64_MAX)
					other->nextTry = index->nextTry;
				delete index;
				return B_ERROR;
			}
		}
		index->next = fDamagedIndices;
		fDamagedIndices = index;
		fDamagedIndicesFound++;
	}

	FATAL(("The index \"%s\" of volume \"%s\" is damaged (%s). It is not "
		"changed any more, and queries can miss files. Run checkfs to make it "
		"again.\n", name, Name(), strerror(reason)));
	return B_OK;
}


/*!	The index was emptied to be made again, or is gone. */
void
Volume::RemoveDamagedIndex(ino_t id)
{
	MutexLocker _(fDamagedIndicesLock);
	for (damaged_index** link = &fDamagedIndices; *link != NULL;
			link = &(*link)->next) {
		damaged_index* index = *link;
		if (index->id == id) {
			*link = index->next;
			delete index;
			return;
		}
	}
}


bool
Volume::IsDamagedIndex(ino_t id, bool* _cannotBeOpened)
{
	MutexLocker _(fDamagedIndicesLock);
	for (damaged_index* index = fDamagedIndices; index != NULL;
			index = index->next) {
		if (index->id == id) {
			if (_cannotBeOpened != NULL) {
				*_cannotBeOpened = index->cannotBeOpened
					&& system_time() < index->nextTry;
			}
			return true;
		}
	}
	return false;
}


/*!	The error passed, and the index can be opened again. It stays marked. */
void
Volume::DamagedIndexOpened(ino_t id)
{
	MutexLocker _(fDamagedIndicesLock);
	for (damaged_index* index = fDamagedIndices; index != NULL;
			index = index->next) {
		if (index->id == id && index->cannotBeOpened) {
			index->cannotBeOpened = false;
			index->nextTry = 0;
		}
	}
}


/*!	Takes the magic number out of the header of \a index: from then on it is
	known on the disk that files are missing from it, for the next mount, for
	checkfs, and for a system that does not know damaged indices. This is done in
	the same transaction as the first change that does without the index, so the
	disk never has only one of the two. Nothing else is written: when there is no
	valid header at that place, a mount sees that by itself. The header of
	another tree is left alone, and the syslog says so. When checkfs found
	that a file uses the same blocks, nothing is written at all: only checkfs
	knows about that index after a new start, and says so each time.
	The only error is B_NO_MEMORY, and the change has to be taken back then. When
	the block cannot be written, the change goes on without the mark. It is tried
	again with a later change, and by sync(), which also runs before an unmount
	(MarkDamagedIndices()). Only when none of these works, or the system stops
	before them, the index looks whole at the next start.
*/
status_t
Volume::MarkDamagedIndex(Transaction& transaction, Inode* index)
{
	{
		MutexLocker _(fDamagedIndicesLock);
		for (damaged_index* other = fDamagedIndices; other != NULL;
				other = other->next) {
			if (other->id == index->ID() && system_time() < other->nextTry)
				return B_OK;
		}
	}

	const status_t status = _WriteMark(transaction, index);
	if (status == B_NO_MEMORY || status == B_OK)
		return status;

	_NotMarked(index->ID(), status);
	return B_OK;
}


/*!	Tries once more to write the marks that are not on the disk yet. An index
	that could not be opened was left out without one.
*/
void
Volume::MarkDamagedIndices()
{
	if (IsReadOnly() || !HasDamagedIndex())
		return;

	// Memory is allocated without the lock, as in AddIndexRetry().
	int32 count = 0;
	{
		MutexLocker _(fDamagedIndicesLock);
		for (damaged_index* index = fDamagedIndices; index != NULL;
				index = index->next) {
			count++;
		}
	}
	ino_t* ids = new(std::nothrow) ino_t[count];
	if (ids == NULL)
		return;
	int32 found = 0;
	{
		MutexLocker _(fDamagedIndicesLock);
		// (one that was added meanwhile is for the next time)
		for (damaged_index* index = fDamagedIndices;
				index != NULL && found < count; index = index->next) {
			if (index->nextTry == INT64_MAX)
				continue;
			ids[found++] = index->id;
			if (!index->cannotBeOpened)
				index->nextTry = 0;
		}
	}

	while (found > 0) {
		const ino_t id = ids[--found];
		Transaction transaction(this, id);
		if (!transaction.IsStarted())
			break;
		// (checkfs can have made it again by now)
		if (!IsDamagedIndex(id))
			continue;

		// Not through its vnode: that may be what cannot be had.
		Inode* index;
		status_t status = r5_open_index_inode(this, id, "", &index);
		if (status == B_BAD_DATA) {
			// a mount sees this, too
			continue;
		}
		if (status == B_OK) {
			status = _WriteMark(transaction, index);
			if (status == B_OK)
				status = transaction.Done();
			delete index;
		}
		if (status != B_OK)
			_NotMarked(id, status);
	}
	delete[] ids;
}


/*!	The folder of the indices cannot be read at the place of \a name. This is
	told once, not with each change.
*/
void
Volume::IndicesNotFound(const char* name, status_t reason)
{
	{
		MutexLocker _(fDamagedIndicesLock);
		if (fIndicesNotFound)
			return;
		fIndicesNotFound = true;
	}

	FATAL(("The folder of the indices of volume \"%s\" is damaged (%s): \"%s\" "
		"and maybe others are not changed any more, and queries can miss files. "
		"Run checkfs.\n", Name(), strerror(reason), name));
}


/*!	Returns B_BAD_DATA when the block has the header of another tree, like that
	of a folder that uses the same blocks: that one needs its magic number.
*/
status_t
Volume::_WriteMark(Transaction& transaction, Inode* index)
{
	block_run run;
	off_t offset;
	status_t status = index->FindBlockRun(0, run, offset);
	if (status != B_OK)
		return status;

	CachedBlock cached(this);
	status = cached.SetTo(run);
	if (status != B_OK)
		return status;

	const bplustree_header* header = (const bplustree_header*)cached.Block();
	if (!header->IsValid())
		return B_OK;
	if (header->MaximumSize() != index->Size()
		|| (int32)header->DataType()
			!= BPlusTree::ModeToKeyType(index->Mode()))
		return B_BAD_DATA;

	status = cached.SetToWritable(transaction, run);
	if (status == B_OK)
		((bplustree_header*)cached.WritableBlock())->magic = 0;
	return status;
}


void
Volume::_NotMarked(ino_t id, status_t reason)
{
	FATAL(("The disk of volume \"%s\" does not know yet that the index at %"
		B_PRIdINO " is damaged: %s. Run checkfs before the next start.\n",
		Name(), id, strerror(reason)));

	MutexLocker _(fDamagedIndicesLock);
	for (damaged_index* index = fDamagedIndices; index != NULL;
			index = index->next) {
		if (index->id == id && index->nextTry != INT64_MAX) {
			// (what is damaged on the disk stays so)
			index->nextTry = reason == B_BAD_DATA ? INT64_MAX
				: system_time() + kDamagedIndexRetryTime;
		}
	}
}


/*!	This file got longer, and the disk has a shorter size as long as it does not
	have the new contents, too (Inode::MakeSizeSafe()). That is done soon by
	_SizeSaver(), and by a sync, fsync() or unmount.
	A file that is added while SaveSizes() is busy is for the next round.
*/
void
Volume::AddUnsafeSize(Inode* inode, bool failed, bool again)
{
	{
		MutexLocker _(fUnsafeSizesLock);
		if (inode->UnsafeLink() == NULL)
			_LinkUnsafeSize(inode);
		else if (!again)
			return;
	}
	_SetSizesDue(system_time()
		+ (failed ? kSaveSizesAgainAfter : kSaveSizesAfter));
}


void
Volume::_LinkUnsafeSize(Inode* inode)
{
	inode->SaveRound() = fSaveRound;
	inode->NextUnsafe() = fUnsafeSizes;
	if (fUnsafeSizes != NULL)
		fUnsafeSizes->UnsafeLink() = &inode->NextUnsafe();
	inode->UnsafeLink() = &fUnsafeSizes;
	fUnsafeSizes = inode;
}


void
Volume::_UnlinkUnsafeSize(Inode* inode)
{
	*inode->UnsafeLink() = inode->NextUnsafe();
	if (inode->NextUnsafe() != NULL)
		inode->NextUnsafe()->UnsafeLink() = inode->UnsafeLink();
	inode->NextUnsafe() = NULL;
	inode->UnsafeLink() = NULL;
}


/*!	With \a onlyWhenSafe, a file that got longer meanwhile stays where it is: a
	sync that began since then has to come to it.
*/
void
Volume::RemoveUnsafeSize(Inode* inode, bool onlyWhenSafe)
{
	MutexLocker _(fUnsafeSizesLock);
	if (inode->UnsafeLink() == NULL
		|| (onlyWhenSafe && inode->IsSizeBehind()))
		return;
	_UnlinkUnsafeSize(inode);
}


/*!	A file was cut to nothing and written again. Until its size is saved, a
	power cut leaves neither the old nor the new contents.
*/
void
Volume::HurrySizes()
{
	_SetSizesDue(system_time());
}


void
Volume::_SetSizesDue(bigtime_t due)
{
	{
		MutexLocker _(fUnsafeSizesLock);
		if (fSizesDue != 0 && fSizesDue <= due)
			return;
		atomic_set64(&fSizesDue, due);
	}
	const sem_id sem = fSizeSaverSem;
	if (sem >= 0)
		release_sem(sem);
}


/*!	Remembers up to where the contents of an \a inode that leaves the memory are
	on the disk, when its size could not be saved now. Returns false without
	memory.
*/
bool
Volume::KeepSize(Inode* inode)
{
	kept_size* newKept = new(std::nothrow) kept_size;
	if (newKept == NULL)
		return false;
	{
		MutexLocker _(fUnsafeSizesLock);
		// (a sync that began before this still has to come to it)
		bool isOfRound = inode->UnsafeLink() != NULL
			&& inode->SaveRound() != fSaveRound;
		kept_size* kept = _FindKeptSize(inode->ID());
		if (kept != NULL) {
			// it was in memory for a while
			isOfRound |= kept->round != fSaveRound;
			_RemoveKeptSize(kept);
			delete kept;
		}
		newKept->id = inode->ID();
		newKept->size = inode->WrittenSize();
		newKept->isShorter = inode->WrittenSize() < inode->Size();
		newKept->round = isOfRound ? fSaveRound - 1 : fSaveRound;

		kept_size*& first = fKeptTable[newKept->id % kKeptTableSize];
		newKept->nextInTable = first;
		first = newKept;
		(isOfRound ? fKeptOfRound : fKeptSizes).Add(newKept);
		fKeptCount++;
	}
	_SetSizesDue(system_time() + kSaveSizesAfter);
	return true;
}


Volume::kept_size*
Volume::_FindKeptSize(ino_t id)
{
	kept_size* kept = fKeptTable[id % kKeptTableSize];
	while (kept != NULL && kept->id != id)
		kept = kept->nextInTable;
	return kept;
}


void
Volume::_RemoveKeptSize(kept_size* kept)
{
	kept_size** link = &fKeptTable[kept->id % kKeptTableSize];
	while (*link != kept)
		link = &(*link)->nextInTable;
	*link = kept->nextInTable;
	(kept->round != fSaveRound ? fKeptOfRound : fKeptSizes).Remove(kept);
	fKeptCount--;
}


/*!	Returns what KeepSize() got for this inode, or -1. */
off_t
Volume::KeptSize(ino_t id)
{
	if (fKeptCount == 0)
		return -1;

	MutexLocker _(fUnsafeSizesLock);
	const kept_size* kept = _FindKeptSize(id);
	return kept != NULL ? kept->size : -1;
}


/*!	The \a inode is \c NULL when it could not be read. */
bool
Volume::_WaitsForSize(ino_t id, Inode* inode)
{
	if (KeptSize(id) >= 0)
		return true;

	MutexLocker _(fUnsafeSizesLock);
	if (inode != NULL)
		return inode->UnsafeLink() != NULL;
	for (inode = fUnsafeSizes; inode != NULL; inode = inode->NextUnsafe()) {
		if (inode->ID() == id)
			return true;
	}
	return false;
}


/*!	The size is on the disk, or the inode is gone. */
void
Volume::ForgetSize(ino_t id)
{
	if (fKeptCount == 0)
		return;

	MutexLocker _(fUnsafeSizesLock);
	kept_size* kept = _FindKeptSize(id);
	if (kept != NULL) {
		_RemoveKeptSize(kept);
		delete kept;
	}
}


/*!	Returns the next file of this round of SaveSizes(), or -1. It is not of this
	round any more then.
*/
ino_t
Volume::_NextOfRound()
{
	MutexLocker _(fUnsafeSizesLock);
	if (fSizesOfRound != NULL) {
		Inode* inode = fSizesOfRound;
		_UnlinkUnsafeSize(inode);
		_LinkUnsafeSize(inode);
		return inode->ID();
	}
	kept_size* kept = fKeptOfRound.RemoveHead();
	if (kept == NULL)
		return -1;
	kept->round = fSaveRound;
	fKeptSizes.Add(kept);
	return kept->id;
}


/*!	The last contents of a file could not be written before it left the memory.
	Its size on the disk stays the one without them.
*/
void
Volume::AddShorterFile()
{
	atomic_add(&fShorterFiles, 1);
}


/*!	Saves the size of every file that waits for it when this is called. Each one
	is tried once: with a page that can never be written this has to end, too.
	Then the disk keeps the shorter size, and the error is returned.
	Without a lock or a transaction.
*/
status_t
Volume::SaveSizes()
{
	static const int32 kMaxFailures = 8;
		// in a row: the disk is gone, or worse

#ifndef FS_SHELL
	// ends when nothing could be written for 30 seconds
	PageWriteFailures pageFailures;
	PageWriteFailures* writeFailures = &pageFailures;
#else
	class PageWriteFailures* writeFailures = NULL;
#endif

	MutexLocker locker(fSaveSizesLock);

	{
		// What waits now is for this round. Files that come meanwhile are not
		// looked at again and again.
		MutexLocker _(fUnsafeSizesLock);
		fSaveRound++;
		fSizesOfRound = fUnsafeSizes;
		fUnsafeSizes = NULL;
		if (fSizesOfRound != NULL)
			fSizesOfRound->UnsafeLink() = &fSizesOfRound;
		fKeptOfRound.TakeFrom(&fKeptSizes);
		atomic_set64(&fSizesDue, 0);
	}

	status_t status = B_OK;
	int32 failures = 0;
	int32 left = 0;
	while (!IsReadOnly() && failures < kMaxFailures) {
		const ino_t id = _NextOfRound();
		if (id < 0)
			break;

		Vnode vnode(this, id);
		Inode* inode = NULL;
		status_t error = vnode.Get(&inode);
		if (error == B_OK)
			error = inode->MakeSizeSafe(writeFailures);
		else
			inode = NULL;
		if (error == B_OK || !_WaitsForSize(id, inode)) {
			// (it can have been deleted meanwhile)
			failures = 0;
			continue;
		}

		failures++;
#ifndef FS_SHELL
		if (pageFailures.IsDiskGone())
			failures = kMaxFailures;
#endif
		left++;
		if (status == B_OK)
			status = error;
	}

	// (those that were not tried)
	while (_NextOfRound() >= 0) {
		if (!IsReadOnly())
			left++;
	}

	if (left > 0) {
		FATAL(("%" B_PRId32 " files of volume \"%s\" are shorter on the disk "
			"than in memory, as their contents could not be written: %s\n",
			left, Name(), strerror(status)));
	}

	if ((fUnsafeSizes != NULL || fKeptCount != 0) && !IsReadOnly())
		_SetSizesDue(system_time() + kSaveSizesAgainAfter);
	return status;
}


void
Volume::_StartSizeSaver()
{
	if (IsReadOnly())
		return;

	// Without it, a sync or an unmount saves the sizes.
	fSizeSaverSem = create_sem(0, "bfs size saver");
	if (fSizeSaverSem < 0)
		return;
	fSizeSaver = spawn_kernel_thread(&Volume::_SizeSaver, "bfs size saver",
		B_NORMAL_PRIORITY, this);
	if (fSizeSaver > 0)
		resume_thread(fSizeSaver);
}


void
Volume::_StopSizeSaver()
{
	const sem_id sem = fSizeSaverSem;
	fSizeSaverSem = -1;
	if (sem >= 0)
		delete_sem(sem);
	if (fSizeSaver > 0)
		wait_for_thread(fSizeSaver, NULL);
	fSizeSaver = -1;
}


status_t
Volume::_SizeSaver(void* _volume)
{
	Volume* volume = (Volume*)_volume;
	while (true) {
		const sem_id sem = volume->fSizeSaverSem;
		if (sem < 0)
			break;

		// (when it changes, the semaphore is released)
		const bigtime_t due = atomic_get64(&volume->fSizesDue);
		const status_t status = due == 0 ? acquire_sem(sem)
			: acquire_sem_etc(sem, 1, B_ABSOLUTE_TIMEOUT, due);
		if (status == B_TIMED_OUT)
			volume->SaveSizes();
		else if (status != B_OK && status != B_INTERRUPTED)
			break;
	}
	return B_OK;
}


/*!	For an unmount: the VFS does not know the files any more. Their contents are
	on the disk.
*/
void
Volume::_SaveKeptSizes()
{
	ino_t indexID;
	if (fKeptCount != 0 && fIndicesNode != NULL
		&& fIndicesNode->Tree() != NULL
		&& fIndicesNode->Tree()->Find((const uint8*)"size", 4, &indexID)
			== B_OK && !IsDamagedIndex(indexID)) {
		Inode* index = new(std::nothrow) Inode(this, indexID);
		if (index != NULL && index->InitCheck() == B_OK) {
			index->SetVnodeGone();
			fUnmountedSizeIndex = index;
		} else
			delete index;
	}

	while (const kept_size* kept = fKeptSizes.First()) {
		const ino_t id = kept->id;
		const bool isShorter = kept->isShorter;
		Inode* inode = new(std::nothrow) Inode(this, id);
		status_t status = B_NO_MEMORY;
		if (inode != NULL) {
			status = inode->Node().InitCheck(this, id);
			if (status == B_OK)
				status = inode->SaveSize(true, true);
			delete inode;
		}
		if (status != B_OK && !isShorter)
			AddShorterFile();
		ForgetSize(id);
	}
	delete fUnmountedSizeIndex;
	fUnmountedSizeIndex = NULL;
	// (an index can have been found damaged only now)
	MarkDamagedIndices();

	if (fShorterFiles > 0) {
		FATAL(("%" B_PRId32 " files of volume \"%s\" are shorter than programs "
			"made them, as their contents could not be written\n",
			fShorterFiles, Name()));
	}
}
// SPDX-SnippetEnd


void
Volume::UpdateLiveQueries(Inode* inode, const char* attribute, int32 type,
	const uint8* oldKey, size_t oldLength, const uint8* newKey,
	size_t newLength)
{
	MutexLocker _(fQueryLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fQueries.IsEmpty())
		return;

	// A pattern reads up to the 0 at the end, which an attribute does not need
	// to have. (The names of files, which can be longer, have it.)
	uint8 oldString[MAX_INDEX_KEY_LENGTH + 1];
	uint8 newString[MAX_INDEX_KEY_LENGTH + 1];
	if (oldKey != NULL && oldLength <= MAX_INDEX_KEY_LENGTH) {
		memcpy(oldString, oldKey, oldLength);
		oldString[oldLength] = '\0';
		oldKey = oldString;
	}
	if (newKey != NULL && newLength <= MAX_INDEX_KEY_LENGTH) {
		memcpy(newString, newKey, newLength);
		newString[newLength] = '\0';
		newKey = newString;
	}
	// SPDX-SnippetEnd

	DoublyLinkedList<Query>::Iterator iterator = fQueries.GetIterator();
	while (iterator.HasNext()) {
		Query* query = iterator.Next();
		query->LiveUpdate(inode, attribute, type, oldKey, oldLength, newKey,
			newLength);
	}
}


void
Volume::UpdateLiveQueriesRenameMove(Inode* inode, ino_t oldDirectoryID,
	const char* oldName, ino_t newDirectoryID, const char* newName)
{
	MutexLocker _(fQueryLock);

	size_t oldLength = strlen(oldName);
	size_t newLength = strlen(newName);

	DoublyLinkedList<Query>::Iterator iterator = fQueries.GetIterator();
	while (iterator.HasNext()) {
		Query* query = iterator.Next();
		query->LiveUpdateRenameMove(inode, oldDirectoryID, oldName, oldLength,
			newDirectoryID, newName, newLength);
	}
}


/*!	Checks if there is a live query whose results depend on the presence
	or value of the specified attribute.
	Don't use it if you already have all the data together to evaluate
	the queries - it wouldn't safe you anything in this case.
*/
bool
Volume::CheckForLiveQuery(const char* attribute)
{
	MutexLocker _(fQueryLock);
	// TODO: check for a live query that depends on the specified attribute
	return !fQueries.IsEmpty();
}


void
Volume::AddQuery(Query* query)
{
	MutexLocker _(fQueryLock);
	fQueries.Add(query);
}


void
Volume::RemoveQuery(Query* query)
{
	MutexLocker _(fQueryLock);
	fQueries.Remove(query);
}


status_t
Volume::CreateCheckVisitor()
{
	if (fCheckVisitor != NULL)
		return B_BUSY;

	fCheckVisitor = new(std::nothrow) ::CheckVisitor(this);
	if (fCheckVisitor == NULL)
		return B_NO_MEMORY;

	return B_OK;
}


void
Volume::DeleteCheckVisitor()
{
	delete fCheckVisitor;
	fCheckVisitor = NULL;
}


//	#pragma mark - Disk scanning and initialization


/*static*/ status_t
Volume::CheckSuperBlock(const uint8* data, uint32* _offset)
{
	disk_super_block* superBlock = (disk_super_block*)(data + 512);
	if (superBlock->IsMagicValid()) {
		if (superBlock->IsValid()) {
			if (_offset != NULL)
				*_offset = 512;
			return B_OK;
		}

		FATAL(("invalid superblock at offset 512!\n"));
	}

#ifndef BFS_LITTLE_ENDIAN_ONLY
	// For PPC, the superblock might be located at offset 0
	superBlock = (disk_super_block*)data;
	if (superBlock->IsValid()) {
		if (_offset != NULL)
			*_offset = 0;
		return B_OK;
	}
#endif

	return B_BAD_VALUE;
}


/*static*/ status_t
Volume::Identify(int fd, disk_super_block* superBlock)
{
	uint8 buffer[1024];
	if (read_pos(fd, 0, buffer, sizeof(buffer)) != sizeof(buffer))
		return B_IO_ERROR;

	uint32 offset;
	if (CheckSuperBlock(buffer, &offset) != B_OK)
		return B_BAD_VALUE;

	memcpy(superBlock, buffer + offset, sizeof(disk_super_block));
	return B_OK;
}


/*static*/ off_t
Volume::CalculateLogSize(off_t numBlocks, off_t deviceSize)
{
	// determine log size depending on the size of the volume
	off_t logSize = 2048;
	if (numBlocks <= 20480)
		logSize = 512;
	if (deviceSize > 1LL * 1024 * 1024 * 1024)
		logSize = 4096;

	return logSize;
}


status_t
Volume::Initialize(int fd, const char* name, uint32 blockSize,
	uint32 flags)
{
	// although there is no really good reason for it, we won't
	// accept '/' in disk names (mkbfs does this, too - and since
	// Tracker names mounted volumes like their name)
	if (strchr(name, '/') != NULL)
		return B_BAD_VALUE;

	if (blockSize != 1024 && blockSize != 2048 && blockSize != 4096
		&& blockSize != 8192)
		return B_BAD_VALUE;

	DeviceOpener opener(fd, O_RDWR);
	if (opener.Device() < B_OK)
		return B_BAD_VALUE;

	if (opener.IsReadOnly())
		return B_READ_ONLY_DEVICE;

	fDevice = opener.Device();

	uint32 deviceBlockSize;
	off_t deviceSize;
	if (opener.GetSize(&deviceSize, &deviceBlockSize) < B_OK)
		return B_ERROR;

	off_t numBlocks = deviceSize / blockSize;

	// create valid superblock

	fSuperBlock.Initialize(name, numBlocks, blockSize);

	// initialize short hands to the superblock (to save byte swapping)
	fBlockSize = fSuperBlock.BlockSize();
	fBlockShift = fSuperBlock.BlockShift();
	fAllocationGroupShift = fSuperBlock.AllocationGroupShift();

	off_t logSize = CalculateLogSize(numBlocks, deviceSize);

	// since the allocator has not been initialized yet, we
	// cannot use BlockAllocator::BitmapSize() here
	off_t bitmapBlocks = (numBlocks + blockSize * 8 - 1) / (blockSize * 8);

	fSuperBlock.log_blocks = ToBlockRun(bitmapBlocks + 1);
	fSuperBlock.log_blocks.length = HOST_ENDIAN_TO_BFS_INT16(logSize);
	fSuperBlock.log_start = fSuperBlock.log_end = HOST_ENDIAN_TO_BFS_INT64(
		ToBlock(Log()));

	// set the current log pointers, so that journaling will work correctly
	fLogStart = fSuperBlock.LogStart();
	fLogEnd = fSuperBlock.LogEnd();

	if (!IsValidSuperBlock())
		RETURN_ERROR(B_ERROR);

	if ((fBlockCache = opener.InitCache(NumBlocks(), fBlockSize)) == NULL)
		return B_ERROR;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// This volume is never mounted, so neither Unmount() nor the VFS deletes
	// its journal and nodes. That has to happen after the transaction has
	// ended, and before the opener deletes the block cache: the thread of the
	// journal uses both the cache and this volume.
	struct Cleanup {
		Cleanup(Volume* volume)
			:
			fVolume(volume),
			fIndexCount(0)
		{
		}

		~Cleanup()
		{
			Run();
		}

		void AddIndex(Inode* node)
		{
			ASSERT(fIndexCount < (int32)(sizeof(fIndexNodes)
				/ sizeof(fIndexNodes[0])));
			fIndexNodes[fIndexCount++] = node;
		}

		void Run()
		{
			while (fIndexCount > 0)
				delete fIndexNodes[--fIndexCount];

			delete fVolume->fIndicesNode;
			fVolume->fIndicesNode = NULL;
			delete fVolume->fRootNode;
			fVolume->fRootNode = NULL;

			delete fVolume->fJournal;
			fVolume->fJournal = NULL;
		}

	private:
		Volume*	fVolume;
		Inode*	fIndexNodes[4];
		int32	fIndexCount;
	} cleanup(this);
	// SPDX-SnippetEnd

	fJournal = new(std::nothrow) Journal(this);
	if (fJournal == NULL || fJournal->InitCheck() < B_OK)
		RETURN_ERROR(B_ERROR);

	// ready to write data to disk

	Transaction transaction(this, 0);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!transaction.IsStarted())
		RETURN_ERROR(B_NO_MEMORY);
	// SPDX-SnippetEnd

	if (fBlockAllocator.InitializeAndClearBitmap(transaction) < B_OK)
		RETURN_ERROR(B_ERROR);

	off_t id;
	status_t status = Inode::Create(transaction, NULL, NULL,
		S_DIRECTORY | 0755, 0, 0, NULL, &id, &fRootNode);
	if (status < B_OK)
		RETURN_ERROR(status);

	fSuperBlock.root_dir = ToBlockRun(id);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if ((flags & VOLUME_NO_INDICES) == 0) {
		// The indices root directory will be created automatically
		// when the standard indices are created (or any other).
		Index index(this);
		status = index.Create(transaction, "name", B_STRING_TYPE);
		if (status < B_OK)
			return status;
		cleanup.AddIndex(index.Node());

		status = index.Create(transaction, "BEOS:APP_SIG", B_STRING_TYPE);
		if (status < B_OK)
			return status;
		cleanup.AddIndex(index.Node());

		status = index.Create(transaction, "last_modified", B_INT64_TYPE);
		if (status < B_OK)
			return status;
		cleanup.AddIndex(index.Node());

		status = index.Create(transaction, "size", B_INT64_TYPE);
		if (status < B_OK)
			return status;
		cleanup.AddIndex(index.Node());
	}
	// SPDX-SnippetEnd

	status = CreateVolumeID(transaction);
	if (status < B_OK)
		return status;

	status = _EraseUnusedBootBlock();
	if (status < B_OK)
		return status;

	status = WriteSuperBlock();
	if (status < B_OK)
		return status;

	status = transaction.Done();
	if (status < B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Only when this worked are the transactions above in the log and on the
	// disk. After an error everything goes in this order: the cleanup deletes
	// the nodes and then the journal, which aborts what is not in the log and
	// takes back its listeners. Then the opener deletes the cache. It writes
	// nothing, as this disk already refused it.
	status = Sync();
	if (status != B_OK)
		return status;
	cleanup.Run();
	// SPDX-SnippetEnd

	opener.RemoveCache(true);
	return B_OK;
}


/*!	Erase the first boot block, as we don't use it and there
 *	might be leftovers from other file systems. This can cause
 *	confusion for identifying the partition if not erased.
 */
status_t
Volume::_EraseUnusedBootBlock()
{
	const int32 blockSize = 512;
	const char emptySector[blockSize] = { 0 };
	// Erase boot block if any
	if (write_pos(fDevice, 0, emptySector, blockSize) != blockSize)
		return B_IO_ERROR;
	// Erase ext2 superblock if any
	if (write_pos(fDevice, 1024, emptySector, blockSize) != blockSize)
		return B_IO_ERROR;

	return B_OK;
}
