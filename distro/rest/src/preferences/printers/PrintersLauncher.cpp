/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Printers preferences are a page of Settings now (issue #4615,
 * docs/design/SETTINGS-LAUNCHERS.md). This program keeps its name, its
 * signature and its icon (Printers.rdef), so a launch by name or
 * signature and Tracker still find it (it has no link in the Deskbar
 * Preferences menu). It has no window: it opens Settings
 * on the "printers" page and quits, also when it was started with arguments
 * or files. It is shaped like AboutSystem (AboutStub.cpp).
 *
 * The print panels of libbe (run_select_printer_panel(),
 * run_add_printer_panel()) open the page themselves; this program is only
 * for a launch by name, signature or path.
 */


#include <Application.h>
#include <Catalog.h>

#include <R5UI.h>


class PrintersLauncher : public BApplication {
public:
	PrintersLauncher()
		:
		BApplication("application/x-vnd.Be-PRNT")
	{
	}

	virtual void ReadyToRun()
	{
		r5_settings_open_page("printers");
		Quit();
	}
};


int
main()
{
	// The name Tracker shows comes from this catalog entry
	// (app_name_catalog_entry in Printers.rdef).
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("Printers");

	PrintersLauncher app;
	app.Run();
	return 0;
}
