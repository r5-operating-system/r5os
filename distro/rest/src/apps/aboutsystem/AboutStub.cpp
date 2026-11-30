/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * About R5 is a page in Settings (issue #4720). This program keeps the old
 * signature, application/x-vnd.Haiku-About, so that everything that still
 * starts it lands on that page: run_be_about() in libbe, a launch by
 * signature, Tracker. It has no window: it opens Settings on the About R5
 * page and quits (issue #4728).
 *
 * The program file also carries the What's new and license texts and the
 * icon as resources (AboutSystem.rdef). The Settings pages read the texts
 * from this file, and the Information page takes the icon from this
 * signature.
 */


#include <Application.h>

#include <R5UI.h>


static const char* kSignature = "application/x-vnd.Haiku-About";


class AboutStub : public BApplication {
public:
	AboutStub()
		:
		BApplication(kSignature)
	{
	}

	virtual void ReadyToRun()
	{
		r5_settings_open_page("about");
		Quit();
	}
};


int
main()
{
	AboutStub app;
	app.Run();
	return 0;
}
