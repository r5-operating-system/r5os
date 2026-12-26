/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */
#ifndef REQUEST_H
#define REQUEST_H


#include "ReplyInterpreter.h"
#include "RequestBuilder.h"
#include "RPCServer.h"


struct Cookie;
class FileSystem;

class Request {
public:
	inline						Request(RPC::Server* server,
									FileSystem* fileSystem,
									uid_t uid, gid_t gid, bool singleAttempt = false);

	inline	RequestBuilder&		Builder();
	inline	ReplyInterpreter&	Reply();

			status_t			Send(Cookie* cookie = NULL);
			void				Reset(uid_t uid, gid_t gid);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// For a request that writes back or gives something back, on a
			// volume that does not wait for ever ("soft"). When the server has
			// just not answered another one, Send() fails at once. Otherwise an
			// unmount waits for each file.
	inline	void				SkipWhenSilent();
			// SPDX-SnippetEnd

private:
			status_t			_SendUDP(Cookie* cookie);
			status_t			_SendTCP(Cookie* cookie);

			RPC::Server*		fServer;
			FileSystem*			fFileSystem;

			RequestBuilder		fBuilder;
			ReplyInterpreter	fReply;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			bool				fSingleAttempt;
			bool				fSkipWhenSilent;
			// SPDX-SnippetEnd
};


inline
Request::Request(RPC::Server* server, FileSystem* fileSystem, uid_t uid, gid_t gid,
	bool singleAttempt)
	:
	fServer(server),
	fFileSystem(fileSystem),
	fBuilder(uid, gid),
	fSingleAttempt(singleAttempt)
{
	ASSERT(server != NULL);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fSkipWhenSilent = false;
	// SPDX-SnippetEnd
}


inline RequestBuilder&
Request::Builder()
{
	return fBuilder;
}


inline ReplyInterpreter&
Request::Reply()
{
	return fReply;
}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
inline void
Request::SkipWhenSilent()
{
	fSkipWhenSilent = true;
}
// SPDX-SnippetEnd


#endif	// REQUEST_H

