/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The VirtualMemory preferences are a page of Settings now (issue #4615,
 * docs/design/SETTINGS-LAUNCHERS.md). This program keeps its name, its
 * signature and its icon (VirtualMemory.rdef), so a launch by name or
 * signature and Tracker still find it (it has no link in the Deskbar
 * Preferences menu). It has no window: it opens Settings
 * on the "virtualmemory" page and quits, also when it was started with arguments or
 * files. It is shaped like AboutSystem (AboutStub.cpp).
 */


#include <Application.h>
#include <Catalog.h>

#include <R5UI.h>


class VirtualMemoryLauncher : public BApplication {
public:
	VirtualMemoryLauncher()
		:
		BApplication("application/x-vnd.Haiku-VirtualMemory")
	{
	}

	virtual void ReadyToRun()
	{
		r5_settings_open_page("virtualmemory");
		Quit();
	}
};


int
main()
{
	// The name Tracker shows comes from this catalog entry
	// (app_name_catalog_entry in VirtualMemory.rdef).
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("VirtualMemory");

	VirtualMemoryLauncher app;
	app.Run();
	return 0;
}
