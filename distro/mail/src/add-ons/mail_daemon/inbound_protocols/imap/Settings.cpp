/*
 * Copyright 2011-2013, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */


#include "Settings.h"

#include <crypt.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <string.h>
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <FindDirectory.h>
#include <OnlineAccounts.h>
#include <R5Security.h>
#include <R5Storage.h>
// SPDX-SnippetEnd


Settings::Settings(const char* accountName, const BMessage& archive)
	:
	fMessage(archive),
	fAccountName(accountName)
{
}


Settings::~Settings()
{
}


BNetworkAddress
Settings::ServerAddress() const
{
	return BNetworkAddress(Server(), Port());
}


BString
Settings::Server() const
{
	return fMessage.GetString("server", "");
}


uint16
Settings::Port() const
{
	int32 port;
	if (fMessage.FindInt32("port", &port) == B_OK)
		return port;

	return UseSSL() ? 993 : 143;
}


bool
Settings::UseSSL() const
{
	return fMessage.GetInt32("flavor", 1) == 1;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
Settings::UseStartTLS() const
{
	return fMessage.GetInt32("flavor", 1) == 2;
}
// SPDX-SnippetEnd


BString
Settings::Username() const
{
	return fMessage.GetString("username", "");
}


BString
Settings::Password() const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// An account added in Settings > Online accounts keeps its password in
	// the key store, not here (docs/design/MAIL.md).
	const char* onlineAccount = fMessage.GetString("online account", NULL);
	if (onlineAccount != NULL) {
		BString password;
		r5_online_get_password(onlineAccount, B_ONLINE_SERVICE_MAIL,
			&password);
		return password;
	}
// SPDX-SnippetEnd

	BString password;
	char* passwd = get_passwd(&fMessage, "cpasswd");
	if (passwd != NULL) {
		password = passwd;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The caller wipes the copy it gets (code review P1, Dec 2026).
		BSecurityKit::BSecureBuffer::WipeMemory(passwd, strlen(passwd));
// SPDX-SnippetEnd
		delete[] passwd;
		return password;
	}

	return "";
}


BPath
Settings::Destination() const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Home layout (9 Dec 2026): a folder stored while the administrator's
	// home was /boot/home is in the person's own home now, and the default
	// is the mail folder of the home this add-on runs for.
	BString destination(fMessage.FindString("destination"));
	if (!destination.IsEmpty()) {
		r5_update_old_home_path(destination);
		return BPath(destination.String());
	}
	BPath path;
	if (find_directory(B_USER_DIRECTORY, &path) != B_OK)
		return BPath();
	path.Append("mail");
	path.Append(fAccountName.String());
	return path;
// SPDX-SnippetEnd
}


int32
Settings::MaxConnections() const
{
	return fMessage.GetInt32("max connections", 1);
}


bool
Settings::IdleMode() const
{
	return fMessage.GetBool("idle", true);
}


int32
Settings::BodyFetchLimit() const
{
	return fMessage.GetInt32("partial_download_limit", -1);
}

bool
Settings::DeleteRemoteWhenLocal() const
{
	return fMessage.FindBool("delete_remote_when_local");
}
