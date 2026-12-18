/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Keymap preferences are the Keyboard page of Settings now (issue #5674,
 * docs/design/SETTINGS-LAUNCHERS.md). This program keeps its name, its
 * signature and its icon (Keymap.rdef), so a launch by name or signature
 * and Tracker still find it (it has no link in the Deskbar Preferences
 * menu). It has no window: it opens Settings on the "keyboard" page and
 * quits, also when it was started with arguments or files. It is shaped
 * like NotificationsLauncher.cpp.
 */


#include <Application.h>
#include <Catalog.h>

#include <R5UI.h>


class KeymapLauncher : public BApplication {
public:
	KeymapLauncher()
		:
		BApplication("application/x-vnd.Haiku-Keymap")
	{
	}

	virtual void ReadyToRun()
	{
		r5_settings_open_page("keyboard");
		Quit();
	}
};


int
main()
{
	// The name Tracker shows comes from this catalog entry
	// (app_name_catalog_entry in Keymap.rdef).
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("Keymap");

	KeymapLauncher app;
	app.Run();
	return 0;
}
