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

#include "VnodeToInode.h"


// What the server has in memory only, R5 keeps too. Above these sizes the
// server has to store the data at once.
static const uint32 kMaxUnstableFileSize = 4 * 1024 * 1024;
static const int32 kMaxUnstableTotalSize = 32 * 1024 * 1024;

static int32 sUnstableTotalSize = 0;

// The files of all volumes that have copies, or had them and are still in
// memory. The lock comes after Inode::fUnstableLock.
static DoublyLinkedList<UnstableFile> sUnstableFiles;
static mutex sUnstableFilesLock = MUTEX_INITIALIZER("nfs4 unstable files");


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

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// What could not be stored before the file was closed goes first, so that
	// the server has the same contents. When that fails, ReadDirect() still
	// gives the right data.
	if (fOpenState == NULL && fCacheWriteFailed)
		Sync(true, true);
	if (fOpenState == NULL && Dirty())
		CommitUnstable();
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
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A server can refuse data for a file that is not open.
		if ((mode & O_RWMASK) != O_RDONLY && Dirty())
			CommitUnstable();
		// SPDX-SnippetEnd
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
			fOpenState->SetUser(RPC::Credentials::Current());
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

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// After a restart the server is asked for all of this as one user:
			// the one who can write, so that nothing is lost.
			if (newMode != O_RDONLY)
				fOpenState->SetUser(RPC::Credentials::Current());
			if (Dirty())
				CommitUnstable();
			// SPDX-SnippetEnd
			if (oldMode == O_RDONLY)
				RevalidateFileCache();
		} else {
			int newMode = mode & O_RWMASK;
			uint32 allowed = 0;
			if (newMode == O_RDWR || newMode == O_RDONLY)
				allowed |= R_OK;
			if (newMode == O_RDWR || newMode == O_WRONLY)
				allowed |= W_OK;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// No OPEN goes to the server, so this is what checks the rights. An
			// answer of a minute ago could be from before they were taken away.
			status_t result = Access(allowed, true);
			// SPDX-SnippetEnd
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
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (fCacheWriteFailed) {
				// A delegation for reading would be in the way of what the
				// server still has to get.
				RecallReadDelegation();
			}
			// SPDX-SnippetEnd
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

	Opened(mode);
	// SPDX-SnippetEnd

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Writes back what is in the cache, so that close() can say when that fails.
	Close() is too late for it: nobody gets its result.
*/
status_t
Inode::WriteBackForClose(OpenFileCookie* cookie)
{
	ASSERT(cookie != NULL);

	if ((cookie->fMode & O_RWMASK) == O_RDONLY)
		return B_OK;

	cookie->fCloseResult = SyncAndCommit(false, cookie);
	return cookie->fCloseResult;
}
// SPDX-SnippetEnd


status_t
Inode::Close(OpenFileCookie* cookie)
{
	ASSERT(cookie != NULL);
	ASSERT(fOpenState == cookie->fOpenState);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The file is closed also when not everything could be written. That then
	// stays in the cache, and is written later, see _GetWriteState().
	// Not again when that failed at the close(): the program knows, and it would
	// only wait for the server a second time.
	status_t result = cookie->fCloseResult;
	int mode = cookie->fMode & O_RWMASK;
	if (result == B_OK && (mode == O_RDWR || mode == O_WRONLY))
		result = SyncAndCommit(false, cookie);
	if (result != B_OK) {
		INFORM("node %" B_PRIdDEV ":%" B_PRIdINO " was closed, but not "
			"everything could be stored on the server: %s\n",
			fFileSystem->DevId(), ID(), strerror(result));
	}
	if (mode == O_RDWR || mode == O_WRONLY)
		atomic_add(&fWriterCount, -1);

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
	ASSERT(buffer != NULL);
	ASSERT(_length != NULL);
	ASSERT(eof != NULL);

	*eof = false;
	uint32 size = 0;

	uint32 ioSize = fFileSystem->Root()->IOSize();
	*_length = min_c(ioSize, *_length);

	status_t result;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The memory of a program is not touched with these locks held: it can be
	// a mapped file of this volume, and loading that takes the locks too.
	char* data = reinterpret_cast<char*>(buffer);
	MemoryDeleter dataDeleter;
	if (IS_USER_ADDRESS(buffer)) {
		data = reinterpret_cast<char*>(malloc(max_c(*_length, 1)));
		if (data == NULL)
			return B_NO_MEMORY;
		dataDeleter.SetTo(data);
	}
	const bool attribute = cookie != NULL
		&& cookie->fOpenState->fInfo.fHandle != fInfo.fHandle;
	// SPDX-SnippetEnd
	ReadLocker delegationLocker(fDelegationLock);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// While this is locked, _ResendWrites() cannot bring data back that the
	// READ missed, and remove the copy of it.
	ReadLocker writeLocker(fWriteLock);
	// SPDX-SnippetEnd
	while (size < *_length && !*eof) {
		uint32 len = *_length - size;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		const uint32 requested = len;
		// Without a cookie this is for the cache. The file can be closed on the
		// server, when somebody has it mapped.
		OpenState* state = cookie != NULL ? cookie->fOpenState : fOpenState;
		ASSERT(state == NULL || state->fDelegation == fDelegation);
		result = ReadFile(cookie, state, pos + size, &len, data + size, eof);
		// SPDX-SnippetEnd
		if (result != B_OK) {
			if (size == 0)
				return result;
			else
				break;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (!attribute)
			_ReadUnstable(pos + size, requested, data + size, &len, eof);
		// SPDX-SnippetEnd

		size += len;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	writeLocker.Unlock();
	delegationLocker.Unlock();

	if (data != buffer && user_memcpy(buffer, data, size) != B_OK)
		return B_BAD_ADDRESS;
	// SPDX-SnippetEnd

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
	// Not the memory of a program with these locks held, see ReadDirect().
	MemoryDeleter bufferDeleter;
	if (IS_USER_ADDRESS(buffer)) {
		char* copy = reinterpret_cast<char*>(malloc(max_c(*_length, 1)));
		if (copy == NULL)
			return B_NO_MEMORY;
		bufferDeleter.SetTo(copy);
		if (user_memcpy(copy, buffer, *_length) != B_OK)
			return B_BAD_ADDRESS;
		buffer = copy;
	}

	ReadLocker delegationLocker(fDelegationLock);
	ReadLocker writeLocker(fWriteLock);
	if (cookie == NULL) {
		// This comes from the cache, also after the file was closed.
		status_t result = _GetWriteState(&state);
		if (result != B_OK)
			return result;
	}
	ASSERT(state == NULL || state->fDelegation == fDelegation);
	uint64 end = pos;
	while (size < *_length) {
		uint32 len = *_length - size;
		status_t result = B_OK;
		if (cookie == NULL) {
			// This comes from the cache, and the file can be shorter by now.
			const uint64 fileSize = WritableSize();
			if (end < fileSize)
				len = min_c(len, fileSize - end);
			else if (fWriteLimit != UINT64_MAX) {
				// If making it shorter fails, this has to be written after all.
				result = B_BUSY;
			} else {
				size = *_length;
				break;
			}
		}

		const char* data = buffer + size;
		bool stable = attribute || fUnstableSize >= kMaxUnstableFileSize
			|| atomic_get(&sUnstableTotalSize) >= kMaxUnstableTotalSize
			|| low_resource_state(B_KERNEL_RESOURCE_PAGES
				| B_KERNEL_RESOURCE_MEMORY) != B_NO_LOW_RESOURCE;

		// The copy comes first: without memory for it, the server has to store
		// the data at once.
		UnstableWrite* unstable = NULL;
		if (result == B_OK && !stable) {
			stable = !_PrepareUnstable()
				|| UnstableWrite::Create(data, len, &unstable) != B_OK;
		}
		ObjectDeleter<UnstableWrite> unstableDeleter(unstable);

		uint64 verifier = 0;
		if (result == B_OK) {
			result = WriteFile(cookie, state, end, &len, data, &stable,
				&verifier);
			if (result == B_BUSY && cookie == NULL) {
				// the size changed, look again
				continue;
			}
			if (result != B_OK && cookie == NULL && state != NULL
				&& !_HasWriteState()) {
				// The server has just dropped the open file, and no program
				// writes to it any more.
				state = NULL;
				continue;
			}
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
			_AddWrite(end, len, data, stable ? NULL : unstable);
		}

		size += len;
		end += len;
	}
	const bool hasDelegation = fDelegation != NULL;
	writeLocker.Unlock();
	delegationLocker.Unlock();

	*_length = size;

	fMetaCache.GrowFile(end);
	fFileSystem->Root()->MakeInfoInvalid();

	if (!attribute && !hasDelegation && fUnstableSize >= kMaxUnstableFileSize) {
		// Keep the copies small. An error comes back at the next fsync(), as
		// the copies stay. Not with a delegation: the server may want that back
		// first, and that needs this thread.
		if (mutex_trylock(&fCommitLock) == B_OK) {
			MutexLocker commitLocker(fCommitLock, true);
			_CommitLocked(Writer());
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

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Two programs that append at the same time must not get the same place.
	MutexLocker appendLocker(fAppendLock);
	// SPDX-SnippetEnd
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
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	appendLocker.Unlock();
	// SPDX-SnippetEnd

	if ((cookie->fMode & O_NOCACHE) != 0) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		status_t result = WriteDirect(cookie, pos, _buffer, _length);
		if (result == B_OK)
			result = Commit(cookie->fUser);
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
Inode::Commit(const RPC::Credentials& user)
{
	MutexLocker _(fCommitLock);
	return _CommitLocked(user);
}


/*!	@pre fCommitLock is locked. */
status_t
Inode::_CommitLocked(const RPC::Credentials& user)
{
	// The server can refuse a COMMIT from somebody who did not write.
	const RPC::Credentials sender = _HasWriteState() ? user : Writer();

	MutexLocker locker(fUnstableLock);
	if (fUnstableWrites.IsEmpty())
		return B_OK;
	const uint64 lastSequence = fUnstableSequence;
	locker.Unlock();

	uint64 verifier;
	status_t result = CommitWrites(fDelegation != NULL, sender, &verifier);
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
	OpenState* state;
	status_t result = _GetWriteState(&state);
	if (result != B_OK)
		return result;

	MutexLocker locker(fUnstableLock);
	UnstableWrite* next = fUnstableWrites.Head();
	while (next != NULL && next->fSequence <= lastSequence) {
		UnstableWrite* unstable = next;
		if (unstable->fVerifier == verifier) {
			next = fUnstableWrites.GetNext(unstable);
			continue;
		}

		fResending = unstable;
		uint32 done = 0;
		while (done < unstable->fLength) {
			const uint64 offset = unstable->fOffset + done;
			uint32 length = unstable->fLength - done;
			if (offset >= fWriteLimit) {
				// The file is being made shorter. If that fails, the rest is
				// needed after all.
				result = B_BUSY;
				break;
			}
			length = min_c(length, fWriteLimit - offset);
			locker.Unlock();

			bool stable = true;
			uint64 newVerifier;
			result = WriteFile(NULL, state, offset, &length,
				unstable->fData + done, &stable, &newVerifier, true);

			locker.Lock();
			if (result == B_BUSY) {
				// the size changed, look again
				result = B_OK;
				continue;
			}
			if (result != B_OK && state != NULL && !_HasWriteState()) {
				// see WriteDirect()
				state = NULL;
				result = B_OK;
				continue;
			}
			if (result != B_OK)
				break;
			done += length;
		}
		fResending = NULL;
		if (result != B_OK)
			return result;

		next = fUnstableWrites.GetNext(unstable);
		_RemoveUnstableWrite(unstable);
	}

	return B_OK;
}


/*!	Whether data up to \a end is still to be written, after the locks were
	released for a moment. \a resend is for _ResendWrites().
	@pre fWriteLock is locked.
*/
bool
Inode::CanStillWrite(uint64 end, bool resend)
{
	if (!resend)
		return end <= WritableSize();

	MutexLocker _(fUnstableLock);
	return end <= fWriteLimit
		&& end <= fResending->fOffset + fResending->fLength;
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


/*!	Where the file ends at least, or 0. */
uint64
Inode::_UnstableEnd()
{
	MutexLocker _(fUnstableLock);

	uint64 end = 0;
	DoublyLinkedList<UnstableWrite>::Iterator iterator
		= fUnstableWrites.GetIterator();
	while (UnstableWrite* unstable = iterator.Next()) {
		if (unstable->fLength > 0)
			end = max_c(end, unstable->fOffset + unstable->fLength);
	}
	return end;
}


/*!	Puts what the server can have lost over what it answered to a READ of
	\a requested bytes. The file can be shorter there too.
	@pre fWriteLock is read-locked since the READ.
*/
void
Inode::_ReadUnstable(uint64 offset, uint32 requested, char* buffer,
	uint32* _length, bool* _eof)
{
	if (*_eof) {
		const uint64 fileEnd = _UnstableEnd();
		if (fileEnd > offset + *_length) {
			const uint32 length = min_c(fileEnd - offset, requested);
			memset(buffer + *_length, 0, length - *_length);
			*_length = length;
			*_eof = fileEnd == offset + length;
		}
	}

	MutexLocker _(fUnstableLock);

	// in the order in which they were written
	DoublyLinkedList<UnstableWrite>::Iterator iterator
		= fUnstableWrites.GetIterator();
	while (UnstableWrite* unstable = iterator.Next()) {
		const uint64 start = max_c(offset, unstable->fOffset);
		const uint64 end = min_c(offset + *_length,
			unstable->fOffset + unstable->fLength);
		if (start < end) {
			memcpy(buffer + (start - offset),
				unstable->fData + (start - unstable->fOffset), end - start);
		}
	}
}


/*!	Every successful open calls this once. Close() takes the writer off again. */
void
Inode::Opened(int mode)
{
	mode &= O_RWMASK;
	const RPC::Credentials user = RPC::Credentials::Current();

	MutexLocker _(fUserLock);
	if (mode != O_WRONLY) {
		fReader = user;
		fHasReader = true;
	}
	if (mode != O_RDONLY) {
		fWriter = user;
		fHasWriter = true;
		atomic_add(&fWriterCount, 1);
	}
}


/*!	Whether data from the cache can be sent with the open file. Not when it is
	open for reading only, or when the server dropped it. In the last case a
	program that still writes has to get the error, as its locks are gone too.
*/
bool
Inode::_HasWriteState() const
{
	const OpenState* state = fOpenState;
	return state != NULL && (state->fMode & O_RWMASK) != O_RDONLY
		&& (!state->fStateLost || fWriterCount > 0);
}


/*!	The open file to send data from the cache with, or NULL to send it without
	one, as the user who had the file open for writing last. That happens when a
	program closed the file before the server took everything.
	@pre The caller keeps fOpenState, with BeginAIOOp() for example.
*/
status_t
Inode::_GetWriteState(OpenState** _state)
{
	if (_HasWriteState()) {
		*_state = fOpenState;
		return B_OK;
	}

	if (!CanWriteUnopened()) {
		// Another thread gives the delegation back. Then it can be tried again.
		fDelegation->QueueRecall();
		return B_FILE_ERROR;
	}

	*_state = NULL;
	return B_OK;
}


/*!	Has to succeed before a copy is made. */
bool
Inode::_PrepareUnstable()
{
	MutexLocker _(fUnstableLock);
	if (fUnstableFile != NULL)
		return true;

	UnstableFile* file = new(std::nothrow) UnstableFile;
	if (file == NULL)
		return false;
	file->fFileSystem = fFileSystem;
	file->fNode = ID();
	file->fEvicted = false;

	MutexLocker filesLocker(sUnstableFilesLock);
	sUnstableFiles.Add(file);
	fUnstableFile = file;
	return true;
}


/*!	The node leaves memory. Nobody else uses it any more. */
void
Inode::_KeepUnstable()
{
	if (fUnstableFile == NULL)
		return;

	MutexLocker _(sUnstableFilesLock);
	if (fUnstableWrites.IsEmpty()) {
		sUnstableFiles.Remove(fUnstableFile);
		delete fUnstableFile;
		return;
	}

	fUnstableFile->fInfo = fInfo;
	fUnstableFile->fWrites.TakeFrom(&fUnstableWrites);
	fUnstableFile->fSize = fUnstableSize;
	fUnstableFile->fSequence = fUnstableSequence;
	fUnstableFile->fUser = fWriter;
	fUnstableFile->fEvicted = true;
}


/*!	The node was loaded: takes back what _KeepUnstable() left. */
void
Inode::_AdoptUnstable()
{
	MutexLocker _(sUnstableFilesLock);

	DoublyLinkedList<UnstableFile>::Iterator iterator
		= sUnstableFiles.GetIterator();
	while (UnstableFile* file = iterator.Next()) {
		// With another handle it is a new file that got the same number.
		if (!file->fEvicted || file->fFileSystem != fFileSystem
			|| file->fNode != ID() || file->fInfo.fHandle != fInfo.fHandle) {
			continue;
		}

		fUnstableWrites.TakeFrom(&file->fWrites);
		fUnstableSize = file->fSize;
		fUnstableSequence = file->fSequence;
		fWriter = file->fUser;
		fHasWriter = true;
		file->fEvicted = false;
		fUnstableFile = file;
		return;
	}
}


/*!	The file is deleted. */
void
Inode::DiscardUnstable()
{
	MutexLocker _(fCommitLock);
	MutexLocker locker(fUnstableLock);
	while (UnstableWrite* unstable = fUnstableWrites.Head())
		_RemoveUnstableWrite(unstable);
}


/*!	Like Commit(), for a caller that does not have the file open. */
status_t
Inode::CommitUnstable()
{
	if (Dirty())
		RecallReadDelegation();

	// This keeps fOpenState when somebody closes the file meanwhile.
	BeginAIOOp();
	const status_t status = Commit(Writer());
	EndAIOOp();
	return status;
}


/*!	Whether the error is about one file, so that others can still work. Errors
	of the server that R5 does not know are B_ERROR.
*/
static bool
IsFileError(status_t status)
{
	switch (status) {
		case B_ERROR:
		case B_ENTRY_NOT_FOUND:
		case B_NOT_ALLOWED:
		case B_PERMISSION_DENIED:
		case B_READ_ONLY_DEVICE:
		case B_FILE_TOO_LARGE:
		case B_FILE_ERROR:
		case B_BAD_VALUE:
		case B_IO_ERROR:
		case B_BUSY:
			return true;
		default:
			return false;
	}
}


/*!	Stores the copies of all files of the volume, also of files that are closed
	or not in memory any more. Returns the first error.
*/
/*static*/ status_t
Inode::CommitAllUnstable(FileSystem* fileSystem, fs_volume* volume)
{
	MutexLocker locker(sUnstableFilesLock);
	int32 count = 0;
	DoublyLinkedList<UnstableFile>::Iterator iterator
		= sUnstableFiles.GetIterator();
	while (UnstableFile* file = iterator.Next()) {
		if (file->fFileSystem == fileSystem)
			count++;
	}
	if (count == 0)
		return B_OK;

	ino_t* nodes = new(std::nothrow) ino_t[count];
	if (nodes == NULL)
		return B_NO_MEMORY;
	ArrayDeleter<ino_t> nodesDeleter(nodes);

	int32 index = 0;
	iterator = sUnstableFiles.GetIterator();
	while (UnstableFile* file = iterator.Next()) {
		if (file->fFileSystem == fileSystem)
			nodes[index++] = file->fNode;
	}
	locker.Unlock();

	status_t firstError = B_OK;
	for (index = 0; index < count; index++) {
		const status_t status = _CommitNode(fileSystem, volume, nodes[index]);
		if (status == B_OK)
			continue;

		INFORM("node %" B_PRIdDEV ":%" B_PRIdINO " has data that could not be "
			"stored on the server: %s\n", fileSystem->DevId(), nodes[index],
			strerror(status));
		if (firstError == B_OK)
			firstError = status;
		if (!IsFileError(status)) {
			// The server does not answer or is not ready, and each of the
			// others would take as long.
			break;
		}
	}
	return firstError;
}


/*static*/ status_t
Inode::_CommitNode(FileSystem* fileSystem, fs_volume* volume, ino_t id)
{
	// When the node is just leaving memory, its entry in the map goes last. Then
	// it cannot be loaded the first time.
	status_t status = B_ENTRY_NOT_FOUND;
	for (int32 i = 0; i < 2 && status == B_ENTRY_NOT_FOUND; i++)
		status = _TryCommitNode(fileSystem, volume, id);

	if (status == B_ENTRY_NOT_FOUND && DropUnstableIfGone(fileSystem, id))
		return B_OK;
	return status;
}


/*static*/ status_t
Inode::_TryCommitNode(FileSystem* fileSystem, fs_volume* volume, ino_t id)
{
	// A node that is not in memory has no entry in the map any more, and cannot
	// be loaded without one.
	FileInfo info;
	MutexLocker locker(sUnstableFilesLock);
	const UnstableFile* file = _FindUnstable(fileSystem, id, true);
	const bool evicted = file != NULL;
	if (evicted)
		info = file->fInfo;
	else if (_FindUnstable(fileSystem, id, false) == NULL) {
		// stored or deleted meanwhile
		return B_OK;
	}
	locker.Unlock();

	if (evicted) {
		FileInfo known;
		if (fileSystem->InoIdMap()->GetFileInfo(&known, id) == B_OK) {
			if (known.fHandle != info.fHandle) {
				// another file has the number now
				return B_ENTRY_NOT_FOUND;
			}
		} else {
			MutexLocker namesLocker(info.fNames->fLock);
			InodeName* first = info.fNames->fNames.Head();
			if (first == NULL)
				return B_ENTRY_NOT_FOUND;
			BReference<InodeNames> parent(first->fParent);
			char* name = strdup(first->fName);
			namesLocker.Unlock();
			if (name == NULL)
				return B_NO_MEMORY;

			MemoryDeleter nameDeleter(name);
			FileInfo newInfo;
			newInfo.fFileId = info.fFileId;
			newInfo.fHandle = info.fHandle;
			newInfo.fAttrDir = info.fAttrDir;
			status_t status = fileSystem->InoIdMap()->AddName(newInfo, parent,
				name, id);
			if (status != B_OK)
				return status;
		}
	}

	void* node;
	status_t status = get_vnode(volume, id, &node);
	if (status != B_OK)
		return status;

	VnodeToInode* vti = reinterpret_cast<VnodeToInode*>(node);
	VnodeToInodeLocker nodeLocker(vti);
	Inode* inode = vti->Get();
	status = inode != NULL ? inode->CommitUnstable() : B_ENTRY_NOT_FOUND;
	if (status == B_ENTRY_NOT_FOUND && inode != NULL
		&& inode->fOpenState == NULL
		&& _IsGone(fileSystem, inode->fInfo.fHandle)) {
		// (a program that has it open must still get the error)
		INFORM("node %" B_PRIdDEV ":%" B_PRIdINO " was deleted on the server, "
			"dropping what was not stored\n", fileSystem->DevId(), id);
		inode->DiscardUnstable();
		status = B_OK;
	}
	nodeLocker.Unlock();

	put_vnode(volume, id);
	return status;
}


/*!	@pre sUnstableFilesLock is locked. */
/*static*/ UnstableFile*
Inode::_FindUnstable(FileSystem* fileSystem, ino_t id, bool evicted)
{
	DoublyLinkedList<UnstableFile>::Iterator iterator
		= sUnstableFiles.GetIterator();
	while (UnstableFile* file = iterator.Next()) {
		if (file->fFileSystem == fileSystem && file->fNode == id
			&& file->fEvicted == evicted) {
			return file;
		}
	}
	return NULL;
}


/*!	Whether the server says that the file does not exist any more. After a
	restart a server can say that about all files, until it has its disks. So the
	root of the volume has to be there, in the same request.
*/
/*static*/ bool
Inode::_IsGone(FileSystem* fileSystem, const FileHandle& handle)
{
	Request request(fileSystem->Server(), fileSystem, geteuid(), getegid());
	RequestBuilder& req = request.Builder();

	Attribute attr[] = { FATTR4_TYPE };
	req.PutFH(fileSystem->Root()->fInfo.fHandle);
	req.GetAttr(attr, sizeof(attr) / sizeof(Attribute));
	req.PutFH(handle);
	req.GetAttr(attr, sizeof(attr) / sizeof(Attribute));

	if (request.Send() != B_OK)
		return false;

	ReplyInterpreter& reply = request.Reply();
	AttrValue* values;
	uint32 count;
	if (reply.PutFH() != B_OK || reply.GetAttr(&values, &count) != B_OK)
		return false;
	delete[] values;

	return reply.NFS4Error() == NFS4ERR_STALE;
}


/*!	Drops the copies of a file that is not in memory, when it does not exist on
	the server any more. It can still have another name.
*/
/*static*/ bool
Inode::DropUnstableIfGone(FileSystem* fileSystem, ino_t id)
{
	MutexLocker locker(sUnstableFilesLock);
	UnstableFile* file = _FindUnstable(fileSystem, id, true);
	if (file == NULL)
		return false;
	const FileHandle handle = file->fInfo.fHandle;
	locker.Unlock();

	if (!_IsGone(fileSystem, handle))
		return false;

	locker.Lock();
	file = _FindUnstable(fileSystem, id, true);
	if (file == NULL || file->fInfo.fHandle != handle)
		return false;

	INFORM("node %" B_PRIdDEV ":%" B_PRIdINO " was deleted on the server, "
		"dropping what was not stored\n", fileSystem->DevId(), id);
	while (UnstableWrite* unstable = file->fWrites.RemoveHead())
		delete unstable;
	sUnstableFiles.Remove(file);
	delete file;
	return true;
}


/*!	The volume is unmounted. */
/*static*/ void
Inode::ForgetAllUnstable(FileSystem* fileSystem)
{
	MutexLocker _(sUnstableFilesLock);

	UnstableFile* next = sUnstableFiles.Head();
	while (UnstableFile* file = next) {
		next = sUnstableFiles.GetNext(file);
		if (file->fFileSystem != fileSystem)
			continue;

		INFORM("node %" B_PRIdDEV ":%" B_PRIdINO ": the server did not store "
			"everything that was written, and it is lost\n",
			fileSystem->DevId(), file->fNode);
		while (UnstableWrite* unstable = file->fWrites.RemoveHead())
			delete unstable;
		sUnstableFiles.Remove(file);
		delete file;
	}
}
// SPDX-SnippetEnd

