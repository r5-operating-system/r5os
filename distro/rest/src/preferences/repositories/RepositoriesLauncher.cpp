/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Repositories preferences are the Repositories tab of the Software
 * update page in Settings now (issue #5702, docs/design/SETTINGS-LAUNCHERS.md).
 * This program keeps its name, its signature and its icon (Repositories.rdef),
 * so a launch by name or signature and Tracker still find it (it has no link
 * in the Deskbar Preferences menu). It has no window: it opens Settings on the
 * "softwareupdate" page, tab "repositories", and quits. Haiku's Repositories
 * took no arguments and no dropped files, so there is nothing to pass on. It
 * is shaped like SoundsLauncher.cpp.
 */


#include <Application.h>
#include <Catalog.h>
#include <Roster.h>


static const char* kSettingsSignature = "application/x-vnd.R5OS-Settings";


class RepositoriesLauncher : public BApplication {
public:
	RepositoriesLauncher()
		:
		BApplication("application/x-vnd.Haiku-Repositories")
	{
	}

	virtual void ReadyToRun()
	{
		// A running Settings gets the arguments as B_ARGV_RECEIVED.
		const char* arguments[] = { "--page", "softwareupdate", "--tab",
			"repositories", NULL };
		be_roster->Launch(kSettingsSignature, 4, arguments);
		Quit();
	}
};


int
main()
{
	// The name Tracker shows comes from this catalog entry
	// (app_name_catalog_entry in Repositories.rdef).
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("Repositories");

	RepositoriesLauncher app;
	app.Run();
	return 0;
}
