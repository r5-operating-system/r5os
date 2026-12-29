/*
	Copyright 1999, Be Incorporated.   All Rights Reserved.
	This file may be used under the terms of the Be Sample Code License.
*/


#include "TeapotApp.h"

#include <Catalog.h>


int
main(int argc, char** argv)
{
	TeapotApp* app = new TeapotApp("application/x-vnd.Haiku-GLTeapot");
	app->Run();
	delete app;	
	return 0;
}


TeapotApp::TeapotApp(const char* sign)
	:
	BApplication(sign)
{
	fTeapotWindow = new TeapotWindow(BRect(5, 25, 300, 315),
		B_TRANSLATE_SYSTEM_NAME("GLTeapot"), B_TITLED_WINDOW, 0);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5's tab is higher than the room above this place
	fTeapotWindow->MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
	// SPDX-SnippetEnd
	fTeapotWindow->Show();
}


void
TeapotApp::MessageReceived(BMessage* msg)
{
	switch (msg->what) {

		default:
			BApplication::MessageReceived(msg);
	}		
}
