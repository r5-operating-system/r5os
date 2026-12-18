/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Media, the app for audio work (issue #5680). It keeps Haiku's signature,
 * so the Deskbar speaker, Device Manager and scripts still open it.
 */


#include <Application.h>

#include "MediaAppWindow.h"


static const char* kSignature = "application/x-vnd.Haiku-Media";


class MediaApp : public BApplication {
public:
	MediaApp()
		:
		BApplication(kSignature)
	{
	}

	virtual void ReadyToRun()
	{
		(new MediaAppWindow())->Show();
	}
};


int
main()
{
	MediaApp app;
	app.Run();
	return 0;
}
