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

#include <R5VSTPlugins.h>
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
//    only, never a folder of a person. A person's own plug-ins are added to
//    the list by that person's program, by name, through media_server
//    (issue #5157, R5VSTPlugins.h); they get ids from kR5VSTOwnFlavorBase;
//  - in the person's program, the plug-in of that name is looked for in the
//    system folders, then in that person's own (find_directory()), and only
//    there loaded.


// The folders to look in: the system's, and for a person their own too.
static void
plugin_folders(BStringList& folders)
{
	r5_vst_plugin_folders(false, folders);
	if (geteuid() != 0)
		r5_vst_plugin_folders(true, folders);
}


// The file of the plug-in called "name": in the system folders first (the
// ones the flavors come from), then in the person's own.
static status_t
find_plugin(const char* name, BString& _path)
{
	if (!r5_vst_valid_plugin_name(name))
		return B_BAD_VALUE;

	BStringList folders;
	plugin_folders(folders);
	for (int32 i = 0; i < folders.CountStrings(); i++) {
		BStringList names;
		BStringList paths;
		r5_vst_scan_folder(folders.StringAt(i).String(), 0, names, paths);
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
	r5_vst_plugin_format(fFormat);

	// The flavors are the system's plug-ins, in every team the same list
	// in the same order, so a flavor's number means the same everywhere.
	BStringList folders;
	r5_vst_plugin_folders(false, folders);
	BStringList names;
	BStringList paths;
	for (int32 i = 0; i < folders.CountStrings(); i++)
		r5_vst_scan_folder(folders.StringAt(i).String(), 0, names, paths);

	for (int32 i = 0; i < names.CountStrings(); i++) {
		flavor_info* info = new(std::nothrow) flavor_info;
		if (info == NULL)
			break;
		r5_vst_plugin_flavor(*info, NULL, i, &fFormat);
		info->name = strdup(names.StringAt(i).String());
		info->info = strdup("VST plug-in");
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
