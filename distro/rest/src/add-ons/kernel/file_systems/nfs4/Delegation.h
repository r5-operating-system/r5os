/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */
#ifndef DELEGATION_H
#define DELEGATION_H


#include <lock.h>
#include <SupportDefs.h>

#include "NFS4Object.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "RPCAuth.h"
// SPDX-SnippetEnd


class Inode;

class Delegation : public NFS4Object,
	public DoublyLinkedListLinkImpl<Delegation> {
public:
						Delegation(const OpenDelegationData& data, Inode* inode,
							uint64 clientID, bool attr = false);

	status_t			GiveUp(bool truncate = false);
			status_t	PrepareGiveUp(bool truncate);
			status_t	DoGiveUp(bool truncate, bool wait = true);

	inline	void		SetData(const OpenDelegationData& data);
	inline	Inode*		GetInode() const;
			void		GetStateIDandSeq(uint32* stateID, uint32& stateSeq) const;
	inline	OpenDelegation Type();
	inline	void		MarkRecalled();
	inline	bool		RecallInitiated() const;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Queues a DelegationRecall job for this, unless there is one already. The
	// caller holds a lock that keeps the delegation from being deleted.
			status_t	QueueRecall(bool truncate = false);
	// SPDX-SnippetEnd

	void				Dump(void (*xprintf)(const char*, ...) = dprintf) const;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The handle that FileSystem has this delegation listed under. fInfo can
	// get another one from the server later.
	FileHandle			fListedHandle;
	// SPDX-SnippetEnd

protected:
	status_t			ReturnDelegation();

private:
	uint64				fClientID;
	OpenDelegationData	fData;
	Inode*				fInode;
	bool				fAttribute;
	uint32				fStateID[3];
	uint32				fStateSeq;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	RPC::Credentials	fUser;
	// SPDX-SnippetEnd
	bool				fRecalled;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int32				fRecallQueued;
	// SPDX-SnippetEnd
};


inline void
Delegation::SetData(const OpenDelegationData& data)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// READ and WRITE use fStateID and fStateSeq, DELEGRETURN uses fData.
	if (data.fType == OPEN_DELEGATE_NONE) {
		// The server did not give the delegation again, and data has no ID.
		fData.fType = OPEN_DELEGATE_NONE;
		return;
	}

	fData = data;
	memcpy(fStateID, data.fStateID, sizeof(fStateID));
	fStateSeq = data.fStateSeq;
	// SPDX-SnippetEnd
}


inline Inode*
Delegation::GetInode() const
{
	return fInode;
}


inline OpenDelegation
Delegation::Type()
{
	return fData.fType;
}


inline void
Delegation::MarkRecalled()
{
	fRecalled = true;
}


inline bool
Delegation::RecallInitiated() const
{
	return fRecalled;
}


#endif	// DELEGATION_H

