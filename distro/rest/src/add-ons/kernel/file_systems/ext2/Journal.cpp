/*
 * Copyright 2010, Haiku Inc. All rights reserved.
 * Copyright 2001-2010, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 *
 * Authors:
 *		Janito V. Ferreira Filho
 */


#include "Journal.h"

#include <new>
#include <string.h>
#include <unistd.h>

#include <fs_cache.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <util/AutoLock.h>
// SPDX-SnippetEnd

#include "CachedBlock.h"
#include "CRCTable.h"
#include "HashRevokeManager.h"


//#define TRACE_EXT2
#ifdef TRACE_EXT2
#	define TRACE(x...) dprintf("\33[34mext2:\33[0m " x)
#else
#	define TRACE(x...) ;
#endif
#define ERROR(x...) dprintf("\33[34mext2:\33[0m " x)
#define WARN(x...) dprintf("\33[34mext2:\33[0m " x)


class LogEntry : public DoublyLinkedListLinkImpl<LogEntry> {
public:
							LogEntry(Journal* journal, uint32 logStart,
								uint32 length);
							~LogEntry();

			uint32			Start() const { return fStart; }
			uint32			CommitID() const { return fCommitID; }

			Journal*		GetJournal() { return fJournal; }
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			int32			TransactionID() const { return fTransactionID; }
			void			SetTransactionID(int32 id)
								{ fTransactionID = id; }
			bool			IsFinished() const { return fIsFinished; }
			void			SetFinished() { fIsFinished = true; }
				// all its blocks are in their place; under fLogEntriesLock
			// SPDX-SnippetEnd

private:
			Journal*		fJournal;
			uint32			fStart;
			uint32			fCommitID;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			int32			fTransactionID;
			bool			fIsFinished;
			// SPDX-SnippetEnd
};


LogEntry::LogEntry(Journal* journal, uint32 logStart, uint32 commitID)
	:
	fJournal(journal),
	fStart(logStart),
	fCommitID(commitID)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fTransactionID = -1;
	fIsFinished = false;
	// SPDX-SnippetEnd
}


LogEntry::~LogEntry()
{
}


void
JournalHeader::MakeDescriptor(uint32 sequence)
{
	this->magic = B_HOST_TO_BENDIAN_INT32(JOURNAL_MAGIC);
	this->sequence = B_HOST_TO_BENDIAN_INT32(sequence);
	this->block_type = B_HOST_TO_BENDIAN_INT32(JOURNAL_DESCRIPTOR_BLOCK);
}


void
JournalHeader::MakeCommit(uint32 sequence)
{
	this->magic = B_HOST_TO_BENDIAN_INT32(JOURNAL_MAGIC);
	this->sequence = B_HOST_TO_BENDIAN_INT32(sequence);
	this->block_type = B_HOST_TO_BENDIAN_INT32(JOURNAL_COMMIT_BLOCK);
}


Journal::Journal(Volume* fsVolume, Volume* jVolume)
	:
	fJournalVolume(jVolume),
	fJournalBlockCache(jVolume->BlockCache()),
	fFilesystemVolume(fsVolume),
	fFilesystemBlockCache(fsVolume->BlockCache()),
	fRevokeManager(NULL),
	fInitStatus(B_OK),
	fBlockSize(sizeof(JournalSuperBlock)),
	fFirstCommitID(0),
	fFirstCacheCommitID(0),
	fFirstLogBlock(1),
	fLogSize(0),
	fVersion(0),
	fLogStart(0),
	fLogEnd(0),
	fFreeBlocks(0),
	fMaxTransactionSize(0),
	fCurrentCommitID(0),
	fHasSubTransaction(false),
	fSeparateSubTransactions(false),
	fUnwrittenTransactions(0),
	fTransactionID(0)
{
	recursive_lock_init(&fLock, "ext2 journal");
	mutex_init(&fLogEntriesLock, "ext2 journal log entries");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fLogFlusherSem = -1;
	fLogFlusher = -1;
	fIdleFlushRequested = 0;
	fEntriesFinished = 0;
	fFlushedLogStart = 0;
	// SPDX-SnippetEnd

	HashRevokeManager* revokeManager = new(std::nothrow) HashRevokeManager(
		fsVolume->Has64bitFeature());
	TRACE("Journal::Journal(): Allocated a hash revoke manager at %p\n",
		revokeManager);

	if (revokeManager == NULL)
		fInitStatus = B_NO_MEMORY;
	else {
		fInitStatus = revokeManager->Init();

		if (fInitStatus == B_OK) {
			fRevokeManager = revokeManager;
			fInitStatus = _LoadSuperBlock();
		} else
			delete revokeManager;
	}
}


Journal::Journal()
	:
	fJournalVolume(NULL),
	fJournalBlockCache(NULL),
	fFilesystemVolume(NULL),
	fFilesystemBlockCache(NULL),
	fOwner(NULL),
	fRevokeManager(NULL),
	fInitStatus(B_OK),
	fBlockSize(sizeof(JournalSuperBlock)),
	fFirstCommitID(0),
	fFirstCacheCommitID(0),
	fFirstLogBlock(1),
	fLogSize(0),
	fVersion(0),
	fIsStarted(false),
	fLogStart(0),
	fLogEnd(0),
	fFreeBlocks(0),
	fMaxTransactionSize(0),
	fCurrentCommitID(0),
	fHasSubTransaction(false),
	fSeparateSubTransactions(false),
	fUnwrittenTransactions(0),
	fTransactionID(0),
	fChecksumEnabled(false),
	fChecksumV3Enabled(false),
	fFeature64bits(false)
{
	recursive_lock_init(&fLock, "ext2 journal");
	mutex_init(&fLogEntriesLock, "ext2 journal log entries");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fLogFlusherSem = -1;
	fLogFlusher = -1;
	fIdleFlushRequested = 0;
	fEntriesFinished = 0;
	fFlushedLogStart = 0;
	// SPDX-SnippetEnd
}


Journal::~Journal()
{
	TRACE("Journal destructor.\n");

	TRACE("Journal::~Journal(): Attempting to delete revoke manager at %p\n",
		fRevokeManager);
	delete fRevokeManager;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_StopLogFlusher();
	// SPDX-SnippetEnd

	recursive_lock_destroy(&fLock);
	mutex_destroy(&fLogEntriesLock);
}


status_t
Journal::InitCheck()
{
	return fInitStatus;
}


status_t
Journal::Uninit()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Also when the log is not started: small transactions wait in memory, and
	// only writing them to the log starts it again (#5943).
	_StopLogFlusher();
	status_t status = FlushLogAndBlocks();
	_LetGoOfCache();
	return status;
	// SPDX-SnippetEnd
}


/*virtual*/ status_t
Journal::StartLog()
{
	fLogStart = fFirstLogBlock;
	fLogEnd = fFirstLogBlock;
	fFreeBlocks = 0;
	fIsStarted = true;

	fCurrentCommitID = fFirstCommitID;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = _SaveSuperBlock();
	if (status == B_OK && fFlushedLogStart == 0) {
		// The volume was just mounted, and the disk itself may still have the
		// log that was replayed.
		status = _FlushDriveCache();
	}
	return status;
	// SPDX-SnippetEnd
}


status_t
Journal::RestartLog()
{
	fFirstCommitID = 1;

	return B_OK;
}


/*virtual*/ status_t
Journal::Lock(Transaction* owner, bool separateSubTransactions)
{
	TRACE("Journal::Lock()\n");
	status_t status = recursive_lock_lock(&fLock);
	if (status != B_OK)
		return status;

	TRACE("Journal::Lock(): Aquired lock\n");

	if (!fSeparateSubTransactions && recursive_lock_get_recursion(&fLock) > 1) {
		// reuse current transaction
		TRACE("Journal::Lock(): Reusing current transaction\n");
		return B_OK;
	}

	if (separateSubTransactions)
		fSeparateSubTransactions = true;

	if (owner != NULL)
		owner->SetParent(fOwner);

	fOwner = owner;

	if (fOwner != NULL) {
		if (fUnwrittenTransactions > 0) {
			// start a sub transaction
			TRACE("Journal::Lock(): Starting sub transaction\n");
			cache_start_sub_transaction(fFilesystemBlockCache, fTransactionID);
			fHasSubTransaction = true;
		} else {
			TRACE("Journal::Lock(): Starting new transaction\n");
			fTransactionID = cache_start_transaction(fFilesystemBlockCache);
		}

		if (fTransactionID < B_OK) {
			recursive_lock_unlock(&fLock);
			return fTransactionID;
		}

		cache_add_transaction_listener(fFilesystemBlockCache, fTransactionID,
			TRANSACTION_IDLE, _TransactionIdle, this);
	}

	return B_OK;
}


/*virtual*/ status_t
Journal::Unlock(Transaction* owner, bool success)
{
	TRACE("Journal::Unlock(): Lock recursion: %" B_PRId32 "\n",
		recursive_lock_get_recursion(&fLock));
	if (fSeparateSubTransactions
		|| recursive_lock_get_recursion(&fLock) == 1) {
		// we only end the transaction if we unlock it
		if (owner != NULL) {
			TRACE("Journal::Unlock(): Calling _TransactionDone\n");
			status_t status = _TransactionDone(success);
			if (status != B_OK)
				return status;

			TRACE("Journal::Unlock(): Returned from _TransactionDone\n");
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// before the listeners: they can start a new transaction
			fFilesystemVolume->TransactionDone(success);
			// SPDX-SnippetEnd
			bool separateSubTransactions = fSeparateSubTransactions;
			fSeparateSubTransactions = true;
			TRACE("Journal::Unlock(): Notifying listeners for: %p\n", owner);
			owner->NotifyListeners(success);
			TRACE("Journal::Unlock(): Done notifying listeners\n");
			fSeparateSubTransactions = separateSubTransactions;

			fOwner = owner->Parent();
		} else
			fOwner = NULL;

		if (fSeparateSubTransactions
			&& recursive_lock_get_recursion(&fLock) == 1)
			fSeparateSubTransactions = false;
	} else
		owner->MoveListenersTo(fOwner);

	TRACE("Journal::Unlock(): Unlocking the lock\n");

	recursive_lock_unlock(&fLock);
	return B_OK;
}


status_t
Journal::MapBlock(off_t logical, fsblock_t& physical)
{
	TRACE("Journal::MapBlock()\n");
	physical = logical;

	return B_OK;
}


inline uint32
Journal::FreeLogBlocks() const
{
	TRACE("Journal::FreeLogBlocks(): start: %" B_PRIu32 ", end: %" B_PRIu32
		", size: %" B_PRIu32 "\n", fLogStart, fLogEnd, fLogSize);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return _FreeLogBlocks(fLogStart);
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
uint32
Journal::_FreeLogBlocks(uint32 logStart) const
{
	return logStart <= fLogEnd
		? fLogSize - fLogEnd + logStart - fFirstLogBlock
		: logStart - fLogEnd;
}


/*!	How many blocks _WritePartialTransactionToLog() can put behind one
	descriptor block.
*/
uint32
Journal::_TagsPerDescriptor() const
{
	return (fBlockSize - 2 * sizeof(JournalHeader) + sizeof(JournalBlockTag) - 1)
		/ sizeof(JournalBlockTag);
}


/*!	The space that \a size blocks take in the log. Each part of a transaction
	has a descriptor block and a commit block.
*/
size_t
Journal::_LogEntryLength(size_t size) const
{
	const uint32 tags = _TagsPerDescriptor();
	return size + 2 * ((size + tags - 1) / tags);
}
// SPDX-SnippetEnd


status_t
Journal::FlushLogAndBlocks()
{
	return _FlushLog(true, true);
}


int32
Journal::TransactionID() const
{
	return fTransactionID;
}


status_t
Journal::_WritePartialTransactionToLog(JournalHeader* descriptorBlock,
	bool detached, uint8** _escapedData, uint32 &logBlock, off_t& blockNumber,
	long& cookie, ArrayDeleter<uint8>& escapedDataDeleter, uint32& blockCount,
	bool& finished)
{
	TRACE("Journal::_WritePartialTransactionToLog()\n");

	uint32 descriptorBlockPos = logBlock;
	uint8* escapedData = *_escapedData;

	JournalBlockTag* tag = (JournalBlockTag*)descriptorBlock->data;
	JournalBlockTag* lastTag = (JournalBlockTag*)((uint8*)descriptorBlock
		+ fBlockSize - sizeof(JournalHeader));

	finished = false;
	status_t status = B_OK;

	while (tag < lastTag && status == B_OK) {
		tag->SetBlockNumber(blockNumber);
		tag->SetFlags(0);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Not from the block cache: when only the main part is written, that has
		// the changes of the sub transaction already, and those are not complete
		// in this entry.
		const JournalHeader* blockData = (const JournalHeader*)fBlockContents;
		// SPDX-SnippetEnd

		void* finalData;

		if (blockData->CheckMagic()) {
			// The journaled block starts with the magic value
			// We must remove it to prevent confusion
			TRACE("Journal::_WritePartialTransactionToLog(): Block starts with "
				"magic number. Escaping it\n");
			tag->SetEscapedFlag();

			if (escapedData == NULL) {
				TRACE("Journal::_WritePartialTransactionToLog(): Allocating "
					"space for escaped block (%" B_PRIu32 ")\n", fBlockSize);
				escapedData = new(std::nothrow) uint8[fBlockSize];
				if (escapedData == NULL) {
					TRACE("Journal::_WritePartialTransactionToLof(): Failed to "
						"allocate buffer for escaped data block\n");
					return B_NO_MEMORY;
				}
				escapedDataDeleter.SetTo(escapedData);
				*_escapedData = escapedData;

				((int32*)escapedData)[0] = 0; // Remove magic
			}

			memcpy(escapedData + 4, blockData->data, fBlockSize - 4);
			finalData = escapedData;
		} else
			finalData = (void*)blockData;

		// TODO: use iovecs?

		logBlock = _WrapAroundLog(logBlock + 1);

		fsblock_t physicalBlock;
		status = MapBlock(logBlock, physicalBlock);
		if (status != B_OK)
			return status;

		off_t logOffset = physicalBlock * fBlockSize;

		TRACE("Journal::_WritePartialTransactionToLog(): Writing from memory: "
			"%p, to disk: %" B_PRIdOFF "\n", finalData, logOffset);
		size_t written = write_pos(fJournalVolume->Device(), logOffset,
			finalData, fBlockSize);
		if (written != fBlockSize) {
			TRACE("Failed to write journal block.\n");
			return B_IO_ERROR;
		}

		TRACE("Journal::_WritePartialTransactionToLog(): Wrote a journal block "
			"at: %" B_PRIu32 "\n", logBlock);

		blockCount++;
		tag++;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status = cache_next_block_in_transaction(fFilesystemBlockCache,
			fTransactionID, detached, &cookie, &blockNumber,
			&fBlockContents, NULL);
		// SPDX-SnippetEnd
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Without this the rest of the transaction would be left out.
	if (status != B_OK && status != B_ENTRY_NOT_FOUND)
		return status;
	// SPDX-SnippetEnd
	finished = status != B_OK;

	// Write descriptor block
	--tag;
	tag->SetLastTagFlag();

	fsblock_t physicalBlock;
	status = MapBlock(descriptorBlockPos, physicalBlock);
	if (status != B_OK)
		return status;

	off_t descriptorBlockOffset = physicalBlock * fBlockSize;

	TRACE("Journal::_WritePartialTransactionToLog(): Writing to: %" B_PRIdOFF
		"\n", descriptorBlockOffset);
	size_t written = write_pos(fJournalVolume->Device(),
		descriptorBlockOffset, descriptorBlock, fBlockSize);
	if (written != fBlockSize) {
		TRACE("Failed to write journal descriptor block.\n");
		return B_IO_ERROR;
	}

	blockCount++;
	logBlock = _WrapAroundLog(logBlock + 1);

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The current transaction is in the log: its blocks can go to their place.
	With \a detached that is only its main part, and the sub transaction becomes
	the current one.
*/
status_t
Journal::_EndTransaction(bool detached, LogEntry* logEntry)
{
	if (detached) {
		int32 id = cache_detach_sub_transaction(fFilesystemBlockCache,
			fTransactionID, _TransactionWritten, logEntry);
		if (id < B_OK) {
			// The sub transaction is not in the log, so its owner has to know
			fFilesystemVolume->Fail(id, "a transaction could not be split");
			return id;
		}

		fTransactionID = id;
		fHasSubTransaction = false;
		fUnwrittenTransactions = 1;
		return B_OK;
	}

	fHasSubTransaction = false;
	status_t status = cache_end_transaction(fFilesystemBlockCache,
		fTransactionID, _TransactionWritten, logEntry);
	if (status != B_OK) {
		// The transaction is complete in the log and counts, but the cache
		// still has it open. It stays open until the volume is unmounted.
		fFilesystemVolume->Fail(status, "a transaction could not be ended");
		fUnwrittenTransactions = 1;
		return B_OK;
	}

	fUnwrittenTransactions = 0;
	return status;
}


/*!	Writes the blocks of older transactions to their place, until an entry of
	\a length blocks fits in the log. Returns the last error, also when there is
	enough space: a block that cannot be written only keeps the log from its own
	entry on. The caller holds fLock.
*/
status_t
Journal::_MakeSpaceInLog(size_t length)
{
	// The log flusher may not have come to the entries that are finished
	status_t status = _MoveLogStart(false);

	while (length >= FreeLogBlocks() && !fFilesystemVolume->HasFailed()) {
		uint32 before = FreeLogBlocks();

		status = cache_sync_transaction(fFilesystemBlockCache, fTransactionID);
		if (status != B_OK) {
			// It did not wait for the notifications of what it could write.
			// There is no transaction with this ID, so this only waits.
			cache_sync_transaction(fFilesystemBlockCache, -1);
		}

		status_t moveStatus = _MoveLogStart(false);
		if (moveStatus != B_OK)
			return moveStatus;

		if (FreeLogBlocks() <= before)
			break;
	}

	return status;
}


/*!	What was written until now is on the disk after this, also the start of the
	log. The caller holds fLock, so that does not move meanwhile.
*/
status_t
Journal::_FlushDriveCache()
{
	status_t status = fFilesystemVolume->FlushDriveCache();
	if (status == B_OK && fJournalVolume != fFilesystemVolume)
		status = fJournalVolume->FlushDriveCache();
	if (status == B_OK)
		fFlushedLogStart = fLogStart;
	return status;
}
// SPDX-SnippetEnd


status_t
Journal::_WriteTransactionToLog()
{
	TRACE("Journal::_WriteTransactionToLog()\n");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fFilesystemVolume->HasFailed())
		return B_IO_ERROR;
	// SPDX-SnippetEnd
	// Transaction enters the Flush state
	bool detached = false;
	TRACE("Journal::_WriteTransactionToLog(): Attempting to get transaction "
		"size\n");
	size_t size = _FullTransactionSize();
	TRACE("Journal::_WriteTransactionToLog(): transaction size: %" B_PRIuSIZE
		"\n", size);

	if (size > fMaxTransactionSize) {
		TRACE("Journal::_WriteTransactionToLog(): not enough free space "
			"for the transaction. Attempting to free some space.\n");
		size = _MainTransactionSize();
		TRACE("Journal::_WriteTransactionToLog(): main transaction size: %"
			B_PRIuSIZE "\n", size);

		if (fHasSubTransaction && size < fMaxTransactionSize) {
			TRACE("Journal::_WriteTransactionToLog(): transaction doesn't fit, "
				"but it can be separated\n");
			detached = true;
		} else {
			// Error: transaction can't fit in log
			panic("transaction too large (size: %" B_PRIuSIZE ", max size: %"
				B_PRIu32 ", log size: %" B_PRIu32 ")\n", size,
				fMaxTransactionSize, fLogSize);
			return B_BUFFER_OVERFLOW;
		}
	}

	TRACE("Journal::_WriteTransactionToLog(): free log blocks: %" B_PRIu32
		"\n", FreeLogBlocks());
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const size_t length = _LogEntryLength(size);
	if (length >= FreeLogBlocks()) {
		status_t status = _MakeSpaceInLog(length);
		if (length >= FreeLogBlocks()) {
			// The blocks of an older transaction cannot be written. They are only
			// in the log, so that part of it cannot be used again.
			if (status == B_OK)
				status = B_IO_ERROR;
			fFilesystemVolume->Fail(status,
				"changes in the log could not be written back");
			return status;
		}
	}
	if (fFilesystemVolume->HasFailed())
		return B_IO_ERROR;

	// After a power cut the log starts where the superblock on the disk itself
	// says. Nothing may be written over the part from there on.
	if (fIsStarted && length >= _FreeLogBlocks(fFlushedLogStart)) {
		status_t status = _FlushDriveCache();
		if (status != B_OK)
			return status;
	}
	// SPDX-SnippetEnd

	TRACE("Journal::_WriteTransactionToLog(): finished managing space for "
		"the transaction\n");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// fHasSubTransaction stays until the log is written: after an error only
	// the last change is taken back. The ones before it have returned already.
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!fIsStarted) {
		status_t status = StartLog();
		if (status != B_OK) {
			fFilesystemVolume->Fail(status, "the log could not be started");
			return status;
		}
	}
	// SPDX-SnippetEnd

	// Prepare Descriptor block
	TRACE("Journal::_WriteTransactionToLog(): attempting to allocate space for "
		"the descriptor block, block size %" B_PRIu32 "\n", fBlockSize);
	JournalHeader* descriptorBlock =
		(JournalHeader*)new(std::nothrow) uint8[fBlockSize];
	if (descriptorBlock == NULL) {
		TRACE("Journal::_WriteTransactionToLog(): Failed to allocate a buffer "
			"for the descriptor block\n");
		return B_NO_MEMORY;
	}
	ArrayDeleter<uint8> descriptorBlockDeleter((uint8*)descriptorBlock);

	descriptorBlock->MakeDescriptor(fCurrentCommitID);

	// Prepare Commit block
	TRACE("Journal::_WriteTransactionToLog(): attempting to allocate space for "
		"the commit block, block size %" B_PRIu32 "\n", fBlockSize);
	JournalHeader* commitBlock =
		(JournalHeader*)new(std::nothrow) uint8[fBlockSize];
	if (commitBlock == NULL) {
		TRACE("Journal::_WriteTransactionToLog(): Failed to allocate a buffer "
			"for the commit block\n");
		return B_NO_MEMORY;
	}
	ArrayDeleter<uint8> commitBlockDeleter((uint8*)commitBlock);

	commitBlock->MakeCommit(fCurrentCommitID + 1);
	memset(commitBlock->data, 0, fBlockSize - sizeof(JournalHeader));
		// TODO: This probably isn't necessary

	uint8* escapedData = NULL;
	ArrayDeleter<uint8> escapedDataDeleter;

	off_t blockNumber;
	long cookie = 0;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = cache_next_block_in_transaction(fFilesystemBlockCache,
		fTransactionID, detached, &cookie, &blockNumber, &fBlockContents, NULL);
	// SPDX-SnippetEnd
	if (status != B_OK) {
		TRACE("Journal::_WriteTransactionToLog(): Transaction has no blocks to "
			"write\n");
		return B_OK;
	}

	uint32 blockCount = 0;

	uint32 logBlock = _WrapAroundLog(fLogEnd);

	bool finished = false;

	status = _WritePartialTransactionToLog(descriptorBlock, detached,
		&escapedData, logBlock, blockNumber, cookie, escapedDataDeleter,
		blockCount, finished);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	uint32 commitBlockPos = logBlock;

	while (!finished) {
		descriptorBlock->IncrementSequence();

		status = _WritePartialTransactionToLog(descriptorBlock, detached,
			&escapedData, logBlock, blockNumber, cookie, escapedDataDeleter,
			blockCount, finished);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status != B_OK)
			return status;
		// SPDX-SnippetEnd

		// It is okay to write the commit blocks of the partial transactions
		// as long as the commit block of the first partial transaction isn't
		// written. When it recovery reaches where the first commit should be
		// and doesn't find it, it considers it found the end of the log.

		fsblock_t physicalBlock;
		status = MapBlock(logBlock, physicalBlock);
		if (status != B_OK)
			return status;

		off_t logOffset = physicalBlock * fBlockSize;

		TRACE("Journal::_WriteTransactionToLog(): Writting commit block to "
			"%" B_PRIdOFF "\n", logOffset);
		off_t written = write_pos(fJournalVolume->Device(), logOffset,
			commitBlock, fBlockSize);
		if (written != fBlockSize) {
			TRACE("Failed to write journal commit block.\n");
			return B_IO_ERROR;
		}

		commitBlock->IncrementSequence();
		blockCount++;

		logBlock = _WrapAroundLog(logBlock + 1);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Whoever finds the commit block replays what is before it, so all of that
	// has to be on the disk first.
	status = _FlushDriveCache();
	if (status != B_OK)
		return status;

	// There is no way back once the entry is in the log, so get the memory for
	// it first.
	LogEntry* logEntry = new(std::nothrow) LogEntry(this,
		_WrapAroundLog(fLogEnd + blockCount + 1), fCurrentCommitID);
	if (logEntry == NULL)
		return B_NO_MEMORY;
	ObjectDeleter<LogEntry> logEntryDeleter(logEntry);
	logEntry->SetTransactionID(fTransactionID);
	// SPDX-SnippetEnd

	// Transaction will enter the Commit state
	fsblock_t physicalBlock;
	status = MapBlock(commitBlockPos, physicalBlock);
	if (status != B_OK)
		return status;

	off_t logOffset = physicalBlock * fBlockSize;

	TRACE("Journal::_WriteTransactionToLog(): Writing to: %" B_PRIdOFF "\n",
		logOffset);
	off_t written = write_pos(fJournalVolume->Device(), logOffset, commitBlock,
		fBlockSize);
	if (written != fBlockSize) {
		TRACE("Failed to write journal commit block.\n");
		return B_IO_ERROR;
	}

	blockCount++;
	fLogEnd = _WrapAroundLog(fLogEnd + blockCount);

	status = _SaveSuperBlock();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The blocks can go to their place from here on. The log has to be on the
	// disk before them, in case the power goes halfway.
	if (status == B_OK)
		status = _FlushDriveCache();
	if (status != B_OK) {
		fFilesystemVolume->Fail(status, "the log could not be written");
		return status;
	}
	// SPDX-SnippetEnd

	// Transaction will enter Finished state
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fCurrentCommitID++;
	logEntryDeleter.Detach();
	// SPDX-SnippetEnd

	mutex_lock(&fLogEntriesLock);
	fLogEntries.Add(logEntry);
	mutex_unlock(&fLogEntriesLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = _EndTransaction(detached, logEntry);
	if (status != B_OK)
		return status;

	if (detached && _FullTransactionSize() > fMaxTransactionSize) {
		// If the transaction is too large after writing, there is no way to
		// recover, so let this transaction fail.
		ERROR("transaction too large (%" B_PRIuSIZE " blocks, log size %"
			B_PRIu32 ")!\n", _FullTransactionSize(), fLogSize);
		return B_BUFFER_OVERFLOW;
	}
	// SPDX-SnippetEnd

	return B_OK;
}


status_t
Journal::_SaveSuperBlock()
{
	TRACE("Journal::_SaveSuperBlock()\n");
	fsblock_t physicalBlock;
	status_t status = MapBlock(0, physicalBlock);
	if (status != B_OK)
		return status;

	off_t superblockPos = physicalBlock * fBlockSize;

	JournalSuperBlock superblock;
	size_t bytesRead = read_pos(fJournalVolume->Device(), superblockPos,
		&superblock, sizeof(superblock));

	if (bytesRead != sizeof(superblock))
		return B_IO_ERROR;

	superblock.SetFirstCommitID(fFirstCommitID);
	superblock.SetLogStart(fLogStart);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The log is empty when this comes here first, and what we write to it has
	// short tags without checksums. Linux turns these on again when it mounts
	// the volume.
	if (fVersion >= 2)
		superblock.ClearTagFeatures();
	// SPDX-SnippetEnd

	TRACE("Journal::SaveSuperBlock(): Write to %" B_PRIdOFF "\n",
		superblockPos);
	size_t bytesWritten = write_pos(fJournalVolume->Device(), superblockPos,
		&superblock, sizeof(superblock));

	if (bytesWritten != sizeof(superblock))
		return B_IO_ERROR;

	TRACE("Journal::_SaveSuperBlock(): Done\n");

	return B_OK;
}


status_t
Journal::_LoadSuperBlock()
{
	STATIC_ASSERT(sizeof(struct JournalHeader) == 12);
	STATIC_ASSERT(sizeof(struct JournalSuperBlock) == 1024);

	TRACE("Journal::_LoadSuperBlock()\n");
	fsblock_t superblockPos;

	status_t status = MapBlock(0, superblockPos);
	if (status != B_OK)
		return status;

	TRACE("Journal::_LoadSuperBlock(): superblock physical block: %" B_PRIu64
		"\n", superblockPos);

	JournalSuperBlock superblock;
	size_t bytesRead = read_pos(fJournalVolume->Device(), superblockPos
		* fJournalVolume->BlockSize(), &superblock, sizeof(superblock));

	if (bytesRead != sizeof(superblock)) {
		ERROR("Journal::_LoadSuperBlock(): failed to read superblock\n");
		return B_IO_ERROR;
	}

	if (!superblock.header.CheckMagic()) {
		ERROR("Journal::_LoadSuperBlock(): Invalid superblock magic %" B_PRIx32
			"\n", superblock.header.Magic());
		return B_BAD_VALUE;
	}

	if (superblock.header.BlockType() == JOURNAL_SUPERBLOCK_V1) {
		TRACE("Journal::_LoadSuperBlock(): Journal superblock version 1\n");
		fVersion = 1;
	} else if (superblock.header.BlockType() == JOURNAL_SUPERBLOCK_V2) {
		TRACE("Journal::_LoadSuperBlock(): Journal superblock version 2\n");
		fVersion = 2;
	} else {
		ERROR("Journal::_LoadSuperBlock(): Invalid superblock version\n");
		return B_BAD_VALUE;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fChecksumEnabled = false;
	fChecksumV3Enabled = false;
	fFeature64bits = false;
	bool badChecksum = false;
	// SPDX-SnippetEnd
	if (fVersion >= 2) {
		TRACE("Journal::_LoadSuperBlock(): incompatible features %" B_PRIx32
			", read-only features %" B_PRIx32 "\n",
			superblock.IncompatibleFeatures(),
			superblock.ReadOnlyCompatibleFeatures());

		status = _CheckFeatures(&superblock);

		if (status != B_OK)
			return status;

		if (fChecksumEnabled) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			badChecksum = superblock.Checksum() != _Checksum(&superblock);
			// SPDX-SnippetEnd
			fChecksumSeed = calculate_crc32c(0xffffffff, (uint8*)superblock.uuid,
				sizeof(superblock.uuid));
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (superblock.BlockSize() != fJournalVolume->BlockSize()) {
		ERROR("Journal::_LoadSuperBlock(): Invalid block size\n");
		return B_BAD_DATA;
	}
	// SPDX-SnippetEnd
	fBlockSize = superblock.BlockSize();
	fFirstCommitID = superblock.FirstCommitID();
	fFirstLogBlock = superblock.FirstLogBlock();
	fLogStart = superblock.LogStart();
	fLogSize = superblock.NumBlocks();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (badChecksum && fLogStart != 0) {
		// Older versions of R5 did not update the checksum, and nothing in the
		// log that they wrote can be replayed (#5946). The descriptor blocks of
		// Linux have a checksum, those of R5 do not.
		fsblock_t physical;
		status = MapBlock(fLogStart, physical);
		if (status != B_OK)
			return status;
		CachedBlock cached(fJournalVolume);
		JournalHeader* header = (JournalHeader*)cached.SetTo(physical);
		if (header == NULL)
			return B_IO_ERROR;
		if (header->CheckMagic() && header->Sequence() == fFirstCommitID
			&& _Checksum((uint8*)header, false)) {
			ERROR("Journal::_LoadSuperBlock(): Invalid checksum\n");
			return B_BAD_DATA;
		}
		fLogStart = 0;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// One block of the log stays free, as a full log looks like an empty one.
	// See _LogEntryLength() for the rest.
	uint32 descriptorTags = _TagsPerDescriptor();
	uint32 usable = fLogSize > fFirstLogBlock + 1
		? fLogSize - fFirstLogBlock - 1 : 0;
	uint32 lastPart = usable % (descriptorTags + 2);
	fMaxTransactionSize = usable / (descriptorTags + 2) * descriptorTags;
	if (lastPart > 2)
		fMaxTransactionSize += lastPart - 2;
	// SPDX-SnippetEnd
		// Maximum size of a "logical" transaction
		// TODO: Why is "superblock.MaxTransactionBlocks();" zero?
	//fFirstCacheCommitID = fFirstCommitID - fTransactionID /*+ 1*/;

	TRACE("Journal::_LoadSuperBlock(): block size: %" B_PRIu32 ", first commit"
		" id: %" B_PRIu32 ", first log block: %" B_PRIu32 ", log start: %"
		B_PRIu32 ", log size: %" B_PRIu32 ", max transaction size: %" B_PRIu32
		"\n", fBlockSize, fFirstCommitID, fFirstLogBlock, fLogStart,
		fLogSize, fMaxTransactionSize);

	return B_OK;
}


status_t
Journal::_CheckFeatures(JournalSuperBlock* superblock)
{
	uint32 readonly = superblock->ReadOnlyCompatibleFeatures();
	uint32 incompatible = superblock->IncompatibleFeatures();
	bool hasReadonly = (readonly & ~JOURNAL_KNOWN_READ_ONLY_COMPATIBLE_FEATURES)
		!= 0;
	bool hasIncompatible = (incompatible
		& ~JOURNAL_KNOWN_INCOMPATIBLE_FEATURES) != 0;
	if (hasReadonly || hasIncompatible ) {
		ERROR("Journal::_CheckFeatures(): Unsupported features: %" B_PRIx32
			" %" B_PRIx32 "\n", readonly, incompatible);
		return B_UNSUPPORTED;
	}

	bool hasCsumV2 =
		(superblock->IncompatibleFeatures() & JOURNAL_FEATURE_INCOMPATIBLE_CSUM_V2) != 0;
	bool hasCsumV3 =
		(superblock->IncompatibleFeatures() & JOURNAL_FEATURE_INCOMPATIBLE_CSUM_V3) != 0;
	if (hasCsumV2 && hasCsumV3) {
		return B_BAD_VALUE;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fChecksumEnabled = hasCsumV2 || hasCsumV3;
	// SPDX-SnippetEnd
	fChecksumV3Enabled = hasCsumV3;
	fFeature64bits =
		(superblock->IncompatibleFeatures() & JOURNAL_FEATURE_INCOMPATIBLE_64BIT) != 0;
	return B_OK;
}


uint32
Journal::_Checksum(JournalSuperBlock* superblock)
{
	uint32 oldChecksum = superblock->checksum;
	superblock->checksum = 0;
	uint32 checksum = calculate_crc32c(0xffffffff, (uint8*)superblock,
		sizeof(JournalSuperBlock));
	superblock->checksum = oldChecksum;
	return checksum;
}


bool
Journal::_Checksum(uint8* block, bool set)
{
	JournalBlockTail *tail = (JournalBlockTail*)(block + fBlockSize
		- sizeof(JournalBlockTail));
	uint32 oldChecksum = tail->checksum;
	tail->checksum = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	uint32 checksum = calculate_crc32c(fChecksumSeed, block, fBlockSize);
	checksum = B_HOST_TO_BENDIAN_INT32(checksum);
	// SPDX-SnippetEnd
	if (set) {
		tail->checksum = checksum;
	} else {
		tail->checksum = oldChecksum;
	}
	return checksum == oldChecksum;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Reads the tag at \a offset of a descriptor block, and moves \a offset to the
	next one. Linux writes them in three sizes. Returns \c false when there is no
	room for another tag.
*/
bool
Journal::_NextTag(const JournalHeader* descriptorBlock, size_t& offset,
	LogTag& tag) const
{
	const size_t end = fBlockSize
		- (fChecksumEnabled ? sizeof(JournalBlockTail) : 0);
	const size_t size = _TagSize();
	if (offset + size > end)
		return false;

	const uint8* data = (const uint8*)descriptorBlock + offset;
	if (fChecksumV3Enabled) {
		const JournalBlockTagV3* blockTag = (const JournalBlockTagV3*)data;
		tag.block = blockTag->BlockNumber(fFeature64bits);
		tag.flags = blockTag->Flags();
		tag.checksum = B_BENDIAN_TO_HOST_INT32(blockTag->checksum);
	} else {
		const JournalBlockTag* blockTag = (const JournalBlockTag*)data;
		tag.block = blockTag->BlockNumber();
		tag.flags = blockTag->Flags();
		tag.checksum = B_BENDIAN_TO_HOST_INT16(blockTag->checksum);
		if (fFeature64bits) {
			uint32 high;
			memcpy(&high, data + sizeof(JournalBlockTag), sizeof(high));
			tag.block |= (uint64)B_BENDIAN_TO_HOST_INT32(high) << 32;
		}
	}

	offset += size;
	if ((tag.flags & JOURNAL_FLAG_SAME_UUID) == 0)
		offset += 16;
	return true;
}


uint32
Journal::_CountTags(const JournalHeader* descriptorBlock) const
{
	uint32 count = 0;
	size_t offset = sizeof(JournalHeader);
	LogTag tag;
	while (_NextTag(descriptorBlock, offset, tag)) {
		count++;
		if ((tag.flags & JOURNAL_FLAG_LAST_TAG) != 0)
			break;
	}

	TRACE("Journal::_CountTags(): counted tags: %" B_PRIu32 "\n", count);

	return count;
}


size_t
Journal::_TagSize() const
{
	if (fChecksumV3Enabled)
		return sizeof(JournalBlockTagV3);

	size_t size = sizeof(JournalBlockTag);
	if (fChecksumEnabled)
		size += sizeof(uint16);
	if (fFeature64bits)
		size += sizeof(uint32);
	return size;
}


/*!	Whether \a data, a block of the log, is what was written for \a tag. */
bool
Journal::_CheckTag(const LogTag& tag, const uint8* data, uint32 commitID) const
{
	if (!fChecksumEnabled)
		return true;

	const uint32 sequence = B_HOST_TO_BENDIAN_INT32(commitID);
	uint32 checksum = calculate_crc32c(fChecksumSeed, (uint8*)&sequence,
		sizeof(sequence));
	checksum = calculate_crc32c(checksum, (uint8*)data, fBlockSize);
	return tag.checksum == (fChecksumV3Enabled ? checksum : checksum & 0xffff);
}


bool
Journal::_CheckCommit(const JournalHeader* header) const
{
	// Behind the header are the type and the size of the checksum, and it is at
	// 16. It counts as zero itself.
	const size_t offset = 16;
	const uint32 zero = 0;
	const uint8* data = (const uint8*)header;
	uint32 checksum = calculate_crc32c(fChecksumSeed, (uint8*)data, offset);
	checksum = calculate_crc32c(checksum, (uint8*)&zero, sizeof(zero));
	checksum = calculate_crc32c(checksum,
		(uint8*)data + offset + sizeof(zero),
		fBlockSize - offset - sizeof(zero));
	uint32 stored;
	memcpy(&stored, data + offset, sizeof(stored));
	return B_BENDIAN_TO_HOST_INT32(stored) == checksum;
}
// SPDX-SnippetEnd


/*virtual*/ status_t
Journal::Recover()
{
	TRACE("Journal::Recover()\n");
	if (fLogStart == 0) // Journal was cleanly unmounted
		return B_OK;

	TRACE("Journal::Recover(): Journal needs recovery\n");

	uint32 lastCommitID;

	status_t status = _RecoverPassScan(lastCommitID);
	if (status != B_OK)
		return status;

	status = _RecoverPassRevoke(lastCommitID);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// StartLog() makes the log empty next
	status = _RecoverPassReplay(lastCommitID);
	if (status == B_OK)
		status = block_cache_sync(fFilesystemBlockCache);
	if (status == B_OK)
		status = _FlushDriveCache();
	// What is still in the log may not look like a part of the new one. It can
	// have a part of transaction lastCommitID.
	if (status == B_OK)
		fFirstCommitID = lastCommitID + 1;
	// StartLog() has to flush again, after it wrote that the log is empty: the
	// drive still has the start of the log that was replayed.
	fFlushedLogStart = 0;
	return status;
	// SPDX-SnippetEnd
}


// First pass: Find the end of the log
status_t
Journal::_RecoverPassScan(uint32& lastCommitID)
{
	TRACE("Journal Recover: 1st Pass: Scan\n");

	CachedBlock cached(fJournalVolume);
	JournalHeader* header;
	uint32 nextCommitID = fFirstCommitID;
	uint32 nextBlock = fLogStart;
	fsblock_t nextBlockPos;

	status_t status = MapBlock(nextBlock, nextBlockPos);
	if (status != B_OK)
		return status;

	header = (JournalHeader*)cached.SetTo(nextBlockPos);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	uint32 blocksSeen = 0;
	bool damaged = false;
	if (header == NULL)
		return B_IO_ERROR;
	// SPDX-SnippetEnd

	while (header->CheckMagic() && header->Sequence() == nextCommitID) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A damaged log can go round for ever.
		if (++blocksSeen > fLogSize)
			return B_BAD_DATA;
		// SPDX-SnippetEnd
		uint32 blockType = header->BlockType();

		if (blockType == JOURNAL_DESCRIPTOR_BLOCK) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The last transaction may be written only partly. That is the end of
			// the log then, as long as it has no commit block.
			if (fChecksumEnabled && !_Checksum((uint8*)header, false))
				damaged = true;
			// SPDX-SnippetEnd
			uint32 tags = _CountTags(header);
			nextBlock += tags;
			TRACE("Journal recover pass scan: Found a descriptor block with "
				"%" B_PRIu32 " tags\n", tags);
		} else if (blockType == JOURNAL_COMMIT_BLOCK) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (damaged) {
				ERROR("Journal::_RecoverPassScan(): Invalid checksum\n");
				return B_BAD_DATA;
			}
			// As above: this one was not written completely.
			if (fChecksumEnabled && !_CheckCommit(header))
				break;
			// SPDX-SnippetEnd
			nextCommitID++;
			TRACE("Journal recover pass scan: Found a commit block. Next "
				"commit ID: %" B_PRIu32 "\n", nextCommitID);
		} else if (blockType != JOURNAL_REVOKE_BLOCK) {
			TRACE("Journal recover pass scan: Reached an unrecognized block, "
				"assuming as log's end.\n");
			break;
		} else {
			TRACE("Journal recover pass scan: Found a revoke block, "
				"skipping it\n");
		}

		nextBlock = _WrapAroundLog(nextBlock + 1);

		status = MapBlock(nextBlock, nextBlockPos);
		if (status != B_OK)
			return status;

		header = (JournalHeader*)cached.SetTo(nextBlockPos);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (header == NULL)
			return B_IO_ERROR;
		// SPDX-SnippetEnd
	}

	TRACE("Journal Recovery pass scan: Last detected transaction ID: %"
		B_PRIu32 "\n", nextCommitID);

	lastCommitID = nextCommitID;
	return B_OK;
}


// Second pass: Collect all revoked blocks
status_t
Journal::_RecoverPassRevoke(uint32 lastCommitID)
{
	TRACE("Journal Recover: 2nd Pass: Revoke\n");

	CachedBlock cached(fJournalVolume);
	JournalHeader* header;
	uint32 nextCommitID = fFirstCommitID;
	uint32 nextBlock = fLogStart;
	fsblock_t nextBlockPos;

	status_t status = MapBlock(nextBlock, nextBlockPos);
	if (status != B_OK)
		return status;

	header = (JournalHeader*)cached.SetTo(nextBlockPos);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (header == NULL)
		return B_IO_ERROR;
	// SPDX-SnippetEnd

	while (nextCommitID < lastCommitID) {
		if (!header->CheckMagic() || header->Sequence() != nextCommitID) {
			// Somehow the log is different than the expexted
			return B_ERROR;
		}

		uint32 blockType = header->BlockType();

		if (blockType == JOURNAL_DESCRIPTOR_BLOCK)
			nextBlock += _CountTags(header);
		else if (blockType == JOURNAL_COMMIT_BLOCK)
			nextCommitID++;
		else if (blockType == JOURNAL_REVOKE_BLOCK) {
			TRACE("Journal::_RecoverPassRevoke(): Found a revoke block\n");
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status = _ScanRevokeBlock(header, nextCommitID);
			// SPDX-SnippetEnd

			if (status != B_OK)
				return status;
		} else {
			WARN("Journal::_RecoverPassRevoke(): Found an unrecognized block\n");
			break;
		}

		nextBlock = _WrapAroundLog(nextBlock + 1);

		status = MapBlock(nextBlock, nextBlockPos);
		if (status != B_OK)
			return status;

		header = (JournalHeader*)cached.SetTo(nextBlockPos);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (header == NULL)
			return B_IO_ERROR;
		// SPDX-SnippetEnd
	}

	if (nextCommitID != lastCommitID) {
		// Possibly because of some sort of IO error
		TRACE("Journal::_RecoverPassRevoke(): Incompatible commit IDs\n");
		return B_ERROR;
	}

	TRACE("Journal recovery pass revoke: Revoked blocks: %" B_PRIu32 "\n",
		fRevokeManager->NumRevokes());

	return B_OK;
}


// Third pass: Replay log
status_t
Journal::_RecoverPassReplay(uint32 lastCommitID)
{
	TRACE("Journal Recover: 3rd Pass: Replay\n");

	uint32 nextCommitID = fFirstCommitID;
	uint32 nextBlock = fLogStart;
	fsblock_t nextBlockPos;

	status_t status = MapBlock(nextBlock, nextBlockPos);
	if (status != B_OK)
		return status;

	CachedBlock cached(fJournalVolume);
	JournalHeader* header = (JournalHeader*)cached.SetTo(nextBlockPos);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (header == NULL)
		return B_IO_ERROR;
	// SPDX-SnippetEnd

	int count = 0;

	uint8* data = new(std::nothrow) uint8[fBlockSize];
	if (data == NULL) {
		TRACE("Journal::_RecoverPassReplay(): Failed to allocate memory for "
			"data\n");
		return B_NO_MEMORY;
	}

	ArrayDeleter<uint8> dataDeleter(data);

	while (nextCommitID < lastCommitID) {
		if (!header->CheckMagic() || header->Sequence() != nextCommitID) {
			// Somehow the log is different than the expected
			ERROR("Journal::_RecoverPassReplay(): Weird problem with block\n");
			return B_ERROR;
		}

		uint32 blockType = header->BlockType();

		if (blockType == JOURNAL_DESCRIPTOR_BLOCK) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			size_t offset = sizeof(JournalHeader);
			LogTag tag;
			while (_NextTag(header, offset, tag)) {
				nextBlock = _WrapAroundLog(nextBlock + 1);

				status = MapBlock(nextBlock, nextBlockPos);
				if (status != B_OK)
					return status;

				if (tag.block > UINT32_MAX)
					return B_UNSUPPORTED;
				if (!fRevokeManager->Lookup(tag.block, nextCommitID)) {
					if (read_pos(fJournalVolume->Device(),
							nextBlockPos * fBlockSize, data, fBlockSize)
							!= (ssize_t)fBlockSize)
						return B_IO_ERROR;
					if (!_CheckTag(tag, data, nextCommitID)) {
						ERROR("Journal::_RecoverPassReplay(): Invalid checksum "
							"for block %" B_PRIu64 "\n", tag.block);
						return B_BAD_DATA;
					}

					status = _ReplayBlock(tag, data);
					if (status != B_OK)
						return status;
					++count;
				}

				if ((tag.flags & JOURNAL_FLAG_LAST_TAG) != 0)
					break;
			}
			// SPDX-SnippetEnd
		} else if (blockType == JOURNAL_COMMIT_BLOCK)
			nextCommitID++;
		else if (blockType != JOURNAL_REVOKE_BLOCK) {
			WARN("Journal::_RecoverPassReplay(): Found an unrecognized block\n");
			break;
		} // If blockType == JOURNAL_REVOKE_BLOCK we just skip it

		nextBlock = _WrapAroundLog(nextBlock + 1);

		status = MapBlock(nextBlock, nextBlockPos);
		if (status != B_OK)
			return status;

		header = (JournalHeader*)cached.SetTo(nextBlockPos);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (header == NULL)
			return B_IO_ERROR;
		// SPDX-SnippetEnd
	}

	if (nextCommitID != lastCommitID) {
		// Possibly because of some sort of IO error
		return B_ERROR;
	}

	TRACE("Journal recovery pass replay: Replayed blocks: %u\n", count);

	return B_OK;
}


status_t
Journal::_FlushLog(bool canWait, bool flushBlocks)
{
	TRACE("Journal::_FlushLog()\n");
	status_t status = canWait ? recursive_lock_lock(&fLock)
		: recursive_lock_trylock(&fLock);

	TRACE("Journal::_FlushLog(): Acquired fLock, recursion: %" B_PRId32 "\n",
		recursive_lock_get_recursion(&fLock));
	if (status != B_OK)
		return status;

	if (recursive_lock_get_recursion(&fLock) > 1) {
		// Called from inside a transaction
		recursive_lock_unlock(&fLock);
		TRACE("Journal::_FlushLog(): Called from a transaction. Leaving...\n");
		return B_OK;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fFilesystemVolume->HasFailed()) {
		recursive_lock_unlock(&fLock);
		return B_IO_ERROR;
	}

	// When only the main part of a transaction fits, the rest becomes a
	// transaction of its own, which has to be written as well.
	for (int32 part = 0; part < 2; part++) {
		if (fUnwrittenTransactions == 0 || _FullTransactionSize() == 0)
			break;

		status = _WriteTransactionToLog();
		if (status < B_OK) {
			ERROR("Failed flushing transaction: %s\n", strerror(status));
			recursive_lock_unlock(&fLock);
			return status;
		}
	}
	// SPDX-SnippetEnd

	TRACE("Journal::_FlushLog(): Attempting to flush journal volume at %p\n",
		fJournalVolume);

	// TODO: Not sure this is correct. Need to review...
	// NOTE: Not correct. Causes double lock of a block cache mutex
	// TODO: Need some other way to synchronize the journal...
	/*status = fJournalVolume->FlushDevice();
	if (status != B_OK)
		return status;*/

	TRACE("Journal::_FlushLog(): Flushed journal volume\n");

	if (flushBlocks) {
		TRACE("Journal::_FlushLog(): Attempting to flush file system volume "
			"at %p\n", fFilesystemVolume);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// block_cache_sync() leaves out a block that is being written right
		// now. This one waits for it. No transaction is open here, except an
		// empty one.
		status = cache_sync_transaction(fFilesystemBlockCache, INT32_MAX);
		if (status == B_OK)
			status = fFilesystemVolume->FlushDevice();
		if (status == B_OK)
			status = _MoveLogStart(true);
		// SPDX-SnippetEnd
	}

	TRACE("Journal::_FlushLog(): Finished. Releasing lock\n");

	recursive_lock_unlock(&fLock);

	TRACE("Journal::_FlushLog(): Done, final status: %s\n", strerror(status));
	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The start of the log moves behind the entries whose blocks are all in their
	place, so that their part of the log can be used again. With \a markClean it
	is marked as clean, when that goes for all entries: the caller has written
	all transactions and all blocks. The next transaction that is written to the
	log starts it again.
	The caller holds fLock. The block cache only calls _TransactionWritten(),
	which leaves this to the log flusher, and to whoever needs it earlier.
*/
status_t
Journal::_MoveLogStart(bool markClean)
{
	atomic_set(&fEntriesFinished, 0);

	mutex_lock(&fLogEntriesLock);
	int32 count = 0;
	LogEntry* last = NULL;
	LogEntryList::Iterator iterator = fLogEntries.GetIterator();
	while (LogEntry* entry = iterator.Next()) {
		if (!entry->IsFinished())
			break;
		last = entry;
		count++;
	}
	if (last != fLogEntries.Last() || !fIsStarted)
		markClean = false;
	mutex_unlock(&fLogEntriesLock);

	if (fFilesystemVolume->HasFailed())
		return B_IO_ERROR;
	if (count == 0 && !markClean)
		return B_OK;

	// The log no longer has these blocks after this, so they have to be in their
	// place, and not only in the cache of the drive.
	status_t status = _FlushDriveCache();
	if (status != B_OK)
		return status;

	if (markClean) {
		// The next transaction gets an ID that is not in the log yet.
		fLogStart = 0;
		fFirstCommitID = fCurrentCommitID;
	} else {
		fLogStart = last->Start();
		fFirstCommitID = last->CommitID();
	}

	status = _SaveSuperBlock();
	if (status != B_OK) {
		// The disk still says that the log starts at the old position, so that
		// part of it must not be used again.
		fFilesystemVolume->Fail(status,
			"the superblock of the log could not be written");
		return status;
	}

	if (markClean) {
		fIsStarted = false;

		// The log is empty: FreeLogBlocks() is used before StartLog().
		fLogStart = fFirstLogBlock;
		fLogEnd = fFirstLogBlock;

		// The next transaction starts at the front again, over what the disk
		// may still see as the log.
		status = _FlushDriveCache();
	}

	// Only this function removes entries, and new ones go to the end.
	mutex_lock(&fLogEntriesLock);
	while (count-- > 0)
		delete fLogEntries.RemoveHead();
	mutex_unlock(&fLogEntriesLock);
	return status;
}


/*!	Writes the log when the current transaction is idle, and moves the start of
	the log when the block cache has written what is in an entry.
*/
/*static*/ status_t
Journal::_LogFlusher(void* _journal)
{
	Journal* journal = (Journal*)_journal;
	while (true) {
		status_t status = acquire_sem(journal->fLogFlusherSem);
		if (status == B_INTERRUPTED)
			continue;
		if (status != B_OK)
			break;

		if (atomic_get_and_set(&journal->fIdleFlushRequested, 0) != 0)
			journal->_FlushLog(false, false);
		if (atomic_get(&journal->fEntriesFinished) != 0) {
			RecursiveLocker locker(journal->fLock);
			journal->_MoveLogStart(false);
		}
	}
	return B_OK;
}


/*!	Volume::Mount() calls this for a volume that can be written to. */
status_t
Journal::StartLogFlusher()
{
	if (fLogFlusher >= 0)
		return B_OK;

	if (fLogFlusherSem < 0) {
		fLogFlusherSem = create_sem(0, "ext2 log flusher");
		if (fLogFlusherSem < 0)
			return fLogFlusherSem;
	}

	thread_id thread = spawn_kernel_thread(&Journal::_LogFlusher,
		"ext2 log flusher", B_NORMAL_PRIORITY, this);
	if (thread < 0)
		return thread;
	fLogFlusher = thread;
	resume_thread(thread);
	return B_OK;
}


/*!	It can wait for fLock, so the caller must not hold that. */
void
Journal::_StopLogFlusher()
{
	if (fLogFlusherSem >= 0) {
		delete_sem(fLogFlusherSem);
		fLogFlusherSem = -1;
	}
	if (fLogFlusher >= 0) {
		wait_for_thread(fLogFlusher, NULL);
		fLogFlusher = -1;
	}
}


/*!	Makes sure that the block cache does not call the journal anymore, also when
	blocks could not be written: the cache lives longer than the journal.
*/
void
Journal::_LetGoOfCache()
{
	if (fUnwrittenTransactions != 0) {
		// These changes could not be written to the log
		cache_abort_transaction(fFilesystemBlockCache, fTransactionID);
		fUnwrittenTransactions = 0;
		fHasSubTransaction = false;
	}

	mutex_lock(&fLogEntriesLock);
	LogEntryList::Iterator iterator = fLogEntries.GetIterator();
	while (LogEntry* entry = iterator.Next()) {
		cache_remove_transaction_listener(fFilesystemBlockCache,
			entry->TransactionID(), _TransactionWritten, entry);
	}
	mutex_unlock(&fLogEntriesLock);

	// There is no transaction with this ID: this only waits for the calls that
	// are already on their way.
	cache_sync_transaction(fFilesystemBlockCache, -1);

	while (LogEntry* entry = fLogEntries.RemoveHead())
		delete entry;
}
// SPDX-SnippetEnd


inline uint32
Journal::_WrapAroundLog(uint32 block)
{
	TRACE("Journal::_WrapAroundLog()\n");
	if (block >= fLogSize)
		return block - fLogSize + fFirstLogBlock;
	else
		return block;
}


size_t
Journal::_CurrentTransactionSize() const
{
	TRACE("Journal::_CurrentTransactionSize(): transaction %" B_PRIu32 "\n",
		fTransactionID);

	size_t count;

	if (fHasSubTransaction) {
		count = cache_blocks_in_sub_transaction(fFilesystemBlockCache,
			fTransactionID);

		TRACE("\tSub transaction size: %" B_PRIuSIZE "\n", count);
	} else {
		count =  cache_blocks_in_transaction(fFilesystemBlockCache,
			fTransactionID);

		TRACE("\tTransaction size: %" B_PRIuSIZE "\n", count);
	}

	return count;
}


size_t
Journal::_FullTransactionSize() const
{
	TRACE("Journal::_FullTransactionSize(): transaction %" B_PRIu32 "\n",
		fTransactionID);
	TRACE("\tFile sytem block cache: %p\n", fFilesystemBlockCache);

	size_t count = cache_blocks_in_transaction(fFilesystemBlockCache,
		 fTransactionID);

	TRACE("\tFull transaction size: %" B_PRIuSIZE "\n", count);

	return count;
}


size_t
Journal::_MainTransactionSize() const
{
	TRACE("Journal::_MainTransactionSize(): transaction %" B_PRIu32 "\n",
		fTransactionID);

	size_t count =  cache_blocks_in_main_transaction(fFilesystemBlockCache,
		fTransactionID);

	TRACE("\tMain transaction size: %" B_PRIuSIZE "\n", count);

	return count;
}


status_t
Journal::_TransactionDone(bool success)
{
	if (!success) {
		if (fHasSubTransaction) {
			TRACE("Journal::_TransactionDone(): transaction %" B_PRIu32
				" failed, aborting subtransaction\n", fTransactionID);
			cache_abort_sub_transaction(fFilesystemBlockCache, fTransactionID);
			// parent is unaffected
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			fHasSubTransaction = false;
			// SPDX-SnippetEnd
		} else {
			TRACE("Journal::_TransactionDone(): transaction %" B_PRIu32
				" failed, aborting\n", fTransactionID);
			cache_abort_transaction(fFilesystemBlockCache, fTransactionID);
			fUnwrittenTransactions = 0;
		}

		TRACE("Journal::_TransactionDone(): returning B_OK\n");
		return B_OK;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Nothing can be written anymore. The owner undoes its changes.
	if (fFilesystemVolume->HasFailed())
		return B_READ_ONLY_DEVICE;
	// SPDX-SnippetEnd

	// If possible, delay flushing the transaction
	uint32 size = _FullTransactionSize();
	TRACE("Journal::_TransactionDone(): full transaction size: %" B_PRIu32
		", max transaction size: %" B_PRIu32 ", free log blocks: %" B_PRIu32
		"\n", size, fMaxTransactionSize, FreeLogBlocks());
	if (fMaxTransactionSize > 0 && size < fMaxTransactionSize) {
		TRACE("Journal::_TransactionDone(): delaying flush of transaction "
			"%" B_PRIu32 "\n", fTransactionID);

		// Make sure the transaction fits in the log
		if (size < FreeLogBlocks())
			cache_sync_transaction(fFilesystemBlockCache, fTransactionID);

		fUnwrittenTransactions++;
		TRACE("Journal::_TransactionDone(): returning B_OK\n");
		return B_OK;
	}

	return _WriteTransactionToLog();
}


/*static*/ void
Journal::_TransactionWritten(int32 transactionID, int32 event, void* _logEntry)
{
	LogEntry* logEntry = (LogEntry*)_logEntry;

	TRACE("Journal::_TransactionWritten(): Transaction %" B_PRIu32
		" checkpointed\n", transactionID);

	Journal* journal = logEntry->GetJournal();

	TRACE("Journal::_TransactionWritten(): log entry: %p, journal: %p\n",
		logEntry, journal);
	TRACE("Journal::_TransactionWritten(): log entries: %p\n",
		&journal->fLogEntries);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The block cache has its lock for all volumes now. A slow drive would stop
	// every volume here, and an image file on another ext2 disk would wait for
	// itself, so the log flusher does the work: see _MoveLogStart().
	mutex_lock(&journal->fLogEntriesLock);
	logEntry->SetFinished();
	mutex_unlock(&journal->fLogEntriesLock);
		// (from here on the entry can be deleted)

	if (atomic_get_and_set(&journal->fEntriesFinished, 1) == 0) {
		release_sem_etc(journal->fLogFlusherSem, 1, B_DO_NOT_RESCHEDULE);
	}
	// SPDX-SnippetEnd
}


/*static*/ void
Journal::_TransactionIdle(int32 transactionID, int32 event, void* _journal)
{
	Journal* journal = (Journal*)_journal;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// not in this thread, as in _TransactionWritten()
	atomic_set(&journal->fIdleFlushRequested, 1);
	release_sem_etc(journal->fLogFlusherSem, 1, B_DO_NOT_RESCHEDULE);
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Takes the blocks that a transaction freed from the log. */
status_t
Journal::_ScanRevokeBlock(const JournalHeader* header, uint32 commitID)
{
	const size_t end = fBlockSize
		- (fChecksumEnabled ? sizeof(JournalBlockTail) : 0);
	const size_t size = fFeature64bits ? sizeof(uint64) : sizeof(uint32);
	const size_t used = ((const JournalRevokeHeader*)header)->NumBytes();
		// with the header
	if (used < sizeof(JournalRevokeHeader) || used > end
		|| (fChecksumEnabled && !_Checksum((uint8*)header, false)))
		return B_BAD_DATA;

	const uint8* data = (const uint8*)header;
	for (size_t offset = sizeof(JournalRevokeHeader); offset + size <= used;
			offset += size) {
		uint32 number[2] = {};
		memcpy(number, data + offset, size);
		if (fFeature64bits && number[0] != 0)
			return B_UNSUPPORTED;
		status_t status = fRevokeManager->Insert(
			B_BENDIAN_TO_HOST_INT32(number[fFeature64bits ? 1 : 0]), commitID);
		if (status != B_OK)
			return status;
	}

	return B_OK;
}


/*!	Writes a block from the log to its place. It goes through the block cache:
	that has some blocks already, to find the log, and would keep the old ones.
*/
status_t
Journal::_ReplayBlock(const LogTag& tag, uint8* data)
{
	if (tag.block >= (uint64)fFilesystemVolume->NumBlocks()) {
		// Linux made the volume larger. Mount() stops after this, as the block
		// cache has the old size.
		const uint32 magic = B_HOST_TO_BENDIAN_INT32(JOURNAL_MAGIC);
		if ((tag.flags & JOURNAL_FLAG_ESCAPED) != 0)
			memcpy(data, &magic, sizeof(magic));
		return write_pos(fFilesystemVolume->Device(), tag.block * fBlockSize,
			data, fBlockSize) == (ssize_t)fBlockSize ? B_OK : B_IO_ERROR;
	}

	void* block = block_cache_get_empty(fFilesystemBlockCache, tag.block, -1);
	if (block == NULL)
		return B_IO_ERROR;

	memcpy(block, data, fBlockSize);
	if ((tag.flags & JOURNAL_FLAG_ESCAPED) != 0) {
		const uint32 magic = B_HOST_TO_BENDIAN_INT32(JOURNAL_MAGIC);
		memcpy(block, &magic, sizeof(magic));
	}
	block_cache_put(fFilesystemBlockCache, tag.block);
	return B_OK;
}
// SPDX-SnippetEnd
