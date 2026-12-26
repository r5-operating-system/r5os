/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */
#ifndef NFS4OBJECT_H
#define NFS4OBJECT_H

#include "FileInfo.h"
#include "NFS4Defs.h"
#include "RPCServer.h"


struct OpenStateCookie;
struct OpenState;

class NFS4Object {
public:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// user: as whom the request was sent, NULL for this thread's
			bool		HandleErrors(uint32& attempt, uint32 nfs4Error,
							RPC::Server* server, OpenStateCookie* cookie = NULL,
							OpenState* state = NULL, uint32* sequence = NULL,
							const RPC::Credentials* user = NULL);
			// SPDX-SnippetEnd

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t	ConfirmOpen(const FileHandle& fileHandle,
							OpenState* state, uint32* sequence,
							const RPC::Credentials* user = NULL);
			// SPDX-SnippetEnd

	static	uint32		IncrementSequence(uint32 error);

	inline				NFS4Object();

			FileInfo	fInfo;
			FileSystem*	fFileSystem;
};


inline
NFS4Object::NFS4Object()
	:
	fFileSystem(NULL)
{
}


#endif	// NFS4OBJECT_H

