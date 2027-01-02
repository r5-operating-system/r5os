/*
 * Copyright 2011, Jérôme Duval, korli@users.berlios.de.
 * Copyright 2008-2010, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */

/*
 * Janos Szenfner's modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work. The hardening changes were ported from RenkuOS.
 */



//! Superblock, mounting, etc.


#include "Volume.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Drivers.h>
// SPDX-SnippetEnd
#include <errno.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <sys/ioctl.h>
// SPDX-SnippetEnd

#include <fs_cache.h>
#include <fs_volume.h>

#include <util/AutoLock.h>

#include "CachedBlock.h"
#include "CRCTable.h"
#include "DeviceOpener.h"
#include "Inode.h"
#include "InodeJournal.h"
#include "NoJournal.h"


//#define TRACE_EXT2
#ifdef TRACE_EXT2
#	define TRACE(x...) dprintf("\33[34mext2:\33[0m " x)
#else
#	define TRACE(x...) ;
#endif
#	define FATAL(x...) dprintf("\33[34mext2:\33[0m " x)


//	#pragma mark -


bool
ext2_super_block::IsMagicValid()
{
	return Magic() == (uint32)EXT2_SUPER_BLOCK_MAGIC;
}


bool
ext2_super_block::IsValid()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS a345d71a9a.
	bool has64bits = (IncompatibleFeatures()
		& EXT2_INCOMPATIBLE_FEATURE_64BIT) != 0;
	if (!IsMagicValid()
			|| B_LENDIAN_TO_HOST_INT32(block_shift) > 6
			|| BlockShift() > 16
			|| BlocksPerGroup() != (1UL << BlockShift()) * 8
			|| InodeSize() > (1UL << BlockShift())
			|| RevisionLevel() > EXT2_MAX_REVISION
			|| ReservedGDTBlocks() > (1UL << BlockShift()) / 4
			|| NumBlocks(has64bits) == 0
			|| NumInodes() == 0
			|| InodesPerGroup() == 0
			|| InodeSize() == 0
			|| FreeInodes() > NumInodes()) {
	// SPDX-SnippetEnd
		return false;
	}

	return true;
}


//	#pragma mark -


Volume::Volume(fs_volume* volume)
	:
	fFSVolume(volume),
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS a345d71a9a.
	fDevice(-1),
	fBlockAllocator(NULL),
	fInodeAllocator(this),
	fJournal(NULL),
	fJournalInode(NULL),
	fFlags(0),
	fBlockSize(0),
	fBlockShift(0),
	fFirstDataBlock(0),
	fNumInodes(0),
	fNumGroups(0),
	fFreeBlocks(0),
	fFreeInodes(0),
	fGroupsPerBlock(1),
	fGroupBlocks(NULL),
	fInodesPerBlock(0),
	fGroupDescriptorSize(0),
	fBlockCache(NULL),
	fRootNode(NULL),
	fChecksumSeed(0)
{
	// SPDX-SnippetEnd
	mutex_init(&fLock, "ext2 volume");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fFailed = false;
	fSuperBlockChanged = false;
	fBlockGroupsChanged = false;
	fGroupIsBad = NULL;
	fAbortedInodes = NULL;
	mutex_init(&fFlushLock, "ext2 drive flush");
	fFlushWorked = false;
	fFlushErrorShown = false;
	// SPDX-SnippetEnd
}


Volume::~Volume()
{
	TRACE("Volume destructor.\n");
	delete fBlockAllocator;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS a345d71a9a.
	if (fGroupBlocks != NULL && fGroupsPerBlock != 0) {
		uint64 blockCount = ((uint64)fNumGroups + fGroupsPerBlock - 1)
			/ fGroupsPerBlock;
		for (uint64 i = 0; i < blockCount; i++)
			free(fGroupBlocks[i]);
	// SPDX-SnippetEnd

		free(fGroupBlocks);
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	free(fGroupIsBad);
	mutex_destroy(&fFlushLock);
	// SPDX-SnippetEnd
}


bool
Volume::IsValidSuperBlock()
{
	return fSuperBlock.IsValid();
}


bool
Volume::HasExtendedAttributes() const
{
	return (fSuperBlock.CompatibleFeatures() & EXT2_FEATURE_EXT_ATTR) != 0;
}


const char*
Volume::Name() const
{
	// The name may be empty, in that case, userspace will generate one.
	return fSuperBlock.name;
}


void
Volume::SetName(const char* name)
{
	strlcpy(fSuperBlock.name, name, sizeof(fSuperBlock.name));
}


status_t
Volume::Mount(const char* deviceName, uint32 flags)
{
	// flags |= B_MOUNT_READ_ONLY;
		// we only support read-only for now

	if ((flags & B_MOUNT_READ_ONLY) != 0) {
		TRACE("Volume::Mount(): Read only\n");
	} else {
		TRACE("Volume::Mount(): Read write\n");
	}

	DeviceOpener opener(deviceName, (flags & B_MOUNT_READ_ONLY) != 0
		? O_RDONLY : O_RDWR);
	fDevice = opener.Device();
	if (fDevice < B_OK) {
		FATAL("Volume::Mount(): couldn't open device\n");
		return fDevice;
	}

	if (opener.IsReadOnly())
		fFlags |= VOLUME_READ_ONLY;

	// read the superblock
	status_t status = Identify(fDevice, &fSuperBlock);
	if (status != B_OK) {
		FATAL("Volume::Mount(): Identify() failed\n");
		return status;
	}

	TRACE("features %" B_PRIx32 ", incompatible features %" B_PRIx32
		", read-only features %" B_PRIx32 "\n",
		fSuperBlock.CompatibleFeatures(), fSuperBlock.IncompatibleFeatures(),
		fSuperBlock.ReadOnlyFeatures());

	// check read-only features if mounting read-write
	if (!IsReadOnly() && _UnsupportedReadOnlyFeatures(fSuperBlock) != 0)
		return B_UNSUPPORTED;

	if (HasMetaGroupChecksumFeature() && HasChecksumFeature())
		return B_ERROR;

	if (!_VerifySuperBlock())
		return B_ERROR;

	if ((fSuperBlock.State() & EXT2_FS_STATE_VALID) == 0
		|| (fSuperBlock.State() & EXT2_FS_STATE_ERROR) != 0) {
		if (!IsReadOnly()) {
			FATAL("Volume::Mount(): can't mount R/W, volume not clean\n");
			return B_NOT_ALLOWED;
		} else {
			FATAL("Volume::Mount(): warning: volume not clean\n");
		}
	}

	// initialize short hands to the superblock (to save byte swapping)
	fBlockShift = fSuperBlock.BlockShift();
	if (fBlockShift < 10 || fBlockShift > 16)
		return B_ERROR;
	if (fBlockShift > 12) {
		FATAL("blocksize not supported!\n");
		return B_UNSUPPORTED;
	}
	fBlockSize = 1UL << fBlockShift;
	fFirstDataBlock = fSuperBlock.FirstDataBlock();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The super block is 1024 bytes from the start, so it has a block of its own
	// only when the blocks are that small.
	if (fFirstDataBlock != (fBlockSize == 1024 ? 1 : 0))
		return B_BAD_DATA;
	// SPDX-SnippetEnd

	fFreeBlocks = fSuperBlock.FreeBlocks(Has64bitFeature());
	fFreeInodes = fSuperBlock.FreeInodes();

	if (fFirstDataBlock > fSuperBlock.NumBlocks(Has64bitFeature()))
		return B_ERROR;

	uint32 blocksPerGroup = fSuperBlock.BlocksPerGroup();
	if (blocksPerGroup == 0 || fSuperBlock.FragmentsPerGroup() == 0) {
		FATAL("zero blocksPerGroup or fragmentsPerGroup!\n");
		return B_UNSUPPORTED;
	}
	if (blocksPerGroup != fSuperBlock.FragmentsPerGroup()) {
		FATAL("blocksPerGroup is not equal to fragmentsPerGroup!\n");
		return B_UNSUPPORTED;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS a345d71a9a.

	uint64 totalBlocks = fSuperBlock.NumBlocks(Has64bitFeature());
	if (totalBlocks == 0 || totalBlocks > (((uint64)1 << 63) - 1)
		|| fFirstDataBlock >= totalBlocks)
		return B_ERROR;

	uint64 numBlocks = totalBlocks - fFirstDataBlock;
	uint64 numGroups = numBlocks / blocksPerGroup;
	if (numBlocks % blocksPerGroup != 0)
		numGroups++;
	if (numGroups == 0 || numGroups > 0x7fffffff)
		return B_UNSUPPORTED;
	fNumGroups = (uint32)numGroups;
	// SPDX-SnippetEnd

	if (Has64bitFeature()) {
		TRACE("64bits\n");
		fGroupDescriptorSize = fSuperBlock.GroupDescriptorSize();
		if (fGroupDescriptorSize < sizeof(ext2_block_group))
			return B_ERROR;
		if (fGroupDescriptorSize != sizeof(ext2_block_group))
			return B_UNSUPPORTED;
	} else
		fGroupDescriptorSize = EXT2_BLOCK_GROUP_NORMAL_SIZE;
	fGroupsPerBlock = fBlockSize / fGroupDescriptorSize;
	fNumInodes = fSuperBlock.NumInodes();

	TRACE("block size %" B_PRIu32 ", num groups %" B_PRIu32 ", groups per "
		"block %" B_PRIu32 ", first %" B_PRIu32 ", group_descriptor_size %"
		B_PRIu32 "\n", fBlockSize, fNumGroups,
		fGroupsPerBlock, fFirstDataBlock, fGroupDescriptorSize);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS a345d71a9a.
	uint64 blockCount64 = ((uint64)fNumGroups + fGroupsPerBlock - 1)
		/ fGroupsPerBlock;
	if (blockCount64 == 0 || blockCount64 > 0xffffffffULL
		|| blockCount64 > ((uint64)-1) / sizeof(uint8*))
		return B_UNSUPPORTED;
	uint32 blockCount = (uint32)blockCount64;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (HasMetaGroupFeature()
		&& fSuperBlock.FirstMetaBlockGroup() > blockCount) {
		return B_BAD_DATA;
	}
	// SPDX-SnippetEnd

	fGroupBlocks = (uint8**)malloc(blockCount * sizeof(uint8*));
	if (fGroupBlocks == NULL)
		return B_NO_MEMORY;

	memset(fGroupBlocks, 0, blockCount * sizeof(uint8*));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fGroupIsBad = (bool*)calloc(fNumGroups, sizeof(bool));
	if (fGroupIsBad == NULL)
		return B_NO_MEMORY;
	// SPDX-SnippetEnd
	fInodesPerBlock = fBlockSize / InodeSize();

	_SuperBlockChecksumSeed();

	// check if the device size is large enough to hold the file system
	off_t diskSize;
	status = opener.GetSize(&diskSize);
	if (status != B_OK)
		return status;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS a345d71a9a.
	if (totalBlocks > ((((uint64)1 << 63) - 1) >> BlockShift())) {
		FATAL("invalid number of blocks!\n");
		return B_BAD_VALUE;
	}
	uint64 fileSystemSize = totalBlocks << BlockShift();
	if (diskSize < 0 || (uint64)diskSize < fileSystemSize) {
	// SPDX-SnippetEnd
		FATAL("diskSize is too small for the number of blocks!\n");
		return B_BAD_VALUE;
	}

	fBlockCache = opener.InitCache(NumBlocks(), fBlockSize);
	if (fBlockCache == NULL)
		return B_ERROR;

	TRACE("Volume::Mount(): Initialized block cache: %p\n", fBlockCache);

	// initialize journal if mounted read-write
	if (!IsReadOnly() && HasJournalFeature()) {
		// TODO: There should be a mount option to ignore the existent journal
		if (fSuperBlock.JournalInode() != 0) {
			fJournalInode = new(std::nothrow) Inode(this,
				fSuperBlock.JournalInode());

			if (fJournalInode == NULL)
				return B_NO_MEMORY;

			TRACE("Opening an on disk, inode mapped journal.\n");
			fJournal = new(std::nothrow) InodeJournal(fJournalInode);
		} else {
			// TODO: external journal
			TRACE("Can not open an external journal.\n");
			return B_UNSUPPORTED;
		}
	} else {
		TRACE("Opening a fake journal (NoJournal).\n");
		fJournal = new(std::nothrow) NoJournal(this);
	}

	if (fJournal == NULL) {
		TRACE("No memory to create the journal\n");
		return B_NO_MEMORY;
	}

	TRACE("Volume::Mount(): Checking if journal was initialized\n");
	status = fJournal->InitCheck();
	if (status != B_OK) {
		FATAL("could not initialize journal!\n");
		return status;
	}

	// TODO: Only recover if asked to
	TRACE("Volume::Mount(): Asking journal to recover\n");
	status = fJournal->Recover();
	if (status != B_OK) {
		FATAL("could not recover journal!\n");
		return status;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool sameVolume = true;
	status = _LoadAfterRecovery(sameVolume);
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	TRACE("Volume::Mount(): Restart journal log\n");
	status = fJournal->StartLog();
	if (status != B_OK) {
		FATAL("could not initialize start journal!\n");
		return status;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!sameVolume) {
		// Linux made the volume larger just before it stopped, for example. The
		// log is empty now, so that the next try starts with the right size.
		FATAL("the log changed the layout of the volume, mount it again\n");
		return B_BUSY;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!IsReadOnly() && HasJournalFeature()) {
		status = fJournal->StartLogFlusher();
		if (status != B_OK) {
			FATAL("could not start the log flusher!\n");
			return status;
		}
	}
	// SPDX-SnippetEnd

	if (!IsReadOnly()) {
		// Initialize allocators
		fBlockAllocator = new(std::nothrow) BlockAllocator(this);
		if (fBlockAllocator != NULL) {
			TRACE("Volume::Mount(): Initialize block allocator\n");
			status = fBlockAllocator->Initialize();
		}
		if (fBlockAllocator == NULL || status != B_OK) {
			delete fBlockAllocator;
			fBlockAllocator = NULL;
			FATAL("could not initialize block allocator, going read-only!\n");
			fFlags |= VOLUME_READ_ONLY;
			fJournal->Uninit();
			delete fJournal;
			delete fJournalInode;
			fJournalInode = NULL;
			fJournal = new(std::nothrow) NoJournal(this);
		}
	}

	// ready
	status = get_vnode(fFSVolume, EXT2_ROOT_NODE, (void**)&fRootNode);
	if (status != B_OK) {
		FATAL("could not create root node: get_vnode() failed!\n");
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// stops the log flusher
		fJournal->Uninit();
		// SPDX-SnippetEnd
		return status;
	}

	// all went fine
	opener.Keep();

	return B_OK;
}


status_t
Volume::Unmount()
{
	TRACE("Volume::Unmount()\n");

	status_t status = fJournal->Uninit();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Uninit() has written everything, and the journal is not called anymore.
	// The transactions that are not in the log are gone, so what is left can go
	// to its place, also after an error.
	FlushDevice();
	// SPDX-SnippetEnd
	delete fJournal;
	delete fJournalInode;

	TRACE("Volume::Unmount(): Putting root node\n");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The VFS has already deleted the root node: only its ID may be used.
	put_vnode(fFSVolume, EXT2_ROOT_NODE);
	// SPDX-SnippetEnd
	TRACE("Volume::Unmount(): Deleting the block cache\n");
	block_cache_delete(fBlockCache, !IsReadOnly());
	TRACE("Volume::Unmount(): Closing device\n");
	close(fDevice);

	TRACE("Volume::Unmount(): Done\n");
	return status;
}


status_t
Volume::GetInodeBlock(ino_t id, off_t& block)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS a345d71a9a.
	if (id <= 0 || (uint64)id > fNumInodes || fSuperBlock.InodesPerGroup() == 0)
		return B_BAD_VALUE;

	ext2_block_group* group;
	// SPDX-SnippetEnd
	status_t status = GetBlockGroup((id - 1) / fSuperBlock.InodesPerGroup(),
		&group);
	if (status != B_OK)
		return status;

	block = group->InodeTable(Has64bitFeature())
		+ ((id - 1) % fSuperBlock.InodesPerGroup()) / fInodesPerBlock;
	if (block < 0)
		return B_BAD_DATA;
	return B_OK;
}


uint32
Volume::InodeBlockIndex(ino_t id) const
{
	return ((id - 1) % fSuperBlock.InodesPerGroup()) % fInodesPerBlock;
}


/*static*/ uint32
Volume::_UnsupportedIncompatibleFeatures(ext2_super_block& superBlock)
{
	uint32 supportedIncompatible = EXT2_INCOMPATIBLE_FEATURE_FILE_TYPE
		| EXT2_INCOMPATIBLE_FEATURE_RECOVER
		| EXT2_INCOMPATIBLE_FEATURE_JOURNAL
		| EXT2_INCOMPATIBLE_FEATURE_EXTENTS
		| EXT2_INCOMPATIBLE_FEATURE_FLEX_GROUP
		| EXT2_INCOMPATIBLE_FEATURE_64BIT
		| EXT2_INCOMPATIBLE_FEATURE_CSUM_SEED
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		| EXT2_INCOMPATIBLE_FEATURE_META_GROUP;
		// SPDX-SnippetEnd
	uint32 unsupported = superBlock.IncompatibleFeatures()
		& ~supportedIncompatible;

	if (unsupported != 0) {
		FATAL("ext2: incompatible features not supported: %" B_PRIx32
			" (extents %x)\n", unsupported, EXT2_INCOMPATIBLE_FEATURE_EXTENTS);
	}

	return unsupported;
}


/*static*/ uint32
Volume::_UnsupportedReadOnlyFeatures(ext2_super_block& superBlock)
{
	uint32 supportedReadOnly = EXT2_READ_ONLY_FEATURE_SPARSE_SUPER
		| EXT2_READ_ONLY_FEATURE_LARGE_FILE
		| EXT2_READ_ONLY_FEATURE_HUGE_FILE
		| EXT2_READ_ONLY_FEATURE_EXTRA_ISIZE
		| EXT2_READ_ONLY_FEATURE_DIR_NLINK
		| EXT2_READ_ONLY_FEATURE_GDT_CSUM
		| EXT4_READ_ONLY_FEATURE_METADATA_CSUM;
	// TODO actually implement EXT2_READ_ONLY_FEATURE_SPARSE_SUPER when
	// implementing superblock backup copies

	uint32 unsupported = superBlock.ReadOnlyFeatures() & ~supportedReadOnly;

	if (unsupported != 0) {
		FATAL("ext2: readonly features not supported: %" B_PRIx32 "\n",
			unsupported);
	}

	return unsupported;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether the group starts with a copy of the super block, and of the group
	descriptors.
*/
bool
Volume::HasSuperBlockCopy(uint32 group) const
{
	if (group == 0)
		return true;

	if ((fSuperBlock.CompatibleFeatures() & EXT2_FEATURE_SPARSESUPER2) != 0) {
		return group == fSuperBlock.BackupGroup(0)
			|| group == fSuperBlock.BackupGroup(1);
	}
	if ((fSuperBlock.ReadOnlyFeatures()
			& EXT2_READ_ONLY_FEATURE_SPARSE_SUPER) == 0) {
		return true;
	}

	// Only group 1 and the powers of 3, 5 and 7 have one.
	const uint32 kBases[] = { 3, 5, 7 };
	for (int32 i = 0; i < 3; i++) {
		uint32 rest = group;
		while (rest % kBases[i] == 0)
			rest /= kBases[i];
		if (rest == 1)
			return true;
	}
	return false;
}


/*!	With the meta block group feature, a block with descriptors is at the start
	of the first group it describes, after the copy of the super block if that
	group has one.
*/
fsblock_t
Volume::_GroupDescriptorBlock(uint32 blockIndex)
{
	if (!HasMetaGroupFeature()
		|| blockIndex < fSuperBlock.FirstMetaBlockGroup()) {
		return (fsblock_t)fFirstDataBlock + blockIndex + 1;
	}

	const uint32 group = blockIndex * fGroupsPerBlock;
	return fFirstDataBlock + (fsblock_t)group * BlocksPerGroup()
		+ (HasSuperBlockCopy(group) ? 1 : 0);
}
// SPDX-SnippetEnd


uint16
Volume::_GroupCheckSum(ext2_block_group *group, int32 index)
{
	int32 number = B_HOST_TO_LENDIAN_INT32(index);
	size_t offset = offsetof(ext2_block_group, checksum);
	size_t offsetExt4 = offsetof(ext2_block_group, block_bitmap_high);
	if (HasMetaGroupChecksumFeature()) {
		uint16 dummy = 0;
		uint32 checksum = calculate_crc32c(fChecksumSeed, (uint8*)&number,
			sizeof(number));
		checksum = calculate_crc32c(checksum, (uint8*)group, offset);
		checksum = calculate_crc32c(checksum, (uint8*)&dummy, sizeof(dummy));
		if (fGroupDescriptorSize > offset + sizeof(dummy)) {
			checksum = calculate_crc32c(checksum, (uint8*)group + offsetExt4,
				fGroupDescriptorSize - offsetExt4);
		}
		return checksum & 0xffff;
	} else if (HasChecksumFeature()) {
		uint16 checksum = calculate_crc(0xffff, fSuperBlock.uuid,
			sizeof(fSuperBlock.uuid));
		checksum = calculate_crc(checksum, (uint8*)&number, sizeof(number));
		checksum = calculate_crc(checksum, (uint8*)group, offset);
		if (Has64bitFeature() && fGroupDescriptorSize > offsetExt4) {
			checksum = calculate_crc(checksum, (uint8*)group + offsetExt4,
				fGroupDescriptorSize - offsetExt4);
		}
		return checksum;
	}
	return 0;
}


/*!	Makes the requested block group available.
	The block groups are loaded on demand, but are kept in memory until the
	volume is unmounted; therefore we don't use the block cache.
*/
status_t
Volume::GetBlockGroup(int32 index, ext2_block_group** _group)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS a345d71a9a.
	if (index < 0 || (uint32)index >= fNumGroups)
		return B_BAD_VALUE;
	// SPDX-SnippetEnd

	int32 blockIndex = index / fGroupsPerBlock;
	int32 blockOffset = index % fGroupsPerBlock;

	MutexLocker _(fLock);

	if (fGroupBlocks[blockIndex] == NULL) {
		CachedBlock cached(this);
		const uint8* block = cached.SetTo(_GroupDescriptorBlock(blockIndex));
		if (block == NULL)
			return B_IO_ERROR;

		fGroupBlocks[blockIndex] = (uint8*)malloc(fBlockSize);
		if (fGroupBlocks[blockIndex] == NULL)
			return B_NO_MEMORY;

		memcpy(fGroupBlocks[blockIndex], block, fBlockSize);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Only now: later the checksum is behind while somebody changes the
		// group, until WriteBlockGroup().
		const bool hasChecksums = HasChecksumFeature()
			|| HasMetaGroupChecksumFeature();
		const uint32 firstGroup = blockIndex * fGroupsPerBlock;
		for (uint32 i = 0; hasChecksums && i < fGroupsPerBlock
				&& firstGroup + i < fNumGroups; i++) {
			ext2_block_group* group = (ext2_block_group*)
				(fGroupBlocks[blockIndex] + i * fGroupDescriptorSize);
			fGroupIsBad[firstGroup + i]
				= group->checksum != _GroupCheckSum(group, firstGroup + i);
		}
		// SPDX-SnippetEnd

		TRACE("group [%" B_PRId32 "]: inode table %" B_PRIu64 "\n", index,
			((ext2_block_group*)(fGroupBlocks[blockIndex] + blockOffset
				* fGroupDescriptorSize))->InodeTable(Has64bitFeature()));
	}

	*_group = (ext2_block_group*)(fGroupBlocks[blockIndex]
		+ blockOffset * fGroupDescriptorSize);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return fGroupIsBad[index] ? B_BAD_DATA : B_OK;
	// SPDX-SnippetEnd
}


status_t
Volume::WriteBlockGroup(Transaction& transaction, int32 index)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS a345d71a9a.
	if (index < 0 || (uint32)index >= fNumGroups)
		return B_BAD_VALUE;
	// SPDX-SnippetEnd

	TRACE("Volume::WriteBlockGroup()\n");

	int32 blockIndex = index / fGroupsPerBlock;
	int32 blockOffset = index % fGroupsPerBlock;

	MutexLocker _(fLock);

	if (fGroupBlocks[blockIndex] == NULL)
		return B_BAD_VALUE;

	ext2_block_group *group = (ext2_block_group*)(fGroupBlocks[blockIndex]
		+ blockOffset * fGroupDescriptorSize);

	group->checksum = _GroupCheckSum(group, index);
	TRACE("Volume::WriteBlockGroup() checksum 0x%x for group %" B_PRId32 " "
		"(free inodes %" B_PRIu32 ", unused %" B_PRIu32 ")\n", group->checksum,
		index, group->FreeInodes(Has64bitFeature()),
		group->UnusedInodes(Has64bitFeature()));

	CachedBlock cached(this);
	uint8* block = cached.SetToWritable(transaction,
		_GroupDescriptorBlock(blockIndex));
	if (block == NULL)
		return B_IO_ERROR;

	memcpy(block, (const uint8*)fGroupBlocks[blockIndex], fBlockSize);

	// TODO: Write copies

	return B_OK;
}


status_t
Volume::ActivateLargeFiles(Transaction& transaction)
{
	if ((fSuperBlock.ReadOnlyFeatures()
		& EXT2_READ_ONLY_FEATURE_LARGE_FILE) != 0)
		return B_OK;

	fSuperBlock.SetReadOnlyFeatures(fSuperBlock.ReadOnlyFeatures()
		| EXT2_READ_ONLY_FEATURE_LARGE_FILE);

	return WriteSuperBlock(transaction);
}


status_t
Volume::ActivateDirNLink(Transaction& transaction)
{
	if ((fSuperBlock.ReadOnlyFeatures()
		& EXT2_READ_ONLY_FEATURE_DIR_NLINK) != 0)
		return B_OK;

	fSuperBlock.SetReadOnlyFeatures(fSuperBlock.ReadOnlyFeatures()
		| EXT2_READ_ONLY_FEATURE_DIR_NLINK);

	return WriteSuperBlock(transaction);
}


status_t
Volume::AllocateInode(Transaction& transaction, Inode* parent, int32 mode,
	ino_t& id)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fBlockGroupsChanged = true;
	// SPDX-SnippetEnd
	status_t status = fInodeAllocator.New(transaction, parent, mode, id);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fSuperBlockChanged = true;
	// SPDX-SnippetEnd
	--fFreeInodes;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (_IsAbortedInode(id)) {
		// It has to stay free until the last one closes it. Take another one, as
		// long as this one is marked as used.
		const ino_t abortedID = id;
		status = AllocateInode(transaction, parent, mode, id);
		if (status == B_OK)
			status = _ClearInode(transaction, abortedID);
		if (status == B_OK)
			status = FreeInode(transaction, abortedID, S_ISDIR(mode));
		return status;
	}
	// SPDX-SnippetEnd

	return WriteSuperBlock(transaction);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	For a node that is free, but no longer one of those that were never used at
	the end of its group: the disk can still have anything there. Nothing but
	zeros needs no checksum, e2fsck accepts that as it is.
*/
status_t
Volume::_ClearInode(Transaction& transaction, ino_t id)
{
	off_t blockNumber;
	status_t status = GetInodeBlock(id, blockNumber);
	if (status != B_OK)
		return status;

	CachedBlock cached(this);
	uint8* block = cached.SetToWritable(transaction, blockNumber);
	if (block == NULL)
		return B_IO_ERROR;
	memset(block + InodeBlockIndex(id) * InodeSize(), 0, InodeSize());
	return B_OK;
}
// SPDX-SnippetEnd


status_t
Volume::FreeInode(Transaction& transaction, ino_t id, bool isDirectory)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fBlockGroupsChanged = true;
	// SPDX-SnippetEnd
	status_t status = fInodeAllocator.Free(transaction, id, isDirectory);
	if (status != B_OK)
		return status;

	++fFreeInodes;

	return WriteSuperBlock(transaction);
}


status_t
Volume::AllocateBlocks(Transaction& transaction, uint32 minimum, uint32 maximum,
	uint32& blockGroup, fsblock_t& start, uint32& length)
{
	TRACE("Volume::AllocateBlocks()\n");
	if (IsReadOnly())
		return B_READ_ONLY_DEVICE;

	TRACE("Volume::AllocateBlocks(): Calling the block allocator\n");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fBlockGroupsChanged = true;
	// SPDX-SnippetEnd
	status_t status = fBlockAllocator->AllocateBlocks(transaction, minimum,
		maximum, blockGroup, start, length);
	if (status != B_OK)
		return status;

	TRACE("Volume::AllocateBlocks(): Allocated %" B_PRIu32 " blocks\n",
		length);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fSuperBlockChanged = true;
	// SPDX-SnippetEnd
	fFreeBlocks -= length;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// These can have been extents or indirect blocks of another file, which are
	// still in the block cache. It may not write them over the data that the
	// file cache writes to them now.
	block_cache_discard(fBlockCache, start, length);
	// SPDX-SnippetEnd

	return WriteSuperBlock(transaction);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether one of these blocks is not for files: see
	BlockAllocator::_FindSystemBlocks(). Without an allocator the volume is
	read-only, and nothing can go wrong.
*/
bool
Volume::IsSystemBlock(fsblock_t start, uint32 length) const
{
	return fBlockAllocator != NULL
		&& fBlockAllocator->IsSystemBlock(start, length);
}
// SPDX-SnippetEnd


status_t
Volume::FreeBlocks(Transaction& transaction, fsblock_t start, uint32 length)
{
	TRACE("Volume::FreeBlocks(%" B_PRIu64 ", %" B_PRIu32 ")\n", start, length);
	if (IsReadOnly())
		return B_READ_ONLY_DEVICE;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fBlockGroupsChanged = true;
	// SPDX-SnippetEnd
	status_t status = fBlockAllocator->Free(transaction, start, length);
	if (status != B_OK)
		return status;

	TRACE("Volume::FreeBlocks(): number of free blocks (before): %" B_PRIdOFF
		"\n", fFreeBlocks);
	fFreeBlocks += length;
	TRACE("Volume::FreeBlocks(): number of free blocks (after): %" B_PRIdOFF
		"\n", fFreeBlocks);

	return WriteSuperBlock(transaction);
}


status_t
Volume::LoadSuperBlock()
{
	CachedBlock cached(this);
	const uint8* block = cached.SetTo(fFirstDataBlock);

	if (block == NULL)
		return B_IO_ERROR;

	if (fFirstDataBlock == 0)
		memcpy(&fSuperBlock, block + 1024, sizeof(fSuperBlock));
	else
		memcpy(&fSuperBlock, block, sizeof(fSuperBlock));

	fFreeBlocks = fSuperBlock.FreeBlocks(Has64bitFeature());
	fFreeInodes = fSuperBlock.FreeInodes();

	return B_OK;
}


status_t
Volume::WriteSuperBlock(Transaction& transaction)
{
	TRACE("Volume::WriteSuperBlock()\n");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fSuperBlockChanged = true;
	// SPDX-SnippetEnd
	fSuperBlock.SetFreeBlocks(fFreeBlocks, Has64bitFeature());
	fSuperBlock.SetFreeInodes(fFreeInodes);
	// TODO: Rest of fields that can be modified

	if (HasMetaGroupChecksumFeature()) {
		fSuperBlock.checksum = calculate_crc32c(0xffffffff, (uint8*)&fSuperBlock,
			offsetof(struct ext2_super_block, checksum));
	}

	TRACE("Volume::WriteSuperBlock(): free blocks: %" B_PRIu64 ", free inodes:"
		" %" B_PRIu32 "\n", fSuperBlock.FreeBlocks(Has64bitFeature()),
		fSuperBlock.FreeInodes());

	CachedBlock cached(this);
	uint8* block = cached.SetToWritable(transaction, fFirstDataBlock);

	if (block == NULL)
		return B_IO_ERROR;

	TRACE("Volume::WriteSuperBlock(): first data block: %" B_PRIu32 ", block:"
		" %p, superblock: %p\n", fFirstDataBlock, block, &fSuperBlock);

	if (fFirstDataBlock == 0)
		memcpy(block + 1024, &fSuperBlock, sizeof(fSuperBlock));
	else
		memcpy(block, &fSuperBlock, sizeof(fSuperBlock));

	TRACE("Volume::WriteSuperBlock(): Done\n");

	return B_OK;
}


void
Volume::_SuperBlockChecksumSeed()
{
	if (HasChecksumSeedFeature()) {
		fChecksumSeed = fSuperBlock.checksum_seed;
	} else if (HasMetaGroupChecksumFeature()) {
		fChecksumSeed = calculate_crc32c(0xffffffff, (uint8*)fSuperBlock.uuid,
			sizeof(fSuperBlock.uuid));
	} else
		fChecksumSeed = 0;
}


bool
Volume::_VerifySuperBlock()
{
	if (!HasMetaGroupChecksumFeature())
		return true;

	uint32 checksum = calculate_crc32c(0xffffffff, (uint8*)&fSuperBlock,
		offsetof(struct ext2_super_block, checksum));
	return checksum == fSuperBlock.checksum;
}


status_t
Volume::FlushDevice()
{
	TRACE("Volume::FlushDevice(): %p, %p\n", this, fBlockCache);
	return block_cache_sync(fBlockCache);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	From now on nothing is written anymore: the volume is read-only, and
	Sync() returns an error.
*/
void
Volume::Fail(status_t status, const char* reason)
{
	if (fFailed)
		return;
	fFailed = true;
	fFlags |= VOLUME_READ_ONLY;
	FATAL("volume \"%s\" is read-only from now on: %s: %s\n", Name(), reason,
		strerror(status));
}


/*!	Everything that was written until now is on the disk itself after this, and
	not only in the cache of the drive. When that fails, nobody knows what the
	drive has lost, so the volume stops. One thread at a time does this: the
	flush of another one would succeed after the one that failed.

	Many drives do not know the command, and that is no error. So as long as no
	flush worked on this volume, only what surely means that the disk failed is
	one, as in BFS (Volume::FlushDriveCache() there).
*/
status_t
Volume::FlushDriveCache()
{
	MutexLocker locker(fFlushLock);
	if (HasFailed())
		return B_IO_ERROR;
	if (IsReadOnly())
		return B_OK;

	status_t status = B_OK;
	for (int32 tries = 0; tries < 3; tries++) {
		if (tries > 0)
			snooze(100000);

		if (ioctl(fDevice, B_FLUSH_DRIVE_CACHE) == 0) {
			fFlushWorked = true;
			return B_OK;
		}

		// The flush was not done, and can be a moment later. After a time-out
		// the drive may have been reset, and then the next one works without
		// what was in its cache.
		status = errno;
		if (status != B_NO_MEMORY && status != B_BUSY
			&& status != B_INTERRUPTED) {
			break;
		}
	}

	if (status == B_OK)
		status = B_IO_ERROR;
	if (!fFlushWorked) {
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
				break;

			case ENOTTY:
			case B_DEV_INVALID_IOCTL:
			case B_UNSUPPORTED:
			case B_NOT_SUPPORTED:
				return B_OK;

			default:
				if (!fFlushErrorShown) {
					fFlushErrorShown = true;
					FATAL("volume \"%s\": the drive does not flush its cache: "
						"%s\n", Name(), strerror(status));
				}
				return B_OK;
		}
	}

	Fail(status, "the drive could not write its cache");
	return status;
}
// SPDX-SnippetEnd


status_t
Volume::Sync()
{
	TRACE("Volume::Sync()\n");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (HasFailed())
		return B_IO_ERROR;
	status_t status = fJournal->FlushLogAndBlocks();
	if (status == B_OK)
		status = FlushDriveCache();
	return status;
	// SPDX-SnippetEnd
}


//	#pragma mark - Disk scanning and initialization


/*static*/ status_t
Volume::Identify(int fd, ext2_super_block* superBlock)
{
	if (read_pos(fd, EXT2_SUPER_BLOCK_OFFSET, superBlock,
			sizeof(ext2_super_block)) != sizeof(ext2_super_block))
		return B_IO_ERROR;

	if (!superBlock->IsMagicValid())
		return B_BAD_VALUE;

	if (!superBlock->IsValid()) {
		FATAL("invalid superblock!\n");
		return B_BAD_VALUE;
	}

	if (_UnsupportedIncompatibleFeatures(*superBlock) != 0)
		return B_UNSUPPORTED;

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The journal calls this at the end of every transaction. The blocks have their
	old contents again when it was aborted, and what we have of them in memory
	has to go back as well. Otherwise the next transaction writes free counts
	that are wrong, and the volume can only be mounted read-only after that.
*/
void
Volume::TransactionDone(bool success)
{
	const bool superBlockChanged = fSuperBlockChanged;
	const bool blockGroupsChanged = fBlockGroupsChanged;
	fSuperBlockChanged = false;
	fBlockGroupsChanged = false;
	if (success)
		return;

	status_t status = B_OK;
	if (superBlockChanged)
		status = LoadSuperBlock();
	if (status == B_OK && blockGroupsChanged)
		status = _ReloadBlockGroups();
	if (status != B_OK) {
		Fail(status, "could not go back to the state before a failed change");
	}
}


/*!	The log can have a newer super block and newer group descriptors than we read
	to find the log. Nobody has pointers to them yet.
*/
status_t
Volume::_LoadAfterRecovery(bool& sameVolume)
{
	sameVolume = true;
	if (IsReadOnly() || !HasJournalFeature())
		return B_OK;

	const ext2_super_block old = fSuperBlock;
	status_t status = LoadSuperBlock();
	if (status != B_OK)
		return status;
	if (!fSuperBlock.IsMagicValid() || !fSuperBlock.IsValid()
		|| !_VerifySuperBlock())
		return B_BAD_DATA;
	if ((fSuperBlock.State() & EXT2_FS_STATE_VALID) == 0
		|| (fSuperBlock.State() & EXT2_FS_STATE_ERROR) != 0) {
		FATAL("Volume::Mount(): can't mount R/W, volume not clean\n");
		return B_NOT_ALLOWED;
	}

	const uint32 blockCount = ((uint64)fNumGroups + fGroupsPerBlock - 1)
		/ fGroupsPerBlock;

	MutexLocker locker(fLock);
	for (uint32 i = 0; i < blockCount; i++) {
		free(fGroupBlocks[i]);
		fGroupBlocks[i] = NULL;
	}
	memset(fGroupIsBad, 0, fNumGroups * sizeof(bool));
	locker.Unlock();

	sameVolume = _IsSameVolume(old);
	if (!sameVolume || ((old.IncompatibleFeatures()
			| fSuperBlock.IncompatibleFeatures())
			& EXT2_INCOMPATIBLE_FEATURE_RECOVER) == 0)
		return B_OK;

	// While Linux has the volume mounted, the numbers in the super block are
	// behind. Those of the groups are right.
	off_t freeBlocks = 0;
	uint32 freeInodes = 0;
	for (uint32 i = 0; i < fNumGroups; i++) {
		ext2_block_group* group;
		status = GetBlockGroup(i, &group);
		if (status == B_BAD_DATA) {
			// Nothing is taken from this volume later, so it does not matter.
			return B_OK;
		}
		if (status != B_OK)
			return status;
		freeBlocks += group->FreeBlocks(Has64bitFeature());
		freeInodes += group->FreeInodes(Has64bitFeature());
	}
	fFreeBlocks = freeBlocks;
	fFreeInodes = freeInodes;
	return B_OK;
}


/*!	Whether what Mount() took from the super block is still right. */
bool
Volume::_IsSameVolume(const ext2_super_block& other) const
{
	const uint32 ignored = EXT2_INCOMPATIBLE_FEATURE_RECOVER;
	// Linux sets these when it makes the first file or folder that needs them.
	const uint32 readOnlyIgnored = EXT2_READ_ONLY_FEATURE_LARGE_FILE
		| EXT2_READ_ONLY_FEATURE_HUGE_FILE | EXT2_READ_ONLY_FEATURE_DIR_NLINK;
	return fSuperBlock.NumBlocks(Has64bitFeature())
			== other.NumBlocks(Has64bitFeature())
		&& fSuperBlock.NumInodes() == other.NumInodes()
		&& fSuperBlock.BlockShift() == other.BlockShift()
		&& fSuperBlock.FirstDataBlock() == other.FirstDataBlock()
		&& fSuperBlock.BlocksPerGroup() == other.BlocksPerGroup()
		&& fSuperBlock.FirstMetaBlockGroup() == other.FirstMetaBlockGroup()
		&& fSuperBlock.InodesPerGroup() == other.InodesPerGroup()
		&& fSuperBlock.InodeSize() == other.InodeSize()
		&& ((fSuperBlock.ReadOnlyFeatures() ^ other.ReadOnlyFeatures())
			& ~readOnlyIgnored) == 0
		&& ((fSuperBlock.IncompatibleFeatures() ^ other.IncompatibleFeatures())
			& ~ignored) == 0;
}


/*!	In place: AllocationBlockGroup has pointers to them. */
status_t
Volume::_ReloadBlockGroups()
{
	const uint32 blockCount = ((uint64)fNumGroups + fGroupsPerBlock - 1)
		/ fGroupsPerBlock;

	MutexLocker _(fLock);

	for (uint32 i = 0; i < blockCount; i++) {
		if (fGroupBlocks[i] == NULL)
			continue;

		CachedBlock cached(this);
		const uint8* block = cached.SetTo(_GroupDescriptorBlock(i));
		if (block == NULL)
			return B_IO_ERROR;
		memcpy(fGroupBlocks[i], block, fBlockSize);
	}

	return B_OK;
}


/*!	Adds a node whose transaction was aborted after it was made. The disk has no
	such node, but others can still have its vnode, and there can be only one with
	its number: AllocateInode() must not give that to a new file before the vnode
	is gone.
*/
void
Volume::AddAbortedInode(Inode* inode)
{
	MutexLocker _(fLock);
	inode->NextAborted() = fAbortedInodes;
	fAbortedInodes = inode;
}


void
Volume::RemoveAbortedInode(Inode* inode)
{
	MutexLocker _(fLock);
	Inode** link = &fAbortedInodes;
	while (*link != NULL && *link != inode)
		link = &(*link)->NextAborted();
	if (*link != NULL)
		*link = inode->NextAborted();
}


bool
Volume::_IsAbortedInode(ino_t id)
{
	MutexLocker _(fLock);
	for (Inode* inode = fAbortedInodes; inode != NULL;
			inode = inode->NextAborted()) {
		if (inode->ID() == id)
			return true;
	}
	return false;
}
// SPDX-SnippetEnd


void
Volume::RemovedFromTransaction()
{
	// TODO: Does it make a difference?
}
