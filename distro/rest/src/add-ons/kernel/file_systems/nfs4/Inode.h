/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */
#ifndef INODE_H
#define INODE_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <util/DoublyLinkedList.h>
// SPDX-SnippetEnd

#include "DirectoryCache.h"
#include "MetadataCache.h"
#include "NFS4Inode.h"
#include "OpenState.h"


class Delegation;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A copy of data that the server has in memory only. It is lost there when the
	server restarts, and then has to be sent again.
*/
struct UnstableWrite : DoublyLinkedListLinkImpl<UnstableWrite> {
	static	status_t			Create(const void* buffer, uint32 length,
									UnstableWrite** _write);
								~UnstableWrite();

			uint64				fOffset;
			uint32				fLength;
			uint32				fAllocated;
			uint64				fVerifier;
			uint64				fSequence;
			char*				fData;

private:
								UnstableWrite();
};


/*!	A file with such copies. It stays when the node leaves memory with copies
	that could not be stored, and gives them back when the node is loaded again.
*/
struct UnstableFile : DoublyLinkedListLinkImpl<UnstableFile> {
			FileSystem*			fFileSystem;
			ino_t				fNode;
			bool				fEvicted;

			// only while fEvicted is set
			FileInfo			fInfo;
			DoublyLinkedList<UnstableWrite> fWrites;
			uint32				fSize;
			uint64				fSequence;
			RPC::Credentials	fUser;
};
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A write of the cache that waits for its turn, or that runs now. */
struct QueuedWrite : DoublyLinkedListLinkImpl<QueuedWrite> {
								QueuedWrite() : fLimit(UINT64_MAX) {}

			// The smallest size that the file had since the write was queued.
			// What was behind it is old, also when the file is longer again.
			uint64				fLimit;
};
// SPDX-SnippetEnd

class Inode : public NFS4Inode {
public:
	static			status_t	CreateInode(FileSystem* fs, const FileInfo& fi,
									Inode** inode);
	virtual						~Inode();

	inline			ino_t		ID() const;
	inline			mode_t		Type() const;
	virtual			const char*	Name() const;
	inline			FileSystem*	GetFileSystem() const;

	inline			void		SetOpenState(OpenState* state);

	inline			void*		FileCache();
					status_t	RevalidateFileCache();

	inline			uint64		MaxFileSize();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
					uint64		WritableSize(bool withPending = true);
	// SPDX-SnippetEnd

	inline			uint64		Change();
	inline			bool		Dirty();

	inline			OpenState*	GetOpenState();

	inline			Delegation*	GetDelegation() const;
					void		SetDelegation(Delegation* delegation);
					void		RecallDelegation(bool truncate = false);
					void		RecallReadDelegation();
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					void		DropLostDelegation();
					// SPDX-SnippetEnd
					void		UnlockAndRelockStateLocks();
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					void		UnlockAndRelockDelegationLock();
					void		UnlockAndRelockDelegationAndWriteLock();
					void		UnlockAndRelockSizeLocks();
					// SPDX-SnippetEnd
					void		UnlockAndRelockWriteLock();

					status_t	LookUp(const char* name, ino_t* id);

					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					// askServer: do not take a kept answer
					status_t	Access(int mode, bool askServer = false);
					// SPDX-SnippetEnd

					status_t	Sync(bool force = false, bool wait = true);
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					status_t	Commit(const RPC::Credentials& user);
					status_t	CommitUnstable();
	inline			bool		CanWriteUnopened() const;
					void		Opened(int mode);
	inline			void		CacheWriteFailed();
					void		DiscardUnstable();
	static			status_t	CommitAllUnstable(FileSystem* fileSystem,
									fs_volume* volume);
	static			void		ForgetAllUnstable(FileSystem* fileSystem);
	static			bool		DropUnstableIfGone(FileSystem* fileSystem,
									ino_t id);

					bool		CanStillWrite(uint64 end, bool resend);
					// SPDX-SnippetEnd
					status_t	SyncAndCommit(bool force = false, OpenStateCookie* cookie = NULL);

					status_t	CreateObject(const char* name, const char* path,
									int mode, FileType type, ino_t* id);

					status_t	CreateLink(const char* name, const char* path,
									int mode, ino_t* id);

					status_t	Link(Inode* dir, const char* name);
					status_t	Remove(const char* name, FileType type,
									ino_t* id = NULL);
	static			status_t	Rename(Inode* from, Inode* to,
									const char* fromName, const char* toName,
									bool attribute = false, ino_t* id = NULL,
									ino_t* oldID = NULL);

					status_t	Stat(struct stat* st,
									OpenAttrCookie* attr = NULL, bool revalidate = false);
					status_t	WriteStat(const struct stat* st, uint32 mask,
									OpenAttrCookie* attr = NULL);

					status_t	Create(const char* name, int mode, int perms,
									OpenFileCookie* cookie,
									OpenDelegationData* data, ino_t* id);
					status_t	Open(int mode, OpenFileCookie* cookie);
					status_t	Close(OpenFileCookie* cookie);
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					status_t	WriteBackForClose(
									OpenFileCookie* cookie);
					// SPDX-SnippetEnd

					status_t	OpenAttr(const char* name,  int mode,
									OpenAttrCookie* cookie, bool create,
									int32 type = 0);
					status_t	CloseAttr(OpenAttrCookie* cookie);

					status_t	Read(OpenFileCookie* cookie, off_t pos,
									void* buffer, size_t* length);
					status_t	Write(OpenFileCookie* cookie, off_t pos,
									const void* buffer, size_t* _length);

					status_t	ReadDirect(OpenStateCookie* cookie, off_t pos,
									void* buffer, size_t* length, bool* eof);
					status_t	WriteDirect(OpenStateCookie* cookie, off_t pos,
									const void* buffer, size_t* _length);

					status_t	CreateDir(const char* name, int mode,
									ino_t* id);
					status_t	OpenDir(OpenDirCookie* cookie);
					status_t	ReadDir(void* buffer, uint32 size,
									uint32* count, OpenDirCookie* cookie);

					status_t	OpenAttrDir(OpenDirCookie* cookie);

					status_t	TestLock(OpenFileCookie* cookie,
									struct flock* lock);
					status_t	AcquireLock(OpenFileCookie* cookie,
									const struct flock* lock, bool wait);
					status_t	ReleaseLock(OpenFileCookie* cookie,
									const struct flock* lock);
					status_t	ReleaseAllLocks(OpenFileCookie* cookie);

					status_t	GetDirSnapshot(DirectoryCacheSnapshot**
									_snapshot, OpenDirCookie* cookie,
									uint64* _change, bool attribute);

					status_t	LoadAttrDirHandle();

	static inline	ino_t		FileIdToInoT(uint64 fileid);

					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					void		BeginAIOOp(QueuedWrite* write = NULL);
					void		StartWrite(QueuedWrite* write);
					void		EndAIOOp(QueuedWrite* write = NULL);
					// SPDX-SnippetEnd
					bool		AIOIncomplete();
	inline			void		WaitAIOComplete();

	inline			void		SetStale(bool stale = true);
	inline			bool		IsStale() const;

					void		Dump(void (*xprintf)(const char*, ...) = dprintf);

protected:
								Inode();

					void		ReleaseOpenState();

					status_t	CreateState(const char* name, int mode,
									int perms, OpenState* state,
									OpenDelegationData* data);

					void		ReturnDelegation(bool truncate);

					status_t	ReadDirUp(struct dirent* de, uint32 pos,
									uint32 size);
					status_t	FillDirEntry(struct dirent* de, ino_t id,
									const char* name, uint32 pos, uint32 size);

					status_t	ChildAdded(const char* name, uint64 fileID,
									const FileHandle& fileHandle);

					status_t	GetStat(struct stat* st,
									OpenAttrCookie* attr = NULL);

					char*		AttrToFileName(const char* path);

	static inline	status_t	CheckLockType(short ltype, uint32 mode);

private:
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					void		_AddWrite(uint64 offset, uint32 length,
									const char* data, UnstableWrite* unstable);
					void		_RemoveUnstableWrite(UnstableWrite* unstable);
					void		_TruncateUnstableWrites(uint64 size);
					void		_LimitQueuedWrites(uint64 size);
					uint64		_UnstableEnd();
					void		_ReadUnstable(uint64 offset, uint32 requested,
									char* buffer, uint32* _length, bool* _eof);
					bool		_PrepareUnstable();
					bool		_HasWriteState() const;
					status_t	_GetWriteState(OpenState** _state);
					void		_KeepUnstable();
					void		_AdoptUnstable();
	static			status_t	_CommitNode(FileSystem* fileSystem,
									fs_volume* volume, ino_t id);
	static			status_t	_TryCommitNode(FileSystem* fileSystem,
									fs_volume* volume, ino_t id);
	static			UnstableFile* _FindUnstable(FileSystem* fileSystem,
									ino_t id, bool evicted);
	static			bool		_IsGone(FileSystem* fileSystem,
									const FileHandle& handle);
					status_t	_CommitLocked(const RPC::Credentials& user);
					status_t	_ResendWrites(uint64 verifier,
									uint64 lastSequence);
					// SPDX-SnippetEnd
					void		_DumpLocked(void (*xprintf)(const char*, ...), bool dumpDelegation,
									bool dumpAIO) const;
private:
					uint32		fType;

					MetadataCache	fMetaCache;
					DirectoryCache*	fCache;
					DirectoryCache*	fAttrCache;

					rw_lock		fDelegationLock;
					Delegation*	fDelegation;

					uint64		fChange;
					void*		fFileCache;
					mutex		fFileCacheLock;
					uint64		fMaxFileSize;
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					// The new end while the server is asked to make the file
					// shorter, UINT64_MAX otherwise. Changed with fWriteLock
					// write-locked.
					uint64		fWriteLimit;
					// Held by a write(), and by who sets another size. Not
					// needed to read or write a page. It is taken before all
					// other locks of the node.
					mutex		fAppendLock;
					// SPDX-SnippetEnd

					OpenState*	fOpenState;
					mutex		fStateLock;

					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					// Whoever needs more of these locks takes them in this order,
					// and after fDelegationLock:
					// - one COMMIT at a time, and what follows from it. Only its
					//   owner removes from fUnstableWrites.
					// - read-locked for a READ or WRITE, write-locked to send
					//   data again and to change the size. fStateLock can follow.
					// - fUnstableWrites, never during a request to the server
					mutex		fCommitLock;
					rw_lock		fWriteLock;
					mutex		fUnstableLock;
					DoublyLinkedList<UnstableWrite> fUnstableWrites;
					uint32		fUnstableSize;
					uint64		fUnstableSequence;
					UnstableFile* fUnstableFile;
					// what _ResendWrites() is sending
					UnstableWrite* fResending;

					// how often the file is open for writing here
					int32		fWriterCount;
					// The cache can have data that the server did not take.
					bool		fCacheWriteFailed;
					// SPDX-SnippetEnd

					sem_id		fAIOWait;
					uint32		fAIOCount;
					mutex		fAIOLock;
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					// both with fAIOLock locked
					DoublyLinkedList<QueuedWrite> fQueuedWrites;
					QueuedWrite* fRunningWrite;
					// SPDX-SnippetEnd
					uint32		fOpenStateReleasesPending;

					bool		fStale;
};


inline void
Inode::WaitAIOComplete()
{
	acquire_sem(fAIOWait);
	release_sem(fAIOWait);
}


inline ino_t
Inode::FileIdToInoT(uint64 fileid)
{
	if (sizeof(ino_t) >= sizeof(uint64))
		return fileid;
	else
		return (ino_t)fileid ^ (fileid >>
					(sizeof(uint64) - sizeof(ino_t)) * 8);
}


inline ino_t
Inode::ID() const
{
	return FileIdToInoT(fInfo.fFileId);
}


inline mode_t
Inode::Type() const
{
	return sNFSFileTypeToHaiku[fType];
}


inline FileSystem*
Inode::GetFileSystem() const
{
	ASSERT(fFileSystem != NULL);
	return fFileSystem;
}


inline void*
Inode::FileCache()
{
	return fFileCache;
}


inline void
Inode::SetOpenState(OpenState* state)
{
	ASSERT(state != NULL);
	fOpenState = state;
}


inline uint64
Inode::MaxFileSize()
{
	return fMaxFileSize;
}


inline uint64
Inode::Change()
{
	return fChange;
}


inline bool
Inode::Dirty()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return !fUnstableWrites.IsEmpty();
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether the server takes data for this file that is sent without an open
	file. With a delegation it would ask for that back first, as it cannot see
	who sends the data. A lost open file has lost its delegation too.
	@pre fDelegationLock is locked.
*/
inline bool
Inode::CanWriteUnopened() const
{
	return fDelegation == NULL || fOpenState->fStateLost;
}


inline void
Inode::CacheWriteFailed()
{
	fCacheWriteFailed = true;
}
// SPDX-SnippetEnd


inline OpenState*
Inode::GetOpenState()
{
	return fOpenState;
}


inline Delegation*
Inode::GetDelegation() const
{
	return fDelegation;
}


inline void
Inode::SetStale(bool stale)
{
	fStale = stale;
}


inline bool
Inode::IsStale() const
{
	return fStale;
}


#endif	// INODE_H

