/*
 * Copyright 2012 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Paweł Dziepak, pdziepak@quarnos.org
 */
#ifndef RPCAUTH_H
#define RPCAUTH_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <unistd.h>
// SPDX-SnippetEnd

#include "XDR.h"


namespace RPC {

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Who sends a request. A user can be allowed to read a file only through one of
// the extra groups, and a kernel thread has none. So they are kept with the
// uid and gid when a request is sent for somebody else.
struct Credentials {
									// user 0 without extra groups
									Credentials();

									// the extra groups are those of the thread
	static	Credentials				Current(uid_t uid = geteuid(),
										gid_t gid = getegid());

			bool					operator==(const Credentials& other) const;

	// the most that AUTH_SYS can take (RFC 5531, appendix A)
	static	const uint32			kMaxGroups = 16;

			uid_t					fUid;
			gid_t					fGid;
			uint32					fGroupCount;
			gid_t					fGroups[kMaxGroups];
};
// SPDX-SnippetEnd

class Auth {
public:
	inline	const XDR::WriteStream&		Stream() const;

	static	const Auth*					CreateNone();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	static	const Auth*					CreateSys(const Credentials& user);
	// SPDX-SnippetEnd

private:
										Auth();

			XDR::WriteStream			fStream;
};


inline const XDR::WriteStream&
Auth::Stream() const
{
	return fStream;
}

}		// namespace RPC


#endif	// RPCAUTH_H

