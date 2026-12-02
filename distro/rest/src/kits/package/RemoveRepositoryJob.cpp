/*
 * Copyright 2011, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Oliver Tappe <zooey@hirschkaefer.de>
 */


#include "RemoveRepositoryJob.h"

#include <Entry.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Messenger.h>
#include <Path.h>
#include <R5Admin.h>
#include <string.h>
#include <unistd.h>
// SPDX-SnippetEnd

#include <package/Context.h>
#include <package/PackageRoster.h>
#include <package/RepositoryCache.h>
#include <package/RepositoryConfig.h>


namespace BPackageKit {

namespace BPrivate {


RemoveRepositoryJob::RemoveRepositoryJob(const BContext& context,
	const BString& title, const BString& repositoryName)
	:
	inherited(context, title),
	fRepositoryName(repositoryName)
{
}


RemoveRepositoryJob::~RemoveRepositoryJob()
{
}


status_t
RemoveRepositoryJob::Execute()
{
	BPackageRoster roster;
	BRepositoryConfig repoConfig;
	status_t result = roster.GetRepositoryConfig(fRepositoryName, &repoConfig);
	if (result != B_OK) {
		if (result == B_ENTRY_NOT_FOUND) {
			BString error = BString("repository '") << fRepositoryName
				<< "' not found!";
			SetErrorString(error);
		}
		return result;
	}

	BString question = BString("Really remove the repository '")
		<< fRepositoryName << "'?";
	bool yes = fContext.DecisionProvider().YesNoDecisionNeeded("", question,
		"yes", "no", "no");
	if (!yes)
		return B_CANCELED;

	BEntry repoConfigEntry = repoConfig.Entry();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BPath configPath;
	if (geteuid() != 0 && !repoConfig.IsUserSpecific()
		&& repoConfigEntry.GetPath(&configPath) == B_OK
		&& strncmp(configPath.Path(),
			"/boot/system/settings/package-repositories/", 43) == 0) {
		BString target("package-repositories/");
		target << configPath.Leaf();
		BMessage req('r5mw');
		req.AddString("target", target);
		req.AddBool("remove", true);
		BMessenger login("application/x-vnd.Haiku-Login");
		if (!login.IsValid())
			return B_PERMISSION_DENIED;
		BMessage reply;
		result = r5_admin_send(login, &req, &reply);
		if (result == B_OK)
			result = reply.GetInt32("error", B_PERMISSION_DENIED);
		if (result != B_OK)
			return result;
	} else
// SPDX-SnippetEnd
	if ((result = repoConfigEntry.Remove()) != B_OK)
		return result;

	BRepositoryCache repoCache;
	if (roster.GetRepositoryCache(fRepositoryName, &repoCache) == B_OK) {
		BEntry repoCacheEntry = repoCache.Entry();
		if ((result = repoCacheEntry.Remove()) != B_OK)
			return result;
	}

	return B_OK;
}


}	// namespace BPrivate

}	// namespace BPackageKit
