/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What FilWip can erase.
 */


#include "CleanItems.h"

#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Roster.h>
#include <Volume.h>
#include <VolumeRoster.h>

#include <fs_info.h>

#include <string.h>
#include <sys/stat.h>
#include <unistd.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CleanItems"


namespace {


enum {
	kGroupFiles,
	kGroupWebPositive,
	kGroupNetSurf,
	kGroupActions
};

struct Item {
	const char*	key;
	int32		group;
	const char*	name;
	const char*	text;
	bool		isDefault;
	const char*	signature;
	const char*	program;
		// the program that writes it
};

const char* const kWebPositive = "application/x-vnd.Haiku-WebPositive";
const char* const kNetSurf = "application/x-vnd.NetSurf";
	// res.rdef of NetSurf 3.11
const char* const kHaikuDepot = "application/x-vnd.Haiku-HaikuDepot";

const Item kItems[kItemCount] = {
	{ "trash", kGroupFiles, B_TRANSLATE_MARK("Trash"),
		B_TRANSLATE_MARK("What you threw away in Tracker"), true,
		NULL, NULL },
	{ "queries", kGroupFiles, B_TRANSLATE_MARK("Queries"),
		B_TRANSLATE_MARK("Saved and recent searches in Tracker"),
		false,
		NULL, NULL },
	{ "store", kGroupFiles, B_TRANSLATE_MARK("App store cache"),
		B_TRANSLATE_MARK("Lists and pictures, fetched again when needed"), true,
		"application/x-vnd.R5-Appsolutely", "Appsolutely" },
	{ "web cache", kGroupWebPositive, B_TRANSLATE_MARK("Cache"),
		B_TRANSLATE_MARK("Pages load a little slower the first time"), true,
		kWebPositive, "WebPositive" },
	{ "web cookies", kGroupWebPositive,
		B_TRANSLATE_MARK("Cookies and website data"),
		B_TRANSLATE_MARK("Signs you out of websites"), false,
		kWebPositive, "WebPositive" },
	{ "web history", kGroupWebPositive, B_TRANSLATE_MARK("History"),
		B_TRANSLATE_MARK("The pages you visited"), false,
		kWebPositive, "WebPositive" },
	{ "web session", kGroupWebPositive, B_TRANSLATE_MARK("Session"),
		B_TRANSLATE_MARK("The tabs that come back when you start it"), false,
		kWebPositive, "WebPositive" },
	{ "netsurf cookies", kGroupNetSurf, B_TRANSLATE_MARK("Cookies"),
		B_TRANSLATE_MARK("Signs you out of websites"), false,
		kNetSurf, "NetSurf" },
	{ "netsurf history", kGroupNetSurf, B_TRANSLATE_MARK("History"),
		B_TRANSLATE_MARK("The pages you visited"), false,
		kNetSurf, "NetSurf" },
	{ "terminal history", kGroupActions, B_TRANSLATE_MARK("Terminal history"),
		B_TRANSLATE_MARK("The commands you typed"), false,
		"application/x-vnd.Haiku-Terminal", "Terminal" },
	{ "playlist", kGroupActions, B_TRANSLATE_MARK("MediaPlayer playlist"),
		B_TRANSLATE_MARK("The last list you played"), false,
		"application/x-vnd.Haiku-MediaPlayer", "MediaPlayer" }
};


void
add_target(std::vector<CleanTarget>& targets, directory_which which,
	const char* leaf, Eraser::Kind kind)
{
	BPath path;
	if (find_directory(which, &path) != B_OK || path.Append(leaf) != B_OK)
		return;
	CleanTarget target;
	target.path = path.Path();
	target.kind = kind;
	target.device = -1;
	targets.push_back(target);
}


void
add_settings(std::vector<CleanTarget>& targets, const char* leaf,
	Eraser::Kind kind = Eraser::kFile)
{
	add_target(targets, B_USER_SETTINGS_DIRECTORY, leaf, kind);
}


void
add_trash(std::vector<CleanTarget>& targets)
{
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (volume.IsReadOnly() || !volume.IsPersistent())
			continue;
		// The trash of the start disk is in the person's own folder, that of
		// another disk below its first folder.
		BPath path;
		BPath top;
		BDirectory root;
		BEntry entry;
		status_t status = find_directory(B_TRASH_DIRECTORY, &path, false,
			&volume);
		if (status == B_OK && volume.Device() == dev_for_path("/boot"))
			status = find_directory(B_USER_DIRECTORY, &top);
		else if (status == B_OK) {
			status = volume.GetRootDirectory(&root);
			if (status == B_OK)
				status = root.GetEntry(&entry);
			if (status == B_OK)
				status = entry.GetPath(&top);
		}
		if (status != B_OK)
			continue;
		CleanTarget target;
		target.path = path.Path();
		target.kind = Eraser::kFolder;
		target.top = top.Path();
		target.device = volume.Device();
		// Another person's trash is not on the list. A FAT disk belongs to
		// one person as a whole.
		struct stat folder;
		if (lstat(path.Path(), &folder) != 0
			|| folder.st_uid != geteuid()) {
			continue;
		}
		// Two volumes never have the same trash, but ask twice for nothing.
		bool known = false;
		for (const CleanTarget& other : targets)
			known = known || other.path == target.path;
		if (!known)
			targets.push_back(target);
	}
}


}	// namespace


const char*
item_key(int32 item)
{
	return kItems[item].key;
}


int32
item_for_key(const char* key)
{
	for (int32 i = 0; i < kItemCount; i++) {
		if (strcmp(kItems[i].key, key) == 0)
			return i;
	}
	return -1;
}


BString
item_group(int32 item)
{
	switch (kItems[item].group) {
		case kGroupFiles:
			return B_TRANSLATE("Files");
		case kGroupWebPositive:
			return B_TRANSLATE_NOCOLLECT("WebPositive");
		case kGroupNetSurf:
			return B_TRANSLATE_NOCOLLECT("NetSurf");
		default:
			return B_TRANSLATE("What you did");
	}
}


BString
item_name(int32 item)
{
	return B_TRANSLATE_NOCOLLECT(kItems[item].name);
}


BString
item_text(int32 item)
{
	return B_TRANSLATE_NOCOLLECT(kItems[item].text);
}


bool
item_is_default(int32 item)
{
	return kItems[item].isDefault;
}


bool
item_exists(int32 item)
{
	const char* folder = NULL;
	if (item == kItemWebCache) {
		// WebKit 1.10 keeps no cache on the disk; older ones left this.
		folder = "WebPositive/Cache";
	} else if (kItems[item].group == kGroupWebPositive)
		folder = "WebPositive";
	else if (kItems[item].group == kGroupNetSurf)
		folder = "NetSurf";
	else
		return true;

	BPath path;
	return find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK
		&& path.Append(folder) == B_OK && BEntry(path.Path()).Exists();
}


BString
item_blocked_by(int32 item)
{
	const Item& entry = kItems[item];
	if (entry.signature != NULL && be_roster->IsRunning(entry.signature))
		return entry.program;
	if (item == kItemStoreFiles && be_roster->IsRunning(kHaikuDepot))
		return "HaikuDepot";
	return "";
}


void
get_item_targets(int32 item, std::vector<CleanTarget>& targets)
{
	switch (item) {
		case kItemTrash:
			add_trash(targets);
			break;
		case kItemQueries:
			add_target(targets, B_USER_DIRECTORY, "queries",
				Eraser::kFolderFiles);
			break;
		case kItemStoreFiles:
			add_target(targets, B_USER_CACHE_DIRECTORY, "Appsolutely",
				Eraser::kFolder);
			// what HaikuDepot, the store before it, left
			add_target(targets, B_USER_CACHE_DIRECTORY, "HaikuDepot",
				Eraser::kFolder);
			break;
		case kItemWebCache:
			add_settings(targets, "WebPositive/Cache", Eraser::kFolder);
			break;
		case kItemWebCookies:
			add_settings(targets, "WebPositive/Cookies");
			// the cookies of WebKit's curl, an SQLite file and its helpers
			add_settings(targets, "WebPositive/cookie.jar.db");
			add_settings(targets, "WebPositive/cookie.jar.db-journal");
			add_settings(targets, "WebPositive/cookie.jar.db-shm");
			add_settings(targets, "WebPositive/cookie.jar.db-wal");
			// WebKit has its own folder for what websites keep: WebPage.cpp
			// and WebDatabaseProvider.cpp in haikuwebkit 1.10.0
			add_settings(targets, "WebKit/LocalStorage", Eraser::kFolder);
			add_settings(targets, "WebKit/IndexedDB", Eraser::kFolder);
			// older versions, BWebSettings::SetPersistentStoragePath()
			add_settings(targets, "WebPositive/Databases", Eraser::kFolder);
			break;
		case kItemWebHistory:
			add_settings(targets, "WebPositive/BrowsingHistory");
			// the small pictures of the pages say which they were
			add_settings(targets, "WebPositive/WebpageIcons.db");
			break;
		case kItemWebSession:
			add_settings(targets, "WebPositive/Session");
			break;
		case kItemNetSurfCookies:
			// find_resource() in frontends/beos/gui.cpp of NetSurf 3.11
			// looks in both places
			add_settings(targets, "NetSurf/Cookies");
			add_target(targets, B_USER_DIRECTORY, ".netsurf/Cookies",
				Eraser::kFile);
			break;
		case kItemNetSurfHistory:
			add_settings(targets, "NetSurf/URLs");
			add_target(targets, B_USER_DIRECTORY, ".netsurf/URLs",
				Eraser::kFile);
			break;
		case kItemTerminalHistory:
			add_settings(targets, "bash_history");
			add_settings(targets, "sh_history");
			break;
		case kItemPlaylist:
			add_settings(targets, "MediaPlayer Current Playlist");
			break;
	}
}
