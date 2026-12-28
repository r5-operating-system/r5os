/*
 * Copyright 2011, Jérôme Duval, korli@users.berlios.de.
 * Copyright 2014 Haiku, Inc. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jérôme Duval, korli@users.berlios.de
 *		John Scipione, jscipione@gmail.com
 */


#include "DirectoryIterator.h"
#include "Inode.h"


//#define TRACE_EXFAT
#ifdef TRACE_EXFAT
#	define TRACE(x...) dprintf("\33[34mexfat:\33[0m " x)
#else
#	define TRACE(x...) ;
#endif

#define ERROR(x...) dprintf("\33[34mexfat:\33[0m " x)


//	#pragma mark - DirectoryIterator


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
// SPDX-License-Identifier: MIT
// Ported from RenkuOS 35f5845182.
DirectoryIterator::DirectoryIterator(Inode* inode)
	:
	fOffset(-2),
	fCluster(inode->StartCluster()),
	fInode(inode),
	fBlock(inode->GetVolume()),
	fCurrent(NULL),
	fClusterChainCount(0)
{
	TRACE("DirectoryIterator::DirectoryIterator() %" B_PRIu32 "\n", fCluster);
}
// SPDX-SnippetEnd


DirectoryIterator::~DirectoryIterator()
{
}


status_t
DirectoryIterator::InitCheck()
{
	return B_OK;
}


status_t
DirectoryIterator::GetNext(char* name, size_t* _nameLength, ino_t* _id,
	EntryVisitor* visitor)
{
	if (fCluster == EXFAT_CLUSTER_END)
		return B_ENTRY_NOT_FOUND;

	if (fOffset == -2) {
		if (*_nameLength < 3)
			return B_BUFFER_OVERFLOW;

		*_nameLength = 2;
		strlcpy(name, "..", *_nameLength + 1);
		if (fInode->ID() == 1)
			*_id = fInode->ID();
		else
			*_id = fInode->Parent();

		fOffset = -1;
		TRACE("DirectoryIterator::GetNext() found \"..\"\n");

		return B_OK;
	} else if (fOffset == -1) {
		if (*_nameLength < 2)
			return B_BUFFER_OVERFLOW;

		*_nameLength = 1;
		strlcpy(name, ".", *_nameLength + 1);
		*_id = fInode->ID();
		fOffset = 0;
		TRACE("DirectoryIterator::GetNext() found \".\"\n");

		return B_OK;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status;
	while (true) {
		// An entry that does not fit the caller's buffer has to come again,
		// so remember where it starts.
		int64 offset = fOffset;
		cluster_t cluster = fCluster;
		uint32 chainCount = fClusterChainCount;
		off_t block = fCurrent != NULL ? fBlock.BlockNumber() : -1;

		size_t utf16CodeUnitCount
			= EXFAT_FILENAME_MAX_LENGTH / sizeof(uint16);
		uint16 utf16Name[EXFAT_FILENAME_MAX_LENGTH / sizeof(uint16)];
		status = _GetNext(utf16Name, &utf16CodeUnitCount, _id, visitor);
		if (status != B_OK || utf16CodeUnitCount == 0)
			break;

		exfat_repair_name(utf16Name, utf16CodeUnitCount);
		ssize_t lengthOrStatus = utf16le_to_utf8(utf16Name,
			utf16CodeUnitCount, name, *_nameLength);
		if (lengthOrStatus >= 0) {
			*_nameLength = (size_t)lengthOrStatus;
			break;
		}
		if (lengthOrStatus != B_NAME_TOO_LONG) {
			status = (status_t)lengthOrStatus;
			break;
		}
		// exFAT allows 255 UTF-16 units. A name that is longer than a
		// file name can be in UTF-8 never fits, so it is left out.
		if (*_nameLength >= B_FILE_NAME_LENGTH)
			continue;

		fOffset = offset;
		fCluster = cluster;
		fClusterChainCount = chainCount;
		fCurrent = NULL;
		if (block >= 0) {
			const uint8* data = fBlock.SetTo(block);
			if (data == NULL)
				return B_IO_ERROR;
			fCurrent = (struct exfat_entry*)data
				+ (offset - 1) % fInode->GetVolume()->EntriesPerBlock();
		}
		return B_BUFFER_OVERFLOW;
	}
	// SPDX-SnippetEnd

	if (status == B_OK) {
		TRACE("DirectoryIterator::GetNext() cluster: %" B_PRIu32 " id: "
			"%" B_PRIdINO " name: \"%s\", length: %zu\n", fInode->Cluster(),
			*_id, name, *_nameLength);
	} else if (status != B_ENTRY_NOT_FOUND) {
		ERROR("DirectoryIterator::GetNext() (%s)\n", strerror(status));
	}

	return status;
}


status_t
DirectoryIterator::Lookup(const char* name, size_t nameLength, ino_t* _id)
{
	if (strcmp(name, ".") == 0) {
		*_id = fInode->ID();
		return B_OK;
	} else if (strcmp(name, "..") == 0) {
		if (fInode->ID() == 1)
			*_id = fInode->ID();
		else
			*_id = fInode->Parent();

		return B_OK;
	}

	Rewind();
	fOffset = 0;

	size_t utf16CodeUnitCount = EXFAT_FILENAME_MAX_LENGTH / sizeof(uint16);
	uint16 utf16Name[utf16CodeUnitCount];
	while (_GetNext(utf16Name, &utf16CodeUnitCount, _id) == B_OK) {
		char utf8Name[nameLength + 1];
		ssize_t lengthOrStatus = utf16le_to_utf8(utf16Name, utf16CodeUnitCount,
			utf8Name, sizeof(utf8Name));
		if (lengthOrStatus > 0 && (size_t)lengthOrStatus == nameLength
			&& strncmp(utf8Name, name, nameLength) == 0) {
			TRACE("DirectoryIterator::Lookup() found ID %" B_PRIdINO "\n",
				*_id);
			return B_OK;
		}
		utf16CodeUnitCount = EXFAT_FILENAME_MAX_LENGTH / sizeof(uint16);
	}

	TRACE("DirectoryIterator::Lookup() not found %s\n", name);

	return B_ENTRY_NOT_FOUND;
}


status_t
DirectoryIterator::LookupEntry(EntryVisitor* visitor)
{
	fCluster = fInode->Cluster();
	fOffset = fInode->Offset();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fCurrent = NULL;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS 35f5845182.
	fClusterChainCount = 0;
	// SPDX-SnippetEnd

	size_t utf16CodeUnitCount = EXFAT_FILENAME_MAX_LENGTH / sizeof(uint16);
	uint16 utf16Name[utf16CodeUnitCount];
	return _GetNext(utf16Name, &utf16CodeUnitCount, NULL, visitor);
}


status_t
DirectoryIterator::Rewind()
{
	fOffset = -2;
	fCluster = fInode->StartCluster();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fCurrent = NULL;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS 35f5845182.
	fClusterChainCount = 0;
	// SPDX-SnippetEnd
	return B_OK;
}


void
DirectoryIterator::Iterate(EntryVisitor &visitor)
{
	fOffset = 0;
	fCluster = fInode->StartCluster();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fCurrent = NULL;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS 35f5845182.
	fClusterChainCount = 0;

	while (_NextEntry() == B_OK) {
		switch (fCurrent->type) {
			case EXFAT_ENTRY_TYPE_BITMAP:
				visitor.VisitBitmap(fCurrent);
				break;
			case EXFAT_ENTRY_TYPE_UPPERCASE:
				visitor.VisitUppercase(fCurrent);
				break;
			case EXFAT_ENTRY_TYPE_LABEL:
				visitor.VisitLabel(fCurrent);
				break;
			case EXFAT_ENTRY_TYPE_FILE:
				visitor.VisitFile(fCurrent);
				break;
			case EXFAT_ENTRY_TYPE_FILEINFO:
				visitor.VisitFileInfo(fCurrent);
				break;
			case EXFAT_ENTRY_TYPE_FILENAME:
				visitor.VisitFilename(fCurrent);
				break;
		}
	}
	// SPDX-SnippetEnd
}


status_t
DirectoryIterator::_GetNext(uint16* utf16Name, size_t* _codeUnitCount,
	ino_t* _id, EntryVisitor* visitor)
{
	size_t nameMax = *_codeUnitCount;
	size_t nameIndex = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS 35f5845182.
	size_t expectedLength = 0;
	status_t status;
	int32 chunkCount = 1;
	bool inFile = false;
	bool fileInfoSeen = false;
	// SPDX-SnippetEnd

	while ((status = _NextEntry()) == B_OK) {
		TRACE("DirectoryIterator::_GetNext() %" B_PRIu32 "/%p, type 0x%x, "
			"offset %" B_PRId64 "\n", fInode->Cluster(), fCurrent,
			fCurrent->type, fOffset);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// After a power cut the disk can have one block of a set of entries and
		// not the other. Such a set is no file, as in exfat_lookup(), and the
		// files behind it are still there.
		const bool secondary = (fCurrent->type & (EXFAT_ENTRY_TYPE_IN_USE
				| EXFAT_ENTRY_TYPE_CATEGORY_SECONDARY))
			== (EXFAT_ENTRY_TYPE_IN_USE | EXFAT_ENTRY_TYPE_CATEGORY_SECONDARY);
		if (inFile && !secondary) {
			ERROR("DirectoryIterator::_GetNext() entries of a file are missing "
				"in folder %" B_PRIu32 "\n", fInode->StartCluster());
			inFile = false;
			chunkCount = 1;
		}
		if (!inFile && secondary)
			continue;
		bool damaged = false;
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// Ported from RenkuOS 35f5845182.
		if (fCurrent->type == EXFAT_ENTRY_TYPE_FILE) {
			inFile = true;
			fileInfoSeen = false;
			nameIndex = 0;
			expectedLength = 0;
			*_codeUnitCount = nameMax;
			chunkCount = fCurrent->file.chunkCount;
			damaged = chunkCount < 2;
			if (!damaged && _id != NULL) {
				*_id = fInode->GetVolume()->GetIno(fCluster, fOffset - 1,
					fInode->ID(), fInode->StartCluster(),
					(uint64)fInode->Size(), fInode->StreamFlags(),
					fInode->ID() == 1);
				if (*_id == 0)
					return B_NO_MEMORY;
			}
			TRACE("DirectoryIterator::_GetNext() File chunkCount %" B_PRId32
				"\n", chunkCount);
			if (!damaged && visitor != NULL)
				visitor->VisitFile(fCurrent);
		} else if (fCurrent->type == EXFAT_ENTRY_TYPE_FILEINFO) {
			chunkCount--;
			expectedLength = (size_t)fCurrent->file_info.name_length;
			damaged = fileInfoSeen || expectedLength == 0
				|| expectedLength > nameMax;
			*_codeUnitCount = expectedLength;
			fileInfoSeen = true;
			TRACE("DirectoryIterator::_GetNext() Filename chunk: %" B_PRId32
				", code unit count: %" B_PRIu8 "\n", chunkCount, *_codeUnitCount);
			if (!damaged && visitor != NULL)
				visitor->VisitFileInfo(fCurrent);
		} else if (fCurrent->type == EXFAT_ENTRY_TYPE_FILENAME) {
			damaged = !fileInfoSeen || nameIndex >= expectedLength;
			chunkCount--;
			size_t avail = expectedLength - nameIndex;
			size_t copyUnits = sizeof(fCurrent->file_name.name) / sizeof(uint16);
			if (copyUnits > avail)
				copyUnits = avail;
			if (!damaged && copyUnits > 0) {
				memcpy(utf16Name + nameIndex, fCurrent->file_name.name,
					copyUnits * sizeof(uint16));
				nameIndex += copyUnits;
			}
			TRACE("DirectoryIterator::_GetNext() Filename index: %zu\n",
				nameIndex);
			if (!damaged && visitor != NULL)
				visitor->VisitFilename(fCurrent);
		} else if (inFile && chunkCount > 0
			&& (fCurrent->type & (EXFAT_ENTRY_TYPE_IN_USE
				| EXFAT_ENTRY_TYPE_CATEGORY_SECONDARY
				| EXFAT_ENTRY_TYPE_IMPORTANCE_BENIGN))
				== (EXFAT_ENTRY_TYPE_IN_USE
				| EXFAT_ENTRY_TYPE_CATEGORY_SECONDARY
				| EXFAT_ENTRY_TYPE_IMPORTANCE_BENIGN)) {
			// Skip unknown benign secondary entries (0xE0-0xFF)
			chunkCount--;
		} else if (inFile && chunkCount > 0
			&& (fCurrent->type & (EXFAT_ENTRY_TYPE_IN_USE
				| EXFAT_ENTRY_TYPE_CATEGORY_SECONDARY))
				== (EXFAT_ENTRY_TYPE_IN_USE
				| EXFAT_ENTRY_TYPE_CATEGORY_SECONDARY)) {
			// Unknown critical secondary entry (0xC2-0xDF): skip the entire set
			// and continue with the next primary entry in the directory.
			inFile = false;
			chunkCount = 1;
			continue;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
		// SPDX-License-Identifier: MIT
		// Ported from RenkuOS 35f5845182.
		if (chunkCount <= 0 && !damaged) {
			damaged = !fileInfoSeen || nameIndex != expectedLength;
			if (!damaged)
				break;
		}
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (damaged) {
			ERROR("DirectoryIterator::_GetNext() the entries of a file are "
				"damaged in folder %" B_PRIu32 "\n", fInode->StartCluster());
			inFile = false;
			chunkCount = 1;
		}
		// SPDX-SnippetEnd
	}

#ifdef TRACE_EXFAT
	if (status == B_OK) {
		size_t utf8Length = B_FILE_NAME_LENGTH * 4;
		char utf8Name[utf8Length + 1];
		ssize_t length = utf16le_to_utf8(utf16Name, *_codeUnitCount, utf8Name,
			utf8Length);
		if (length > 0) {
			TRACE("DirectoryIterator::_GetNext() found name: \"%s\", "
				"length: %d\n", utf8Name, length);
		}
	}
#endif

	return status;
}


status_t
DirectoryIterator::_NextEntry()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	if (fInode->Size() > 0
		&& (uint64)fOffset * 32 >= (uint64)fInode->Size())
		return B_ENTRY_NOT_FOUND;
	// SPDX-SnippetEnd
	if (fCurrent == NULL) {
		fsblock_t block;
		if (fInode->GetVolume()->ClusterToBlock(fCluster, block) != B_OK)
			return B_BAD_DATA;
		block += (fOffset / fInode->GetVolume()->EntriesPerBlock())
			% (1 << fInode->GetVolume()->SuperBlock().BlocksPerClusterShift());
		TRACE("DirectoryIterator::_NextEntry() init to block %" B_PRIu64 "\n",
			block);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		const uint8* blockData = fBlock.SetTo(block);
		if (blockData == NULL)
			return B_IO_ERROR;
		fCurrent = (struct exfat_entry*)blockData
			+ fOffset % fInode->GetVolume()->EntriesPerBlock();
		// SPDX-SnippetEnd
	} else if ((fOffset % fInode->GetVolume()->EntriesPerBlock()) == 0) {
		fsblock_t block;
		if ((fOffset % fInode->GetVolume()->EntriesPerCluster()) == 0) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (fInode->CheckChain() != B_OK)
				return B_BAD_DATA;
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			// Ported from RenkuOS 35f5845182.
			if (fClusterChainCount
					>= fInode->GetVolume()->SuperBlock().ClusterCount())
				return B_BAD_DATA;
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The folder can get longer after its end was read.
			const cluster_t next = fInode->NextCluster(fCluster);
			if (next < 2 || next >= EXFAT_CLUSTER_RESERVED)
				return B_ENTRY_NOT_FOUND;
			fCluster = next;
			fClusterChainCount++;
			// SPDX-SnippetEnd

			if (fInode->GetVolume()->ClusterToBlock(fCluster, block) != B_OK)
				return B_BAD_DATA;
		} else
			block = fBlock.BlockNumber() + 1;

		TRACE("DirectoryIterator::_NextEntry() block %" B_PRIu64 "\n", block);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		const uint8* blockData = fBlock.SetTo(block);
		if (blockData == NULL) {
			// The next call tries this block again.
			fCurrent = NULL;
			return B_IO_ERROR;
		}
		fCurrent = (struct exfat_entry*)blockData;
		// SPDX-SnippetEnd
	} else
		fCurrent++;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fCurrent->type == 0) {
		// The next file that is made comes here: read this entry again.
		fCurrent = NULL;
		return B_ENTRY_NOT_FOUND;
	}
	fOffset++;
	return B_OK;
	// SPDX-SnippetEnd
}
