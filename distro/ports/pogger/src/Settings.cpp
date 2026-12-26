/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The settings of Pogger.
 */


#include "Pogger.h"

#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Path.h>

#include <R5UI.h>

#include <stdlib.h>
#include <string.h>


const char* const kSignature = "application/x-vnd.Pogger";
const char* const kUpdaterSignature = "application/x-vnd.PoggerDaemon";
const char* const kDeskbarSignature = "application/x-vnd.R5-PoggerDeskbar";
const char* const kDeskbarFile = "pogger_deskbar";

static const char* const kFolderField = "entryDir";
static const char* const kNotifyNewField = "notifyNew";
static const char* const kNotifyFailureField = "notifyFailure";
static const char* const kIntervalField = "updateInterval";

static const int32 kLongestInterval = 25;
	// a day


status_t
settings_folder(BString* path)
{
	BPath folder;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &folder, true);
	if (status == B_OK)
		status = folder.Append("Pogger");
	if (status == B_OK)
		status = create_directory(folder.Path(), 0755);
	if (status == B_OK)
		*path = folder.Path();
	return status;
}


static status_t
settings_file(const char* name, BString* path)
{
	const status_t status = settings_folder(path);
	if (status == B_OK)
		*path << "/" << name;
	return status;
}


static status_t
read_settings(BMessage* settings)
{
	BString path;
	status_t status = settings_file("Settings", &path);
	if (status != B_OK)
		return status;
	BFile file(path, B_READ_ONLY);
	status = file.InitCheck();
	return status == B_OK ? settings->Unflatten(&file) : status;
}


/*!	The folder that the settings name. Pogger wrote the folder of the only
	user that Haiku had, also when nobody chose it, and that is not a place
	for a person of R5.
*/
static BString
articles_folder(const char* stored)
{
	BPath home;
	if (find_directory(B_USER_DIRECTORY, &home) != B_OK)
		return "";
	BPath path(stored);
	const BString old("/boot/home/feeds");
	if (stored[0] == '/' && path.InitCheck() == B_OK && old != path.Path())
		return path.Path();
	home.Append("feeds");
	return home.Path();
}


Settings::Settings()
	:
	folder(articles_folder("")),
	notifyNew(true),
	notifyFailure(true),
	interval(1)
{
}


void
Settings::Load()
{
	BMessage settings;
	if (read_settings(&settings) != B_OK)
		return;
	folder = articles_folder(settings.GetString(kFolderField, ""));
	notifyNew = settings.GetBool(kNotifyNewField, notifyNew);
	notifyFailure = settings.GetBool(kNotifyFailureField, notifyFailure);
	interval = settings.GetInt8(kIntervalField, (int8)interval);
	if (interval < 0 || interval > kLongestInterval)
		interval = 1;
}


status_t
Settings::Save() const
{
	// What else is in there stays.
	BMessage settings;
	read_settings(&settings);
	settings.SetString(kFolderField, folder);
	settings.SetBool(kNotifyNewField, notifyNew);
	settings.SetBool(kNotifyFailureField, notifyFailure);
	settings.SetInt8(kIntervalField, (int8)interval);
	BMallocIO flat;
	status_t status = settings.Flatten(&flat);
	BString path;
	if (status == B_OK)
		status = settings_file("Settings", &path);
	if (status == B_OK)
		status = r5_replace_file(path, flat.Buffer(), flat.BufferLength());
	return status;
}


int32
interval_minutes(int32 interval)
{
	if (interval <= 0)
		return 0;
	return interval == 1 ? 30 : (interval - 1) * 60;
}


int64
last_update()
{
	BString path;
	if (settings_file("LastUpdate", &path) != B_OK)
		return 0;
	BFile file(path, B_READ_ONLY);
	char text[32];
	const ssize_t size = file.InitCheck() == B_OK
		? file.Read(text, sizeof(text) - 1) : 0;
	if (size <= 0)
		return 0;
	text[size] = '\0';
	return strtoll(text, NULL, 10);
}


void
set_last_update(int64 when)
{
	BString path;
	if (settings_file("LastUpdate", &path) != B_OK)
		return;
	BString text;
	text << when << "\n";
	r5_replace_file(path, text.String(), text.Length());
}
