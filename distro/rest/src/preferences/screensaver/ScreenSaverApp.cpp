/*
 * Copyright 2003-2014 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jérôme Duval, jerome.duval@free.fr
 *		Michael Phipps
 */


#include <Application.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Catalog.h>
#include <R5UI.h>
// SPDX-SnippetEnd


class ScreenSaverApp : public BApplication {
public:
	ScreenSaverApp();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual	void ReadyToRun();
// SPDX-SnippetEnd
};


//	#pragma mark - ScreenSaverApp


ScreenSaverApp::ScreenSaverApp()
	:
	BApplication("application/x-vnd.Haiku-ScreenSaver")
{
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The ScreenSaver preferences are the Screen saver page of Settings
// (#5662): open it and quit.
void
ScreenSaverApp::ReadyToRun()
{
	r5_settings_open_page("screensaver");
	Quit();
}
// SPDX-SnippetEnd


//	#pragma mark - main()


int
main()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("ScreenSaver");
// SPDX-SnippetEnd
	ScreenSaverApp app;
	app.Run();
	return 0;
}
