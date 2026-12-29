/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Cortex's routing is the Routing page of Media now (issue #5680, owner,
 * 18 Dec 2026). This program keeps Cortex's name, its signature and its
 * icon (Resource.rdef), so a launch by name or signature and Tracker still
 * find it. It has no window: it opens Media on the "routing" page and
 * quits, also when it was started with arguments or files. It is shaped
 * like SoundsLauncher.cpp.
 */


#include <Application.h>
#include <Catalog.h>
#include <Roster.h>


static const char* kMediaSignature = "application/x-vnd.Haiku-Media";


class CortexLauncher : public BApplication {
public:
	CortexLauncher()
		:
		BApplication("application/x-vnd.Cortex.Route")
	{
	}

	virtual void ReadyToRun()
	{
		// A running Media gets the arguments as B_ARGV_RECEIVED.
		const char* arguments[] = { "--page", "routing", NULL };
		be_roster->Launch(kMediaSignature, 2, arguments);
		Quit();
	}
};


int
main()
{
	// The name Tracker shows comes from this catalog entry
	// (app_name_catalog_entry in Resource.rdef).
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("Cortex");

	CortexLauncher app;
	app.Run();
	return 0;
}
