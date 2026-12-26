/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What LibreSprite asks the system, with the Storage Kit.
 */

#include "haiku_support.h"

#include <Entry.h>
#include <FindDirectory.h>
#include <Message.h>
#include <Messenger.h>
#include <Node.h>
#include <Path.h>
#include <Roster.h>
#include <String.h>
#include <image.h>


namespace haiku_support {


static const char* const kTrackerSignature = "application/x-vnd.Be-TRAK";


std::string
app_path()
{
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(B_CURRENT_TEAM, &cookie, &info) == B_OK) {
		if (info.type != B_APP_IMAGE)
			continue;
		// The folder with the data is beside the file itself, not beside a
		// link to it.
		BEntry entry(info.name, true);
		BPath path;
		if (entry.InitCheck() == B_OK && entry.GetPath(&path) == B_OK)
			return path.Path();
		return info.name;
	}
	return "";
}


std::string
settings_path()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return "";
	return path.Path();
}


// "https" for "https://..." and "mailto" for "mailto:..."; "" for a path.
static BString
scheme_of(const std::string& address)
{
	const size_t colon = address.find(':');
	if (colon == std::string::npos || colon < 2)
		return "";
	for (size_t i = 0; i < colon; i++) {
		const char c = address[i];
		if ((c < 'a' || c > 'z') && (c < 'A' || c > 'Z'))
			return "";
	}
	BString scheme(address.c_str(), colon);
	return scheme.ToLower();
}


bool
open(const std::string& path)
{
	status_t status;
	const BString scheme = scheme_of(path);
	if (scheme.Length() > 0) {
		BString type("application/x-vnd.Be.URL.");
		type << scheme;
		const char* arguments[] = { path.c_str(), NULL };
		status = be_roster->Launch(type, 1, arguments);
	} else {
		entry_ref ref;
		status = get_ref_for_path(path.c_str(), &ref);
		if (status == B_OK && !BEntry(&ref).Exists())
			status = B_ENTRY_NOT_FOUND;
		if (status == B_OK)
			status = be_roster->Launch(&ref);
	}
	return status == B_OK || status == B_ALREADY_RUNNING;
}


bool
open_folder(const std::string& path)
{
	BEntry entry(path.c_str(), true);
	if (entry.InitCheck() != B_OK || !entry.Exists())
		return false;
	BMessage message(B_REFS_RECEIVED);
	entry_ref ref;
	if (!entry.IsDirectory()) {
		node_ref node;
		BEntry folder;
		if (entry.GetNodeRef(&node) != B_OK
			|| entry.GetParent(&folder) != B_OK) {
			return false;
		}
		message.AddData("nodeRefToSelect", B_RAW_TYPE, &node, sizeof(node));
		entry = folder;
	}
	if (entry.GetRef(&ref) != B_OK || message.AddRef("refs", &ref) != B_OK)
		return false;
	return BMessenger(kTrackerSignature).SendMessage(&message) == B_OK;
}


}	// namespace haiku_support
