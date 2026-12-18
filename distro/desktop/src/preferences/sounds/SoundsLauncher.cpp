/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Sounds preferences are the System sounds tab of the Sound page in
 * Settings now (issue #5679, docs/design/SETTINGS-LAUNCHERS.md). This
 * program keeps its name, its signature and its icon (Sounds.rdef), so a
 * launch by name or signature and Tracker still find it (it has no link in
 * the Deskbar Preferences menu). It has no window: it opens Settings on the
 * "sound" page, tab "system-sounds", as Deskbar's clock opens the Date and
 * time page on its Clock tab (TimeView.cpp), and quits, also when it was
 * started with arguments or files. It is shaped like KeymapLauncher.cpp.
 */


#include <Application.h>
#include <Catalog.h>
#include <Roster.h>


static const char* kSettingsSignature = "application/x-vnd.R5OS-Settings";


class SoundsLauncher : public BApplication {
public:
	SoundsLauncher()
		:
		BApplication("application/x-vnd.Haiku-Sounds")
	{
	}

	virtual void ReadyToRun()
	{
		// A running Settings gets the arguments as B_ARGV_RECEIVED.
		const char* arguments[] = { "--page", "sound", "--tab",
			"system-sounds", NULL };
		be_roster->Launch(kSettingsSignature, 4, arguments);
		Quit();
	}
};


int
main()
{
	// The name Tracker shows comes from this catalog entry
	// (app_name_catalog_entry in Sounds.rdef).
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("Sounds");

	SoundsLauncher app;
	app.Run();
	return 0;
}
