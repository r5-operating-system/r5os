/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	settings-index: loads the Settings pages without a window, writes their
	index (SettingsIndex.h) and quits. r5_settings_find_pages() starts it
	when the index is missing or stale (issue #5695). It is a program of its
	own, a background one, so that writing the index is not counted as
	opening Settings in Recent: the registrar records an application with
	the flags of its file when it starts, and Settings is a normal
	application.
*/


#include <Application.h>

#include "SettingsIndex.h"
#include "SettingsManager.h"


class SettingsIndexApp : public BApplication {
public:
								SettingsIndexApp();

	virtual	void				ReadyToRun();

private:
			SettingsManager		fManager;
};


SettingsIndexApp::SettingsIndexApp()
	:
	BApplication("application/x-vnd.R5OS-Settings-index")
{
}


void
SettingsIndexApp::ReadyToRun()
{
	fManager.LoadAddOns(NULL);
	write_settings_index(&fManager);
	Quit();
}


int
main()
{
	SettingsIndexApp app;
	app.Run();
	return 0;
}
