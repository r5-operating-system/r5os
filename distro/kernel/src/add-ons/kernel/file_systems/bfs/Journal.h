/*
 * Copyright 2001-2012, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */
#ifndef JOURNAL_H
#define JOURNAL_H


#include "system_dependencies.h"

#include "Volume.h"
#include "Utility.h"


struct run_array;
class Inode;
class LogEntry;
typedef DoublyLinkedList<LogEntry> LogEntryList;


class Journal {
public:
							Journal(Volume* volume);
							~Journal();

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		Stop();
			// SPDX-SnippetEnd
			status_t		InitCheck();

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			status_t		Lock(Transaction* owner,
								bool separateSubTransactions,
								bool canWait = true);
			status_t		Unlock(Transaction* owner, bool success);
			void			WaitForLock();
			void			AssertLocked() { ASSERT_LOCKED_RECURSIVE(&fLock); }
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		AbortStatus()
								{ return atomic_get(&fAbortStatus); }
			void			Abort(status_t status, const char* reason);
			// SPDX-SnippetEnd

			status_t		ReplayLog();

			size_t			CurrentTransactionSize() const;
			bool			CurrentTransactionTooLarge() const;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			const Transaction*	CurrentTransaction() const
								{ return fOwner; }
			// SPDX-SnippetEnd

			status_t		FlushLogAndBlocks();
			status_t		FlushLogAndLockJournal();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		FlushLogForInode(Inode* inode);
			status_t		WriteOutFreedBlocks();
			int64			PassedLogEntry()
								{ return atomic_get64(&fPassedLogEntry); }
			// SPDX-SnippetEnd

			Volume*			GetVolume() const { return fVolume; }
			int32			TransactionID() const { return fTransactionID; }

	inline	uint32			FreeLogBlocks() const;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		EmptyLog();
			void			SetMovedFolder(block_run* run, block_run newRun);
			// SPDX-SnippetEnd
			status_t		MoveLog(block_run newLog);

#ifdef BFS_DEBUGGER_COMMANDS
			void			Dump();
#endif

private:
			bool			_HasSubTransaction() const
								{ return fHasSubtransaction; }

			status_t		_FlushLog(bool canWait, bool flushBlocks,
								bool alreadyLocked = false);
			uint32			_TransactionSize() const;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		_WriteTransactionToLog(bool split = false);
			// SPDX-SnippetEnd
			status_t		_CheckRunArray(const run_array* array);
			status_t		_ReplayRunArray(int32* start);
			status_t		_TransactionDone(bool success);

	static	void			_TransactionWritten(int32 transactionID,
								int32 event, void* _logEntry);
	static	void			_TransactionIdle(int32 transactionID, int32 event,
								void* _journal);
	static	status_t		_LogFlusher(void* _journal);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			void			_SetUnwrittenTransactions(int32 count);
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		_WriteLog(uint32 start, const iovec* vecs,
								int32 count);
			status_t		_EndTransaction(bool detached,
								LogEntry* logEntry);
			status_t		_MakeSpaceInLog(uint32 length);
			void			_LetGoOfCache();
			status_t		_FlushDriveCache();
			status_t		_MoveLogStart();
			void			_SetEmptyLogPosition(off_t position);
	inline	uint32			_FreeLogBlocks(off_t logStart) const;
			// SPDX-SnippetEnd

private:
			Volume*			fVolume;
			recursive_lock	fLock;
			Transaction*	fOwner;
			uint32			fLogSize;
			uint32			fMaxTransactionSize;
			uint32			fUsed;
			int32			fUnwrittenTransactions;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			bigtime_t		fUnwrittenSince;
				// when the oldest of them was done, 0 without any
			int32			fIdleFlushRequested;
			// SPDX-SnippetEnd
			mutex			fEntriesLock;
			LogEntryList	fEntries;
			bigtime_t		fTimestamp;
			int32			fTransactionID;
			bool			fHasSubtransaction;
			bool			fSeparateSubTransactions;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			int32			fAbortStatus;
				// why the journal was aborted, B_OK as long as it works
			bool			fIsStopped;

			// The log start in the superblock moves in three steps: in memory,
			// written (Volume::LogStart()), and out of the cache of the drive.
			// These are the numbers of the last log entry that it passed in the
			// second and third step. All are guarded by fEntriesLock.
			int64			fLastLogEntry;
				// the newest one
			int64			fWrittenPassedLogEntry;
			int64			fPassedLogEntry;
			// These are taken in this order, after fLock and before
			// fEntriesLock, and held while the drive is busy.
			mutex			fLogStartLock;
				// for _MoveLogStart()
			mutex			fFlushLock;
				// for _FlushDriveCache()

			// Volume::LogStart() is what was written to the superblock last,
			// this is what has surely left the cache of the drive. Guarded by
			// fEntriesLock.
			off_t			fFlushedLogStart;
			int32			fEntriesFinished;
				// not 0 when _MoveLogStart() has something to do

			block_run*		fMovedFolder = NULL;
				// a place in the superblock for SetMovedFolder()
			block_run		fMovedFolderRun;
			// SPDX-SnippetEnd

			thread_id		fLogFlusher;
			sem_id			fLogFlusherSem;
};


inline uint32
Journal::FreeLogBlocks() const
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return _FreeLogBlocks(fVolume->LogStart());
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
inline uint32
Journal::_FreeLogBlocks(off_t logStart) const
{
	return logStart <= fVolume->LogEnd()
		? fLogSize - fVolume->LogEnd() + logStart
		: logStart - fVolume->LogEnd();
}
// SPDX-SnippetEnd


class TransactionListener
	: public DoublyLinkedListLinkImpl<TransactionListener> {
public:
								TransactionListener();
	virtual						~TransactionListener();

	virtual void				TransactionDone(bool success) = 0;
	virtual void				RemovedFromTransaction() = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	virtual void				ReleaseForPageWriter() {}
	virtual void				RegainFromPageWriter() {}
	// SPDX-SnippetEnd
};

typedef DoublyLinkedList<TransactionListener> TransactionListeners;


class Transaction {
public:
	Transaction(Volume* volume, off_t refBlock)
		:
		fJournal(NULL),
		fParent(NULL)
	{
		Start(volume, refBlock);
	}

	Transaction(Volume* volume, block_run refRun)
		:
		fJournal(NULL),
		fParent(NULL)
	{
		Start(volume, volume->ToBlock(refRun));
	}

	Transaction()
		:
		fJournal(NULL),
		fParent(NULL)
	{
	}

	~Transaction()
	{
		if (fJournal != NULL)
			fJournal->Unlock(this, false);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	status_t Start(Volume* volume, off_t refBlock, bool canWait = true);
	// SPDX-SnippetEnd
	bool IsStarted() const { return fJournal != NULL; }

	status_t Done()
	{
		status_t status = B_OK;
		if (fJournal != NULL) {
			status = fJournal->Unlock(this, true);
			if (status == B_OK)
				fJournal = NULL;
		}
		return status;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	/*!	Takes back what was changed, and ends the transaction. */
	void Abort()
	{
		if (fJournal != NULL)
			fJournal->Unlock(this, false);
		fJournal = NULL;
	}
	// SPDX-SnippetEnd

	bool HasParent() const
	{
		return fParent != NULL;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	/*!	Whether Abort() takes back what was changed with this one, and nothing
		else. One that is started within another one is often only a part of
		it. While the listeners are told it is not, also when it has a parent.
	*/
	bool IsSeparate() const
	{
		return fJournal != NULL && fJournal->CurrentTransaction() == this;
	}
	// SPDX-SnippetEnd

	bool IsTooLarge() const
	{
		return fJournal->CurrentTransactionTooLarge();
	}

	status_t WriteBlocks(off_t blockNumber, const uint8* buffer,
		size_t numBlocks = 1)
	{
		if (fJournal == NULL)
			return B_NO_INIT;

		void* cache = GetVolume()->BlockCache();
		size_t blockSize = GetVolume()->BlockSize();

		for (size_t i = 0; i < numBlocks; i++) {
			void* block = block_cache_get_empty(cache, blockNumber + i,
				ID());
			if (block == NULL)
				return B_ERROR;

			memcpy(block, buffer, blockSize);
			buffer += blockSize;

			block_cache_put(cache, blockNumber + i);
		}

		return B_OK;
	}

	Volume* GetVolume() const
		{ return fJournal != NULL ? fJournal->GetVolume() : NULL; }
	int32 ID() const
		{ return fJournal->TransactionID(); }

	void AddListener(TransactionListener* listener);
	void RemoveListener(TransactionListener* listener);

	void NotifyListeners(bool success);
	void MoveListenersTo(Transaction* transaction);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	void ReleaseForPageWriter();
	void RegainFromPageWriter();
	// SPDX-SnippetEnd

	void SetParent(Transaction* parent)
		{ fParent = parent; }
	Transaction* Parent() const
		{ return fParent; }

private:
	Transaction(const Transaction& other);
	Transaction& operator=(const Transaction& other);
		// no implementation

	Journal*				fJournal;
	TransactionListeners	fListeners;
	Transaction*			fParent;
};


#ifdef BFS_DEBUGGER_COMMANDS
int dump_journal(int argc, char** argv);
#endif


#endif	// JOURNAL_H
