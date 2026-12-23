/*
Open Tracker License

Terms and Conditions

Copyright (c) 1991-2000, Be Incorporated. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice applies to all licensees
and shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF TITLE, MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
BE INCORPORATED BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF, OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of Be Incorporated shall not be
used in advertising or otherwise to promote the sale, use or other dealings in
this Software without prior written authorization from Be Incorporated.

Tracker(TM), Be(R), BeOS(R), and BeIA(TM) are trademarks or registered trademarks
of Be Incorporated in the United States and other countries. Other brand product
names are registered trademarks or trademarks of their respective holders.
All rights reserved.
*/

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "DeskWindow.h"

#include <AppFileInfo.h>
#include <Catalog.h>
#include <Debug.h>
#include <FindDirectory.h>
#include <Locale.h>
#include <Messenger.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PathFinder.h>
#include <PathMonitor.h>
#include <PopUpMenu.h>
#include <Resources.h>
#include <Screen.h>
#include <String.h>
#include <StringList.h>
#include <Volume.h>
#include <WindowPrivate.h>

#include <fcntl.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <stdio.h>
#include <string.h>
// SPDX-SnippetEnd
#include <unistd.h>

#include "Attributes.h"
#include "AutoLock.h"
#include "Background.h"
#include "BackgroundImage.h"
#include "Commands.h"
#include "FSUtils.h"
#include "IconMenuItem.h"
#include "KeyInfos.h"
#include "MountMenu.h"
#include "PoseView.h"
#include "Shortcuts.h"
#include "TemplatesMenu.h"
#include "Tracker.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5Wallpaper.h>
// SPDX-SnippetEnd


const char* kShelfPath = "tracker_shelf";
	// replicant support

const char* kShortcutsSettings = "shortcuts_settings";
const char* kDefaultShortcut = "BEOS:default_shortcut";
const uint32 kDefaultModifiers = B_OPTION_KEY | B_COMMAND_KEY;


static struct AddOnInfo*
MatchOne(struct AddOnInfo* item, void* castToName)
{
	if (strcmp(item->model->Name(), (const char*)castToName) == 0) {
		// found match, bail out
		return item;
	}

	return 0;
}


static void
AddOneShortcut(Model* model, char key, uint32 modifiers, BDeskWindow* window)
{
	if (key == '\0')
		return;

	BMessage* runAddOn = new BMessage(kLoadAddOn);
	runAddOn->AddRef("refs", model->EntryRef());
	window->AddShortcut(key, modifiers, runAddOn);
}


static struct AddOnInfo*
RevertToDefault(struct AddOnInfo* item, void* castToWindow)
{
	if (item->key != item->defaultKey || item->modifiers != kDefaultModifiers) {
		BDeskWindow* window = static_cast<BDeskWindow*>(castToWindow);
		if (window != NULL) {
			window->RemoveShortcut(item->key, item->modifiers);
			item->key = item->defaultKey;
			item->modifiers = kDefaultModifiers;
			AddOneShortcut(item->model, item->key, item->modifiers, window);
		}
	}

	return 0;
}


static struct AddOnInfo*
FindElement(struct AddOnInfo* item, void* castToOther)
{
	Model* other = static_cast<Model*>(castToOther);
	if (*item->model->EntryRef() == *other->EntryRef())
		return item;

	return 0;
}


static void
LoadAddOnDir(BDirectory directory, BDeskWindow* window,
	LockingList<AddOnInfo, true>* list)
{
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		Model* model = new Model(&entry);
		if (model->InitCheck() == B_OK && model->IsSymLink()) {
			// resolve symlinks
			Model* resolved = new Model(model->EntryRef(), true, true);
			if (resolved->InitCheck() == B_OK)
				model->SetLinkTo(resolved);
			else
				delete resolved;
		}
		if (model->InitCheck() != B_OK
			|| !model->ResolveIfLink()->IsExecutable()) {
			delete model;
			continue;
		}

		char* name = strdup(model->Name());
		if (!list->EachElement(MatchOne, name)) {
			struct AddOnInfo* item = new struct AddOnInfo;
			item->model = model;

			item->has_populate_menu = B_NO_INIT;

			BResources resources(model->ResolveIfLink()->EntryRef());
			size_t size;
			char* shortcut = (char*)resources.LoadResource(B_STRING_TYPE,
				kDefaultShortcut, &size);
			if (shortcut == NULL || strlen(shortcut) > 1)
				item->key = '\0';
			else
				item->key = shortcut[0];
			AddOneShortcut(model, item->key, kDefaultModifiers, window);
			item->defaultKey = item->key;
			item->modifiers = kDefaultModifiers;
			list->AddItem(item);

			// load supported types (if any)
			BFile file(item->model->EntryRef(), B_READ_ONLY);
			if (file.InitCheck() == B_OK) {
				BAppFileInfo info(&file);
				if (info.InitCheck() == B_OK) {
					BMessage types;
					if (info.GetSupportedTypes(&types) == B_OK) {
						int32 i = 0;
						BString supportedType;
						while (types.FindString("types", i, &supportedType) == B_OK) {
							item->supportedTypes.Add(supportedType);
							i++;
						}
					}
				}
			}
		}
		free(name);
	}

	node_ref nodeRef;
	directory.GetNodeRef(&nodeRef);

	TTracker::WatchNode(&nodeRef, B_WATCH_DIRECTORY, window);
}


// #pragma mark - BDeskWindow


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DeskWindow"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static void
desk_log(const char* text)
{
	int fd = open("/dev/dprintf", O_WRONLY | O_CLOEXEC);
	if (fd < 0 || text == NULL)
		return;
	write(fd, text, strlen(text));
	close(fd);
}


// SPDX-SnippetEnd
BDeskWindow::BDeskWindow(LockingList<BWindow>* windowList, uint32 openFlags)
	:
	BContainerWindow(windowList, openFlags, kDesktopWindowLook, kDesktopWindowFeel,
		B_NOT_MOVABLE | B_WILL_ACCEPT_FIRST_CLICK | B_NOT_ZOOMABLE | B_NOT_CLOSABLE
			| B_NOT_MINIMIZABLE | B_NOT_RESIZABLE | B_ASYNCHRONOUS_CONTROLS,
		B_ALL_WORKSPACES, false),
	fDeskShelf(NULL),
	fShortcutsSettings(NULL),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fR5Count(0)
// SPDX-SnippetEnd
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	for (int32 index = 0; index < kR5MaxScreens; index++)
		fR5Views[index] = NULL;
// SPDX-SnippetEnd

	// create pose view
	BDirectory deskDir;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	status_t deskStatus = FSGetDeskDir(&deskDir);
	if (deskStatus == B_OK) {
// SPDX-SnippetEnd
		BEntry entry;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		status_t entryStatus = deskDir.GetEntry(&entry);
		if (entryStatus == B_OK) {
			Model* model = new Model(&entry, true);
			if (model->InitCheck() == B_OK)
				CreatePoseView(model);
			else {
				char line[160];
				snprintf(line, sizeof(line),
					"Tracker: desktop model: %s\n",
					strerror(model->InitCheck()));
				desk_log(line);
				delete model;
			}
		} else {
			char line[160];
			snprintf(line, sizeof(line),
				"Tracker: desktop entry: %s\n", strerror(entryStatus));
			desk_log(line);
		}
	} else {
		char line[160];
		snprintf(line, sizeof(line),
			"Tracker: desktop directory: %s\n", strerror(deskStatus));
		desk_log(line);
// SPDX-SnippetEnd
	}
}


BDeskWindow::~BDeskWindow()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (PoseView() == NULL) {
		stop_watching(this);
		return;
	}

// SPDX-SnippetEnd
	SaveDesktopPoseLocations();
		// explicit call to SavePoseLocations so that extended pose info
		// gets committed properly
	PoseView()->DisableSaveLocation();
		// prevent double-saving, this would slow down quitting
	PoseView()->StopSettingsWatch();
	stop_watching(this);
}


void
BDeskWindow::Init(const BMessage*)
{
	// Set the size of the screen before calling the container window's
	// Init() because it will add volume poses to this window and
	// they will be clipped otherwise

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// More than one screen (docs/DISPLAY-CORE.md): the desktop is on the
	// main screen, which need not start at (0, 0). With one screen this is
	// the same frame as BScreen(this) and (0, 0).
	BScreen screen(B_MAIN_SCREEN_ID);
	fOldFrame = screen.Frame();
	MoveTo(fOldFrame.LeftTop());
// SPDX-SnippetEnd
	ResizeTo(fOldFrame.Width(), fOldFrame.Height());

	InitKeyIndices();
	InitAddOnsList(false);
	ApplyShortcutPreferences(false);

	_inherited::Init();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The container window's Init() moves a window that does not overlap
	// BScreen(this) to (85, 50) (CheckScreenIntersect()); before it is
	// shown that is not the main screen on an extended desktop.
	MoveTo(fOldFrame.LeftTop());

	// PoseView() is null when the desktop directory did not open.
	// BShelf then calls AddFilter on that null view.
	if (PoseView() == NULL)
		return;

	// The window covers every screen, the icons stay on the main screen
	// (issue #4747).
	_R5Layout();
	// The inherited Init() showed the wallpaper before the screens were
	// known: on the main screen only, and by Haiku's fields alone. Show it
	// again, or the other screens stay bare until something else changes
	// (issue #5615).
	if (fBackgroundImage != NULL)
		fBackgroundImage->Show(PoseView(), current_workspace());
// SPDX-SnippetEnd

	entry_ref ref;
	BPath path;
	if (!BootedInSafeMode() && FSFindTrackerSettingsDir(&path) == B_OK) {
		path.Append(kShelfPath);
		close(open(path.Path(), O_RDONLY | O_CREAT, S_IRUSR | S_IWUSR
			| S_IRGRP | S_IROTH));
		if (get_ref_for_path(path.Path(), &ref) == B_OK)
			fDeskShelf = new BShelf(&ref, PoseView());

		if (fDeskShelf != NULL)
			fDeskShelf->SetDisplaysZombies(true);
	}

	// Add icon view switching shortcuts. These are displayed in the context
	// menu, although they obviously don't work from those menu items.
	BMessage* message = new BMessage(kIconMode);
	AddShortcut('1', B_COMMAND_KEY, message, PoseView());

	message = new BMessage(kMiniIconMode);
	AddShortcut('2', B_COMMAND_KEY, message, PoseView());

	message = new BMessage(kIconMode);
	message->AddInt32("scale", 1);
	AddShortcut('+', B_COMMAND_KEY, message, PoseView());

	message = new BMessage(kIconMode);
	message->AddInt32("scale", 0);
	AddShortcut('-', B_COMMAND_KEY, message, PoseView());

	if (TrackerSettings().ShowDisksIcon()) {
		// create model for root of everything
		BEntry entry("/");
		Model model(&entry);
		if (model.InitCheck() == B_OK) {
			// add the root icon to desktop window
			BMessage message;
			message.what = B_NODE_MONITOR;
			message.AddInt32("opcode", B_ENTRY_CREATED);
			message.AddInt32("device", model.NodeRef()->device);
			message.AddInt64("node", model.NodeRef()->node);
			message.AddInt64("directory", model.EntryRef()->directory);
			message.AddString("name", model.EntryRef()->name);

			PostMessage(&message, PoseView());
		}
	}
}


void
BDeskWindow::InitAddOnsList(bool update)
{
	AutoLock<LockingList<AddOnInfo, true> > lock(fAddOnsList);
	if (!lock.IsLocked())
		return;

	if (update) {
		for (int i = fAddOnsList->CountItems() - 1; i >= 0; i--) {
			AddOnInfo* item = fAddOnsList->ItemAt(i);
			RemoveShortcut(item->key, B_OPTION_KEY | B_COMMAND_KEY);
		}
		fAddOnsList->MakeEmpty(true);
	}

	BStringList addOnPaths;
	BPathFinder::FindPaths(B_FIND_PATH_ADD_ONS_DIRECTORY, "Tracker", addOnPaths);
	int32 count = addOnPaths.CountStrings();
	for (int32 i = 0; i < count; i++)
		LoadAddOnDir(BDirectory(addOnPaths.StringAt(i)), this, fAddOnsList);
}


void
BDeskWindow::ApplyShortcutPreferences(bool update)
{
	AutoLock<LockingList<AddOnInfo, true> > lock(fAddOnsList);
	if (!lock.IsLocked())
		return;

	if (!update) {
		BPath path;
		if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) == B_OK) {
			path.Append(kShortcutsSettings);
			BPathMonitor::StartWatching(path.Path(), B_WATCH_STAT | B_WATCH_FILES_ONLY, this);
			fShortcutsSettings = new char[strlen(path.Path()) + 1];
			strcpy(fShortcutsSettings, path.Path());
		}
	}

	fAddOnsList->EachElement(RevertToDefault, this);

	BFile shortcutSettings(fShortcutsSettings, B_READ_ONLY);
	BMessage fileMsg;
	if (shortcutSettings.InitCheck() != B_OK || fileMsg.Unflatten(&shortcutSettings) != B_OK)
		return;

	int32 i = 0;
	BMessage message;
	while (fileMsg.FindMessage("spec", i++, &message) == B_OK) {
		int32 key;
		if (message.FindInt32("key", &key) != B_OK)
			continue;

		// only handle shortcuts referring add-ons
		BString command;
		if (message.FindString("command", &command) != B_OK)
			continue;

		bool isInAddOns = false;

		BStringList addOnPaths;
		BPathFinder::FindPaths(B_FIND_PATH_ADD_ONS_DIRECTORY, "Tracker/", addOnPaths);
		for (int32 i = 0; i < addOnPaths.CountStrings(); i++) {
			if (command.StartsWith(addOnPaths.StringAt(i))) {
				isInAddOns = true;
				break;
			}
		}

		if (!isInAddOns)
			continue;

		BEntry entry(command);
		if (entry.InitCheck() != B_OK)
			continue;

		const char* shortcut = GetKeyName(key);
		if (strlen(shortcut) != 1)
			continue;

		uint32 modifiers = B_COMMAND_KEY;
			// it's required by interface kit to at least
			// have B_COMMAND_KEY
		int32 value;
		if (message.FindInt32("mcidx", 0, &value) == B_OK)
			modifiers |= (value != 0 ? B_SHIFT_KEY : 0);

		if (message.FindInt32("mcidx", 1, &value) == B_OK)
			modifiers |= (value != 0 ? B_CONTROL_KEY : 0);

		if (message.FindInt32("mcidx", 3, &value) == B_OK)
			modifiers |= (value != 0 ? B_OPTION_KEY : 0);

		Model model(&entry);
		AddOnInfo* item = fAddOnsList->EachElement(FindElement, &model);
		if (item != NULL) {
			if (item->key != '\0')
				RemoveShortcut(item->key, item->modifiers);

			item->key = shortcut[0];
			item->modifiers = modifiers;
			AddOneShortcut(&model, item->key, item->modifiers, this);
		}
	}
}


void
BDeskWindow::Quit()
{
	if (fNavigationItem != NULL) {
		// this duplicates BContainerWindow::Quit because
		// fNavigationItem can be part of fTrashContextMenu
		// and would get deleted with it
		BMenu* menu = fNavigationItem->Menu();
		if (menu != NULL)
			menu->RemoveItem(fNavigationItem);

		delete fNavigationItem;
		fNavigationItem = NULL;
	}

	fAddOnsList->MakeEmpty(true);
	delete fAddOnsList;

	delete fDeskShelf;

	// inherited will clean up the rest
	_inherited::Quit();
}


BPoseView*
BDeskWindow::NewPoseView(Model* model, uint32 viewMode)
{
	return new DesktopPoseView(model, viewMode);
}


void
BDeskWindow::CreatePoseView(Model* model)
{
	fPoseView = NewPoseView(model, kIconMode);
	fPoseView->SetIconMapping(false);
	fPoseView->SetEnsurePosesVisible(true);
	fPoseView->SetAutoScroll(false);

	BScreen screen(this);
	rgb_color desktopColor = screen.DesktopColor();
	if (desktopColor.alpha != 255) {
		desktopColor.alpha = 255;
#if B_BEOS_VERSION > B_BEOS_VERSION_5
		// This call seems to have the power to cause R5 to freeze!
		// Please report if commenting this out helped or helped not
		// on your system
		screen.SetDesktopColor(desktopColor);
#endif
	}

	fPoseView->SetViewColor(desktopColor);
	fPoseView->SetLowColor(desktopColor);

	fPoseView->SetResizingMode(B_FOLLOW_ALL);
	fPoseView->ResizeTo(Bounds().Size());
	AddChild(fPoseView);

	PoseView()->StartSettingsWatch();
}


void
BDeskWindow::WorkspaceActivated(int32 workspace, bool state)
{
	if (fBackgroundImage != NULL)
		fBackgroundImage->WorkspaceActivated(PoseView(), workspace, state);
}


void
BDeskWindow::SaveDesktopPoseLocations()
{
	PoseView()->SavePoseLocations(&fOldFrame);
}


void
BDeskWindow::ScreenChanged(BRect frame, color_space space)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// More than one screen: the frame app_server sends is that of the
	// screen with most of this window, not always the main screen. The
	// icons follow the main screen; the window covers every screen
	// (issue #4747).
	frame = BScreen(B_MAIN_SCREEN_ID).Frame();
	bool frameChanged = (frame != fOldFrame);

	if (PoseView() != NULL)
		SaveDesktopPoseLocations();
	fOldFrame = frame;
	_R5Layout();
	if (PoseView() == NULL)
		return;
// SPDX-SnippetEnd

	if (fBackgroundImage != NULL)
		fBackgroundImage->ScreenChanged(frame, space);

	PoseView()->CheckPoseVisibility(frameChanged ? &frame : 0);
		// if frame changed, pass new frame so that icons can
		// get rearranged based on old pose info for the frame
}


void
BDeskWindow::Show()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	_R5GiveScreens();
// SPDX-SnippetEnd
	if (fBackgroundImage != NULL)
		fBackgroundImage->Show(PoseView(), current_workspace());

	PoseView()->CheckPoseVisibility();

	_inherited::Show();
}


bool
BDeskWindow::ShouldAddScrollBars() const
{
	return false;
}


bool
BDeskWindow::ShouldAddMenus() const
{
	return false;
}


bool
BDeskWindow::ShouldAddContainerView() const
{
	return false;
}


void
BDeskWindow::MessageReceived(BMessage* message)
{
	if (message->WasDropped()) {
		const rgb_color* color;
		ssize_t size;
		// handle "roColour"-style color drops
		if (message->FindData("RGBColor", 'RGBC',
			(const void**)&color, &size) == B_OK) {
			BScreen(this).SetDesktopColor(*color);
			PoseView()->SetViewColor(*color);
			PoseView()->SetLowColor(*color);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			for (int32 index = 1; index < fR5Count; index++) {
				fR5Views[index]->SetViewColor(*color);
				fR5Views[index]->Invalidate();
			}
// SPDX-SnippetEnd

			// Notify the backgrounds app that the background changed
			status_t initStatus;
			BMessenger messenger("application/x-vnd.Haiku-Backgrounds", -1,
				&initStatus);
			if (initStatus == B_OK)
				messenger.SendMessage(message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// The Wallpaper page of Settings shows the same colour
			// (issue #4615).
			BMessenger settings("application/x-vnd.R5OS-Settings", -1,
				&initStatus);
			if (initStatus == B_OK)
				settings.SendMessage(message);
// SPDX-SnippetEnd

			return;
		}
	}

	switch (message->what) {
		case B_PATH_MONITOR:
		{
			const char* path = "";
			if (message->FindString("watched_path", &path) == B_OK
					&& strcmp(path, fShortcutsSettings) == 0) {
				ApplyShortcutPreferences(true);
			}

			break;
		}
		case B_NODE_MONITOR:
		{
			PRINT(("will update addon shortcuts\n"));
			InitAddOnsList(true);
			ApplyShortcutPreferences(true);

			// a Tracker add-on may have loaded/unloaded
			TTracker* tracker = dynamic_cast<TTracker*>(be_app);
			if (tracker != NULL) {
				BMessage message(kRebuildAddOnMenus);
				tracker->PostMessageToAllContainerWindows(message);
			}
			break;
		}

		case B_RESTORE_BACKGROUND_IMAGE:
			UpdateBackgroundImage();
			PoseView()->MessageReceived(message);
			break;

		default:
			_inherited::MessageReceived(message);
			break;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
BDeskWindow::UpdateBackgroundImage()
{
	_inherited::UpdateBackgroundImage();
		// a new BackgroundImage, which knows only the pose view
	_R5GiveScreens();
	if (fBackgroundImage != NULL && PoseView() != NULL)
		fBackgroundImage->Show(PoseView(), current_workspace());
}


/*!	The window over the rectangle around every screen, the pose view over
	the main screen, and one plain view on each other screen. Tracker keeps
	icon places relative to the main screen (SavePoseLocations()), so the
	pose view keeps that frame and its coordinates. With one screen the
	window, the pose view and the main screen are the same rectangle, as
	before.
*/
void
BDeskWindow::_R5Layout()
{
	if (PoseView() == NULL)
		return;

	r5_wallpaper_screen screens[kR5MaxScreens];
	int32 count = r5_wallpaper_screens(screens, kR5MaxScreens);
	if (count <= 0) {
		screens[0].frame = BScreen(this).Frame();
		screens[0].main = true;
		screens[0].key = "";
		count = 1;
	}
	BRect mainFrame = screens[0].frame;
	BRect all = mainFrame;
	for (int32 index = 1; index < count; index++)
		all = all | screens[index].frame;

	// app_server keeps the desktop window at the top left of the desktop
	// (Desktop.cpp); this asks for the same place.
	MoveTo(all.LeftTop());
	ResizeTo(all.Width(), all.Height());

	BPoint origin = all.LeftTop();
	PoseView()->SetResizingMode(B_FOLLOW_NONE);
	PoseView()->MoveTo(mainFrame.LeftTop() - origin);
	PoseView()->ResizeTo(mainFrame.Width(), mainFrame.Height());

	rgb_color color = PoseView()->ViewColor();
	for (int32 index = 1; index < kR5MaxScreens; index++) {
		if (index < count) {
			BRect frame = screens[index].frame;
			frame.OffsetBy(-origin.x, -origin.y);
			if (fR5Views[index] == NULL) {
				// A direct child of the top view, so app_server gives it
				// the workspace colour as it does the pose view.
				fR5Views[index] = new BView(frame, "r5:screen",
					B_FOLLOW_NONE, B_WILL_DRAW);
				fR5Views[index]->SetViewColor(color);
				AddChild(fR5Views[index]);
			} else {
				fR5Views[index]->MoveTo(frame.LeftTop());
				fR5Views[index]->ResizeTo(frame.Width(), frame.Height());
			}
		} else if (fR5Views[index] != NULL) {
			fR5Views[index]->RemoveSelf();
			delete fR5Views[index];
			fR5Views[index] = NULL;
		}
	}

	fR5Views[0] = PoseView();
	for (int32 index = 0; index < count; index++) {
		fR5Frames[index] = screens[index].frame;
		fR5Keys[index] = screens[index].key;
	}
	fR5Count = count;
	_R5GiveScreens();
}


void
BDeskWindow::_R5GiveScreens()
{
	if (fBackgroundImage == NULL || fR5Count <= 0)
		return;
	fBackgroundImage->R5SetScreens(fR5Views, fR5Frames, fR5Keys, fR5Count);
}
// SPDX-SnippetEnd
