/*
 * SPDX-FileCopyrightText: 2026 Alan Shearer
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SettingsFile.h"

#include <sys/stat.h>

#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Path.h>
#include <String.h>

#include "BrowserApp.h"


status_t
save_settings_file(const BMessage& settings, const char* name)
{
	BPath path;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append(kApplicationName);
	if (status == B_OK)
		status = path.Append(name);
	if (status != B_OK)
		return status;

	BString tempPath(path.Path());
	tempPath << ".tmp";
	BFile file(tempPath.String(), B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
	status = file.InitCheck();
	if (status != B_OK)
		return status;

	BEntry entry(tempPath.String());
	status = file.SetPermissions(S_IRUSR | S_IWUSR);
	if (status == B_OK)
		status = settings.Flatten(&file);
	if (status == B_OK)
		status = file.Sync();
	file.Unset();
	if (status == B_OK)
		status = entry.Rename(path.Leaf(), true);
	if (status != B_OK)
		entry.Remove();
	return status;
}


void
truncate_file_name(BString& name)
{
	int32 length = B_FILE_NAME_LENGTH - 1;
	if (name.Length() <= length)
		return;
	// 10xxxxxx is inside a character: go back to its first byte
	while (length > 0 && (name.ByteAt(length) & 0xc0) == 0x80)
		length--;
	name.Truncate(length);
}
