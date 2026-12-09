/*
 * Copyright 2012, Gerasim Troeglazov (3dEyes**), 3dEyes@gmail.com.
 * All rights reserved.
 * Distributed under the terms of the MIT License.
 */

#include <Entry.h>
#include <Directory.h>
#include <FindDirectory.h>
#include <PathFinder.h>
#include <StringList.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <new>
#include <stdlib.h>
#include <string.h>
#include <syslog.h>
#include <unistd.h>

#include <Path.h>
// SPDX-SnippetEnd

#include "VSTNode.h"
#include "VSTAddOn.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// R5 (root services audit R16d, owner 9 Dec 2026): a VST plug-in is code
// from anywhere. Haiku's host loaded every plug-in it found, in the user's
// folders too, in media_addon_server, which runs as uid 0 on R5. Now:
//  - the flavors are local (B_FLAVOR_IS_LOCAL): a node is made in the
//    program of the person who asks for it, as that person, never in
//    media_addon_server (which refuses a global request for a local flavor);
//  - listing the flavors loads nothing: a flavor is a plug-in's file name.
//    The list media_addon_server makes (as uid 0) has the system folders
//    only, never a folder of a person;
//  - in the person's program, the plug-in of that name is looked for in the
//    system folders, then in that person's own (find_directory()), and only
//    there loaded.

static const char* kPluginsFolder = "media/vstplugins";
// what a nest of folders, or a loop of links, gets to
static const int32 kMaxDepth = 4;
static const int32 kMaxPlugins = 256;


// Collects the plug-in files of "path" by name, without loading one, into
// lists the caller owns: two node requests may look at the same time. The
// first of a name wins.
static void
scan_plugins_folder(const char* path, int32 depth, BStringList& names,
	BStringList& paths)
{
	if (depth > kMaxDepth)
		return;

	BDirectory dir(path);
	if (dir.InitCheck() != B_OK)
		return;

	BEntry ent;
	while (dir.GetNextEntry(&ent) == B_OK
		&& names.CountStrings() < kMaxPlugins) {
		BPath p(&ent);
		if (p.InitCheck() != B_OK)
			continue;
		if (ent.IsDirectory()) {
			scan_plugins_folder(p.Path(), depth + 1, names, paths);
		} else if (ent.IsFile() && !names.HasString(p.Leaf())) {
			names.Add(p.Leaf());
			paths.Add(p.Path());
		}
	}
}


// The folders to look in: the system's, and for a person their own too.
static void
plugin_folders(BStringList& folders)
{
	static const directory_which kSystem[] = {
		B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY,
		B_SYSTEM_ADDONS_DIRECTORY
	};
	static const directory_which kPerson[] = {
		B_USER_NONPACKAGED_ADDONS_DIRECTORY,
		B_USER_ADDONS_DIRECTORY
	};

	for (size_t i = 0; i < sizeof(kSystem) / sizeof(kSystem[0]); i++) {
		BPath path;
		if (find_directory(kSystem[i], &path) == B_OK
			&& path.Append(kPluginsFolder) == B_OK) {
			folders.Add(path.Path());
		}
	}
	if (geteuid() == 0)
		return;
	for (size_t i = 0; i < sizeof(kPerson) / sizeof(kPerson[0]); i++) {
		BPath path;
		if (find_directory(kPerson[i], &path) == B_OK
			&& path.Append(kPluginsFolder) == B_OK) {
			folders.Add(path.Path());
		}
	}
}


// The file of the plug-in called "name": in the system folders first (the
// ones the flavors come from), then in the person's own.
static status_t
find_plugin(const char* name, BString& _path)
{
	if (strchr(name, '/') != NULL || strcmp(name, ".") == 0
		|| strcmp(name, "..") == 0) {
		return B_BAD_VALUE;
	}

	BStringList folders;
	plugin_folders(folders);
	for (int32 i = 0; i < folders.CountStrings(); i++) {
		BStringList names;
		BStringList paths;
		scan_plugins_folder(folders.StringAt(i).String(), 0, names, paths);
		int32 index = names.IndexOf(name);
		if (index >= 0) {
			_path = paths.StringAt(index);
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
}
// SPDX-SnippetEnd

extern "C" _EXPORT BMediaAddOn* make_media_addon(image_id image)
{
	return new VSTAddOn(image);
}

VSTAddOn::VSTAddOn(image_id image)
	:
	BMediaAddOn(image)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fFormat.type = B_MEDIA_RAW_AUDIO;
	fFormat.u.raw_audio = media_raw_audio_format::wildcard;
	fFormat.u.raw_audio.format = media_raw_audio_format::B_AUDIO_FLOAT;

	// The flavors are the system's plug-ins, in every team the same list
	// in the same order, so a flavor's number means the same everywhere.
	static const directory_which kSystem[] = {
		B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY,
		B_SYSTEM_ADDONS_DIRECTORY
	};
	BStringList names;
	BStringList paths;
	for (size_t i = 0; i < sizeof(kSystem) / sizeof(kSystem[0]); i++) {
		BPath path;
		if (find_directory(kSystem[i], &path) == B_OK
			&& path.Append(kPluginsFolder) == B_OK) {
			scan_plugins_folder(path.Path(), 0, names, paths);
		}
	}

	for (int32 i = 0; i < names.CountStrings(); i++) {
		flavor_info* info = new(std::nothrow) flavor_info;
		if (info == NULL)
			break;
		info->internal_id = i;
		info->kinds = B_BUFFER_CONSUMER | B_BUFFER_PRODUCER | B_CONTROLLABLE;
		info->possible_count = 0;
		info->flavor_flags = B_FLAVOR_IS_LOCAL;
		info->name = strdup(names.StringAt(i).String());
		info->info = strdup("VST plug-in");
		info->in_format_count = 1;
		info->in_format_flags = 0;
		info->in_formats = &fFormat;
		info->out_format_count = 1;
		info->out_format_flags = 0;
		info->out_formats = &fFormat;
		if (!fFlavors.AddItem(info)) {
			free(const_cast<char*>(info->name));
			free(const_cast<char*>(info->info));
			delete info;
			break;
		}
	}
// SPDX-SnippetEnd
}

VSTAddOn::~VSTAddOn()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	for (int32 i = 0; i < fFlavors.CountItems(); i++) {
		flavor_info* info = static_cast<flavor_info*>(fFlavors.ItemAt(i));
		free(const_cast<char*>(info->name));
		free(const_cast<char*>(info->info));
		delete info;
	}
// SPDX-SnippetEnd
}

status_t
VSTAddOn::InitCheck(const char** text)
{
	return B_OK;
}

int32
VSTAddOn::CountFlavors()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return fFlavors.CountItems();
// SPDX-SnippetEnd
}

status_t
VSTAddOn::GetFlavorAt(int32 idx, const flavor_info** info)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (idx < 0 || idx >= fFlavors.CountItems())
		return B_ERROR;
	*info = static_cast<const flavor_info*>(fFlavors.ItemAt(idx));
	return B_OK;
// SPDX-SnippetEnd
}

BMediaNode*
VSTAddOn::InstantiateNodeFor(const flavor_info* info, BMessage* config,
								  status_t* err)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Never as uid 0: media_addon_server refuses a local flavor, and a
	// program of root's does not load plug-ins either.
	if (geteuid() == 0) {
		syslog(LOG_NOTICE, "vst_host: plug-ins are not loaded as uid 0");
		*err = B_NOT_ALLOWED;
		return NULL;
	}
	if (info == NULL || info->name == NULL) {
		*err = B_BAD_VALUE;
		return NULL;
	}

	BString path;
	status_t status = find_plugin(info->name, path);
	if (status != B_OK) {
		*err = status;
		return NULL;
	}

	// Loaded once to see that it is one and to learn its name; the node
	// loads it for itself. ~VSTPlugin() unloads it: UnLoadModule() keeps
	// the plug-in marked active, so calling it here would close it twice.
	BString name;
	{
		VSTPlugin plugin;
		if (plugin.LoadModule(path.String()) != B_OK) {
			*err = B_BAD_DATA;
			return NULL;
		}
		name = plugin.ModuleName();
	}

	VSTNode* node = new(std::nothrow) VSTNode(this, name.String(),
		path.String());
	if (node == NULL)
		*err = B_NO_MEMORY;
	return node;
// SPDX-SnippetEnd
}


status_t
VSTAddOn::GetConfigurationFor(BMediaNode* node, BMessage* message)
{
	return B_OK;
}

bool
VSTAddOn::WantsAutoStart()
{
	return false;
}

status_t
VSTAddOn::AutoStart(int count, BMediaNode** node, int32* id, bool* more)
{
	return B_OK;
}
