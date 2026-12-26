/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */


#include "RPCAuth.h"

#include <string.h>
#include <stdlib.h>
#include <unistd.h>

#include <AutoDeleter.h>
#include <SupportDefs.h>
#include <util/kernel_cpp.h>

#include "RPCDefs.h"


using namespace RPC;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
Credentials::Credentials()
	:
	fUid(0),
	fGid(0),
	fGroupCount(0)
{
	memset(fGroups, 0, sizeof(fGroups));
}


/*static*/ Credentials
Credentials::Current(uid_t uid, gid_t gid)
{
	Credentials user;
	user.fUid = uid;
	user.fGid = gid;

	int count = getgroups(0, NULL);
	if (count <= 0)
		return user;
	gid_t* groups = (gid_t*)malloc(count * sizeof(gid_t));
	if (groups == NULL)
		return user;
	MemoryDeleter groupsDeleter(groups);

	count = getgroups(count, groups);
	if (count > 0) {
		user.fGroupCount = min_c((uint32)count, kMaxGroups);
		memcpy(user.fGroups, groups, user.fGroupCount * sizeof(gid_t));
	}
	return user;
}


bool
Credentials::operator==(const Credentials& other) const
{
	return fUid == other.fUid && fGid == other.fGid
		&& fGroupCount == other.fGroupCount
		&& memcmp(fGroups, other.fGroups, fGroupCount * sizeof(gid_t)) == 0;
}
// SPDX-SnippetEnd


Auth::Auth()
{
}


const Auth*
Auth::CreateNone()
{
	Auth* auth = new(std::nothrow) Auth;
	if (auth == NULL)
		return NULL;

	auth->fStream.AddInt(AUTH_NONE);
	auth->fStream.AddOpaque(NULL, 0);
	if (auth->fStream.Error() != B_OK) {
		delete auth;
		return NULL;
	}

	return auth;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
const Auth*
Auth::CreateSys(const Credentials& user)
// SPDX-SnippetEnd
{
	Auth* auth = new(std::nothrow) Auth;
	if (auth == NULL)
		return NULL;
	ObjectDeleter<Auth> authDeleter(auth);

	XDR::WriteStream xdr;
	xdr.AddUInt(time(NULL));

	char hostname[255];
	if (gethostname(hostname, 255) < 0)
		strcpy(hostname, "unknown");
	xdr.AddString(hostname, 255);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	xdr.AddUInt(user.fUid);
	xdr.AddUInt(user.fGid);

	xdr.AddUInt(user.fGroupCount);
	for (uint32 i = 0; i < user.fGroupCount; i++)
		xdr.AddUInt((uint32)user.fGroups[i]);
	// SPDX-SnippetEnd
	if (xdr.Error() != B_OK)
		return NULL;

	auth->fStream.AddInt(AUTH_SYS);
	auth->fStream.AddOpaque(xdr);
	if (auth->fStream.Error() != B_OK)
		return NULL;

	authDeleter.Detach();
	return auth;
}

