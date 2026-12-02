/*
 * Copyright 2017 Haiku Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Brian Hill
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "RepositoriesSettings.h"

#include <FindDirectory.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Messenger.h>
#include <R5Admin.h>
#include <stdlib.h>
#include <unistd.h>
// SPDX-SnippetEnd
#include <StringList.h>

#include "constants.h"

const char* settingsFilename = "Repositories_settings";


RepositoriesSettings::RepositoriesSettings()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	status_t status = find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &fFilePath);
// SPDX-SnippetEnd
	if (status == B_OK)
		status = fFilePath.Append(settingsFilename);
	fInitStatus = status;
}


BRect
RepositoriesSettings::GetFrame()
{
	BMessage settings(_ReadFromFile());
	BRect frame;
	status_t status = settings.FindRect(key_frame, &frame);
	// Set default off screen so it will center itself
	if (status != B_OK)
		frame.Set(-10, -10, 750, 300);
	return frame;
}


void
RepositoriesSettings::SetFrame(BRect frame)
{
	BMessage settings(_ReadFromFile());
	settings.RemoveData(key_frame);
	settings.AddRect(key_frame, frame);
	_SaveToFile(settings);
}


status_t
RepositoriesSettings::GetRepositories(int32& repoCount, BStringList& nameList,
	BStringList& urlList)
{
	BMessage settings(_ReadFromFile());
	type_code type;
	int32 count;
	settings.GetInfo(key_name, &type, &count);

	status_t result = B_OK;
	int32 index, total = 0;
	BString foundName, foundUrl;
	// get each repository and add to lists
	for (index = 0; index < count; index++) {
		status_t result1 = settings.FindString(key_name, index, &foundName);
		status_t result2 = settings.FindString(key_url, index, &foundUrl);
		if (result1 == B_OK && result2 == B_OK) {
			nameList.Add(foundName);
			urlList.Add(foundUrl);
			total++;
		} else
			result = B_ERROR;
	}
	repoCount = total;
	return result;
}


void
RepositoriesSettings::SetRepositories(BStringList& nameList, BStringList& urlList)
{
	BMessage settings(_ReadFromFile());
	settings.RemoveName(key_name);
	settings.RemoveName(key_url);

	int32 index, count = nameList.CountStrings();
	for (index = 0; index < count; index++) {
		settings.AddString(key_name, nameList.StringAt(index));
		settings.AddString(key_url, urlList.StringAt(index));
	}
	_SaveToFile(settings);
}


BMessage
RepositoriesSettings::_ReadFromFile()
{
	BMessage settings;
	status_t status = fFile.SetTo(fFilePath.Path(), B_READ_ONLY);
	if (status == B_OK)
		status = settings.Unflatten(&fFile);
	fFile.Unset();
	return settings;
}


status_t
RepositoriesSettings::_SaveToFile(BMessage settings)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (geteuid() != 0) {
		ssize_t size = settings.FlattenedSize();
		if (size <= 0 || size > 56 * 1024)
			return B_BAD_VALUE;
		char* buffer = (char*)malloc((size_t)size);
		if (buffer == NULL)
			return B_NO_MEMORY;
		status_t status = settings.Flatten(buffer, size);
		if (status == B_OK) {
			BMessage req('r5mw');
			req.AddString("target", settingsFilename);
			req.AddData("data", B_RAW_TYPE, buffer, size);
			BMessenger login("application/x-vnd.Haiku-Login");
			BMessage reply;
			if (!login.IsValid())
				status = B_PERMISSION_DENIED;
			else {
				status = r5_admin_send(login, &req, &reply);
				if (status == B_OK)
					status = reply.GetInt32("error", B_PERMISSION_DENIED);
			}
		}
		free(buffer);
		return status;
	}
// SPDX-SnippetEnd
	status_t status = fFile.SetTo(fFilePath.Path(),
		B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	if (status == B_OK)
		status = settings.Flatten(&fFile);
	fFile.Unset();
	return status;
}
