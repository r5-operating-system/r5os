/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include "RPCCallback.h"

#include "RPCCallbackRequest.h"
#include "RPCServer.h"


using namespace RPC;


Callback::Callback(Server* server)
	:
	fServer(server)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	rw_lock_init(&fUseLock, "nfs4 Callback");
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
Callback::~Callback()
{
	rw_lock_destroy(&fUseLock);
}
// SPDX-SnippetEnd


status_t
Callback::EnqueueRequest(CallbackRequest* request, Connection* connection)
{
	ASSERT(request != NULL);
	ASSERT(connection != NULL);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (fServer->PrivateData() == NULL) {
		delete request;
		return B_NOT_INITIALIZED;
	}

	return fServer->PrivateData()->ProcessCallback(request, connection);
	// SPDX-SnippetEnd
}

