/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */
#ifndef RPCCALLBACK_H
#define RPCCALLBACK_H


#include "Connection.h"


namespace RPC {

class CallbackServer;
class CallbackRequest;
class Server;

class Callback {
public:
						Callback(Server* server);
						// SPDX-SnippetBegin
						// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
						// SPDX-License-Identifier: MIT
						~Callback();
						// SPDX-SnippetEnd

	inline	void		SetID(int32 id);
	inline	int32		ID();

	inline	void		SetCBServer(CallbackServer* server);
	inline	CallbackServer*	CBServer();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	inline	Server*		GetServer();

	inline	void		BeginUse();
	inline	void		EndUse();
	inline	void		WaitUntilUnused();
	// SPDX-SnippetEnd

			status_t	EnqueueRequest(CallbackRequest* request,
							Connection* connection);

private:
			CallbackServer* fCBServer;
			Server*		fServer;
			int32		fID;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			rw_lock		fUseLock;
			// SPDX-SnippetEnd
};


inline void
Callback::SetID(int32 id)
{
	fID = id;
}


inline int32
Callback::ID()
{
	return fID;
}


inline void
Callback::SetCBServer(CallbackServer* server)
{
	fCBServer = server;
}


inline CallbackServer*
Callback::CBServer()
{
	return fCBServer;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
inline Server*
Callback::GetServer()
{
	return fServer;
}


/*!	While a request is handled, the server it is for cannot be deleted. */
inline void
Callback::BeginUse()
{
	rw_lock_read_lock(&fUseLock);
}


inline void
Callback::EndUse()
{
	rw_lock_read_unlock(&fUseLock);
}


/*!	Only once nobody can find the callback any more. */
inline void
Callback::WaitUntilUnused()
{
	rw_lock_write_lock(&fUseLock);
	rw_lock_write_unlock(&fUseLock);
}
// SPDX-SnippetEnd


}		// namespace RPC


#endif	// RPCCALLBACK_H

