/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include <AutoDeleter.h>

#include "IdMap.h"
#include "Inode.h"
#include "NFS4Inode.h"
#include "Request.h"


status_t
NFS4Inode::GetChangeInfo(uint64* change, bool attrDir)
{
	ASSERT(change != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		if (attrDir)
			req.PutFH(fInfo.fAttrDir);
		else
			req.PutFH(fInfo.fHandle);

		Attribute attr[] = { FATTR4_CHANGE };
		req.GetAttr(attr, sizeof(attr) / sizeof(Attribute));

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		if (HandleErrors(attempt, reply.NFS4Error(), serv))
			continue;

		reply.PutFH();

		AttrValue* values;
		uint32 count;
		result = reply.GetAttr(&values, &count);
		if (result != B_OK)
			return result;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// FATTR4_CHANGE is mandatory
		if (!sHasAttribute(values, count, 0, FATTR4_CHANGE)) {
			delete[] values;
			return B_BAD_VALUE;
		}
		// SPDX-SnippetEnd
		*change = values[0].fData.fValue64;
		delete[] values;

		return B_OK;
	} while (true);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
NFS4Inode::CommitWrites(bool retryFailedSend, const RPC::Credentials& user,
	uint64* verifier)
// SPDX-SnippetEnd
{
	uint32 attempt = 0;
	uint32 retryLimit = 0;
	bool hard = true;
	if (fFileSystem != NULL) {
		retryLimit = fFileSystem->GetConfiguration().fRetryLimit;
		hard = fFileSystem->GetConfiguration().fHard;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// HandleErrors() keeps more in this than a number, see NFS4Object.cpp
	uint32 errorAttempt = 0;
	// SPDX-SnippetEnd

	do {
		RPC::Server* serv = fFileSystem->Server();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		Request request(serv, fFileSystem, user, retryFailedSend);
		// SPDX-SnippetEnd
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.Commit(0, 0);

		status_t result = request.Send();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (result != B_OK) {
			if (!retryFailedSend || (!hard && attempt >= retryLimit))
				return result;

			// The server does not reply to a commit request while it waits for
			// a delegation. The thread that gives it back takes the lock of
			// Inode::Commit() only after that.
			++attempt;
			continue;
		}
		// SPDX-SnippetEnd

		ReplyInterpreter& reply = request.Reply();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (HandleErrors(errorAttempt, reply.NFS4Error(), serv, NULL, NULL,
				NULL, &user)) {
			continue;
		}
		// SPDX-SnippetEnd

		reply.PutFH();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		return reply.Commit(verifier);
		// SPDX-SnippetEnd
	} while (true);
}


status_t
NFS4Inode::Access(uint32* allowed)
{
	ASSERT(allowed != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.Access();

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		if (HandleErrors(attempt, reply.NFS4Error(), serv))
			continue;

		reply.PutFH();

		return reply.Access(NULL, allowed);
	} while (true);
}


status_t
NFS4Inode::LookUp(const char* name, uint64* change, uint64* fileID,
	FileHandle* handle, bool parent)
{
	ASSERT(name != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		(void)parent;	// TODO: add support for named attributes
		req.PutFH(fInfo.fHandle);

		if (change != NULL) {
			Attribute dirAttr[] = { FATTR4_CHANGE };
			req.GetAttr(dirAttr, sizeof(dirAttr) / sizeof(Attribute));
		}

		if (!strcmp(name, ".."))
			req.LookUpUp();
		else
			req.LookUp(name);

		if (handle != NULL)
			req.GetFH();

		Attribute attr[] = { FATTR4_FSID, FATTR4_FILEID };
		req.GetAttr(attr, sizeof(attr) / sizeof(Attribute));

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		if (HandleErrors(attempt, reply.NFS4Error(), serv))
			continue;

		reply.PutFH();

		AttrValue* values;
		uint32 count;
		if (change != NULL) {
			result = reply.GetAttr(&values, &count);
			if (result != B_OK)
				return result;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (!sHasAttribute(values, count, 0, FATTR4_CHANGE)) {
				delete[] values;
				return B_BAD_VALUE;
			}
			// SPDX-SnippetEnd
			*change = values[0].fData.fValue64;
			delete[] values;
		}

		if (!strcmp(name, ".."))
			result = reply.LookUpUp();
		else
			result = reply.LookUp();
		if (result != B_OK)
			return result;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (handle != NULL) {
			result = reply.GetFH(handle);
			if (result != B_OK)
				return result;
		}
		// SPDX-SnippetEnd

		result = reply.GetAttr(&values, &count);
		if (result != B_OK)
			return result;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// FATTR4_FSID is mandatory
		if (!sHasAttribute(values, count, 0, FATTR4_FSID)) {
			delete[] values;
			return B_BAD_VALUE;
		}
		// SPDX-SnippetEnd
		FileSystemId* fsid
			= reinterpret_cast<FileSystemId*>(values[0].fData.fPointer);
		if (*fsid != fFileSystem->FsId()) {
			delete[] values;
			return B_ENTRY_NOT_FOUND;
		}

		if (fileID != NULL) {
			if (count < 2 || values[1].fAttribute != FATTR4_FILEID)
				*fileID = fFileSystem->AllocFileId();
			else
				*fileID = values[1].fData.fValue64;
		}

		delete[] values;

		return B_OK;
	} while (true);
}


status_t
NFS4Inode::Link(Inode* dir, const char* name, ChangeInfo* changeInfo)
{
	ASSERT(dir != NULL);
	ASSERT(name != NULL);
	ASSERT(changeInfo != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.SaveFH();
		req.PutFH(dir->fInfo.fHandle);
		req.Link(name);

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		if (HandleErrors(attempt, reply.NFS4Error(), serv))
			continue;

		reply.PutFH();
		reply.SaveFH();
		reply.PutFH();

		return reply.Link(&changeInfo->fBefore, &changeInfo->fAfter,
			changeInfo->fAtomic);
	} while (true);
}


status_t
NFS4Inode::ReadLink(void* buffer, size_t* length)
{
	ASSERT(buffer != NULL);
	ASSERT(length != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.ReadLink();	

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		if (HandleErrors(attempt, reply.NFS4Error(), serv))
			continue;

		reply.PutFH();

		uint32 size;
		result = reply.ReadLink(buffer, &size, *length);
		*length = static_cast<size_t>(size);

		return result;
	} while (true);
}


status_t
NFS4Inode::GetStat(AttrValue** values, uint32* count, OpenAttrCookie* cookie)
{
	ASSERT(values != NULL);
	ASSERT(count != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		if (cookie != NULL)
			req.PutFH(cookie->fOpenState->fInfo.fHandle);
		else
			req.PutFH(fInfo.fHandle);

		Attribute attr[] = { FATTR4_SIZE, FATTR4_MODE, FATTR4_NUMLINKS,
							FATTR4_OWNER, FATTR4_OWNER_GROUP,
							FATTR4_TIME_ACCESS, FATTR4_TIME_CREATE,
							FATTR4_TIME_METADATA, FATTR4_TIME_MODIFY };
		req.GetAttr(attr, sizeof(attr) / sizeof(Attribute));

		status_t result = request.Send(cookie);
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		if (HandleErrors(attempt, reply.NFS4Error(), serv))
			continue;

		reply.PutFH();

		return reply.GetAttr(values, count);
	} while (true);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	With \a sizeLocked the caller has the locks that change the size of the file,
	see Inode::UnlockAndRelockSizeLocks().
*/
status_t
NFS4Inode::WriteStat(OpenState* state, Delegation* delegation, AttrValue* attrs,
	uint32 attrCount, bool sizeLocked)
// SPDX-SnippetEnd
{
	ASSERT(attrs != NULL);

	uint32 attempt = 0;
	Inode* inode = delegation != NULL ? delegation->GetInode() : NULL;

	bool useDelegationStateID = true;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		uint32 stateID[3];
		memset(stateID, 0, sizeof(stateID));
		uint32 stateSeq = 0;

		if (state != NULL) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (state->fDelegation != NULL && useDelegationStateID
				&& state->fDelegation->Type() != OPEN_DELEGATE_NONE) {
				delegation = state->fDelegation;
				delegation->GetStateIDandSeq(stateID, stateSeq);
			} else {
				memcpy(stateID, state->fStateID, sizeof(stateID));
				stateSeq = state->fStateSeq;
			}
			// SPDX-SnippetEnd
			req.PutFH(state->fInfo.fHandle);
			req.SetAttr(stateID, stateSeq, attrs, attrCount);
		} else {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (delegation != NULL && useDelegationStateID
				&& delegation->Type() != OPEN_DELEGATE_NONE) {
				// We might have a delegation regardless of whether the file is open.
				delegation->GetStateIDandSeq(stateID, stateSeq);
			}
			// SPDX-SnippetEnd
			req.PutFH(fInfo.fHandle);
			req.SetAttr(stateID, stateSeq, attrs, attrCount);
		}

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner (RenkuOS)
		// SPDX-License-Identifier: MIT
		// The delegation might have just been recalled: try once more without
		// it. That is before HandleErrors(), and useDelegationStateID is never
		// set again, so there is one retry at most.
		if ((reply.NFS4Error() == NFS4ERR_OPENMODE
				|| reply.NFS4Error() == NFS4ERR_BAD_STATEID)
			&& useDelegationStateID
			&& (state != NULL ? state->fDelegation : delegation) != NULL) {
			useDelegationStateID = false;
			continue;
		}
		// SPDX-SnippetEnd

		if (HandleErrors(attempt, reply.NFS4Error(), serv, NULL, state)) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (reply.NFS4Error() == NFS4ERR_DELAY && sizeLocked) {
				// The server can be waiting for a delegation, and the thread
				// that gives it back writes to the file first.
				Inode* self = static_cast<Inode*>(this);
				self->UnlockAndRelockSizeLocks();
				// The OpenState and Delegation pointers might be invalid now.
				state = self->GetOpenState();
				delegation = self->GetDelegation();
				continue;
			}
			// SPDX-SnippetEnd
			if (reply.NFS4Error() == NFS4ERR_DELAY && delegation != NULL) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				if (inode != NULL) {
					inode->UnlockAndRelockStateLocks();
					// The OpenState and Delegation pointers might be invalid now.
					state = inode->GetOpenState();
					delegation = inode->GetDelegation();
				} else {
					// The delegation of a named attribute: the caller holds
					// only the delegation lock. The pointer is taken from the
					// state again.
					delegation->GetInode()->UnlockAndRelockDelegationLock();
					delegation = NULL;
				}
				// SPDX-SnippetEnd
			}
			continue;
		}

		reply.PutFH();
		result = reply.SetAttr();

		if (result != B_OK)
			return result;

		return B_OK;
	} while (true);
}


status_t
NFS4Inode::RenameNode(Inode* from, Inode* to, const char* fromName,
	const char* toName, ChangeInfo* fromChange, ChangeInfo* toChange,
	uint64* fileID, bool attribute)
{
	ASSERT(from != NULL);
	ASSERT(to != NULL);
	ASSERT(fromName != NULL);
	ASSERT(toName != NULL);
	ASSERT(fromChange != NULL);
	ASSERT(toChange != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* server = from->fFileSystem->Server();
		Request request(server, from->fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		if (attribute)
			req.PutFH(from->fInfo.fAttrDir);
		else
			req.PutFH(from->fInfo.fHandle);
		req.SaveFH();
		if (attribute)
			req.PutFH(to->fInfo.fAttrDir);
		else
			req.PutFH(to->fInfo.fHandle);
		req.Rename(fromName, toName);

		if (!attribute) {
			req.LookUp(toName);
			Attribute attr[] = { FATTR4_FILEID };
			req.GetAttr(attr, sizeof(attr) / sizeof(Attribute));
		}

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		// If we have to wait, migrate to another server, etc then the first
		// HandleErrors() will do that. However, if the file handles
		// were invalid then we need to update both Inodes.
		bool retry = from->HandleErrors(attempt, reply.NFS4Error(), server);
		if (IsFileHandleInvalid(reply.NFS4Error()))
			retry |= to->HandleErrors(attempt, reply.NFS4Error(), server);
		if (retry)
			continue;

		reply.PutFH();
		reply.SaveFH();
		reply.PutFH();

		result = reply.Rename(&fromChange->fBefore, &fromChange->fAfter,
			fromChange->fAtomic, &toChange->fBefore, &toChange->fAfter,
			toChange->fAtomic);
		if (result != B_OK)
			return result;

		if (!attribute) {
			result = reply.LookUp();
			if (result != B_OK)
				return result;

			AttrValue* values;
			uint32 count;
			result = reply.GetAttr(&values, &count);
			if (result != B_OK)
				return result;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (!sHasAttribute(values, count, 0, FATTR4_FILEID))
				*fileID = from->fFileSystem->AllocFileId();
			else
				*fileID = values[0].fData.fValue64;
			// SPDX-SnippetEnd

			delete[] values;
		}

		return B_OK;
	} while (true);
}


status_t
NFS4Inode::CreateFile(const char* name, int mode, int perms, OpenState* state,
	ChangeInfo* changeInfo, uint64* fileID, FileHandle* handle,
	OpenDelegationData* delegation)
{
	ASSERT(name != NULL);
	ASSERT(state != NULL);
	ASSERT(changeInfo != NULL);
	ASSERT(handle != NULL);
	ASSERT(delegation != NULL);

	bool confirm;
	status_t result;

	uint32 attempt = 0;
	uint32 sequence = fFileSystem->OpenOwnerSequenceLock();
	do {
		state->fClientID = fFileSystem->NFSServer()->ClientId();

		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);

		AttrValue cattr[2];
		uint32 i = 0;
		if ((mode & O_TRUNC) == O_TRUNC) {
			cattr[i].fAttribute = FATTR4_SIZE;
			cattr[i].fFreePointer = false;
			cattr[i].fData.fValue64 = 0;
			i++;
		}
		cattr[i].fAttribute = FATTR4_MODE;
		cattr[i].fFreePointer = false;
		cattr[i].fData.fValue32 = perms;
		i++;

		req.Open(CLAIM_NULL, sequence, sModeToAccess(mode),
			state->fClientID, OPEN4_CREATE, fFileSystem->OpenOwner(), name,
			cattr, i, (mode & O_EXCL) == O_EXCL);

		req.GetFH();

		if (fFileSystem->IsAttrSupported(FATTR4_FILEID)) {
			Attribute attr[] = { FATTR4_FILEID };
			req.GetAttr(attr, sizeof(attr) / sizeof(Attribute));
		}

		result = request.Send();
		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}

		ReplyInterpreter& reply = request.Reply();

		result = reply.PutFH();
		if (result == B_OK)
			sequence += IncrementSequence(reply.NFS4Error());

		if (HandleErrors(attempt, reply.NFS4Error(), serv, NULL, state,
				&sequence)) {
			continue;
		}

		result = reply.Open(state->fStateID, &state->fStateSeq, &confirm,
			delegation, changeInfo);
		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		result = reply.GetFH(handle);
		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}
		// SPDX-SnippetEnd

		if (fFileSystem->IsAttrSupported(FATTR4_FILEID)) {
			AttrValue* values;
			uint32 count;
			result = reply.GetAttr(&values, &count);
			if (result != B_OK) {
				fFileSystem->OpenOwnerSequenceUnlock(sequence);
				return result;
			}

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (sHasAttribute(values, count, 0, FATTR4_FILEID))
				*fileID = values[0].fData.fValue64;
			else
				*fileID = fFileSystem->AllocFileId();
			// SPDX-SnippetEnd

			delete[] values;
		} else
			*fileID = fFileSystem->AllocFileId();

		break;
	} while (true);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Only an open that is confirmed is one: the caller deletes the state after
	// an error, and an opened state would then be closed and taken out of a
	// list that it is not in yet.
	if (confirm)
		result = ConfirmOpen(*handle, state, &sequence);
	if (result == B_OK) {
		state->fOpened = true;
		state->StateRenewed();
	}
	// SPDX-SnippetEnd

	fFileSystem->OpenOwnerSequenceUnlock(sequence);
	return result;
}


status_t
NFS4Inode::OpenFile(OpenState* state, int mode, OpenDelegationData* delegation)
{
	ASSERT(state != NULL);
	ASSERT(delegation != NULL);

	bool confirm;
	status_t result;

	uint32 attempt = 0;
	uint32 sequence = fFileSystem->OpenOwnerSequenceLock();
	do {
		state->fClientID = fFileSystem->NFSServer()->ClientId();

		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		// Since we are opening the file using a pair (parentFH, name) we
		// need to check for race conditions.
		if (fFileSystem->IsAttrSupported(FATTR4_FILEID)) {
			req.PutFH(fInfo.fNames->fNames.Head()->fParent->fHandle);
			req.LookUp(fInfo.fNames->fNames.Head()->fName);
			AttrValue attr;
			attr.fAttribute = FATTR4_FILEID;
			attr.fFreePointer = false;
			attr.fData.fValue64 = fInfo.fFileId;
			req.Verify(&attr, 1);
		} else if (fFileSystem->ExpireType() == FH4_PERSISTENT) {
			req.PutFH(fInfo.fNames->fNames.Head()->fParent->fHandle);
			req.LookUp(fInfo.fNames->fNames.Head()->fName);
			AttrValue attr;
			attr.fAttribute = FATTR4_FILEHANDLE;
			attr.fFreePointer = true;
			attr.fData.fPointer = malloc(sizeof(fInfo.fHandle));
			memcpy(attr.fData.fPointer, &fInfo.fHandle, sizeof(fInfo.fHandle));
			req.Verify(&attr, 1);
		}

		req.PutFH(fInfo.fNames->fNames.Head()->fParent->fHandle);
		req.Open(CLAIM_NULL, sequence, sModeToAccess(mode), state->fClientID,
			OPEN4_NOCREATE, fFileSystem->OpenOwner(),
			fInfo.fNames->fNames.Head()->fName);
		req.GetFH();

		result = request.Send();
		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}

		ReplyInterpreter& reply = request.Reply();

		// Verify if the file we want to open is the file this Inode
		// represents.
		if (fFileSystem->IsAttrSupported(FATTR4_FILEID)
			|| fFileSystem->ExpireType() == FH4_PERSISTENT) {
			reply.PutFH();
			result = reply.LookUp();
			if (result != B_OK) {
				fFileSystem->OpenOwnerSequenceUnlock(sequence);
				return result;
			}

			result = reply.Verify();
			if (result != B_OK && reply.NFS4Error() == NFS4ERR_NOT_SAME) {
				fFileSystem->OpenOwnerSequenceUnlock(sequence);
				return B_ENTRY_NOT_FOUND;
			}
		}

		result = reply.PutFH();
		if (result == B_OK)
			sequence += IncrementSequence(reply.NFS4Error());

		if (HandleErrors(attempt, reply.NFS4Error(), serv, NULL, state,
				&sequence)) {
			continue;
		}

		result = reply.Open(state->fStateID, &state->fStateSeq, &confirm,
			delegation);
		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}

		FileHandle handle;
		result = reply.GetFH(&handle);
		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}

		break;
	} while (true);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Only an open that is confirmed is one: the caller deletes the state after
	// an error, and an opened state would then be closed and taken out of a
	// list that it is not in yet.
	if (confirm)
		result = ConfirmOpen(fInfo.fHandle, state, &sequence);
	if (result == B_OK) {
		state->fOpened = true;
		state->StateRenewed();
	}
	// SPDX-SnippetEnd

	fFileSystem->OpenOwnerSequenceUnlock(sequence);
	return result;
}


status_t
NFS4Inode::OpenAttr(OpenState* state, const char* name, int mode,
	OpenDelegationData* delegation, bool create)
{
	ASSERT(name != NULL);
	ASSERT(state != NULL);
	ASSERT(delegation != NULL);

	bool confirm;
	status_t result;

	uint32 attempt = 0;
	uint32 sequence = fFileSystem->OpenOwnerSequenceLock();
	do {
		state->fClientID = fFileSystem->NFSServer()->ClientId();

		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fAttrDir);
		req.Open(CLAIM_NULL, sequence, sModeToAccess(mode), state->fClientID,
			create ? OPEN4_CREATE : OPEN4_NOCREATE, fFileSystem->OpenOwner(),
			name);
		req.GetFH();

		result = request.Send();
		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}

		ReplyInterpreter& reply = request.Reply();

		result = reply.PutFH();
		if (result == B_OK)
			sequence += IncrementSequence(reply.NFS4Error());

		if (HandleErrors(attempt, reply.NFS4Error(), serv, NULL, state,
				&sequence)) {
			continue;
		}

		result = reply.Open(state->fStateID, &state->fStateSeq, &confirm,
			delegation);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (result == B_OK)
			result = reply.GetFH(&state->fInfo.fHandle);
		// SPDX-SnippetEnd

		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}

		break;
	} while (true);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Only an open that is confirmed is one: the caller deletes the state after
	// an error, and an opened state would then be closed and taken out of a
	// list that it is not in yet.
	if (confirm)
		result = ConfirmOpen(state->fInfo.fHandle, state, &sequence);
	if (result == B_OK) {
		state->fOpened = true;
		state->StateRenewed();
	}
	// SPDX-SnippetEnd

	fFileSystem->OpenOwnerSequenceUnlock(sequence);
	return result;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Who opened the file for writing last. */
RPC::Credentials
NFS4Inode::Writer()
{
	MutexLocker _(fUserLock);
	return fWriter;
}


/*!	The users to read for the cache as, the first one first. The thread that
	does it belongs to nobody. The others are for when the server refuses, as a
	user can lose the right to read while another one still has the file open.
	All of them had the file open, and nobody gets data from the cache without
	opening the file. \a users has room for three.
*/
uint32
NFS4Inode::_GetCacheReaders(const OpenState* state, RPC::Credentials* users)
{
	const RPC::Credentials* known[3] = {};
	const RPC::Credentials opener = state != NULL
		? state->User() : RPC::Credentials();
	const bool writeOnly = state != NULL
		&& (state->fMode & O_RWMASK) == O_WRONLY;

	MutexLocker _(fUserLock);
	// open for writing only: a part of a page is written, not by the reader
	known[writeOnly ? 1 : 0] = fHasReader ? &fReader : NULL;
	known[writeOnly ? 0 : 1] = state != NULL ? &opener : NULL;
	known[2] = fHasWriter ? &fWriter : NULL;

	uint32 count = 0;
	for (int i = 0; i < 3; i++) {
		bool add = known[i] != NULL;
		for (uint32 j = 0; add && j < count; j++)
			add = !(users[j] == *known[i]);
		if (add)
			users[count++] = *known[i];
	}
	return count;
}


/*!	Without \a cookie this fills the cache, see _GetCacheReaders(). Without
	\a state too, the file is not open, but a program still has it mapped. The
	READ then has the anonymous state ID (RFC 7530, 9.1.4.3), which a server can
	refuse.
	@pre fDelegationLock and fWriteLock are read-locked.
*/
// SPDX-SnippetEnd
status_t
NFS4Inode::ReadFile(OpenStateCookie* cookie, OpenState* state, uint64 position,
	uint32* length, void* buffer, bool* eof)
{
	ASSERT(length != NULL);
	ASSERT(buffer != NULL);
	ASSERT(eof != NULL);

	uint32 attempt = 0;
	bool useDelegationStateID = true;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	RPC::Credentials users[3];
	uint32 user = 0;
	uint32 userCount = cookie == NULL ? _GetCacheReaders(state, users) : 0;
	if (userCount == 0) {
		users[0] = RPC::Credentials::Current();
		userCount = 1;
	}
	// SPDX-SnippetEnd
	do {
		RPC::Server* serv = fFileSystem->Server();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		Request request(serv, fFileSystem, users[user]);
		// SPDX-SnippetEnd
		RequestBuilder& req = request.Builder();

		uint32 stateID[3];
		memset(stateID, 0, sizeof(stateID));
		uint32 stateSeq = 0;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (state == NULL) {
			// the anonymous state ID is all zeros
		} else if (state->fDelegation != NULL && useDelegationStateID
			&& state->fDelegation->Type() != OPEN_DELEGATE_NONE) {
			state->fDelegation->GetStateIDandSeq(stateID, stateSeq);
		} else {
			memcpy(stateID, state->fStateID, sizeof(stateID));
			stateSeq = state->fStateSeq;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		req.PutFH(state != NULL ? state->fInfo.fHandle : fInfo.fHandle);
		// SPDX-SnippetEnd
		req.Read(stateID, stateSeq, position, *length);

		status_t result = request.Send(cookie);
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner (RenkuOS)
		// SPDX-License-Identifier: MIT
		// one retry without the delegation, see WriteStat()
		if ((reply.NFS4Error() == NFS4ERR_OPENMODE
				|| reply.NFS4Error() == NFS4ERR_BAD_STATEID)
			&& useDelegationStateID && state != NULL
			&& state->fDelegation != NULL) {
			useDelegationStateID = false;
			continue;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (reply.NFS4Error() == NFS4ERR_ACCESS && user + 1 < userCount) {
			user++;
			continue;
		}
		if (reply.NFS4Error() == NFS4ERR_OPENMODE && cookie == NULL
			&& state != NULL && state->fDelegation == NULL) {
			// The file is open for writing only by now, and somebody still has
			// it mapped.
			state = NULL;
			continue;
		}
		if (state == NULL && reply.NFS4Error() == NFS4ERR_LOCKED) {
			// Somebody else has it locked, or open so that others cannot read.
			// That can take for ever.
			return B_NOT_ALLOWED;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (HandleErrors(attempt, reply.NFS4Error(), serv, cookie, state,
				NULL, &users[user])) {
			// The server can be waiting for a delegation, and the thread that
			// gives it back needs these locks. See Inode::ReadDirect().
			if (reply.NFS4Error() == NFS4ERR_DELAY) {
				static_cast<Inode*>(this)
					->UnlockAndRelockDelegationAndWriteLock();
				if (state == NULL) {
					// It can be open again, with a delegation that the server
					// would wait for.
					state = static_cast<Inode*>(this)->GetOpenState();
				}
			}
			continue;
		}
		// SPDX-SnippetEnd

		reply.PutFH();
		result = reply.Read(buffer, length, eof);
		if (result != B_OK)
			return result;

		return B_OK;
	} while (true);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	With \a stable the server stores the data before it answers. Without it the
	server may keep the data in memory. On return \a stable says what it did, and
	\a verifier which life of the server has the data in memory.
	@pre fDelegationLock and fWriteLock are read-locked. For a \a resend only
	fWriteLock is locked, for writing.

	Without \a state the file is not open. The data is then sent with the
	anonymous state ID (RFC 7530, 9.1.4.3), which a server can refuse.
	Returns B_BUSY when the file was made shorter while the locks were released,
	so that \a length may no longer be right.
*/
status_t
NFS4Inode::WriteFile(OpenStateCookie* cookie, OpenState* state, uint64 position,
	uint32* length, const void* buffer, bool* stable, uint64* verifier,
	bool resend)
// SPDX-SnippetEnd
{
	ASSERT(length != NULL);
	ASSERT(buffer != NULL);

	uint32 attempt = 0;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool useDelegationStateID = !resend && state != NULL;
	// The user of the open file may have opened it only for reading. When the
	// server refuses that one, the user who opened it for writing is tried.
	const RPC::Credentials writer = cookie != NULL ? cookie->fUser : Writer();
	const RPC::Credentials opener = state != NULL ? state->User() : writer;
	bool asWriter = opener == writer;
	// SPDX-SnippetEnd
	do {
		RPC::Server* serv = fFileSystem->Server();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		Request request(serv, fFileSystem, asWriter ? writer : opener);
		// SPDX-SnippetEnd
		RequestBuilder& req = request.Builder();

		uint32 stateID[3];
		memset(stateID, 0, sizeof(stateID));
		uint32 stateSeq = 0;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (state == NULL) {
			// the anonymous state ID is all zeros
		} else if (useDelegationStateID && state->fDelegation != NULL
			&& state->fDelegation->Type() != OPEN_DELEGATE_NONE) {
			state->fDelegation->GetStateIDandSeq(stateID, stateSeq);
		} else {
			memcpy(stateID, state->fStateID, sizeof(stateID));
			stateSeq = state->fStateSeq;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		req.PutFH(state != NULL ? state->fInfo.fHandle : fInfo.fHandle);
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		req.Write(stateID, stateSeq, buffer, position, *length, *stable);
		// SPDX-SnippetEnd

		status_t result = request.Send(cookie);
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Janos Szenfner (RenkuOS)
		// SPDX-License-Identifier: MIT
		// one retry without the delegation, see WriteStat()
		if ((reply.NFS4Error() == NFS4ERR_OPENMODE
				|| reply.NFS4Error() == NFS4ERR_BAD_STATEID)
			&& useDelegationStateID && state->fDelegation != NULL) {
			useDelegationStateID = false;
			continue;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (reply.NFS4Error() == NFS4ERR_ACCESS && !asWriter) {
			asWriter = true;
			continue;
		}
		if (state == NULL && reply.NFS4Error() == NFS4ERR_LOCKED) {
			// Somebody else has it locked, or open so that others cannot write.
			// That can take for ever.
			return B_NOT_ALLOWED;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (HandleErrors(attempt, reply.NFS4Error(), serv, cookie, state,
				NULL, asWriter ? &writer : &opener)) {
			// The server can be waiting for a delegation, and the thread that
			// gives it back needs these locks.
			if (reply.NFS4Error() == NFS4ERR_DELAY) {
				Inode* inode = static_cast<Inode*>(this);
				if (resend)
					inode->UnlockAndRelockWriteLock();
				else
					inode->UnlockAndRelockDelegationAndWriteLock();
				if (state == NULL && !resend && !inode->CanWriteUnopened()) {
					// The file got a delegation meanwhile. The server would
					// wait for that, and giving it back waits for this.
					return B_FILE_ERROR;
				}
				if (cookie == NULL
					&& !inode->CanStillWrite(position + *length, resend)) {
					return B_BUSY;
				}
			}
			continue;
		}
		// SPDX-SnippetEnd

		reply.PutFH();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		result = reply.Write(length, stable, verifier);
		// SPDX-SnippetEnd
		if (result != B_OK)
			return result;

		return B_OK;
	} while (true);
}


status_t
NFS4Inode::CreateObject(const char* name, const char* path, int mode,
	FileType type, ChangeInfo* changeInfo, uint64* fileID, FileHandle* handle,
	bool parent)
{
	ASSERT(name != NULL);
	ASSERT(changeInfo != NULL);
	ASSERT(handle != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		(void)parent;	// TODO: support named attributes
		req.PutFH(fInfo.fHandle);

		uint32 i = 0;
		AttrValue cattr[1];
		cattr[i].fAttribute = FATTR4_MODE;
		cattr[i].fFreePointer = false;
		cattr[i].fData.fValue32 = mode;
		i++;

		switch (type) {
			case NF4DIR:
				req.Create(NF4DIR, name, cattr, i);
				break;
			case NF4LNK:
				req.Create(NF4LNK, name, cattr, i, path);
				break;
			default:
				return B_BAD_VALUE;
		}

		req.GetFH();

		if (fileID != NULL) {
			Attribute attr[] = { FATTR4_FILEID };
			req.GetAttr(attr, sizeof(attr) / sizeof(Attribute));
		}

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		if (HandleErrors(attempt, reply.NFS4Error(), serv))
			continue;

		reply.PutFH();
		result = reply.Create(&changeInfo->fBefore, &changeInfo->fAfter,
			changeInfo->fAtomic);
		if (result != B_OK)
			return result;

		result = reply.GetFH(handle);
		if (result != B_OK)
			return result;

		if (fileID != NULL) {
			AttrValue* values;
			uint32 count;
			result = reply.GetAttr(&values, &count);
			if (result != B_OK)
				return result;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (!sHasAttribute(values, count, 0, FATTR4_FILEID))
				*fileID = fFileSystem->AllocFileId();
			else
				*fileID = values[0].fData.fValue64;
			// SPDX-SnippetEnd

			delete[] values;
		}

		return B_OK;
	} while (true);
}


status_t
NFS4Inode::RemoveObject(const char* name, FileType type, ChangeInfo* changeInfo,
	uint64* fileID)
{
	ASSERT(name != NULL);
	ASSERT(changeInfo != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.LookUp(name);
		AttrValue attr;
		attr.fAttribute = FATTR4_TYPE;
		attr.fFreePointer = false;
		attr.fData.fValue32 = NF4DIR;
		if (type == NF4DIR)
			req.Verify(&attr, 1);
		else
			req.Nverify(&attr, 1);

		if (type != NF4NAMEDATTR) {
			Attribute idAttr[] = { FATTR4_FILEID };
			req.GetAttr(idAttr, sizeof(idAttr) / sizeof(Attribute));
		}

		req.PutFH(fInfo.fHandle);
		req.Remove(name);

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		if (HandleErrors(attempt, reply.NFS4Error(), serv))
			continue;

		reply.PutFH();
		result = reply.LookUp();
		if (result != B_OK)
			return result;

		if (type == NF4DIR)
			result = reply.Verify();
		else
			result = reply.Nverify();

		if (result == NFS4ERR_SAME && type != NF4DIR)
			return B_IS_A_DIRECTORY;
		if (result == NFS4ERR_NOT_SAME && type == NF4DIR)
			return B_NOT_A_DIRECTORY;
		if (result != B_OK)
			return result;

		if (type != NF4NAMEDATTR) {
			AttrValue* values;
			uint32 count;
			result = reply.GetAttr(&values, &count);
			if (result != B_OK)
				return result;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (!sHasAttribute(values, count, 0, FATTR4_FILEID))
				*fileID = fFileSystem->AllocFileId();
			else
				*fileID = values[0].fData.fValue64;
			// SPDX-SnippetEnd
			delete[] values;
		}

		reply.PutFH();
		return reply.Remove(&changeInfo->fBefore, &changeInfo->fAfter,
			changeInfo->fAtomic);
	} while (true);
}


status_t
NFS4Inode::ReadDirOnce(DirEntry** dirents, uint32* count, OpenDirCookie* cookie,
	bool* eof, uint64* change, uint64* dirCookie, uint64* dirCookieVerf,
	bool attribute)
{
	ASSERT(dirents != NULL);
	ASSERT(count != NULL);
	ASSERT(eof != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		if (attribute)
			req.PutFH(fInfo.fAttrDir);
		else
			req.PutFH(fInfo.fHandle);

		Attribute dirAttr[] = { FATTR4_CHANGE };
		if (*change == 0)
			req.GetAttr(dirAttr, sizeof(dirAttr) / sizeof(Attribute));

		Attribute attr[] = { FATTR4_FSID, FATTR4_FILEID };
		req.ReadDir(*dirCookie, *dirCookieVerf, attr,
			sizeof(attr) / sizeof(Attribute));

		req.GetAttr(dirAttr, sizeof(dirAttr) / sizeof(Attribute));

		status_t result = request.Send(cookie);
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		if (HandleErrors(attempt, reply.NFS4Error(), serv))
			continue;

		reply.PutFH();

		AttrValue* before = NULL;
		uint32 attrCount;
		if (*change == 0) {
			result = reply.GetAttr(&before, &attrCount);
			if (result != B_OK)
				return result;
		}
		ArrayDeleter<AttrValue> beforeDeleter(before);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (*change == 0 && !sHasAttribute(before, attrCount, 0, FATTR4_CHANGE))
			return B_BAD_VALUE;
		// SPDX-SnippetEnd

		result = reply.ReadDir(dirCookie, dirCookieVerf, dirents, count, eof);
		if (result != B_OK)
			return result;

		ArrayDeleter<DirEntry> entriesDeleter(*dirents);

		AttrValue* after;
		result = reply.GetAttr(&after, &attrCount);
		if (result != B_OK)
			return result;

		ArrayDeleter<AttrValue> afterDeleter(after);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (!sHasAttribute(after, attrCount, 0, FATTR4_CHANGE))
			return B_BAD_VALUE;
		// SPDX-SnippetEnd

		if ((*change == 0
				&& before[0].fData.fValue64 == after[0].fData.fValue64)
			|| *change == after[0].fData.fValue64)
			*change = after[0].fData.fValue64;
		else
			return B_ERROR;

		entriesDeleter.Detach();
		return B_OK;
	} while (true);
}


status_t
NFS4Inode::OpenAttrDir(FileHandle* handle)
{
	ASSERT(handle != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.OpenAttrDir(true);
		req.GetFH();

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		if (HandleErrors(attempt, reply.NFS4Error(), serv))
			continue;

		reply.PutFH();
		result = reply.OpenAttrDir();
		if (result != B_OK)
			return result;

		return reply.GetFH(handle);
	} while (true);
}


status_t
NFS4Inode::TestLock(OpenFileCookie* cookie, LockType* type, uint64* position,
	uint64* length, bool& conflict)
{
	ASSERT(cookie != NULL);
	ASSERT(type != NULL);
	ASSERT(position != NULL);
	ASSERT(length != NULL);

	uint32 attempt = 0;
	do {
		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.LockT(*type, *position, *length, cookie->fOpenState);

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();
		if (reply.NFS4Error() != NFS4ERR_DENIED) {
			if (HandleErrors(attempt, reply.NFS4Error(), serv, cookie))
				continue;
		}

		reply.PutFH();
		result = reply.LockT(position, length, type);
		if (reply.NFS4Error() == NFS4ERR_DENIED) {
			conflict = true;
			result = B_OK;
		} else if (reply.NFS4Error() == NFS4_OK)
			conflict = false;

		return result;
	} while (true);

	return B_OK;
}


status_t
NFS4Inode::AcquireLock(OpenFileCookie* cookie, LockInfo* lockInfo, bool wait)
{
	ASSERT(cookie != NULL);
	ASSERT(lockInfo != NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// first the file has to be opened again
	if (cookie->fOpenState->fStateLost)
		return B_FILE_ERROR;

	bool ownerSequenceCorrected = false;
	bool openSequenceCorrected = false;
	// SPDX-SnippetEnd

	uint32 attempt = 0;
	uint32 sequence = fFileSystem->OpenOwnerSequenceLock();
	do {
		MutexLocker ownerLocker(lockInfo->fOwner->fLock);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		const bool newOwner = lockInfo->fOwner->IsNew();
		// SPDX-SnippetEnd

		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.Lock(cookie->fOpenState, lockInfo, &sequence);

		status_t result = request.Send();
		if (result != B_OK) {
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}

		ReplyInterpreter& reply = request.Reply();

		result = reply.PutFH();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (result == B_OK) {
			// Only the LOCK of a new lock owner uses the open owner's sequence.
			const uint32 increment = IncrementSequence(reply.NFS4Error());
			if (newOwner)
				sequence += increment;
			lockInfo->fOwner->fSequence += increment;
		}

		result = reply.Lock(lockInfo);

		if (reply.NFS4Error() == NFS4ERR_BAD_SEQID && !newOwner) {
			// It is the lock owner's sequence that is wrong. The server is one
			// ahead when it never got its answer through; try that once.
			if (!ownerSequenceCorrected) {
				ownerSequenceCorrected = true;
				lockInfo->fOwner->fSequence++;
				continue;
			}
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}
		if (reply.NFS4Error() == NFS4ERR_BAD_SEQID && openSequenceCorrected) {
			// Counting one more, as HandleErrors() did, was not it. So the open
			// owner's number was right, and it is what opening files needs.
			sequence--;
			fFileSystem->OpenOwnerSequenceUnlock(sequence);
			return result;
		}
		openSequenceCorrected = reply.NFS4Error() == NFS4ERR_BAD_SEQID;

		ownerLocker.Unlock();
		// SPDX-SnippetEnd

		if (reply.NFS4Error() != NFS4ERR_DENIED || wait) {
			if (HandleErrors(attempt, reply.NFS4Error(), serv, cookie, NULL,
					&sequence)) {
				continue;
			}
		}

		fFileSystem->OpenOwnerSequenceUnlock(sequence);
		if (result != B_OK)
			return result;

		return B_OK;
	} while (true);
}


status_t
NFS4Inode::ReleaseLock(OpenFileCookie* cookie, LockInfo* lockInfo)
{
	ASSERT(cookie != NULL);
	ASSERT(lockInfo != NULL);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool ownerSequenceCorrected = false;
	// SPDX-SnippetEnd
	uint32 attempt = 0;
	do {
		MutexLocker ownerLocker(lockInfo->fOwner->fLock);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (lockInfo->fOwner->IsNew()) {
			// The state was lost or could not be reclaimed: the server has no
			// lock of this owner.
			return B_OK;
		}
		// SPDX-SnippetEnd

		RPC::Server* serv = fFileSystem->Server();
		Request request(serv, fFileSystem, geteuid(), getegid());
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.LockU(lockInfo);

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		result = reply.PutFH();
		if (result == B_OK) {
			lockInfo->fOwner->fSequence
				+= IncrementSequence(reply.NFS4Error());
		}
		result = reply.LockU(lockInfo);

		switch (reply.NFS4Error()) {
			case NFS4ERR_BAD_SEQID:
				// see AcquireLock()
				if (ownerSequenceCorrected)
					return result;
				ownerSequenceCorrected = true;
				lockInfo->fOwner->fSequence++;
				continue;

			case NFS4ERR_STALE_CLIENTID:
			case NFS4ERR_STALE_STATEID:
			case NFS4ERR_EXPIRED:
				// The server has restarted or dropped the state, so the lock
				// is gone. Reclaiming from here would wait for fLocksLock,
				// which ReleaseAllLocks() holds.
				return B_OK;
		}

		ownerLocker.Unlock();
		// SPDX-SnippetEnd
		if (HandleErrors(attempt, reply.NFS4Error(), serv, cookie))
			continue;

		if (result != B_OK)
			return result;

		return B_OK;
	} while (true);
}

