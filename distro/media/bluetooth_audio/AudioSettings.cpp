/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5OS Contributors
 */


#include "AudioSettings.h"

#include <pwd.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <DataIO.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <R5Admin.h>
#include <String.h>


static const char* kRelativePath = "Media/bluetooth_audio";


status_t
bluetooth_audio_own_settings_path(BPath& path)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status != B_OK)
		return status;
	return path.Append(kRelativePath);
}


status_t
bluetooth_audio_session_settings_path(BPath& path)
{
	if (geteuid() == 0) {
		// Login's root-owned session file (libr5admin.so)
		BString name;
		struct passwd* account = r5_admin_active_session(name) == B_OK
			? getpwnam(name.String()) : NULL;
		if (account != NULL && account->pw_dir != NULL
			&& account->pw_dir[0] == '/') {
			status_t status = path.SetTo(account->pw_dir, "config/settings");
			if (status == B_OK)
				status = path.Append(kRelativePath);
			return status;
		}
	}
	return bluetooth_audio_own_settings_path(path);
}


// The home a settings path is in: every path above ends in
// "config/settings/Media/bluetooth_audio".
static const char* kHomeRelativePath = "config/settings/Media/bluetooth_audio";


static status_t
split_settings_path(const BPath& path, BString& home)
{
	BString full(path.Path());
	BString suffix("/");
	suffix << kHomeRelativePath;
	if (full.Length() <= suffix.Length() || !full.EndsWith(suffix))
		return B_BAD_VALUE;
	full.Truncate(full.Length() - suffix.Length());
	home = full;
	return B_OK;
}


// The file is read and written without following a link and without
// waiting on a FIFO, also by the uid 0 media add-on in the shown person's
// home (root services audit R10).
status_t
bluetooth_audio_read_device(const BPath& path, bdaddr_t* device)
{
	BString home;
	status_t status = split_settings_path(path, home);
	if (status != B_OK)
		return status;
	// A settings file is small; a large one is not this file.
	BMallocIO file;
	status = r5_admin_read_home_file(home.String(), kHomeRelativePath, file,
		4096);
	if (status != B_OK)
		return status;

	BMessage settings;
	status = settings.Unflatten(&file);
	if (status != B_OK)
		return status;

	const void* data;
	ssize_t length;
	if (settings.FindData("device", B_RAW_TYPE, &data, &length) != B_OK)
		return B_ENTRY_NOT_FOUND;
	if (data == NULL || length != (ssize_t)sizeof(bdaddr_t))
		return B_BAD_DATA;
	memcpy(device, data, sizeof(bdaddr_t));
	return B_OK;
}


status_t
bluetooth_audio_write_device(const BPath& path, const bdaddr_t* device)
{
	BString home;
	status_t status = split_settings_path(path, home);
	if (status != B_OK)
		return status;

	BMessage settings;
	if (device != NULL)
		settings.AddData("device", B_RAW_TYPE, device, sizeof(bdaddr_t));

	BMallocIO data;
	status = settings.Flatten(&data);
	if (status != B_OK)
		return status;
	return r5_admin_replace_home_file(home.String(), kHomeRelativePath,
		data.Buffer(), data.BufferLength(), 0644);
}
