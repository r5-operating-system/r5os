/*
 * Copyright 2011-2018, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Oliver Tappe <zooey@hirschkaefer.de>
 *		Andrew Lindesay <apl@lindesay.co.nz>
 */


#include "ActivateRepositoryConfigJob.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <File.h>
#include <Messenger.h>
#include <Path.h>
#include <R5Admin.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
// SPDX-SnippetEnd

#include <package/Context.h>
#include <package/RepositoryConfig.h>
#include <package/RepositoryInfo.h>


namespace BPackageKit {

namespace BPrivate {


ActivateRepositoryConfigJob::ActivateRepositoryConfigJob(
	const BContext& context, const BString& title,
	const BEntry& archivedRepoInfoEntry, const BString& repositoryBaseURL,
	const BDirectory& targetDirectory)
	:
	inherited(context, title),
	fArchivedRepoInfoEntry(archivedRepoInfoEntry),
	fRepositoryBaseURL(repositoryBaseURL),
	fTargetDirectory(targetDirectory)
{
}


ActivateRepositoryConfigJob::~ActivateRepositoryConfigJob()
{
}


status_t
ActivateRepositoryConfigJob::Execute()
{
	BRepositoryInfo repoInfo(fArchivedRepoInfoEntry);
	status_t result = repoInfo.InitCheck();
	if (result != B_OK)
		return result;

	result = fTargetEntry.SetTo(&fTargetDirectory, repoInfo.Name().String());
	if (result != B_OK)
		return result;

	if (fTargetEntry.Exists()) {
		BString description = BString("A repository configuration for ")
			<< repoInfo.Name() << " already exists.";
		BString question("overwrite?");
		bool yes = fContext.DecisionProvider().YesNoDecisionNeeded(
			description, question, "yes", "no", "no");
		if (!yes) {
			fTargetEntry.Unset();
			return B_CANCELED;
		}
	}

	// create and store the configuration (injecting the BaseURL that was
	// actually used).
	BRepositoryConfig repoConfig;
	repoConfig.SetName(repoInfo.Name());
	repoConfig.SetBaseURL(fRepositoryBaseURL);
	repoConfig.SetIdentifier(repoInfo.Identifier());
	repoConfig.SetPriority(repoInfo.Priority());

	if (fRepositoryBaseURL.IsEmpty()) {
		repoConfig.SetBaseURL(repoInfo.BaseURL());
	} else {
		repoConfig.SetBaseURL(fRepositoryBaseURL);
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BPath targetPath;
	if (geteuid() != 0 && fTargetEntry.GetPath(&targetPath) == B_OK
		&& strncmp(targetPath.Path(), "/boot/system/settings/package-repositories/",
			43) == 0) {
		char tmpPath[] = "/tmp/r5-repo-XXXXXX";
		int fd = mkstemp(tmpPath);
		if (fd < 0)
			return errno;
		close(fd);
		BEntry tmpEntry(tmpPath);
		result = repoConfig.Store(tmpEntry);
		if (result != B_OK) {
			unlink(tmpPath);
			return result;
		}
		BFile file(tmpPath, B_READ_ONLY);
		off_t size = 0;
		result = file.InitCheck();
		if (result == B_OK)
			result = file.GetSize(&size);
		if (result == B_OK && (size < 0 || size > 56 * 1024))
			result = B_BAD_VALUE;
		char* buffer = NULL;
		if (result == B_OK && size > 0) {
			buffer = (char*)malloc((size_t)size);
			if (buffer == NULL)
				result = B_NO_MEMORY;
			else if (file.Read(buffer, (size_t)size) != size)
				result = B_IO_ERROR;
		}
		file.Unset();
		unlink(tmpPath);
		if (result != B_OK) {
			free(buffer);
			return result;
		}
		BString target("package-repositories/");
		target << targetPath.Leaf();
		BMessage req('r5mw');
		req.AddString("target", target);
		req.AddData("data", B_RAW_TYPE, buffer != NULL ? buffer : "",
			(ssize_t)size);
		free(buffer);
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
	if ((result = repoConfig.Store(fTargetEntry)) != B_OK)
		return result;

	// store name of activated repository as result
	fRepositoryName = repoConfig.Name();

	return B_OK;
}


void
ActivateRepositoryConfigJob::Cleanup(status_t jobResult)
{
	if (jobResult != B_OK && State() != BSupportKit::B_JOB_STATE_ABORTED
		&& fTargetEntry.InitCheck() == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		BPath targetPath;
		if (geteuid() != 0 && fTargetEntry.GetPath(&targetPath) == B_OK
			&& strncmp(targetPath.Path(),
				"/boot/system/settings/package-repositories/", 43) == 0) {
			BString target("package-repositories/");
			target << targetPath.Leaf();
			BMessage req('r5mw');
			req.AddString("target", target);
			req.AddBool("remove", true);
			BMessenger login("application/x-vnd.Haiku-Login");
			BMessage reply;
			if (login.IsValid())
				r5_admin_send(login, &req, &reply);
			return;
		}
// SPDX-SnippetEnd
		fTargetEntry.Remove();
	}
}


const BString&
ActivateRepositoryConfigJob::RepositoryName() const
{
	return fRepositoryName;
}


}	// namespace BPrivate

}	// namespace BPackageKit
