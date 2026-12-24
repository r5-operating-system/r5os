/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Network preferences are a page of Settings now (issue #4615,
 * docs/design/SETTINGS-LAUNCHERS.md). This program keeps its name, its
 * signature and its icon (Network.rdef), so a launch by name or
 * signature and Tracker still find it (it has no link in the Deskbar
 * Preferences menu). It has no window: it opens Settings
 * on the "connections" page and quits, also when it was started with arguments or
 * files. It is shaped like AboutSystem (AboutStub.cpp).
 *
 * The add-ons in "Network Settings" (FTP, SSH, Telnet, ...) are loaded by the
 * Discovery page. What they share is in libr5networksettings.so (issue #5911),
 * no longer in this program.
 */


#include <Application.h>
#include <Catalog.h>

#include <R5UI.h>


class NetworkLauncher : public BApplication {
public:
	NetworkLauncher()
		:
		BApplication("application/x-vnd.Haiku-Network")
	{
	}

	virtual void ReadyToRun()
	{
		r5_settings_open_page("connections");
		Quit();
	}
};


int
main()
{
	// The name Tracker shows comes from this catalog entry
	// (app_name_catalog_entry in Network.rdef).
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("Network");

	NetworkLauncher app;
	app.Run();
	return 0;
}
