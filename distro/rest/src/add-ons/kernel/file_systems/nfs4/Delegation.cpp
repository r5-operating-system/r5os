/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include "Delegation.h"

#include "Inode.h"
#include "Request.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "WorkQueue.h"
// SPDX-SnippetEnd


Delegation::Delegation(const OpenDelegationData& data, Inode* inode,
	uint64 clientID, bool attribute)
	:
	fClientID(clientID),
	fData(data),
	fInode(inode),
	fAttribute(attribute),
	fStateSeq(data.fStateSeq),
	fRecalled(false)
{
	ASSERT(inode != NULL);
	memcpy(fStateID, data.fStateID, sizeof(fStateID));

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fRecallQueued = 0;
	fUser = RPC::Credentials::Current();
	// SPDX-SnippetEnd
}


status_t
Delegation::GiveUp(bool truncate)
{
	PrepareGiveUp(truncate);

	return DoGiveUp(truncate);
}


status_t
Delegation::PrepareGiveUp(bool truncate)
{
	status_t status = B_OK;
	if (!fAttribute && !truncate)
		status = fInode->Sync(true, false);

	return status;
}


status_t
Delegation::DoGiveUp(bool truncate, bool wait)
{
	if (!fAttribute && !truncate && wait)
		fInode->WaitAIOComplete();

	status_t status = ReturnDelegation();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const status_t commitStatus = fInode->Commit(fUser);
	if (commitStatus != B_OK) {
		// nobody waits for this who could be told
		INFORM("the server did not commit changes of node %" B_PRIdDEV ":%"
			B_PRIdINO ": %s\n", fFileSystem->DevId(), fInode->ID(),
			strerror(commitStatus));
	}
	// SPDX-SnippetEnd

	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
Delegation::QueueRecall(bool truncate)
{
	if (atomic_test_and_set(&fRecallQueued, 1, 0) != 0)
		return B_OK;

	status_t result = fFileSystem->RecallQueue()->EnqueueNodeJob(
		DelegationRecall, fFileSystem->DevId(), fInode->ID(), truncate);
	if (result != B_OK) {
		// no memory: the server or RecallAll() can ask again
		atomic_set(&fRecallQueued, 0);
	}
	return result;
}
// SPDX-SnippetEnd


void
Delegation::GetStateIDandSeq(uint32* stateID, uint32& stateSeq) const
{
	memcpy(stateID, fStateID, sizeof(uint32) * 3);
	stateSeq = fStateSeq;
}


void
Delegation::Dump(void (*xprintf)(const char*, ...)) const
{
	xprintf("Delegation at %p for Inode at %p (ino %" B_PRIdINO ")\n", this, fInode, fInode->ID());
	if (fData.fType == OPEN_DELEGATE_READ)
		xprintf("\ttype OPEN_DELEGATE_READ, ");
	else if (fData.fType == OPEN_DELEGATE_WRITE)
		xprintf("\ttype OPEN_DELEGATE_WRITE, ");
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	xprintf("attribute %d, uid %" B_PRIu32 ", gid %" B_PRIu32 "\n", fAttribute,
		fUser.fUid, fUser.fGid);
	// SPDX-SnippetEnd
	xprintf("\tstate id and sequence %" B_PRIu32 " %" B_PRIu32 " %" B_PRIu32 " %" B_PRIu32 "\n",
		fData.fStateID[0], fData.fStateID[1], fData.fStateID[2], fData.fStateSeq);

	return;
}


status_t
Delegation::ReturnDelegation()
{
	uint32 attempt = 0;
	do {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (fData.fType == OPEN_DELEGATE_NONE) {
			// lost when the server restarted, there is nothing to return
			return B_OK;
		}
		// SPDX-SnippetEnd

		RPC::Server* serv = fFileSystem->Server();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		Request request(serv, fFileSystem, fUser);
		// SPDX-SnippetEnd
		RequestBuilder& req = request.Builder();

		req.PutFH(fInfo.fHandle);
		req.DelegReturn(fData.fStateID, fData.fStateSeq);

		status_t result = request.Send();
		if (result != B_OK)
			return result;

		ReplyInterpreter& reply = request.Reply();

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The server has restarted or dropped the delegation, so there is
		// nothing to return any more. Reclaiming the open file from here would
		// bring back the delegation that the caller is about to delete.
		if (reply.NFS4Error() == NFS4ERR_STALE_STATEID
			|| reply.NFS4Error() == NFS4ERR_STALE_CLIENTID
			|| reply.NFS4Error() == NFS4ERR_EXPIRED) {
			return B_OK;
		}
		// SPDX-SnippetEnd

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (HandleErrors(attempt, reply.NFS4Error(), serv, NULL,
				fInode->GetOpenState(), NULL, &fUser)) {
			continue;
		}
		// SPDX-SnippetEnd

		reply.PutFH();

		return reply.DelegReturn();
	} while (true);
}

