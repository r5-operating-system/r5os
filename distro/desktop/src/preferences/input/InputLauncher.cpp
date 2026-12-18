/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Input preferences are pages of Settings now: Mouse and Touchpad
 * (issue #5670) and the key repeat on Keyboard (issue #5674,
 * docs/design/SETTINGS-LAUNCHERS.md). This program keeps its name, its
 * signature and its icon (Input.rdef), so a launch by name or signature and
 * Tracker still find it (it has no link in the Deskbar Preferences menu).
 * It has no window: it opens Settings on the "mouse" page and quits, also
 * when it was started with arguments or files. It is shaped like
 * NotificationsLauncher.cpp.
 */


#include <Application.h>
#include <Catalog.h>

#include <R5UI.h>


class InputLauncher : public BApplication {
public:
	InputLauncher()
		:
		BApplication("application/x-vnd.Haiku-Input")
	{
	}

	virtual void ReadyToRun()
	{
		r5_settings_open_page("mouse");
		Quit();
	}
};


int
main()
{
	// The name Tracker shows comes from this catalog entry
	// (app_name_catalog_entry in Input.rdef).
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("Input");

	InputLauncher app;
	app.Run();
	return 0;
}
