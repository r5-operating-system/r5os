/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include "OpenState.h"

#include <util/AutoLock.h>

#include "FileSystem.h"
#include "Request.h"
#include "WorkQueue.h"


OpenState::OpenState()
	:
	fOpened(false),
	fDelegation(NULL),
	fLocks(NULL),
	fLockOwners(NULL)
{
	mutex_init(&fLock, "nfs4 OpenState::fLock");

	mutex_init(&fLocksLock, "nfs4 OpenState::fLocksLock");
	mutex_init(&fOwnerLock, "nfs4 OpenState::fOwnerLock");

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_init(&fUserLock, "nfs4 OpenState::fUserLock");
	fStateLost = false;
	fUser = RPC::Credentials::Current();
	// SPDX-SnippetEnd
}


OpenState::~OpenState()
{
	if (fOpened)
		fFileSystem->RemoveOpenFile(this);
	Close();

	mutex_destroy(&fLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	mutex_destroy(&fUserLock);
	// SPDX-SnippetEnd
	mutex_destroy(&fLocksLock);
	mutex_destroy(&fOwnerLock);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
RPC::Credentials
OpenState::User() const
{
	MutexLocker _(fUserLock);
	return fUser;
}


void
OpenState::SetUser(const RPC::Credentials& user)
{
	MutexLocker _(fUserLock);
	fUser = user;
}
// SPDX-SnippetEnd


LockOwner*
OpenState::GetLockOwner(uint32 owner)
{
	LockOwner* current = fLockOwners;
	while (current != NULL) {
		if (current->fOwner == owner)
			return current;

		current = current->fNext;
	}

	current = new LockOwner(owner);
	if (current == NULL)
		return NULL;

	current->fNext = fLockOwners;
	if (fLockOwners != NULL)
		fLockOwners->fPrev = current;
	fLockOwners = current;

	return current;
}


// Caller must hold fLocksLock
void
OpenState::AddLock(LockInfo* lock)
{
	lock->fNext = fLocks;
	fLocks = lock;
}


// Caller must hold fLocksLock
void
OpenState::RemoveLock(LockInfo* lock, LockInfo* prev)
{
	if (prev != NULL)
		prev->fNext = lock->fNext;
	else
		fLocks = lock->fNext;
}


void
OpenState::DeleteLock(LockInfo* lock)
{
	MutexLocker _(fOwnerLock);

	LockOwner* owner = lock->fOwner;
	delete lock;

	if (owner->fUseCount == 0) {
		if (owner->fPrev)
			owner->fPrev->fNext = owner->fNext;
		else
			fLockOwners = owner->fNext;
		if (owner->fNext)
			owner->fNext->fPrev = owner->fPrev;

		_ReleaseLockOwner(owner);
		delete owner;
	}
}


status_t
OpenState::_ReleaseLockOwner(LockOwner* owner)
{
	ASSERT(owner != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* server = fFileSystem->Server();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		const RPC::Credentials user = User();
		Request request(server, fFileSystem, user);
		// SPDX-SnippetEnd
		RequestBuilder& req = request.Builder();

		req.ReleaseLockOwner(this, owner);

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (HandleErrors(attempt, reply.NFS4Error(), server, NULL, NULL,
				NULL, &user)) {
			continue;
		}
		// SPDX-SnippetEnd

		return reply.ReleaseLockOwner();
	} while (true);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The file was opened, or opened again after its state was lost. The server
	then no longer knows the owners of the old locks either.
*/
void
OpenState::StateRenewed()
{
	if (!fStateLost)
		return;

	MutexLocker _(fOwnerLock);
	for (LockOwner* owner = fLockOwners; owner != NULL; owner = owner->fNext) {
		MutexLocker ownerLocker(owner->fLock);
		memset(owner->fStateId, 0, sizeof(owner->fStateId));
	}
	fStateLost = false;
}
// SPDX-SnippetEnd


status_t
OpenState::Reclaim(uint64 newClientID)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!fOpened || fStateLost)
		return B_OK;
	// SPDX-SnippetEnd

	MutexLocker _(fLock);

	if (fClientID == newClientID)
		return B_OK;
	fClientID = newClientID;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_ReclaimOpen(newClientID);
	if (!fStateLost)
		_ReclaimLocks(newClientID);
	// SPDX-SnippetEnd

	return B_OK;
}


status_t
OpenState::_ReclaimOpen(uint64 newClientID)
{
	bool confirm;
	OpenDelegationData delegation;
	delegation.fType = OPEN_DELEGATE_NONE;
	delegation.fRecall = false;

	status_t result;
	uint32 sequence = fFileSystem->OpenOwnerSequenceLock();
	OpenDelegation delegType = fDelegation != NULL ? fDelegation->Type()
		: OPEN_DELEGATE_NONE;
	uint32 attempt = 0;
	do {
		RPC::Server* server = fFileSystem->Server();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		const RPC::Credentials user = User();
		Request request(server, fFileSystem, user);
		// SPDX-SnippetEnd
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.Open(CLAIM_PREVIOUS, sequence, sModeToAccess(fMode), newClientID,
			OPEN4_NOCREATE, fFileSystem->OpenOwner(), NULL, NULL, 0, false,
			delegType);

		result = request.Send();
		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}

		ReplyInterpreter& reply = request.Reply();

		result = reply.PutFH();
		if (result == B_OK)
			sequence += IncrementSequence(reply.NFS4Error());

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Migrate() would wait for the lock of the list of open files, which
		// the caller of Reclaim() holds.
		if (reply.NFS4Error() != NFS4ERR_STALE_CLIENTID
			&& reply.NFS4Error() != NFS4ERR_MOVED
			&& reply.NFS4Error() != NFS4ERR_LEASE_MOVED
			&& HandleErrors(attempt, reply.NFS4Error(), server, NULL, NULL,
				&sequence, &user)) {
			continue;
		}

		result = reply.Open(fStateID, &fStateSeq, &confirm, &delegation);
		if (result != B_OK) {
			// The server does not give the file back, asking again does not
			// help. Unless it has restarted once more: then this is called
			// again.
			if (reply.NFS4Error() != NFS4ERR_STALE_CLIENTID)
				fStateLost = true;
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}
		// SPDX-SnippetEnd

		break;
	} while (true);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fDelegation != NULL) {
		fDelegation->SetData(delegation);

		// Give it up when the server wants it back, and also when the server
		// did not give it again: the file must then be checked for changes.
		// Another thread does that, and writes what is in the cache first.
		if (delegation.fRecall || delegation.fType == OPEN_DELEGATE_NONE)
			fDelegation->QueueRecall();
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (confirm) {
		const RPC::Credentials user = User();
		result = ConfirmOpen(fInfo.fHandle, this, &sequence, &user);
		if (result != B_OK) {
			// the server does not accept an open file that is not confirmed
			fStateLost = true;
		}
	}
	// SPDX-SnippetEnd

 	fFileSystem->OpenOwnerSequenceUnlock(sequence);
	return result;
}


status_t
OpenState::_ReclaimLocks(uint64 newClientID)
{
	MutexLocker _(fLocksLock);
	LockInfo* linfo = fLocks;
	while (linfo != NULL) {
		uint32 attempt = 0;
		uint32 sequence = fFileSystem->OpenOwnerSequenceLock();
		do {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Always after the lock of the sequence, as in AcquireLock(), and
			// not while waiting in HandleErrors(), which takes that one again.
			MutexLocker locker(linfo->fOwner->fLock);
			if (linfo->fOwner->fClientId != newClientID) {
				memset(linfo->fOwner->fStateId, 0, sizeof(linfo->fOwner->fStateId));
				linfo->fOwner->fClientId = newClientID;
			}
			// SPDX-SnippetEnd

			RPC::Server* server = fFileSystem->Server();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			const RPC::Credentials user = User();
			Request request(server, fFileSystem, user);
			// SPDX-SnippetEnd
			RequestBuilder& req = request.Builder();

			req.PutFH(fInfo.fHandle);
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			const bool newOwner = linfo->fOwner->IsNew();
			req.Lock(this, linfo, &sequence, true);
			// SPDX-SnippetEnd

			status_t result = request.Send();
			if (result != B_OK) {
				fFileSystem->OpenOwnerSequenceUnlock(sequence);
				break;
			}

			ReplyInterpreter& reply = request.Reply();

			result = reply.PutFH();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (result == B_OK) {
				const uint32 increment = IncrementSequence(reply.NFS4Error());
				if (newOwner)
					sequence += increment;
				linfo->fOwner->fSequence += increment;
			}

			reply.Lock(linfo);
			locker.Unlock();

			// see _ReclaimOpen() for NFS4ERR_MOVED
			if (reply.NFS4Error() != NFS4ERR_STALE_CLIENTID
				&& reply.NFS4Error() != NFS4ERR_STALE_STATEID
				&& reply.NFS4Error() != NFS4ERR_MOVED
				&& reply.NFS4Error() != NFS4ERR_LEASE_MOVED
				&& (newOwner || reply.NFS4Error() != NFS4ERR_BAD_SEQID)
				&& HandleErrors(attempt, reply.NFS4Error(), server, NULL, NULL,
					&sequence, &user)) {
				continue;
			}
			// SPDX-SnippetEnd

			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			break;
		} while (true);

		linfo = linfo->fNext;
	}

	return B_OK;
}


status_t
OpenState::Close()
{
	if (!fOpened)
		return B_OK;

	MutexLocker _(fLock);
	fOpened = false;

	uint32 attempt = 0;
	uint32 sequence = fFileSystem->OpenOwnerSequenceLock();
	do {
		RPC::Server* serv = fFileSystem->Server();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		const RPC::Credentials user = User();
		Request request(serv, fFileSystem, user);
		// SPDX-SnippetEnd
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.Close(sequence, fStateID, fStateSeq);

		status_t result = request.Send();
		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}

		ReplyInterpreter& reply = request.Reply();

		result = reply.PutFH();
		if (result == B_OK)
			sequence += IncrementSequence(reply.NFS4Error());

		// RFC 3530 8.10.1. Some servers does not do anything to help client
		// recognize retried CLOSE requests so we just assume that BAD_STATEID
		// on CLOSE request is just a result of retransmission.
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A server that has restarted or let the lease expire has nothing left
		// to close either.
		if (reply.NFS4Error() == NFS4ERR_BAD_STATEID
			|| reply.NFS4Error() == NFS4ERR_STALE_STATEID
			|| reply.NFS4Error() == NFS4ERR_STALE_CLIENTID
			|| reply.NFS4Error() == NFS4ERR_EXPIRED) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return B_OK;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (HandleErrors(attempt, reply.NFS4Error(), serv, NULL, this,
				&sequence, &user)) {
			continue;
		}
		// SPDX-SnippetEnd
 		fFileSystem->OpenOwnerSequenceUnlock(sequence);

		return reply.Close();
	} while (true);
}


void
OpenState::Dump(void (*xprintf)(const char*, ...))
{
	status_t status = B_OK;
	if (xprintf != kprintf)
		status = mutex_trylock(&fLock);

	if (status == B_OK)
		_DumpLocked(xprintf);
	else
		xprintf("OpenState at %p locked\n", this);

	if (xprintf != kprintf && status == B_OK)
		mutex_unlock(&fLock);

	return;
}


void
OpenState::_DumpLocked(void (*xprintf)(const char*, ...)) const
{
	xprintf("OpenState at %p for ino %" B_PRIdINO "\n", this, Inode::FileIdToInoT(fInfo.fFileId));

	xprintf("\tFileHandle ");
	fInfo.fHandle.Dump(xprintf);

	xprintf("\t");
	fInfo.fNames->Dump(xprintf);

	xprintf("\tmode %x, opened %d, delegation %p, refs %" B_PRIu32 "\n",
		static_cast<unsigned int>(fMode), fOpened, fDelegation, CountReferences());

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	xprintf("\tuid %" B_PRIu32 ", gid %" B_PRIu32 "\n", fUser.fUid,
		fUser.fGid);
	// SPDX-SnippetEnd

	xprintf("\tstate id and sequence %" B_PRIu32 " %" B_PRIu32 " %" B_PRIu32 " %" B_PRIu32 "\n",
		fStateID[0], fStateID[1], fStateID[2], fStateSeq);

	return;
}

