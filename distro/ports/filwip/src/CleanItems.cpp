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
	{ "web cookies", kGroupWebPositive,
		B_TRANSLATE_MARK("Cookies and website data"),
		B_TRANSLATE_MARK("Signs you out, also in other WebKit programs"),
		false,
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


// The places of one item, and how many could not be asked for.
class Targets {
public:
	Targets(std::vector<CleanTarget>& targets)
		:
		fTargets(targets),
		fMissing(0)
	{
	}

	int32 Missing() const { return fMissing; }

	void Add(directory_which which, const char* leaf, Eraser::Kind kind)
	{
		BPath path;
		if (find_directory(which, &path) != B_OK || path.Append(leaf) != B_OK)
			fMissing++;
		else {
			fTargets.push_back({ Eraser::Place(path.Path(), kind), "",
				false });
		}
	}

	void AddSettings(const char* leaf, Eraser::Kind kind = Eraser::kFile)
	{
		Add(B_USER_SETTINGS_DIRECTORY, leaf, kind);
	}

	// An SQLite file and the helpers it can leave beside it.
	void AddDatabase(const char* leaf)
	{
		const char* const kEnds[] = { "", "-journal", "-shm", "-wal" };
		for (const char* end : kEnds)
			AddSettings(BString(leaf) << end);
	}

	void AddTrash();

private:
	void _AddTrash(const BVolume& volume);

	std::vector<CleanTarget>& fTargets;
	int32			fMissing;
};


void
Targets::AddTrash()
{
	BVolumeRoster roster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (!volume.IsReadOnly() && volume.IsPersistent())
			_AddTrash(volume);
	}
}


void
Targets::_AddTrash(const BVolume& volume)
{
	BPath path;
	BVolume asked(volume);
	status_t status = find_directory(B_TRASH_DIRECTORY, &path, false, &asked);
	if (status == B_ENTRY_NOT_FOUND)
		return;
			// exFAT, NTFS: such a disk has no trash

	// The trash of the start disk is in the person's own folder, that of
	// another disk below its first folder.
	const bool isOther = volume.Device() != dev_for_path("/boot");
	BPath top;
	BDirectory root;
	BEntry entry;
	if (status == B_OK && !isOther)
		status = find_directory(B_USER_DIRECTORY, &top);
	else if (status == B_OK) {
		status = volume.GetRootDirectory(&root);
		if (status == B_OK)
			status = root.GetEntry(&entry);
		if (status == B_OK)
			status = entry.GetPath(&top);
	}
	if (status != B_OK) {
		fMissing++;
		return;
	}

	// The eraser looks whose it is. The first account of every computer has
	// the same number, so the disk of a friend can pass for the person's own:
	// the row and the question name the disks.
	CleanTarget target = { Eraser::Place(path.Path(), Eraser::kFolder), "",
		isOther };
	target.place.top = top.Path();
	target.place.device = volume.Device();
	char name[B_FILE_NAME_LENGTH] = {};
	if (volume.GetName(name) != B_OK || name[0] == '\0')
		strlcpy(name, top.Leaf(), sizeof(name));
	target.disk = name;
	// Two disks can have the same name, their folders cannot.
	for (const CleanTarget& other : fTargets) {
		if (other.disk == name) {
			target.disk << " (" << (isOther ? top.Path() : "/boot") << ")";
			break;
		}
	}
	fTargets.push_back(target);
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
	if (kItems[item].group == kGroupWebPositive)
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


int32
get_item_targets(int32 item, std::vector<CleanTarget>& targets)
{
	Targets places(targets);
	switch (item) {
		case kItemTrash:
			places.AddTrash();
			break;
		case kItemQueries:
			places.Add(B_USER_DIRECTORY, "queries",
				Eraser::kFolderFiles);
			break;
		case kItemStoreFiles:
			places.Add(B_USER_CACHE_DIRECTORY, "Appsolutely",
				Eraser::kFolder);
			// what HaikuDepot, the store before it, left
			places.Add(B_USER_CACHE_DIRECTORY, "HaikuDepot",
				Eraser::kFolder);
			break;
		case kItemWebCookies:
			places.AddSettings("WebPositive/Cookies");
			// the cookies of WebKit's curl, from BrowserApp.cpp
			places.AddDatabase("WebPositive/cookie.jar.db");
			// WebKit has its own folder for what websites keep: WebPage.cpp
			// and WebDatabaseProvider.cpp in haikuwebkit 1.10.0
			places.AddSettings("WebKit/LocalStorage", Eraser::kFolder);
			places.AddSettings("WebKit/IndexedDB", Eraser::kFolder);
			break;
		case kItemWebHistory:
			places.AddSettings("WebPositive/BrowsingHistory");
			// the small pictures of the pages say which they were
			places.AddDatabase("WebPositive/WebpageIcons.db");
			break;
		case kItemWebSession:
			places.AddSettings("WebPositive/Session");
			break;
		case kItemNetSurfCookies:
			// find_resource() in frontends/beos/gui.cpp of NetSurf 3.11
			// looks in both places
			places.AddSettings("NetSurf/Cookies");
			places.Add(B_USER_DIRECTORY, ".netsurf/Cookies",
				Eraser::kFile);
			break;
		case kItemNetSurfHistory:
			places.AddSettings("NetSurf/URLs");
			places.Add(B_USER_DIRECTORY, ".netsurf/URLs",
				Eraser::kFile);
			break;
		case kItemTerminalHistory:
			// where Haiku's bash 5.3 keeps them, as bash and as sh
			places.AddSettings("bash_history");
			places.AddSettings("sh_history");
			break;
		case kItemPlaylist:
			places.AddSettings("MediaPlayer Current Playlist");
			break;
	}
	return places.Missing();
}
