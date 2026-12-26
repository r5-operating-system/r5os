/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Puts Pogger in the Deskbar.
 */


#include "DeskbarItem.h"

#include <Application.h>
#include <Deskbar.h>
#include <Entry.h>
#include <Path.h>
#include <Roster.h>

#include "Pogger.h"


const char* const kItemName = "Pogger";


void
show_in_deskbar(bool show)
{
	BDeskbar deskbar;
	if (deskbar.HasItem(kItemName) == show)
		return;
	if (!show) {
		deskbar.RemoveItem(kItemName);
		return;
	}
	app_info info;
	BPath path;
	entry_ref ref;
	if (be_app->GetAppInfo(&info) == B_OK && path.SetTo(&info.ref) == B_OK
		&& path.GetParent(&path) == B_OK && path.Append(kDeskbarFile) == B_OK
		&& get_ref_for_path(path.Path(), &ref) == B_OK) {
		deskbar.AddItem(&ref);
	}
}
