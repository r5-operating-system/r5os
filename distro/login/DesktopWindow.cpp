/*
 * Copyright 2008, François Revol, <revol@free.fr>. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include <string.h>
#include <stdio.h>

#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Screen.h>
#include <View.h>
#include <WindowPrivate.h>

#include "LoginApp.h"
#include "DesktopWindow.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5Wallpaper.h>

#include "SignInBackground.h"
// SPDX-SnippetEnd

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Desktop Window"


DesktopWindow::DesktopWindow(BRect frame, bool editMode)
	: BWindow(frame, B_TRANSLATE("Desktop"),
		kDesktopWindowLook,
		kDesktopWindowFeel,
		B_NOT_MOVABLE | B_NOT_CLOSABLE | B_NOT_ZOOMABLE
		 | B_NOT_MINIMIZABLE | B_NOT_RESIZABLE
		 | B_ASYNCHRONOUS_CONTROLS,
		editMode?B_CURRENT_WORKSPACE:B_ALL_WORKSPACES),
	  fEditShelfMode(editMode)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The R5 Sign in background instead of the plain desktop color.
	BView *desktop = new SignInBackground(Bounds());
	AddChild(desktop);
	desktop->SetResizingMode(B_FOLLOW_NONE);
	fBackground = desktop;
	_Layout();
// SPDX-SnippetEnd

	// load the shelf
	BPath path;
	status_t err;
	entry_ref ref;
	err = find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &path, true);
	if (err >= B_OK) {
		BDirectory dir(path.Path());
		if (!dir.Contains("x-vnd.Haiku-Login", B_DIRECTORY_NODE))
			dir.CreateDirectory("x-vnd.Haiku-Login", NULL);
		path.Append("x-vnd.Haiku-Login");
		dir.SetTo(path.Path());
		if (!dir.Contains("Shelf", B_FILE_NODE))
			dir.CreateFile("Shelf", NULL);
		path.Append("Shelf");
		get_ref_for_path(path.Path(), &ref);
	}

	fDesktopShelf = new BShelf(&ref, desktop, fEditShelfMode, "DesktopShelf");
	if (fDesktopShelf)
		fDesktopShelf->SetDisplaysZombies(true);
}


DesktopWindow::~DesktopWindow()
{
	delete fDesktopShelf;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
DesktopWindow::ScreenChanged(BRect frame, color_space space)
{
	BWindow::ScreenChanged(frame, space);
	_Layout();
}


/*!	app_server keeps a desktop window at the top left of the desktop, over
	every screen (Desktop::MoveWindowBy()). So it covers all of them, as
	Tracker's BDeskWindow and the installer's InstallBackdrop do. The
	background is on the main screen and the others have the plain desktop
	color.
*/
void
DesktopWindow::_Layout()
{
	const int32 kMaxScreens = 8;
		// As BDeskWindow's kR5MaxScreens.
	BPrivate::r5_wallpaper_screen screens[kMaxScreens];
	int32 count = BPrivate::r5_wallpaper_screens(screens, kMaxScreens);
	if (count <= 0) {
		screens[0].frame = BScreen(this).Frame();
		count = 1;
	}
	BRect all = screens[0].frame;
	for (int32 index = 1; index < count; index++)
		all = all | screens[index].frame;
	MoveTo(all.LeftTop());
	ResizeTo(all.Width(), all.Height());

	fBackground->MoveTo(screens[0].frame.LeftTop() - all.LeftTop());
	fBackground->ResizeTo(screens[0].frame.Width(),
		screens[0].frame.Height());

	while (BView* child = fBackground->NextSibling()) {
		child->RemoveSelf();
		delete child;
	}
	const rgb_color color = BScreen(this).DesktopColor();
	for (int32 index = 1; index < count; index++) {
		BRect frame = screens[index].frame;
		frame.OffsetBy(-all.left, -all.top);
		BView* view = new BView(frame, "screen", B_FOLLOW_NONE, 0);
		view->SetViewColor(color);
		AddChild(view);
	}
}
// SPDX-SnippetEnd


bool
DesktopWindow::QuitRequested()
{
	status_t err;
	err = fDesktopShelf->Save();
	printf(B_TRANSLATE_COMMENT("error %s\n",
		"A return message from fDesktopShelf->Save(). It can be \"B_OK\""),
		strerror(err));
	return BWindow::QuitRequested();
}


void
DesktopWindow::DispatchMessage(BMessage *message, BHandler *handler)
{
	switch (message->what) {
		case B_MOUSE_DOWN:
		case B_MOUSE_UP:
		case B_MOUSE_MOVED:
		case B_KEY_DOWN:
		case B_KEY_UP:
		case B_UNMAPPED_KEY_DOWN:
		case B_UNMAPPED_KEY_UP:
			/* don't allow interacting with the replicants */
			if (!fEditShelfMode)
				break;
		default:
		BWindow::DispatchMessage(message, handler);
	}
}


