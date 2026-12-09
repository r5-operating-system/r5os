/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The VST plug-ins of the vst_host media add-on (root services audit R16d,
 * issues #5156 and #5157). Private to libmedia, media_server and vst_host:
 * not part of the Media Kit API.
 *
 * A plug-in is listed by its file name and never loaded to list it. The
 * system's plug-ins are vst_host's own flavors (ids from 0), the same in
 * every team. A person's own plug-ins are sent by that person's program to
 * media_server, by name only, and media_server lists them for that uid
 * only (ids from kR5VSTOwnFlavorBase). Root never reads a person's folder
 * and never loads a plug-in: the node is made in the person's program.
 */
#ifndef _R5_VST_PLUGINS_H
#define _R5_VST_PLUGINS_H


#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <MediaAddOn.h>
#include <MediaDefs.h>
#include <Path.h>
#include <StringList.h>

#include <string.h>


// The file name of the add-on and the folder of the plug-ins in an add-ons
// folder.
static const char* const kR5VSTAddOnName = "vst_host.media_addon";
static const char* const kR5VSTPluginsFolder = "media/vstplugins";
// What a nest of folders, or a loop of links, gets to.
static const int32 kR5VSTMaxDepth = 4;
static const int32 kR5VSTMaxPlugins = 256;
// The flavor ids of a person's own plug-ins start here.
static const int32 kR5VSTOwnFlavorBase = 0x10000;


/*!	Collects the plug-in files of \a path by name, without loading one, into
	lists the caller owns. The first of a name wins.
*/
static inline void
r5_vst_scan_folder(const char* path, int32 depth, BStringList& names,
	BStringList& paths)
{
	if (depth > kR5VSTMaxDepth)
		return;

	BDirectory dir(path);
	if (dir.InitCheck() != B_OK)
		return;

	BEntry entry;
	while (dir.GetNextEntry(&entry) == B_OK
		&& names.CountStrings() < kR5VSTMaxPlugins) {
		BPath entryPath(&entry);
		if (entryPath.InitCheck() != B_OK)
			continue;
		if (entry.IsDirectory()) {
			r5_vst_scan_folder(entryPath.Path(), depth + 1, names, paths);
		} else if (entry.IsFile() && !names.HasString(entryPath.Leaf())) {
			names.Add(entryPath.Leaf());
			paths.Add(entryPath.Path());
		}
	}
}


/*!	The plug-in folders: the system's (\a person false) or the person's own,
	found with find_directory() for the uid this program runs as.
*/
static inline void
r5_vst_plugin_folders(bool person, BStringList& folders)
{
	static const directory_which kSystem[] = {
		B_SYSTEM_NONPACKAGED_ADDONS_DIRECTORY,
		B_SYSTEM_ADDONS_DIRECTORY
	};
	static const directory_which kPerson[] = {
		B_USER_NONPACKAGED_ADDONS_DIRECTORY,
		B_USER_ADDONS_DIRECTORY
	};
	const directory_which* which = person ? kPerson : kSystem;
	for (size_t i = 0; i < 2; i++) {
		BPath path;
		if (find_directory(which[i], &path) == B_OK
			&& path.Append(kR5VSTPluginsFolder) == B_OK) {
			folders.Add(path.Path());
		}
	}
}


//!	A plug-in's file name, as a flavor name: one part, not "." or "..".
static inline bool
r5_vst_valid_plugin_name(const char* name)
{
	if (name == NULL || name[0] == '\0' || strchr(name, '/') != NULL
		|| strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
		return false;
	}
	return strlen(name) < B_FILE_NAME_LENGTH;
}


//!	The format a VST node takes and gives: raw float audio.
static inline void
r5_vst_plugin_format(media_format& format)
{
	format.type = B_MEDIA_RAW_AUDIO;
	format.u.raw_audio = media_raw_audio_format::wildcard;
	format.u.raw_audio.format = media_raw_audio_format::B_AUDIO_FLOAT;
}


/*!	The flavor of the plug-in \a name. \a name and \a format stay the
	caller's: the flavor points to them.
*/
static inline void
r5_vst_plugin_flavor(flavor_info& info, const char* name, int32 id,
	const media_format* format)
{
	info.name = name;
	info.info = "VST plug-in";
	info.kinds = B_BUFFER_CONSUMER | B_BUFFER_PRODUCER | B_CONTROLLABLE;
	info.flavor_flags = B_FLAVOR_IS_LOCAL;
	info.internal_id = id;
	info.possible_count = 0;
	info.in_format_count = 1;
	info.in_format_flags = 0;
	info.in_formats = format;
	info.out_format_count = 1;
	info.out_format_flags = 0;
	info.out_formats = format;
}


#endif	// _R5_VST_PLUGINS_H
