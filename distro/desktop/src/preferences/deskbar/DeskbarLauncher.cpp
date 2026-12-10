/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Deskbar preferences are a page of Settings now (issue #4615,
 * docs/design/SETTINGS-LAUNCHERS.md). This program keeps its name, its
 * signature and its icon (DeskbarPreferences.rdef), so a launch by name or
 * signature and Tracker still find it (it has no link in the Deskbar
 * Preferences menu). It has no window: it opens Settings
 * on the "deskbar" page and quits, also when it was started with arguments or
 * files. It is shaped like AboutSystem (AboutStub.cpp).
 */


#include <Application.h>
#include <Catalog.h>

#include <R5UI.h>


class DeskbarLauncher : public BApplication {
public:
	DeskbarLauncher()
		:
		BApplication("application/x-vnd.Haiku-DeskbarPreferences")
	{
	}

	virtual void ReadyToRun()
	{
		r5_settings_open_page("deskbar");
		Quit();
	}
};


int
main()
{
	// The name Tracker shows comes from this catalog entry
	// (app_name_catalog_entry in DeskbarPreferences.rdef).
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("Deskbar");

	DeskbarLauncher app;
	app.Run();
	return 0;
}
