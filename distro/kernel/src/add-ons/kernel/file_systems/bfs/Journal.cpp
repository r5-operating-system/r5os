/*
 * Copyright 2001-2026, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */


//! Transaction and logging


#include <StackOrHeapArray.h>

#include "Journal.h"

#include "Debug.h"
#include "Inode.h"


struct run_array {
	int32		count;
	int32		max_runs;
	block_run	runs[0];

	void Init(int32 blockSize);
	void Insert(block_run& run);

	int32 CountRuns() const { return BFS_ENDIAN_TO_HOST_INT32(count); }
	int32 MaxRuns() const { return BFS_ENDIAN_TO_HOST_INT32(max_runs) - 1; }
		// that -1 accounts for an off-by-one error in Be's BFS implementation
	const block_run& RunAt(int32 i) const { return runs[i]; }

	static int32 MaxRuns(int32 blockSize);

private:
	static int _Compare(block_run& a, block_run& b);
	int32 _FindInsertionIndex(block_run& run);
};

class RunArrays {
public:
							RunArrays(Journal* journal);
							~RunArrays();

			status_t		Insert(off_t blockNumber);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t		Insert(off_t blockNumber, const void* data);
			// SPDX-SnippetEnd

			run_array*		ArrayAt(int32 i) { return fArrays.Array()[i]; }
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			const void**	DataAt(int32 i) { return fData.Array()[i]; }
				// what goes to the log for each run of the array
			// SPDX-SnippetEnd
			int32			CountArrays() const { return fArrays.CountItems(); }

			uint32			CountBlocks() const { return fBlockCount; }
			uint32			LogEntryLength() const
								{ return CountBlocks() + CountArrays(); }

			int32			MaxArrayLength();

private:
			status_t		_AddArray();
			bool			_ContainsRun(block_run& run);
			bool			_AddRun(block_run& run);

			Journal*		fJournal;
			uint32			fBlockCount;
			Stack<run_array*> fArrays;
			run_array*		fLastArray;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			Stack<const void**> fData;
			// SPDX-SnippetEnd
};

class LogEntry : public DoublyLinkedListLinkImpl<LogEntry> {
public:
							LogEntry(Journal* journal, uint32 logStart,
								uint32 length);
							~LogEntry();

			uint32			Start() const { return fStart; }
			uint32			Length() const { return fLength; }

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void			SetTransactionID(int32 id) { fTransactionID = id; }
			int32			TransactionID() const { return fTransactionID; }
			void			SetNumber(int64 number) { fNumber = number; }
			int64			Number() const { return fNumber; }

			// All its blocks are written. Guarded by fEntriesLock.
			void			SetFinished() { fFinished = true; }
			bool			IsFinished() const { return fFinished; }
			// SPDX-SnippetEnd

			Journal*		GetJournal() { return fJournal; }

private:
			Journal*		fJournal;
			uint32			fStart;
			uint32			fLength;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			int32			fTransactionID;
			int64			fNumber;
			bool			fFinished;
			// SPDX-SnippetEnd
};


#if BFS_TRACING && !defined(FS_SHELL) && !defined(_BOOT_MODE)
namespace BFSJournalTracing {

class LogEntry : public AbstractTraceEntry {
public:
	LogEntry(::LogEntry* entry, off_t logPosition, bool started)
		:
		fEntry(entry),
#ifdef BFS_DEBUGGER_COMMANDS
		fTransactionID(entry->TransactionID()),
#endif
		fStart(entry->Start()),
		fLength(entry->Length()),
		fLogPosition(logPosition),
		fStarted(started)
	{
		Initialized();
	}

	virtual void AddDump(TraceOutput& out)
	{
#ifdef BFS_DEBUGGER_COMMANDS
		out.Print("bfs:j:%s entry %p id %ld, start %lu, length %lu, log %s "
			"%lu\n", fStarted ? "Started" : "Written", fEntry,
			fTransactionID, fStart, fLength,
			fStarted ? "end" : "start", fLogPosition);
#else
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2027 R5 Operating System Contributors
		out.Print("bfs:j:%s entry %p start %" B_PRIu32 ", length %" B_PRIu32 ", log %s %"
			B_PRIu32 "\n", fStarted ? "Started" : "Written", fEntry, fStart, fLength,
			fStarted ? "end" : "start", fLogPosition);
		// SPDX-SnippetEnd
#endif
	}

private:
	::LogEntry*	fEntry;
#ifdef BFS_DEBUGGER_COMMANDS
	int32		fTransactionID;
#endif
	uint32		fStart;
	uint32		fLength;
	uint32		fLogPosition;
	bool		fStarted;
};

}	// namespace BFSJournalTracing

#	define T(x) new(std::nothrow) BFSJournalTracing::x;
#else
#	define T(x) ;
#endif


//	#pragma mark -


static void
add_to_iovec(iovec* vecs, int32& index, int32 max, const void* address,
	size_t size)
{
	if (index > 0 && (addr_t)vecs[index - 1].iov_base
			+ vecs[index - 1].iov_len == (addr_t)address) {
		// the iovec can be combined with the previous one
		vecs[index - 1].iov_len += size;
		return;
	}

	if (index == max)
		panic("no more space for iovecs!");

	// we need to start a new iovec
	vecs[index].iov_base = const_cast<void*>(address);
	vecs[index].iov_len = size;
	index++;
}


//	#pragma mark - LogEntry


LogEntry::LogEntry(Journal* journal, uint32 start, uint32 length)
	:
	fJournal(journal),
	fStart(start),
	fLength(length)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fTransactionID = -1;
	fFinished = false;
	// SPDX-SnippetEnd
}


LogEntry::~LogEntry()
{
}


//	#pragma mark - run_array


/*!	The run_array's size equals the block size of the BFS volume, so we
	cannot use a (non-overridden) new.
	This makes a freshly allocated run_array ready to run.
*/
void
run_array::Init(int32 blockSize)
{
	memset(this, 0, blockSize);
	count = 0;
	max_runs = HOST_ENDIAN_TO_BFS_INT32(MaxRuns(blockSize));
}


/*!	Inserts the block_run into the array. You will have to make sure the
	array is large enough to contain the entry before calling this function.
*/
void
run_array::Insert(block_run& run)
{
	int32 index = _FindInsertionIndex(run);
	if (index == -1) {
		// add to the end
		runs[CountRuns()] = run;
	} else {
		// insert at index
		memmove(&runs[index + 1], &runs[index],
			(CountRuns() - index) * sizeof(off_t));
		runs[index] = run;
	}

	count = HOST_ENDIAN_TO_BFS_INT32(CountRuns() + 1);
}


/*static*/ int32
run_array::MaxRuns(int32 blockSize)
{
	// For whatever reason, BFS restricts the maximum array size
	uint32 maxCount = (blockSize - sizeof(run_array)) / sizeof(block_run);
	if (maxCount < 128)
		return maxCount;

	return 127;
}


/*static*/ int
run_array::_Compare(block_run& a, block_run& b)
{
	int cmp = a.AllocationGroup() - b.AllocationGroup();
	if (cmp == 0)
		return a.Start() - b.Start();

	return cmp;
}


int32
run_array::_FindInsertionIndex(block_run& run)
{
	int32 min = 0, max = CountRuns() - 1;
	int32 i = 0;
	if (max >= 8) {
		while (min <= max) {
			i = (min + max) / 2;

			int cmp = _Compare(runs[i], run);
			if (cmp < 0)
				min = i + 1;
			else if (cmp > 0)
				max = i - 1;
			else
				return -1;
		}

		if (_Compare(runs[i], run) < 0)
			i++;
	} else {
		for (; i <= max; i++) {
			if (_Compare(runs[i], run) > 0)
				break;
		}
		if (i == count)
			return -1;
	}

	return i;
}


//	#pragma mark - RunArrays


RunArrays::RunArrays(Journal* journal)
	:
	fJournal(journal),
	fBlockCount(0),
	fArrays(),
	fLastArray(NULL)
{
}


RunArrays::~RunArrays()
{
	run_array* array;
	while (fArrays.Pop(&array))
		free(array);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const void** data;
	while (fData.Pop(&data))
		free(data);
	// SPDX-SnippetEnd
}


bool
RunArrays::_ContainsRun(block_run& run)
{
	for (int32 i = 0; i < CountArrays(); i++) {
		run_array* array = ArrayAt(i);

		for (int32 j = 0; j < array->CountRuns(); j++) {
			block_run& arrayRun = array->runs[j];
			if (run.AllocationGroup() != arrayRun.AllocationGroup())
				continue;

			if (run.Start() >= arrayRun.Start()
				&& run.Start() + run.Length()
					<= arrayRun.Start() + arrayRun.Length())
				return true;
		}
	}

	return false;
}


/*!	Adds the specified block_run into the array.
	Note: it doesn't support overlapping - it must only be used
	with block_runs of length 1!
*/
bool
RunArrays::_AddRun(block_run& run)
{
	ASSERT(run.length == 1);

	// Be's BFS log replay routine can only deal with block_runs of size 1
	// A pity, isn't it? Too sad we have to be compatible.

	if (fLastArray == NULL || fLastArray->CountRuns() == fLastArray->MaxRuns())
		return false;

	fLastArray->Insert(run);
	fBlockCount++;
	return true;
}


status_t
RunArrays::_AddArray()
{
	int32 blockSize = fJournal->GetVolume()->BlockSize();

	run_array* array = (run_array*)malloc(blockSize);
	if (array == NULL)
		return B_NO_MEMORY;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const void** data = (const void**)malloc(
		run_array::MaxRuns(blockSize) * sizeof(void*));
	if (data == NULL || fData.Push(data) != B_OK) {
		free(data);
		free(array);
		return B_NO_MEMORY;
	}
	if (fArrays.Push(array) != B_OK) {
		// (the destructor frees data)
		free(array);
		return B_NO_MEMORY;
	}
	// SPDX-SnippetEnd

	array->Init(blockSize);
	fLastArray = array;
	return B_OK;
}


status_t
RunArrays::Insert(off_t blockNumber)
{
	Volume* volume = fJournal->GetVolume();
	block_run run = volume->ToBlockRun(blockNumber);

	if (fLastArray != NULL) {
		// check if the block is already in the array
		if (_ContainsRun(run))
			return B_OK;
	}

	// insert block into array

	if (!_AddRun(run)) {
		// array is full
		if (_AddArray() != B_OK || !_AddRun(run))
			return B_NO_MEMORY;
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Adds a block to the log entry. \a data is what the log gets for it: it must
	stay valid as long as this object is used.
*/
status_t
RunArrays::Insert(off_t blockNumber, const void* data)
{
	const uint32 blocks = CountBlocks();
	status_t status = Insert(blockNumber);
	if (status != B_OK || CountBlocks() == blocks)
		return status;

	// The runs of an array are sorted, and their data is in the same order.
	block_run run = fJournal->GetVolume()->ToBlockRun(blockNumber);
	int32 index = 0;
	while (!(fLastArray->RunAt(index) == run))
		index++;

	const void** lastData = DataAt(CountArrays() - 1);
	memmove(&lastData[index + 1], &lastData[index],
		(fLastArray->CountRuns() - 1 - index) * sizeof(void*));
	lastData[index] = data;
	return B_OK;
}
// SPDX-SnippetEnd


int32
RunArrays::MaxArrayLength()
{
	int32 max = 0;
	for (int32 i = 0; i < CountArrays(); i++) {
		if (ArrayAt(i)->CountRuns() > max)
			max = ArrayAt(i)->CountRuns();
	}

	return max;
}


//	#pragma mark - Journal


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
/*!	How long finished transactions may stay in memory only. The log is
	otherwise written when the batch of them gets large, or when no block was
	changed for two seconds (TRANSACTION_IDLE); a volume that sees a small
	change every second or so (a log file, a download) would keep everything
	done on it meanwhile out of the log for hours.
*/
static const bigtime_t kMaxUnwrittenTime = 5000000;
// SPDX-SnippetEnd


Journal::Journal(Volume* volume)
	:
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	fVolume(volume),
	fOwner(NULL),
	fLogSize(volume->Log().Length()),
	fMaxTransactionSize(fLogSize / 2 - 5),
	fUsed(0),
	fUnwrittenTransactions(0),
	fUnwrittenSince(0),
	fIdleFlushRequested(0),
	fHasSubtransaction(false),
	fSeparateSubTransactions(false)
	// SPDX-SnippetEnd
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fAbortStatus = B_OK;
	fLastLogEntry = 0;
	fWrittenPassedLogEntry = 0;
	fPassedLogEntry = 0;
	fIsStopped = false;
	fEntriesFinished = 0;
	fFlushedLogStart = volume->LogStart();
	mutex_init(&fLogStartLock, "bfs log start");
	mutex_init(&fFlushLock, "bfs drive flush");
	// SPDX-SnippetEnd

	recursive_lock_init(&fLock, "bfs journal");
	mutex_init(&fEntriesLock, "bfs journal entries");

	fLogFlusherSem = create_sem(0, "bfs log flusher");
	fLogFlusher = spawn_kernel_thread(&Journal::_LogFlusher, "bfs log flusher",
		B_NORMAL_PRIORITY, this);
	if (fLogFlusher > 0)
		resume_thread(fLogFlusher);
}


Journal::~Journal()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	Stop();

	recursive_lock_destroy(&fLock);
	mutex_destroy(&fEntriesLock);
	mutex_destroy(&fLogStartLock);
	mutex_destroy(&fFlushLock);
	// SPDX-SnippetEnd
}


status_t
Journal::InitCheck()
{
	return B_OK;
}


/*!	\brief Does a very basic consistency check of the run array.
	It will check the maximum run count as well as if all of the runs fall
	within a the volume.
*/
status_t
Journal::_CheckRunArray(const run_array* array)
{
	int32 maxRuns = run_array::MaxRuns(fVolume->BlockSize()) - 1;
		// the -1 works around an off-by-one bug in Be's BFS implementation,
		// same as in run_array::MaxRuns()
	if (array->MaxRuns() != maxRuns
		|| array->CountRuns() > maxRuns
		|| array->CountRuns() <= 0) {
		dprintf("run count: %d, array max: %d, max runs: %d\n",
			(int)array->CountRuns(), (int)array->MaxRuns(), (int)maxRuns);
		FATAL(("Log entry has broken header!\n"));
		return B_ERROR;
	}

	for (int32 i = 0; i < array->CountRuns(); i++) {
		if (fVolume->ValidateBlockRun(array->RunAt(i)) != B_OK)
			return B_ERROR;
	}

	PRINT(("Log entry has %" B_PRId32 " entries\n", array->CountRuns()));
	return B_OK;
}


/*!	Replays an entry in the log.
	\a _start points to the entry in the log, and will be bumped to the next
	one if replaying succeeded.
*/
status_t
Journal::_ReplayRunArray(int32* _start)
{
	PRINT(("ReplayRunArray(start = %" B_PRId32 ")\n", *_start));

	off_t logOffset = fVolume->ToBlock(fVolume->Log());
	off_t firstBlockNumber = *_start % fLogSize;

	CachedBlock cachedArray(fVolume);

	status_t status = cachedArray.SetTo(logOffset + firstBlockNumber);
	if (status != B_OK)
		return status;

	const run_array* array = (const run_array*)cachedArray.Block();
	if (_CheckRunArray(array) < B_OK)
		return B_BAD_DATA;

	// First pass: check integrity of the blocks in the run array

	CachedBlock cached(fVolume);

	firstBlockNumber = (firstBlockNumber + 1) % fLogSize;
	off_t blockNumber = firstBlockNumber;
	int32 blockSize = fVolume->BlockSize();

	for (int32 index = 0; index < array->CountRuns(); index++) {
		const block_run& run = array->RunAt(index);

		off_t offset = fVolume->ToOffset(run);
		for (int32 i = 0; i < run.Length(); i++) {
			status = cached.SetTo(logOffset + blockNumber);
			if (status != B_OK)
				RETURN_ERROR(status);

			// TODO: eventually check other well known offsets, like the
			// root and index dirs
			if (offset == 0) {
				// This log entry writes over the superblock - check if
				// it's valid!
				if (Volume::CheckSuperBlock(cached.Block()) != B_OK) {
					FATAL(("Log contains invalid superblock!\n"));
					RETURN_ERROR(B_BAD_DATA);
				}
			}

			blockNumber = (blockNumber + 1) % fLogSize;
			offset += blockSize;
		}
	}

	// Second pass: write back its blocks

	blockNumber = firstBlockNumber;
	int32 count = 1;

	for (int32 index = 0; index < array->CountRuns(); index++) {
		const block_run& run = array->RunAt(index);
		INFORM(("replay block run %u:%u:%u in log at %" B_PRIdOFF "!\n",
			(int)run.AllocationGroup(), run.Start(), run.Length(), blockNumber));

		off_t offset = fVolume->ToOffset(run);
		for (int32 i = 0; i < run.Length(); i++) {
			status = cached.SetTo(logOffset + blockNumber);
			if (status != B_OK)
				RETURN_ERROR(status);

			ssize_t written = write_pos(fVolume->Device(), offset,
				cached.Block(), blockSize);
			if (written != blockSize)
				RETURN_ERROR(B_IO_ERROR);

			blockNumber = (blockNumber + 1) % fLogSize;
			offset += blockSize;
			count++;
		}
	}

	*_start += count;
	return B_OK;
}


/*!	Replays all log entries - this will put the disk into a
	consistent and clean state, if it was not correctly unmounted
	before.
	This method is called by Journal::InitCheck() if the log start
	and end pointer don't match.
*/
status_t
Journal::ReplayLog()
{
	// TODO: this logic won't work whenever the size of the pending transaction
	//	equals the size of the log (happens with the original BFS only)
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer
	// SPDX-License-Identifier: MIT
	// Older versions could store a log end equal to the log size (when an
	// entry ended exactly at the end of the log), so compare positions
	// modulo the log size.
	if (fLogSize == 0) {
		// Only a damaged or crafted disk has a log of zero blocks; it can
		// neither be replayed nor written. Volume::Mount() then mounts the
		// volume read-only.
		return B_BAD_DATA;
	}
	int32 logEnd = fVolume->LogEnd() % fLogSize;
	if ((int32)(fVolume->LogStart() % fLogSize) == logEnd)
		return B_OK;
	// SPDX-SnippetEnd

	INFORM(("Replay log, disk was not correctly unmounted...\n"));

	if (fVolume->SuperBlock().flags != SUPER_BLOCK_DISK_DIRTY) {
		INFORM(("log_start and log_end differ, but disk is marked clean - "
			"trying to replay log...\n"));
	}

	if (fVolume->IsReadOnly())
		return B_READ_ONLY_DEVICE;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer
	// SPDX-License-Identifier: MIT
	int32 start = fVolume->LogStart() % fLogSize;
	int32 lastStart = -1;
	while (true) {
		// stop if the log is completely flushed
		if (start == logEnd)
			break;

		if (start == lastStart) {
			// strange, flushing the log hasn't changed the log_start pointer
			return B_ERROR;
		}
		lastStart = start;

		status_t status = _ReplayRunArray(&start);
		if (status != B_OK) {
			FATAL(("replaying log entry from %d failed: %s\n", (int)start,
				strerror(status)));
			return B_ERROR;
		}
		start = start % fLogSize;
	}
	// SPDX-SnippetEnd

	PRINT(("replaying worked fine!\n"));
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The log is not needed anymore only when its blocks are in their place.
	status_t status = _FlushDriveCache();
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer
	// SPDX-License-Identifier: MIT
	fVolume->SuperBlock().log_start = HOST_ENDIAN_TO_BFS_INT64(logEnd);
	fVolume->SuperBlock().log_end = HOST_ENDIAN_TO_BFS_INT64(logEnd);
	fVolume->LogStart() = logEnd;
	fVolume->LogEnd() = logEnd;
	// SPDX-SnippetEnd
	fVolume->SuperBlock().flags = HOST_ENDIAN_TO_BFS_INT32(
		SUPER_BLOCK_DISK_CLEAN);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status = fVolume->WriteSuperBlock();
	if (status == B_OK)
		status = _FlushDriveCache();
	return status;
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Writes everything, and ends the log flusher. The journal can only be deleted
	after this. Returns the first error, unless the journal had stopped earlier:
	whoever had to know that has heard it already.
*/
status_t
Journal::Stop()
{
	if (fIsStopped)
		return B_OK;
	fIsStopped = true;

	const bool hadStopped = AbortStatus() != B_OK;

	// Stop the log flusher first: it may wait for the journal lock
	sem_id logFlusher = fLogFlusherSem;
	fLogFlusherSem = -1;
	delete_sem(logFlusher);
	wait_for_thread(fLogFlusher, NULL);

	status_t status = FlushLogAndBlocks();

	_LetGoOfCache();

	// The next mount takes it for granted that the log start it reads is on the
	// disk, and not only in the cache of the drive.
	status_t flushStatus = _FlushDriveCache();
	if (status == B_OK)
		status = flushStatus;
	return hadStopped ? B_OK : status;
}
// SPDX-SnippetEnd


size_t
Journal::CurrentTransactionSize() const
{
	if (_HasSubTransaction()) {
		return cache_blocks_in_sub_transaction(fVolume->BlockCache(),
			fTransactionID);
	}

	return cache_blocks_in_main_transaction(fVolume->BlockCache(),
		fTransactionID);
}


bool
Journal::CurrentTransactionTooLarge() const
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer
	// SPDX-License-Identifier: MIT
	return CurrentTransactionSize() >= fLogSize;
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Moves the start of the log behind the entries whose blocks are all written,
	and says so in the superblock. Must not be called by the block cache.

	The blocks must have left the cache of the drive before the superblock says
	that they are not in the log anymore. So this first looks which entries are
	finished, then flushes, and only then moves the start, over just those. An
	entry that finishes meanwhile is for the next round.
	What was the log before is only used again when the superblock has left the
	cache of the drive as well (see fFlushedLogStart).
*/
status_t
Journal::_MoveLogStart()
{
	MutexLocker locker(fLogStartLock);
	disk_super_block& superBlock = fVolume->SuperBlock();

	while (true) {
		atomic_set(&fEntriesFinished, 0);

		mutex_lock(&fEntriesLock);
		int32 count = 0;
		LogEntryList::Iterator iterator = fEntries.GetIterator();
		while (LogEntry* entry = iterator.Next()) {
			if (!entry->IsFinished())
				break;
			count++;
		}
		mutex_unlock(&fEntriesLock);

		// Nothing is written after an abort: the log on the disk stays as it is,
		// and is replayed on the next mount.
		if (count == 0 || AbortStatus() != B_OK)
			return AbortStatus();

		status_t status = _FlushDriveCache();
		if (status != B_OK)
			return status;

		// Only this function removes entries, and new ones go to the end.
		LogEntryList finished;
		mutex_lock(&fEntriesLock);
		while (count-- > 0) {
			LogEntry* entry = fEntries.RemoveHead();
			fUsed -= entry->Length();
			finished.Add(entry);
		}

		LogEntry* first = fEntries.First();
		off_t logStart = first != NULL
			? first->Start() % fLogSize : fVolume->LogEnd();
		const int64 passedEntry = first != NULL
			? first->Number() - 1 : fLastLogEntry;
		superBlock.log_start = HOST_ENDIAN_TO_BFS_INT64(logStart);
		if (superBlock.log_start == superBlock.log_end)
			superBlock.flags = HOST_ENDIAN_TO_BFS_INT32(SUPER_BLOCK_DISK_CLEAN);
		mutex_unlock(&fEntriesLock);

		while (LogEntry* entry = finished.RemoveHead()) {
			T(LogEntry(entry, logStart, false));
			delete entry;
		}

		status = fVolume->WriteSuperBlock();
		if (status != B_OK) {
			FATAL(("could not write back superblock: %s\n", strerror(status)));
			// The disk still says that the log starts at the old position, so
			// that part of it must not be used again.
			Abort(status, "the superblock could not be written");
			return status;
		}

		mutex_lock(&fEntriesLock);
		fVolume->LogStart() = logStart;
		fWrittenPassedLogEntry = passedEntry;
		mutex_unlock(&fEntriesLock);
	}
}
// SPDX-SnippetEnd


/*!	This is a callback function that is called by the cache, whenever
	all blocks of a transaction have been flushed to disk.
	This lets us keep track of completed transactions, and update
	the log start pointer as needed. Note, the transactions may not be
	completed in the order they were written.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The block cache holds a lock that it has for all volumes when it calls this.
// So this may not wait for a drive, least of all one that is a file on another
// BFS volume. The log flusher does the rest, or who waits for space in the log.
// SPDX-SnippetEnd
/*static*/ void
Journal::_TransactionWritten(int32 transactionID, int32 event, void* _logEntry)
{
	LogEntry* logEntry = (LogEntry*)_logEntry;

	PRINT(("Log entry %p has been finished, transaction ID = %" B_PRId32 "\n",
		logEntry, transactionID));

	Journal* journal = logEntry->GetJournal();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_lock(&journal->fEntriesLock);
	logEntry->SetFinished();
	mutex_unlock(&journal->fEntriesLock);
		// (from here on the entry can be deleted)

	if (atomic_get_and_set(&journal->fEntriesFinished, 1) == 0)
		release_sem_etc(journal->fLogFlusherSem, 1, B_DO_NOT_RESCHEDULE);
	// SPDX-SnippetEnd
}


/*!	Listens to TRANSACTION_IDLE events, and flushes the log when that happens */
/*static*/ void
Journal::_TransactionIdle(int32 transactionID, int32 event, void* _journal)
{
	// The current transaction seems to be idle - flush it. (We can't do this
	// in this thread, as flushing the log can produce new transaction events.)
	Journal* journal = (Journal*)_journal;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	atomic_set(&journal->fIdleFlushRequested, 1);
	// SPDX-SnippetEnd
	release_sem(journal->fLogFlusherSem);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Writes the log when the current transaction is idle, and when finished
	transactions have waited in memory for kMaxUnwrittenTime. Moves the start of
	the log when the block cache has written what is in an entry.
*/
/*static*/ status_t
Journal::_LogFlusher(void* _journal)
{
	Journal* journal = (Journal*)_journal;
	while (true) {
		sem_id sem = journal->fLogFlusherSem;
		if (sem < 0)
			break;

		// The time is read without the lock: it is only a hint, _FlushLog()
		// looks again with the lock held.
		bigtime_t since = atomic_get64(&journal->fUnwrittenSince);
		if (journal->AbortStatus() != B_OK) {
			// what is left will never be written, so there is no deadline
			since = 0;
		}
		status_t status;
		if (since == 0)
			status = acquire_sem(sem);
		else {
			status = acquire_sem_etc(sem, 1, B_ABSOLUTE_TIMEOUT,
				since + kMaxUnwrittenTime);
		}

		if (status == B_OK) {
			// The idle notice, or a new batch of transactions that needs
			// a deadline
			if (atomic_get_and_set(&journal->fIdleFlushRequested, 0) != 0)
				journal->_FlushLog(false, false);
			if (atomic_get(&journal->fEntriesFinished) != 0)
				journal->_MoveLogStart();
		} else if (status == B_TIMED_OUT) {
			since = atomic_get64(&journal->fUnwrittenSince);
			if (since != 0 && system_time() >= since + kMaxUnwrittenTime) {
				// Wait for the lock: a volume that is busy enough to never
				// get idle is the one that needs this.
				journal->_FlushLog(true, false);
			}
		} else if (status != B_INTERRUPTED)
			break;
	}
	return B_OK;
}


/*!	Sets the number of finished transactions that are not in the log yet,
	and when they started to wait. The journal must be locked.
*/
void
Journal::_SetUnwrittenTransactions(int32 count)
{
	bool wasEmpty = fUnwrittenTransactions == 0;
	fUnwrittenTransactions = count;

	if (count == 0)
		atomic_set64(&fUnwrittenSince, 0);
	else if (wasEmpty) {
		atomic_set64(&fUnwrittenSince, system_time());
		// let the log flusher start waiting for it
		release_sem_etc(fLogFlusherSem, 1, B_DO_NOT_RESCHEDULE);
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Writes blocks to the log. \a start is a block of the log. A write that ends
	early counts as failed.
*/
status_t
Journal::_WriteLog(uint32 start, const iovec* vecs, int32 count)
{
	size_t size = 0;
	for (int32 i = 0; i < count; i++)
		size += vecs[i].iov_len;

	off_t offset = (fVolume->ToBlock(fVolume->Log()) + start)
		<< fVolume->BlockShift();
	ssize_t written = writev_pos(fVolume->Device(), offset, vecs, count);
	if (written == (ssize_t)size)
		return B_OK;

	FATAL(("could not write log area: %ld of %lu bytes written at %" B_PRIdOFF
		"\n", (long)written, (unsigned long)size, offset));
	return B_IO_ERROR;
}


/*!	Ends the current transaction in the block cache, once it is in the log.
	\a logEntry is \c NULL if the transaction did not change anything.
*/
status_t
Journal::_EndTransaction(bool detached, LogEntry* logEntry)
{
	void* cache = fVolume->BlockCache();
	transaction_notification_hook hook
		= logEntry != NULL ? _TransactionWritten : NULL;

	if (detached) {
		int32 id = cache_detach_sub_transaction(cache, fTransactionID, hook,
			logEntry);
		if (id < B_OK) {
			// The sub transaction is not in the log, so its owner has to know
			Abort(id, "a transaction could not be split");
			return id;
		}

		fTransactionID = id;
		fHasSubtransaction = false;

		// the detached sub transaction is all that is left unwritten
		_SetUnwrittenTransactions(0);
		_SetUnwrittenTransactions(1);
		return B_OK;
	}

	status_t status = cache_end_transaction(cache, fTransactionID, hook,
		logEntry);
	if (status != B_OK) {
		// The transaction is complete in the log and counts, but the cache
		// still has it open. It stays open until the volume is unmounted.
		Abort(status, "a transaction could not be ended");
		_SetUnwrittenTransactions(1);
		return B_OK;
	}

	fHasSubtransaction = false;
	_SetUnwrittenTransactions(0);
	return B_OK;
}


/*!	Stops the journal for good, because the disk refuses writes the journal
	cannot do without. The volume can only be read from then on. Nothing is
	written to the log or the superblock anymore, so the next mount replays
	what is in the log.
	Transactions can still be started, as few callers check for that, but they
	fail when they are done, and are undone.
	May be called without the journal locked.
*/
void
Journal::Abort(status_t status, const char* reason)
{
	if (status == B_OK)
		status = B_IO_ERROR;
	if (atomic_test_and_set(&fAbortStatus, status, B_OK) != B_OK)
		return;

	fVolume->SetReadOnly();
	FATAL(("volume \"%s\" is read-only from now on: %s: %s\n", fVolume->Name(),
		reason, strerror(status)));
}


/*!	Everything that was written until now is on the disk itself after this, and
	not only in the cache of the drive. When that fails, nobody knows what the
	drive has lost, and it may not fail a second time, so the journal stops.
	That is why one thread at a time does this: the flush of another one would
	succeed after the one that failed, without what the drive has lost.
	May be called without the journal locked, but not with fEntriesLock.
*/
status_t
Journal::_FlushDriveCache()
{
	MutexLocker locker(fFlushLock);

	if (AbortStatus() != B_OK || fVolume->IsDeviceReadOnly()) {
		// the journal has stopped, or nothing was ever written
		return AbortStatus();
	}

	mutex_lock(&fEntriesLock);
	off_t logStart = fVolume->LogStart();
	int64 passedEntry = fWrittenPassedLogEntry;
	mutex_unlock(&fEntriesLock);

	status_t status = fVolume->FlushDriveCache();
	if (status != B_OK) {
		Abort(status, "the drive could not write its cache");
		return status;
	}

	mutex_lock(&fEntriesLock);
	fFlushedLogStart = logStart;
	if (passedEntry > fPassedLogEntry)
		atomic_set64(&fPassedLogEntry, passedEntry);
	mutex_unlock(&fEntriesLock);
	return AbortStatus();
		// (the volume can have been stopped meanwhile)
}


/*!	Writes the blocks of older transactions to their real place, until an entry
	of \a length blocks fits in the log. Returns the last error, also when there
	is enough space: a block that cannot be written only keeps the log from its
	own entry on.
*/
status_t
Journal::_MakeSpaceInLog(uint32 length)
{
	void* cache = fVolume->BlockCache();

	// The log flusher may not have come to the entries that are finished
	status_t status = _MoveLogStart();

	while (length >= FreeLogBlocks() && AbortStatus() == B_OK) {
		uint32 before = FreeLogBlocks();

		status = cache_sync_transaction(cache, fTransactionID);
		if (status != B_OK) {
			// It did not wait for the notifications of what it could write,
			// and they move the log start. There is no transaction with this
			// ID, so this only waits.
			cache_sync_transaction(cache, -1);
		}

		status_t moveStatus = _MoveLogStart();
		if (moveStatus != B_OK)
			return moveStatus;

		if (FreeLogBlocks() <= before)
			break;
	}

	return status;
}


/*!	Makes sure that the block cache does not call the journal anymore, also when
	blocks could not be written: the cache lives longer than the journal.
*/
void
Journal::_LetGoOfCache()
{
	void* cache = fVolume->BlockCache();

	if (fUnwrittenTransactions != 0) {
		// These changes could not be written to the log
		cache_abort_transaction(cache, fTransactionID);
	}

	mutex_lock(&fEntriesLock);
	LogEntryList::Iterator iterator = fEntries.GetIterator();
	while (LogEntry* entry = iterator.Next()) {
		cache_remove_transaction_listener(cache, entry->TransactionID(),
			_TransactionWritten, entry);
	}
	mutex_unlock(&fEntriesLock);

	// There is no transaction with this ID: this only waits for the calls that
	// are already on their way.
	cache_sync_transaction(cache, -1);

	// Those calls can have finished more entries.
	_MoveLogStart();

	while (LogEntry* entry = fEntries.RemoveHead())
		delete entry;
}
// SPDX-SnippetEnd


/*!	Writes the blocks that are part of current transaction into the log,
	and ends the current transaction.
	If the current transaction is too large to fit into the log, it will
	try to detach an existing sub-transaction.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*	With \a split, it always does so: the sub transaction is not done yet, and
	only the finished ones are written.
*/
status_t
Journal::_WriteTransactionToLog(bool split)
// SPDX-SnippetEnd
{
	bool detached = false;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer
	// SPDX-License-Identifier: MIT
	if (split || _TransactionSize() >= fLogSize) {
		// The current transaction won't fit into the log anymore (an entry
		// must leave at least one block free, see below), try to
		// detach the current sub-transaction
		if (_HasSubTransaction() && cache_blocks_in_main_transaction(
				fVolume->BlockCache(), fTransactionID) < (int32)fLogSize - 1) {
			detached = true;
		} else {
			// We created a transaction larger than one we can write back to
			// disk - the only option we have (besides risking disk corruption
			// by writing it back anyway), is to let it fail.
			dprintf("transaction too large (%d blocks, log size %d)!\n",
				(int)_TransactionSize(), (int)fLogSize);
			return B_BUFFER_OVERFLOW;
		}
	}
	// SPDX-SnippetEnd

	off_t logStart = fVolume->LogEnd() % fLogSize;
	off_t logPosition = logStart;
	status_t status;

	// create run_array structures for all changed blocks

	RunArrays runArrays(this);

	off_t blockNumber;
	long cookie = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The contents come from the transaction and not from block_cache_get(),
	// which has the newest ones. When the sub transaction is detached, those
	// have its changes, too, and only a later entry makes them complete.
	// The blocks stay in the cache as long as the transaction is open, and
	// nobody changes them with the journal locked.
	void* data;
	while (cache_next_block_in_transaction(fVolume->BlockCache(),
			fTransactionID, detached, &cookie, &blockNumber, &data,
			NULL) == B_OK) {
		status = runArrays.Insert(blockNumber, data);
		if (status < B_OK) {
			FATAL(("filling log entry failed!"));
			return status;
		}
	}
	// SPDX-SnippetEnd

	if (runArrays.CountBlocks() == 0) {
		// nothing has changed during this transaction
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		fVolume->Allocator().TransactionLogged(detached, fLastLogEntry);
		return _EndTransaction(detached, NULL);
		// SPDX-SnippetEnd
	}

	// If necessary, flush the log, so that we have enough space for this
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer
	// SPDX-License-Identifier: MIT
	// transaction. The entry must not fill the log completely: the log end
	// would then equal the log start, which means "empty", so a crash would
	// replay nothing, and later entries would overwrite pending ones.
	if (runArrays.LogEntryLength() >= FreeLogBlocks()) {
		status = _MakeSpaceInLog(runArrays.LogEntryLength());
		if (runArrays.LogEntryLength() >= FreeLogBlocks()) {
			dprintf("no space in log after sync (%ld for %ld blocks)!\n",
				(long)FreeLogBlocks(), (long)runArrays.LogEntryLength());
			if (status == B_OK)
				return B_BUFFER_OVERFLOW;

			// The disk refuses blocks of an older transaction. They are only
			// in the log, so their part of it cannot be used again.
			Abort(status, "changes in the log could not be written back");
			return status;
		}
	}
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (AbortStatus() != B_OK) {
		// (also when there is enough space: the superblock was not written)
		return AbortStatus();
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// After a power cut the log starts where the superblock on the disk itself
	// says. So nothing can be written over the part from there on, also when the
	// log start in the cache of the drive is further already.
	mutex_lock(&fEntriesLock);
	uint32 freeBlocks = _FreeLogBlocks(fFlushedLogStart);
	mutex_unlock(&fEntriesLock);
	if (runArrays.LogEntryLength() >= freeBlocks) {
		status = _FlushDriveCache();
		if (status != B_OK)
			return status;
	}
	// SPDX-SnippetEnd

	// Write log entries to disk

	int32 maxVecs = runArrays.MaxArrayLength() + 1;
		// one extra for the index block

	BStackOrHeapArray<iovec, 8> vecs(maxVecs);
	if (!vecs.IsValid()) {
		return B_NO_MEMORY;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// There is no way back once the entry is in the log, so get the memory for
	// it first.
	LogEntry* logEntry = new(std::nothrow) LogEntry(this, fVolume->LogEnd(),
		runArrays.LogEntryLength());
	if (logEntry == NULL) {
		FATAL(("no memory to allocate log entries!"));
		return B_NO_MEMORY;
	}
	logEntry->SetTransactionID(fTransactionID);

	status = B_OK;
	bool logFailed = false;

	for (int32 k = 0; k < runArrays.CountArrays() && status == B_OK; k++) {
		run_array* array = runArrays.ArrayAt(k);
		int32 index = 0, count = 1;
		int32 wrap = fLogSize - logStart;

		add_to_iovec(vecs, index, maxVecs, (void*)array, fVolume->BlockSize());

		// add block runs (all of them have a length of 1, see _AddRun())

		for (int32 i = 0; i < array->CountRuns(); i++) {
			if (count >= wrap) {
				// We need to write back the first half of the entry
				// directly as the log wraps around
				status = _WriteLog(logStart, vecs, index);
				if (status != B_OK) {
					logFailed = true;
					break;
				}

				logPosition = logStart + count;
				logStart = 0;
				wrap = fLogSize;
				count = 0;
				index = 0;
			}

			add_to_iovec(vecs, index, maxVecs, runArrays.DataAt(k)[i],
				fVolume->BlockSize());
			count++;
		}

		// write back the rest of the log entry
		if (status == B_OK && count > 0) {
			logPosition = logStart + count;
			status = _WriteLog(logStart, vecs, index);
			logFailed = status != B_OK;
		}

		logStart = logPosition % fLogSize;
	}

	if (status != B_OK) {
		// The log end did not move, so what is in the log now does not count,
		// and the transaction is still open.
		delete logEntry;
		if (logFailed)
			Abort(status, "the log could not be written");
		return status;
	}

	// The drive can write its cache in any order, and the superblock must not
	// say that this entry is there before it is.
	status = _FlushDriveCache();
	if (status != B_OK) {
		delete logEntry;
		return status;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer
	// SPDX-License-Identifier: MIT
	// An entry can end exactly at the end of the log; the next one, and so
	// the log end, then starts at the beginning of the log.
	logPosition %= fLogSize;
	// SPDX-SnippetEnd

	// Update the log end pointer in the superblock

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int64 oldLogEnd = fVolume->SuperBlock().log_end;
	block_run* movedFolder = detached ? NULL : fMovedFolder;
	block_run oldFolder = {};
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// _MoveLogStart() compares and sets both with this lock, too
	mutex_lock(&fEntriesLock);
	fVolume->SuperBlock().flags = HOST_ENDIAN_TO_BFS_INT32(
		SUPER_BLOCK_DISK_DIRTY);
	fVolume->SuperBlock().log_end = HOST_ENDIAN_TO_BFS_INT64(logPosition);
	if (movedFolder != NULL) {
		// (this entry has the folder at its new place)
		oldFolder = *movedFolder;
		*movedFolder = fMovedFolderRun;
		fMovedFolder = NULL;
	}
	mutex_unlock(&fEntriesLock);
	// SPDX-SnippetEnd

	status = fVolume->WriteSuperBlock();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status != B_OK)
		Abort(status, "the superblock could not be written");
	else {
		// Everybody who waits for the log takes the transaction for safe after
		// this, and its blocks can go to their place.
		status = _FlushDriveCache();
	}
	if (status != B_OK) {
		// The disk has the old log end or the new one. Both are fine for the
		// next mount, as long as nothing is written after this.
		fVolume->SuperBlock().log_end = oldLogEnd;
		if (movedFolder != NULL)
			*movedFolder = oldFolder;
		delete logEntry;
		return status;
	}

	// _TransactionWritten() takes the log end as the new log start when there
	// is no entry left, so it must see both change at once.
	mutex_lock(&fEntriesLock);
	fVolume->LogEnd() = logPosition;
	logEntry->SetNumber(++fLastLogEntry);
	fEntries.Add(logEntry);
	fUsed += logEntry->Length();
	mutex_unlock(&fEntriesLock);
	// SPDX-SnippetEnd

	T(LogEntry(logEntry, fVolume->LogEnd(), true));

	// at this point, we can finally end the transaction - we're in
	// a guaranteed valid state

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fVolume->Allocator().TransactionLogged(detached, fLastLogEntry);
	status = _EndTransaction(detached, logEntry);
	if (split)
		return status;
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer
	// SPDX-License-Identifier: MIT
	if (status == B_OK && detached && _TransactionSize() >= fLogSize) {
		// If the transaction is too large after writing, there is no way to
		// recover, so let this transaction fail.
		dprintf("transaction too large (%d blocks, log size %d)!\n",
			(int)_TransactionSize(), (int)fLogSize);
		return B_BUFFER_OVERFLOW;
	}
	// SPDX-SnippetEnd

	return status;
}


/*!	Flushes the current log entry to disk. If \a flushBlocks is \c true it will
	also write back all dirty blocks for this volume. If \a alreadyLocked is \c
	true, we allow the lock to be held when the function is called.
*/
status_t
Journal::_FlushLog(bool canWait, bool flushBlocks, bool alreadyLocked)
{
	status_t status = canWait ? recursive_lock_lock(&fLock)
		: recursive_lock_trylock(&fLock);
	if (status != B_OK)
		return status;

	int32 allowedLocks = alreadyLocked ? 2 : 1;
	if (recursive_lock_get_recursion(&fLock) > allowedLocks) {
		// whoa, FlushLogAndBlocks() was called from inside a transaction
		recursive_lock_unlock(&fLock);
		return B_OK;
	}

	// write the current log entry to disk

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (AbortStatus() == B_OK && fUnwrittenTransactions != 0) {
		status = _WriteTransactionToLog();
		if (status < B_OK) {
			FATAL(("writing current log entry failed: %s\n", strerror(status)));
			// let the log flusher wait before it tries again
			if (fUnwrittenTransactions != 0)
				atomic_set64(&fUnwrittenSince, system_time());
		}
	}

	if (AbortStatus() != B_OK) {
		// Changes were lost, or are only in the log. Whoever asks for them to
		// be on the disk has to know, every time.
		status = AbortStatus();
	} else if (flushBlocks) {
		status_t flushStatus = fVolume->FlushDevice();
		if (status == B_OK)
			status = flushStatus;
		// also when a block could not be written: it only holds up its own entry
		flushStatus = _MoveLogStart();
		if (status == B_OK)
			status = flushStatus;
	}
	// SPDX-SnippetEnd

	recursive_lock_unlock(&fLock);
	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	For fsync(): writes the log if a finished transaction that is only in
	memory has changed \a inode, or the folder it is in. So the size of the
	file, where its blocks are, and its name are on the disk. The caller has
	written the contents of the file already.
*/
status_t
Journal::FlushLogForInode(Inode* inode)
{
	// Without the lock: the changes that the caller asks for were finished
	// before the call, and the number only gets 0 once they are in the log.
	if (atomic_get(&fUnwrittenTransactions) != 0) {
		status_t status = recursive_lock_lock(&fLock);
		if (status != B_OK)
			return status;

		// (nobody moves the inode as long as we have the lock)
		void* cache = fVolume->BlockCache();
		if (recursive_lock_get_recursion(&fLock) == 1
			&& fUnwrittenTransactions != 0
			&& (cache_has_block_in_transaction(cache, fTransactionID,
					inode->BlockNumber())
				|| cache_has_block_in_transaction(cache, fTransactionID,
					fVolume->ToBlock(inode->Parent())))) {
			// this also flushes the cache of the drive
			status = _FlushLog(true, false, true);
			recursive_lock_unlock(&fLock);
			return status;
		}
		recursive_lock_unlock(&fLock);
	}

	// After an abort nobody knows if the file itself is on the disk: it may
	// have been made by a transaction that was lost.
	if (AbortStatus() != B_OK)
		return AbortStatus();

	return _FlushDriveCache();
}


/*!	Writes all finished transactions to the log and their blocks to their place,
	and moves the log start past them, on the disk itself. The block allocator
	calls this when the blocks that they have freed are needed.
	The caller has the journal locked, and can be inside a transaction. That one
	stays open and can still be aborted, alone.
	Returns an error only when the volume cannot go on; if a block could not be
	written, the log start just did not get past it.
*/
status_t
Journal::WriteOutFreedBlocks()
{
	AssertLocked();

	if (AbortStatus() != B_OK)
		return AbortStatus();

	void* cache = fVolume->BlockCache();

	if (fUnwrittenTransactions != 0) {
		const bool split = fOwner != NULL;
		status_t status = _WriteTransactionToLog(split);
		if (AbortStatus() != B_OK)
			return AbortStatus();
		if (status == B_BUFFER_OVERFLOW) {
			// It does not fit in the log, so there is no way to get the blocks.
			return B_DEVICE_FULL;
		}
		if (status != B_OK)
			return status;

		if (split) {
			// What is left has only the current transaction in it, as if it
			// had been started with nothing unwritten
			_SetUnwrittenTransactions(0);
			cache_add_transaction_listener(cache, fTransactionID,
				TRANSACTION_IDLE, _TransactionIdle, this);
		}
	}

	if (cache_sync_transaction(cache, fTransactionID) != B_OK) {
		// see _MakeSpaceInLog()
		cache_sync_transaction(cache, -1);
	}

	// The first flush is for the blocks, the second for the superblock that
	// says that the log does not have them anymore.
	status_t status = _MoveLogStart();
	return status == B_OK ? _FlushDriveCache() : status;
}
// SPDX-SnippetEnd


/*!	Flushes the current log entry to disk, and also writes back all dirty
	blocks for this volume (completing all open transactions).
*/
status_t
Journal::FlushLogAndBlocks()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t status = _FlushLog(true, true);
	if (status == B_OK)
		status = _FlushDriveCache();
	return status;
	// SPDX-SnippetEnd
}


/*!	Locks the journal, in addition to flushing the log and blocks. A return
	value of \c B_OK indicates that the operation was successful, and that
	the journal is locked.
*/
status_t
Journal::FlushLogAndLockJournal()
{
	status_t status = Lock(NULL, true);
	if (status != B_OK)
		return status;

	status = _FlushLog(true, true, true);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status != B_OK)
		Unlock(NULL, true);
	// SPDX-SnippetEnd

	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
status_t
Journal::Lock(Transaction* owner, bool separateSubTransactions, bool canWait)
// SPDX-SnippetEnd
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	status_t status = canWait ? recursive_lock_lock(&fLock)
		: recursive_lock_trylock(&fLock);
	// SPDX-SnippetEnd
	if (status != B_OK)
		return status;

	if (!fSeparateSubTransactions && recursive_lock_get_recursion(&fLock) > 1) {
		// we'll just use the current transaction again
		return B_OK;
	}

	if (separateSubTransactions)
		fSeparateSubTransactions = true;

	if (owner != NULL)
		owner->SetParent(fOwner);

	fOwner = owner;

	// TODO: we need a way to find out how big the current transaction is;
	//	we need to be able to either detach the latest sub transaction on
	//	demand, as well as having some kind of fall back plan in case the
	//	sub transaction itself grows bigger than the log.
	//	For that, it would be nice to have some call-back interface in the
	//	cache transaction API...

	if (fOwner != NULL) {
		if (fUnwrittenTransactions > 0) {
			// start a sub transaction
			cache_start_sub_transaction(fVolume->BlockCache(), fTransactionID);
			fHasSubtransaction = true;
		} else
			fTransactionID = cache_start_transaction(fVolume->BlockCache());

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (fTransactionID < B_OK) {
			status = fTransactionID;
			fOwner = owner->Parent();
			if (recursive_lock_get_recursion(&fLock) == 1)
				fSeparateSubTransactions = false;
			recursive_lock_unlock(&fLock);
			return status;
		}
		fVolume->Allocator().TransactionStarted();
		// SPDX-SnippetEnd

		cache_add_transaction_listener(fVolume->BlockCache(), fTransactionID,
			TRANSACTION_IDLE, _TransactionIdle, this);
	}
	return B_OK;
}


status_t
Journal::Unlock(Transaction* owner, bool success)
{
	if (fSeparateSubTransactions || recursive_lock_get_recursion(&fLock) == 1) {
		// we only end the transaction if we would really unlock it
		// TODO: what about failing transactions that do not unlock?
		// (they must make the parent fail, too)
		if (owner != NULL) {
			status_t status = _TransactionDone(success);
			if (status != B_OK)
				return status;

			// Unlocking the inodes might trigger new transactions, but we
			// cannot reuse the current one anymore, as this one is already
			// closed.
			bool separateSubTransactions = fSeparateSubTransactions;
			fSeparateSubTransactions = true;
			owner->NotifyListeners(success);
			fSeparateSubTransactions = separateSubTransactions;

			fOwner = owner->Parent();
		} else
			fOwner = NULL;

		fTimestamp = system_time();

		if (fSeparateSubTransactions
			&& recursive_lock_get_recursion(&fLock) == 1)
			fSeparateSubTransactions = false;
	} else if (owner != NULL)
		owner->MoveListenersTo(fOwner);

	recursive_lock_unlock(&fLock);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
/*!	Waits until no other thread holds the journal, without keeping it. */
void
Journal::WaitForLock()
{
	recursive_lock_lock(&fLock);
	recursive_lock_unlock(&fLock);
}
// SPDX-SnippetEnd


uint32
Journal::_TransactionSize() const
{
	int32 count = cache_blocks_in_transaction(fVolume->BlockCache(),
		fTransactionID);
	if (count <= 0)
		return 0;

	// take the number of array blocks in this transaction into account
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// An array has one block less than it says, see run_array::MaxRuns()
	uint32 maxRuns = run_array::MaxRuns(fVolume->BlockSize()) - 1;
	// SPDX-SnippetEnd
	uint32 arrayBlocks = (count + maxRuns - 1) / maxRuns;
	return count + arrayBlocks;
}


status_t
Journal::_TransactionDone(bool success)
{
	if (!success) {
		if (_HasSubTransaction()) {
			cache_abort_sub_transaction(fVolume->BlockCache(), fTransactionID);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			fHasSubtransaction = false;
			fVolume->Allocator().TransactionAborted(false);
			// SPDX-SnippetEnd
			// We can continue to use the parent transaction afterwards
		} else {
			cache_abort_transaction(fVolume->BlockCache(), fTransactionID);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			fVolume->Allocator().TransactionAborted(fUnwrittenTransactions != 0);
			// SPDX-SnippetEnd
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			_SetUnwrittenTransactions(0);
			// SPDX-SnippetEnd
		}

		return B_OK;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (AbortStatus() != B_OK) {
		// Nothing can be written anymore. The owner undoes its changes.
		return B_READ_ONLY_DEVICE;
	}
	// SPDX-SnippetEnd

	// Up to a maximum size, we will just batch several
	// transactions together to improve speed
	uint32 size = _TransactionSize();
	if (size < fMaxTransactionSize) {
		// Flush the log from time to time, so that we have enough space
		// for this transaction
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Alan Shearer
		// SPDX-License-Identifier: MIT
		if (size >= FreeLogBlocks())
			_MakeSpaceInLog(size);
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 jmgasper
		// SPDX-License-Identifier: MIT
		_SetUnwrittenTransactions(fUnwrittenTransactions + 1);
		// SPDX-SnippetEnd
		return B_OK;
	}

	return _WriteTransactionToLog();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Sets start and end of a log without entries, also in the superblock in
	memory. The journal must be locked.
*/
void
Journal::_SetEmptyLogPosition(off_t position)
{
	MutexLocker locker(fEntriesLock);
	fVolume->SuperBlock().log_start = HOST_ENDIAN_TO_BFS_INT64(position);
	fVolume->SuperBlock().log_end = HOST_ENDIAN_TO_BFS_INT64(position);
	fVolume->LogStart() = position;
	fVolume->LogEnd() = position;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Waits until there is no entry in the log anymore, on the disk itself. The
	journal must be locked, and have nothing left to write: a block that the block
	writer had at hand when the blocks were flushed was not waited for.
*/
status_t
Journal::EmptyLog()
{
	AssertLocked();

	// (the log is never full)
	status_t status = _MakeSpaceInLog(fLogSize - 1);
	mutex_lock(&fEntriesLock);
	const bool isEmpty = fEntries.IsEmpty();
	mutex_unlock(&fEntriesLock);
	if (!isEmpty)
		return status != B_OK ? status : B_BUSY;

	return _FlushDriveCache();
}


/*!	The root folder or the folder of the indices gets another inode in the open
	transaction. \a run is its place in the superblock, which changes with the
	write that makes the log entry of the transaction count. NULL takes that
	back, for a transaction that failed.
*/
void
Journal::SetMovedFolder(block_run* run, block_run newRun)
{
	fMovedFolder = run;
	fMovedFolderRun = newRun;
}
// SPDX-SnippetEnd


status_t
Journal::MoveLog(block_run newLog)
{
	block_run oldLog = fVolume->Log();
	if (newLog == oldLog)
		return B_OK;

	off_t newEnd = newLog.Start() + newLog.Length();
	off_t oldEnd = oldLog.Start() + oldLog.Length();

	// make sure the new log position is ok
	if (newLog.AllocationGroup() != 0)
		return B_BAD_VALUE;

	if (fVolume->ValidateBlockRun(newLog) != B_OK)
		return B_BAD_VALUE;

	if (newLog.Start() < 1 + fVolume->NumBitmapBlocks())
		return B_BAD_VALUE;

	if (newEnd > fVolume->NumBlocks())
		return B_BAD_VALUE;

	status_t status;
	block_run allocatedRun = {};

	BlockAllocator& allocator = fVolume->Allocator();

	// allocate blocks if necessary
	if (newEnd > oldEnd) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Also what is between the old and the new log: that is for the bitmap.
		allocatedRun.SetTo(newLog.AllocationGroup(), oldEnd, newEnd - oldEnd);
		// SPDX-SnippetEnd

		Transaction transaction(fVolume, 0);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (!transaction.IsStarted())
			return B_NO_MEMORY;
		// SPDX-SnippetEnd

		status = allocator.AllocateBlockRun(transaction, allocatedRun);
		if (status != B_OK) {
			FATAL(("MoveLog: Could not allocate space to move log area!\n"));
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// A resize that was stopped here leaves these blocks in use.
			if (status == B_DEVICE_FULL)
				FATAL(("MoveLog: run checkfs, and then try again\n"));
			// SPDX-SnippetEnd
			return status;
		}

		status = transaction.Done();
		if (status != B_OK)
			return status;
	}

	MutexLocker volumeLock(fVolume->Lock());

	status = FlushLogAndLockJournal();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status == B_OK) {
		// the next mount only looks at the new place
		status = EmptyLog();
		if (status != B_OK)
			Unlock(NULL, true);
	}
	if (status != B_OK) {
		// The log stays where it is: give the blocks back. (When the journal
		// was aborted that cannot be done, and checkfs finds them.)
		volumeLock.Unlock();
		if (allocatedRun.Length() != 0) {
			Transaction transaction(fVolume, 0);
			if (transaction.IsStarted()
				&& allocator.Free(transaction, allocatedRun) == B_OK)
				transaction.Done();
		}
		return status;
	}
	const off_t oldPosition = fVolume->LogEnd();

	// The position has to be in the new log as well: FreeLogBlocks() compares it.
	const off_t newPosition = oldPosition % newLog.Length();
	_SetEmptyLogPosition(newPosition);
	// SPDX-SnippetEnd

	// update references to the log location and size
	fVolume->SuperBlock().log_blocks = newLog;
	status = fVolume->WriteSuperBlock();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status == B_OK) {
		// Nothing goes to the new place, and the old one stays, before the
		// superblock is on the disk itself.
		status = _FlushDriveCache();
	}
	// SPDX-SnippetEnd
	if (status != B_OK) {
		fVolume->SuperBlock().log_blocks = oldLog;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		_SetEmptyLogPosition(oldPosition);

		// The superblock on the disk can have the new place all the same, and
		// the next mount would not replay what goes to the old one. So nothing
		// may be written anymore, also not to free the blocks for the new log:
		// checkfs finds those.
		Abort(status, "the new place of the log cannot be written");
		Unlock(NULL, true);
		// SPDX-SnippetEnd
		return status;
	}

	fLogSize = newLog.Length();
	fMaxTransactionSize = fLogSize / 2 - 5;

	Unlock(NULL, true);
	volumeLock.Unlock();

	// at this point, the log is moved and functional in its new location

	// free blocks if necessary
	if (newEnd < oldEnd) {
		block_run runToFree = block_run::Run(0, newEnd, oldEnd - newEnd);

		Transaction transaction(fVolume, 0);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status = transaction.IsStarted()
			? allocator.Free(transaction, runToFree) : B_NO_MEMORY;
		// SPDX-SnippetEnd
		if (status == B_OK)
			status = transaction.Done();

		// we've already moved the log, no sense in failing just because we
		// couldn't free a couple of blocks
		if (status != B_OK)
			REPORT_ERROR(status);
	}

	return B_OK;
}


//	#pragma mark - debugger commands


#ifdef BFS_DEBUGGER_COMMANDS


void
Journal::Dump()
{
	kprintf("Journal %p\n", this);
	kprintf("  log start:            %" B_PRId32 "\n", fVolume->LogStart());
	kprintf("  log end:              %" B_PRId32 "\n", fVolume->LogEnd());
	kprintf("  owner:                %p\n", fOwner);
	kprintf("  log size:             %" B_PRIu32 "\n", fLogSize);
	kprintf("  max transaction size: %" B_PRIu32 "\n", fMaxTransactionSize);
	kprintf("  used:                 %" B_PRIu32 "\n", fUsed);
	kprintf("  unwritten:            %" B_PRId32 "\n", fUnwrittenTransactions);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	if (fUnwrittenSince != 0) {
		kprintf("  unwritten for:        %" B_PRId64 " ms\n",
			(system_time() - fUnwrittenSince) / 1000);
	}
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fAbortStatus != B_OK)
		kprintf("  aborted:              %s\n", strerror(fAbortStatus));
	// SPDX-SnippetEnd
	kprintf("  timestamp:            %" B_PRId64 "\n", fTimestamp);
	kprintf("  transaction ID:       %" B_PRId32 "\n", fTransactionID);
	kprintf("  has subtransaction:   %d\n", fHasSubtransaction);
	kprintf("  separate sub-trans.:  %d\n", fSeparateSubTransactions);
	kprintf("entries:\n");
	kprintf("  address        id  start length\n");

	LogEntryList::Iterator iterator = fEntries.GetIterator();

	while (iterator.HasNext()) {
		LogEntry* entry = iterator.Next();

		kprintf("  %p %6" B_PRId32 " %6" B_PRIu32 " %6" B_PRIu32 "\n", entry,
			entry->TransactionID(), entry->Start(), entry->Length());
	}
}


int
dump_journal(int argc, char** argv)
{
	if (argc != 2 || !strcmp(argv[1], "--help")) {
		kprintf("usage: %s <ptr-to-volume>\n", argv[0]);
		return 0;
	}

	Volume* volume = (Volume*)parse_expression(argv[1]);
	Journal* journal = volume->GetJournal(0);

	journal->Dump();
	return 0;
}


#endif	// BFS_DEBUGGER_COMMANDS


//	#pragma mark - TransactionListener


TransactionListener::TransactionListener()
{
}


TransactionListener::~TransactionListener()
{
}


//	#pragma mark - Transaction


status_t
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-License-Identifier: MIT
Transaction::Start(Volume* volume, off_t refBlock, bool canWait)
{
	// has it already been started?
	if (fJournal != NULL)
		return B_OK;

	fJournal = volume->GetJournal(refBlock);
	if (fJournal != NULL && fJournal->Lock(this, false, canWait) == B_OK)
		return B_OK;

	fJournal = NULL;
	return B_ERROR;
}
// SPDX-SnippetEnd


void
Transaction::AddListener(TransactionListener* listener)
{
	if (fJournal == NULL)
		panic("Transaction is not running!");

	fListeners.Add(listener);
}


void
Transaction::RemoveListener(TransactionListener* listener)
{
	if (fJournal == NULL)
		panic("Transaction is not running!");

	fListeners.Remove(listener);
	listener->RemovedFromTransaction();
}


void
Transaction::NotifyListeners(bool success)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// All of them first: the lock of an inode also protects the header of its
	// B+tree, which is a listener of its own and comes after the inode.
	TransactionListeners::Iterator iterator = fListeners.GetIterator();
	while (TransactionListener* listener = iterator.Next())
		listener->TransactionDone(success);
	// (it may be deleted by this)
	while (TransactionListener* listener = fListeners.RemoveHead())
		listener->RemovedFromTransaction();
	// SPDX-SnippetEnd
}


/*!	Move the inodes into the parent transaction. This is needed only to make
	sure they will still be reverted in case the transaction is aborted.
*/
void
Transaction::MoveListenersTo(Transaction* transaction)
{
	while (TransactionListener* listener = fListeners.RemoveHead()) {
		transaction->fListeners.Add(listener);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Unlocks the inodes in this transaction that have pages, until
	RegainFromPageWriter() is called. This is for copying data to the file cache:
	that can wait until the page writer has written pages of any file, and
	bfs_io() needs the fLock of each. Nothing else in the transaction changes
	hands. The journal stays locked, so no other transaction can start, and the
	directories stay locked, so nobody finds what was put in them.

	The caller may not hold the fLock of an inode besides these. It also has to
	call this for the outermost transaction, or for one with a parent: a nested
	one that just joined the running transaction (see Journal::Lock()) does not
	know the others, so their inodes would stay locked. Nobody writes data in
	such a transaction.
*/
void
Transaction::ReleaseForPageWriter()
{
	for (Transaction* transaction = this; transaction != NULL;
			transaction = transaction->fParent) {
		TransactionListeners::Iterator iterator
			= transaction->fListeners.GetIterator();
		while (TransactionListener* listener = iterator.Next())
			listener->ReleaseForPageWriter();
	}
}


/*!	Locks the inodes again that ReleaseForPageWriter() unlocked. For each this
	waits for the requests that bfs_io() has started, and later ones wait for the
	end of the transaction.
*/
void
Transaction::RegainFromPageWriter()
{
	for (Transaction* transaction = this; transaction != NULL;
			transaction = transaction->fParent) {
		TransactionListeners::Iterator iterator
			= transaction->fListeners.GetIterator();
		while (TransactionListener* listener = iterator.Next())
			listener->RegainFromPageWriter();
	}
}
// SPDX-SnippetEnd
