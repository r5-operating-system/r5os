/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include "Inode.h"

#include <string.h>

#include <AutoDeleter.h>
#include <fs_cache.h>
#include <NodeMonitor.h>

#include "IdMap.h"
#include "Request.h"
#include "RootInode.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <kernel.h>
#include <low_resource_manager.h>


// What the server has in memory only, R5 keeps too. Above these sizes the
// server has to store the data at once.
static const uint32 kMaxUnstableFileSize = 4 * 1024 * 1024;
static const int32 kMaxUnstableTotalSize = 32 * 1024 * 1024;

static int32 sUnstableTotalSize = 0;


UnstableWrite::UnstableWrite()
	:
	fOffset(0),
	fLength(0),
	fAllocated(0),
	fVerifier(0),
	fSequence(0),
	fData(NULL)
{
}


UnstableWrite::~UnstableWrite()
{
	free(fData);
	atomic_add(&sUnstableTotalSize, -(int32)fAllocated);
}


/*!	Copies \a buffer, which can also be the memory of a program. */
/*static*/ status_t
UnstableWrite::Create(const void* buffer, uint32 length, UnstableWrite** _write)
{
	UnstableWrite* write = new(std::nothrow) UnstableWrite;
	if (write == NULL)
		return B_NO_MEMORY;
	ObjectDeleter<UnstableWrite> deleter(write);

	write->fData = reinterpret_cast<char*>(malloc(length));
	if (write->fData == NULL)
		return B_NO_MEMORY;
	write->fAllocated = length;
	atomic_add(&sUnstableTotalSize, (int32)length);

	if (IS_USER_ADDRESS(buffer)) {
		if (user_memcpy(write->fData, buffer, length) != B_OK)
			return B_BAD_ADDRESS;
	} else
		memcpy(write->fData, buffer, length);

	*_write = deleter.Detach();
	return B_OK;
}
// SPDX-SnippetEnd


status_t
Inode::CreateState(const char* name, int mode, int perms, OpenState* state,
	OpenDelegationData* delegationData) {
	ASSERT(name != NULL);
	ASSERT(state != NULL);
	ASSERT(delegationData != NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fType != NF4DIR)
		return B_NOT_A_DIRECTORY;
	// SPDX-SnippetEnd

	uint64 fileID;
	FileHandle handle;
	ChangeInfo changeInfo;

	status_t result = CreateFile(name, mode, perms, state, &changeInfo,
		&fileID, &handle, delegationData);
	if (result != B_OK)
		return result;

	FileInfo fileInfo;
	fileInfo.fFileId = fileID;
	fileInfo.fHandle = handle;

	fFileSystem->EnsureNoCollision(FileIdToInoT(fileID), handle);

	fFileSystem->InoIdMap()->AddName(fileInfo, fInfo.fNames, name,
		FileIdToInoT(fileID));

	fCache->Lock();
	if (fCache->Valid()) {
		if (changeInfo.fAtomic
			&& fCache->ChangeInfo() == changeInfo.fBefore) {
			fCache->AddEntry(name, fileID, true);
			fCache->SetChangeInfo(changeInfo.fAfter);
		} else
			fCache->Trash();
	}
	fCache->Unlock();

	state->fFileSystem = fFileSystem;
	state->fInfo = fileInfo;
	state->fMode = mode & O_RWMASK;

	return B_OK;
}


status_t
Inode::Create(const char* name, int mode, int perms, OpenFileCookie* cookie,
	OpenDelegationData* data, ino_t* id)
{
	ASSERT(name != NULL);
	ASSERT(cookie != NULL);
	ASSERT(data != NULL);

	cookie->fMode = mode;
	cookie->fLocks = NULL;

	OpenState* state = new(std::nothrow) OpenState;
	if (state == NULL)
		return B_NO_MEMORY;

	status_t result = CreateState(name, mode, perms, state, data);
	if (result != B_OK) {
		delete state;
		return result;
	}

	cookie->fOpenState = state;

	*id = FileIdToInoT(state->fInfo.fFileId);

	fFileSystem->AddOpenFile(state);
	fFileSystem->Root()->MakeInfoInvalid();

	notify_entry_created(fFileSystem->DevId(), ID(), name, *id);

	return B_OK;
}


status_t
Inode::Open(int mode, OpenFileCookie* cookie)
{
	ASSERT(cookie != NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fFileCache == NULL) {
		// a socket or a device on the server, there is nothing to read or write
		return B_UNSUPPORTED;
	}
	// SPDX-SnippetEnd

	MutexLocker locker(fStateLock);

	OpenDelegationData data;
	data.fType = OPEN_DELEGATE_NONE;
	if (fOpenState == NULL) {
		OpenState* state = new(std::nothrow) OpenState;
		if (state == NULL)
			return B_NO_MEMORY;

		state->fInfo = fInfo;
		state->fFileSystem = fFileSystem;
		state->fMode = mode & O_RWMASK;
		state->fDelegation = fDelegation;
		status_t result = OpenFile(state, mode, &data);
		if (result != B_OK) {
			delete state;
			return result;
		}

		fFileSystem->AddOpenFile(state);
		fOpenState = state;
		cookie->fOpenState = state;
		locker.Unlock();
		if (fDelegation == NULL)
			RevalidateFileCache();
	} else {
		fOpenState->AcquireReference();
		cookie->fOpenState = fOpenState;
		locker.Unlock();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		int newMode = mode & O_RWMASK;
		int oldMode = fOpenState->fMode & O_RWMASK;

		if (fOpenState->fStateLost) {
			// The server dropped the open file. Open it again, so that it can
			// also be used by the programs that still have it open. A
			// delegation went with it; what is in the cache stays there.
			RecallDelegation(true);

			const int allModes = oldMode == newMode ? oldMode : O_RDWR;
			status_t result = OpenFile(fOpenState, allModes, &data);
			if (result != B_OK) {
				locker.Lock();
				ReleaseOpenState();
				return result;
			}
			fOpenState->fMode = allModes;
			oldMode = allModes;
			RevalidateFileCache();

			// what could not be written while the state was lost
			SyncAndCommit(true);
		} else
			DropLostDelegation();
		// SPDX-SnippetEnd
		if (oldMode != newMode && oldMode != O_RDWR) {
			if (oldMode == O_RDONLY)
				RecallReadDelegation();

			status_t result = OpenFile(fOpenState, newMode, &data);
			if (result != B_OK) {
				locker.Lock();
				ReleaseOpenState();
				return result;
			}
			fOpenState->fMode = O_RDWR;

			if (oldMode == O_RDONLY)
				RevalidateFileCache();
		} else {
			int newMode = mode & O_RWMASK;
			uint32 allowed = 0;
			if (newMode == O_RDWR || newMode == O_RDONLY)
				allowed |= R_OK;
			if (newMode == O_RDWR || newMode == O_WRONLY)
				allowed |= W_OK;

			status_t result = Access(allowed);
			if (result != B_OK) {
				locker.Lock();
				ReleaseOpenState();
				return result;
			}
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t truncateResult = B_OK;
	if ((mode & O_TRUNC) == O_TRUNC) {
		struct stat st;
		st.st_size = 0;
		truncateResult = WriteStat(&st, B_STAT_SIZE);
	}
	// SPDX-SnippetEnd

	cookie->fMode = mode;
	cookie->fLocks = NULL;

	if (data.fType != OPEN_DELEGATE_NONE) {
		Delegation* delegation
			= new(std::nothrow) Delegation(data, this, fOpenState->fClientID);
		if (delegation != NULL) {
			delegation->fInfo = fOpenState->fInfo;
			delegation->fFileSystem = fFileSystem;
			SetDelegation(delegation);
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (truncateResult != B_OK) {
		// The file still has its old contents, a program that writes a shorter
		// one must not think it is empty.
		locker.Lock();
		ReleaseOpenState();
		return truncateResult;
	}
	// SPDX-SnippetEnd

	return B_OK;
}


status_t
Inode::Close(OpenFileCookie* cookie)
{
	ASSERT(cookie != NULL);
	ASSERT(fOpenState == cookie->fOpenState);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The file is closed also when not everything could be written. That then
	// stays in the cache, and is written after the file is opened again.
	status_t result = B_OK;
	int mode = cookie->fMode & O_RWMASK;
	if (mode == O_RDWR || mode == O_WRONLY)
		result = SyncAndCommit(false, cookie);

	MutexLocker _(fStateLock);
	ReleaseOpenState();

	return result;
	// SPDX-SnippetEnd
}


char*
Inode::AttrToFileName(const char* path)
{
	ASSERT(path != NULL);

	char* name = strdup(path);
	if (name == NULL)
		return NULL;

	char* current = strpbrk(name, "/:");
	while (current != NULL) {
		switch (*current) {
			case '/':
				*current = '#';
				break;
			case ':':
				*current = '$';
				break;
		}
		current = strpbrk(name, "/:");
	}

	return name;
}


status_t
Inode::OpenAttr(const char* _name, int mode, OpenAttrCookie* cookie,
	bool create, int32 type)
{
	ASSERT(_name != NULL);
	ASSERT(cookie != NULL);

	(void)type;

	status_t result = LoadAttrDirHandle();
	if (result != B_OK)
		return result;

	char* name = AttrToFileName(_name);
	if (name == NULL)
		return B_NO_MEMORY;
	MemoryDeleter nameDeleter(name);

	OpenDelegationData data;
	data.fType = OPEN_DELEGATE_NONE;

	OpenState* state = new OpenState;
	if (state == NULL)
		return B_NO_MEMORY;

	state->fFileSystem = fFileSystem;
	result = NFS4Inode::OpenAttr(state, name, mode, &data, create);
	if (result != B_OK) {
		delete state;
		return result;
	}

	fFileSystem->AddOpenFile(state);

	cookie->fOpenState = state;
	cookie->fMode = mode;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (data.fType != OPEN_DELEGATE_NONE) {
		// Nothing of an attribute is cached, so there is no use for a delegation.
		// Give it back at once: when the server recalls one, it is looked up as
		// that of the file.
		Delegation delegation(data, this, state->fClientID, true);
		delegation.fInfo = state->fInfo;
		delegation.fFileSystem = fFileSystem;
		delegation.GiveUp();
	}
	// SPDX-SnippetEnd

	if (create || (mode & O_TRUNC) == O_TRUNC) {
		struct stat st;
		st.st_size = 0;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		result = WriteStat(&st, B_STAT_SIZE, cookie);
		if (result != B_OK) {
			CloseAttr(cookie);
			return result;
		}
		// SPDX-SnippetEnd
	}

	return B_OK;
}


status_t
Inode::CloseAttr(OpenAttrCookie* cookie)
{
	ASSERT(cookie != NULL);

	if (cookie->fOpenState->fDelegation != NULL) {
		cookie->fOpenState->fDelegation->GiveUp();
		fFileSystem->RemoveDelegation(cookie->fOpenState->fDelegation);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// OpenState::Reclaim() uses the delegation while it holds this lock
	mutex_lock(&cookie->fOpenState->fLock);
	Delegation* delegation = cookie->fOpenState->fDelegation;
	cookie->fOpenState->fDelegation = NULL;
	mutex_unlock(&cookie->fOpenState->fLock);
	delete delegation;
	// SPDX-SnippetEnd
	delete cookie->fOpenState;
	return B_OK;
}


status_t
Inode::ReadDirect(OpenStateCookie* cookie, off_t pos, void* buffer,
	size_t* _length, bool* eof)
{
	ASSERT(cookie != NULL || fOpenState != NULL);
	ASSERT(buffer != NULL);
	ASSERT(_length != NULL);
	ASSERT(eof != NULL);

	*eof = false;
	uint32 size = 0;

	uint32 ioSize = fFileSystem->Root()->IOSize();
	*_length = min_c(ioSize, *_length);

	status_t result;
	OpenState* state = cookie != NULL ? cookie->fOpenState : fOpenState;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (state == NULL) {
		// Somebody still uses the cached data (the page writer, mmap()), but
		// the file is closed on the server.
		return B_FILE_ERROR;
	}
	// SPDX-SnippetEnd
	ReadLocker delegationLocker(fDelegationLock);
	ASSERT(state->fDelegation == fDelegation);
	while (size < *_length && !*eof) {
		uint32 len = *_length - size;
		result = ReadFile(cookie, state, pos + size, &len,
			reinterpret_cast<char*>(buffer) + size, eof);
		if (result != B_OK) {
			if (size == 0)
				return result;
			else
				break;
		}

		size += len;
	}

	*_length = size;

	return B_OK;
}


status_t
Inode::Read(OpenFileCookie* cookie, off_t pos, void* buffer, size_t* _length)
{
	ASSERT(cookie != NULL);
	ASSERT(buffer != NULL);
	ASSERT(_length != NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fFileCache == NULL) {
		// a socket or a device on the server, there is nothing to read or write
		return B_UNSUPPORTED;
	}
	// SPDX-SnippetEnd

	bool eof = false;
	if ((cookie->fMode & O_NOCACHE) != 0)
		return ReadDirect(cookie, pos, buffer, _length, &eof);

	MutexLocker _(fFileCacheLock);
	return file_cache_read(fFileCache, pos, buffer, _length);
}


status_t
Inode::WriteDirect(OpenStateCookie* cookie, off_t pos, const void* _buffer,
	size_t* _length)
{
	ASSERT_WITH_DUMP(cookie != NULL || fOpenState != NULL, this);
	ASSERT(_buffer != NULL);
	ASSERT(_length != NULL);

	uint32 size = 0;
	const char* buffer = reinterpret_cast<const char*>(_buffer);

	uint32 ioSize = fFileSystem->Root()->IOSize();
	*_length = min_c(ioSize, *_length);

	bool attribute = false;
	OpenState* state = fOpenState;
	if (cookie != NULL) {
		attribute = cookie->fOpenState->fInfo.fHandle != fInfo.fHandle;
		state = cookie->fOpenState;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (state == NULL) {
		// Somebody still uses the cached data (the page writer, mmap()), but
		// the file is closed on the server.
		return B_FILE_ERROR;
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	ReadLocker delegationLocker(fDelegationLock);
	ReadLocker writeLocker(fWriteLock);
	ASSERT(state->fDelegation == fDelegation);
	while (size < *_length) {
		uint32 len = *_length - size;
		const char* data = buffer + size;
		bool stable = attribute || fUnstableSize >= kMaxUnstableFileSize
			|| atomic_get(&sUnstableTotalSize) >= kMaxUnstableTotalSize
			|| low_resource_state(B_KERNEL_RESOURCE_PAGES
				| B_KERNEL_RESOURCE_MEMORY) != B_NO_LOW_RESOURCE;

		// The copy comes first: without memory for it, the server has to store
		// the data at once.
		UnstableWrite* unstable = NULL;
		status_t result = B_OK;
		if (!stable || IS_USER_ADDRESS(data)) {
			result = UnstableWrite::Create(data, len, &unstable);
			if (result == B_OK)
				data = unstable->fData;
			else if (!IS_USER_ADDRESS(data)) {
				stable = true;
				result = B_OK;
			}
		}
		ObjectDeleter<UnstableWrite> unstableDeleter(unstable);

		uint64 verifier = 0;
		if (result == B_OK) {
			result = WriteFile(cookie, state, pos + size, &len, data, &stable,
				&verifier);
		}
		if (result != B_OK) {
			if (size == 0)
				return result;
			else
				break;
		}

		if (!attribute) {
			if (!stable) {
				unstable->fVerifier = verifier;
				unstableDeleter.Detach();
			}
			_AddWrite(pos + size, len, data, stable ? NULL : unstable);
		}

		size += len;
	}
	const bool hasDelegation = fDelegation != NULL;
	writeLocker.Unlock();
	delegationLocker.Unlock();

	*_length = size;

	fMetaCache.GrowFile(size + pos);
	fFileSystem->Root()->MakeInfoInvalid();

	if (!attribute && !hasDelegation && fUnstableSize >= kMaxUnstableFileSize) {
		// Keep the copies small. An error comes back at the next fsync(), as
		// the copies stay. Not with a delegation: the server may want that back
		// first, and that needs this thread.
		if (mutex_trylock(&fCommitLock) == B_OK) {
			MutexLocker commitLocker(fCommitLock, true);
			_CommitLocked(state->fUid, state->fGid);
		}
	}

	return B_OK;
	// SPDX-SnippetEnd
}


status_t
Inode::Write(OpenFileCookie* cookie, off_t pos, const void* _buffer,
	size_t* _length)
{
	ASSERT(cookie != NULL);
	ASSERT(_buffer != NULL);
	ASSERT(_length != NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fFileCache == NULL) {
		// a socket or a device on the server, there is nothing to read or write
		return B_UNSUPPORTED;
	}
	// SPDX-SnippetEnd

	if (pos < 0)
		pos = 0;

	if ((cookie->fMode & O_RWMASK) == O_RDONLY)
		return B_NOT_ALLOWED;

	if ((cookie->fMode & O_APPEND) != 0)
		pos = fMaxFileSize;

	uint64 fileSize = pos + *_length;
	if (fileSize > fMaxFileSize) {
		status_t result = file_cache_set_size(fFileCache, fileSize);
		if (result != B_OK)
			return result;
		if (static_cast<uint64>(pos) > ROUNDUP(fMaxFileSize, B_PAGE_SIZE)
			&& (cookie->fMode & O_NOCACHE) == 0) {
			// Zero out the start of the file cache page where the write begins.
			// We will let the server zero out the rest of the hole.
			fMaxFileSize = pos;
			size_t pageOffset = pos % B_PAGE_SIZE;
			if (pageOffset != 0)
				file_cache_write(fFileCache, pos - pageOffset, NULL, &pageOffset);
		}
		fMaxFileSize = fileSize;
		fMetaCache.GrowFile(fMaxFileSize);
	}

	if ((cookie->fMode & O_NOCACHE) != 0) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t result = WriteDirect(cookie, pos, _buffer, _length);
		if (result == B_OK)
			result = Commit(cookie->fUid, cookie->fGid);
		if (result != B_OK)
			return result;
		// SPDX-SnippetEnd
	}

	return file_cache_write(fFileCache, pos, _buffer, _length);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Makes the server store everything that was written until now. */
status_t
Inode::Commit(uid_t uid, gid_t gid)
{
	MutexLocker _(fCommitLock);
	return _CommitLocked(uid, gid);
}


/*!	@pre fCommitLock is locked. */
status_t
Inode::_CommitLocked(uid_t uid, gid_t gid)
{
	MutexLocker locker(fUnstableLock);
	if (fUnstableWrites.IsEmpty())
		return B_OK;
	const uint64 lastSequence = fUnstableSequence;
	locker.Unlock();

	uint64 verifier;
	status_t result = CommitWrites(fDelegation != NULL, uid, gid, &verifier);
	if (result != B_OK)
		return result;

	// The COMMIT came after these WRITEs. With the same verifier the server did
	// not restart in between, so it has stored them.
	bool resend = false;
	locker.Lock();
	UnstableWrite* next = fUnstableWrites.Head();
	while (next != NULL && next->fSequence <= lastSequence) {
		UnstableWrite* unstable = next;
		next = fUnstableWrites.GetNext(unstable);
		if (unstable->fVerifier == verifier)
			_RemoveUnstableWrite(unstable);
		else
			resend = true;
	}
	locker.Unlock();

	return resend ? _ResendWrites(verifier, lastSequence) : B_OK;
}


/*!	The server restarted: writes again what it can have lost.
	@pre fCommitLock is locked.
*/
status_t
Inode::_ResendWrites(uint64 verifier, uint64 lastSequence)
{
	INFORM("node %" B_PRIdINO ": the server restarted, writing again what it "
		"had not stored\n", ID());

	// No other WRITE runs meanwhile, so nothing newer is overwritten.
	WriteLocker writeLocker(fWriteLock);
	OpenState* state = fOpenState;
	if (state == NULL)
		return B_FILE_ERROR;

	MutexLocker locker(fUnstableLock);
	UnstableWrite* next = fUnstableWrites.Head();
	while (next != NULL && next->fSequence <= lastSequence) {
		UnstableWrite* unstable = next;
		if (unstable->fVerifier == verifier) {
			next = fUnstableWrites.GetNext(unstable);
			continue;
		}

		uint32 done = 0;
		bool complete = true;
		while (done < unstable->fLength) {
			const uint64 offset = unstable->fOffset + done;
			uint32 length = unstable->fLength - done;
			if (offset + length > fWriteLimit) {
				// The file is being made shorter. If that fails, the rest is
				// needed after all.
				complete = false;
				if (offset >= fWriteLimit)
					break;
				length = fWriteLimit - offset;
			}
			locker.Unlock();

			bool stable = true;
			uint64 newVerifier;
			status_t result = WriteFile(NULL, state, offset, &length,
				unstable->fData + done, &stable, &newVerifier, true);
			if (result != B_OK)
				return result;

			locker.Lock();
			done += length;
		}

		next = fUnstableWrites.GetNext(unstable);
		if (complete)
			_RemoveUnstableWrite(unstable);
	}

	return B_OK;
}


/*!	The server has new data. \a unstable is a copy of it that R5 has to keep, or
	NULL when the server has stored it.
	@pre fWriteLock is read-locked.
*/
void
Inode::_AddWrite(uint64 offset, uint32 length, const char* data,
	UnstableWrite* unstable)
{
	MutexLocker _(fUnstableLock);

	// An older copy must not bring the old data back when it is sent again.
	DoublyLinkedList<UnstableWrite>::Iterator iterator
		= fUnstableWrites.GetIterator();
	while (UnstableWrite* older = iterator.Next()) {
		const uint64 start = max_c(offset, older->fOffset);
		const uint64 end = min_c(offset + length,
			older->fOffset + older->fLength);
		if (start < end) {
			memcpy(older->fData + (start - older->fOffset),
				data + (start - offset), end - start);
		}
	}

	if (unstable != NULL) {
		unstable->fOffset = offset;
		unstable->fLength = length;
		unstable->fSequence = ++fUnstableSequence;
		fUnstableWrites.Add(unstable);
		fUnstableSize += unstable->fAllocated;
	}
}


/*!	@pre fUnstableLock is locked. */
void
Inode::_RemoveUnstableWrite(UnstableWrite* unstable)
{
	fUnstableWrites.Remove(unstable);
	fUnstableSize -= unstable->fAllocated;
	delete unstable;
}


/*!	The file on the server ends at \a size now. */
void
Inode::_TruncateUnstableWrites(uint64 size)
{
	MutexLocker _(fUnstableLock);

	// They are only made shorter, _ResendWrites() can be using one.
	DoublyLinkedList<UnstableWrite>::Iterator iterator
		= fUnstableWrites.GetIterator();
	while (UnstableWrite* unstable = iterator.Next()) {
		if (unstable->fOffset >= size)
			unstable->fLength = 0;
		else if (unstable->fOffset + unstable->fLength > size)
			unstable->fLength = size - unstable->fOffset;
	}
}
// SPDX-SnippetEnd

