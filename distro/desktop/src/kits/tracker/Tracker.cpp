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


#include "Tracker.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT


namespace BPrivate {
	void ForceUnloadCatalog();
}
// SPDX-SnippetEnd

#include <errno.h>
#include <fs_attr.h>
#include <fs_info.h>
#include <image.h>
#include <stdlib.h>
#include <strings.h>
#include <sys/resource.h>
#include <unistd.h>

#include <Alert.h>
#include <Autolock.h>
#include <Catalog.h>
#include <Debug.h>
#include <FindDirectory.h>
#include <Locale.h>
#include <MenuItem.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <MessageRunner.h>
// SPDX-SnippetEnd
#include <NodeInfo.h>
#include <NodeMonitor.h>
#include <Path.h>
#include <PathMonitor.h>
#include <Roster.h>
#include <StackOrHeapArray.h>
#include <StopWatch.h>
#include <Volume.h>
#include <VolumeRoster.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <WindowEffects.h>
// SPDX-SnippetEnd

#include <tracker_private.h>

#include "Attributes.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "FolderSizes.h"
// SPDX-SnippetEnd
#include "AutoLock.h"
#include "Background.h"
#include "BackgroundImage.h"
#include "Bitmaps.h"
#include "Commands.h"
#include "ContainerWindow.h"
#include "DeskWindow.h"
#include "FindPanel.h"
#include "FunctionObject.h"
#include "FSClipboard.h"
#include "FSUtils.h"
#include "InfoWindow.h"
#include "MimeTypes.h"
#include "MimeTypeList.h"
#include "NodePreloader.h"
#include "OpenWithWindow.h"
#include "PoseView.h"
#include "QueryContainerWindow.h"
#include "StatusWindow.h"
#include "TaskLoop.h"
#include "Thread.h"
#include "TrackerSettings.h"
#include "TrackerSettingsWindow.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "TrackerDefaults.h"
// SPDX-SnippetEnd
#include "TrackerString.h"
#include "TrashWatcher.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "ArchiveFolders.h"
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "MountServerRequest.h"
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5UI.h>
// SPDX-SnippetEnd
#include "VirtualDirectoryWindow.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Tracker"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static const uint32 kMountErrorAlertClosed = 'Tmec';
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Tracker's preferences are the Settings page Tracker (owner, 13 Dec 2026),
// as Deskbar's are the page Desktop and Deskbar. `tab` opens one of its
// tabs ("disk-mount", "network-shares"); NULL opens the page as it was.
static void
open_tracker_settings(const char* tab)
{
	if (tab == NULL) {
		r5_settings_open_page("tracker");
		return;
	}
	const char* arguments[] = { "--page", "tracker", "--tab", tab, NULL };
	be_roster->Launch("application/x-vnd.R5OS-Settings", 4, arguments);
}
// SPDX-SnippetEnd


// prototypes for some private kernel calls that will some day be public
#ifndef _IMPEXP_ROOT
#	define _IMPEXP_ROOT
#endif


const int32 DEFAULT_MON_NUM = 4096;
	// copied from fsil.c

const int8 kOpenWindowNoFlags = 0;
const int8 kOpenWindowMinimized = 1;
const int8 kOpenWindowHasState = 2;

const uint32 PSV_MAKE_PRINTER_ACTIVE_QUIETLY = 'pmaq';
	// from pr_server.h

const int32 kNodeMonitorBumpValue = 512;


namespace BPrivate {

NodePreloader* gPreloader = NULL;


class LaunchLooper : public BLooper {
public:
	LaunchLooper()
		:
		BLooper("launch looper")
	{
	}

	virtual void
	MessageReceived(BMessage* message)
	{
		void (*function)(const entry_ref*, const BMessage*, bool);
		BMessage refs;
		bool openWithOK;
		entry_ref appRef;

		if (message->FindPointer("function", (void**)&function) != B_OK
			|| message->FindMessage("refs", &refs) != B_OK
			|| message->FindBool("openWithOK", &openWithOK) != B_OK) {
			printf("incomplete launch message\n");
			return;
		}

		if (message->FindRef("appRef", &appRef) == B_OK)
			function(&appRef, &refs, openWithOK);
		else
			function(NULL, &refs, openWithOK);
	}
};

BLooper* gLaunchLooper = NULL;


// #pragma mark - functions


void
InitIconPreloader()
{
	static int32 lock = 0;

	if (atomic_add(&lock, 1) != 0) {
		// Just wait for the icon cache to be instantiated
		int32 tries = 20;
		while (IconCache::sIconCache == NULL && tries-- > 0)
			snooze(10000);
		return;
	}

	if (IconCache::sIconCache != NULL)
		return;

	// only start the node preloader if its Tracker or the Deskbar itself,
	// don't start it for file panels

	bool preload = dynamic_cast<TTracker*>(be_app) != NULL;
	if (!preload) {
		// check for deskbar
		app_info info;
		if (be_app->GetAppInfo(&info) == B_OK
			&& !strcmp(info.signature, kDeskbarSignature))
			preload = true;
	}

	if (preload) {
		gPreloader = NodePreloader::InstallNodePreloader("NodePreloader",
			be_app);
	}

	IconCache::sIconCache = new IconCache();

	atomic_add(&lock, -1);
}

}	// namespace BPrivate


uint32
GetVolumeFlags(Model* model)
{
	fs_info info;
	if (model->IsVolume()) {
		// search for the correct volume
		int32 cookie = 0;
		dev_t device;
		while ((device = next_dev(&cookie)) >= B_OK) {
			if (fs_stat_dev(device,&info))
				continue;

			if (!strcmp(info.volume_name,model->Name()))
				return info.flags;
		}
		return B_FS_HAS_ATTR;
	}
	if (!fs_stat_dev(model->NodeRef()->device,&info))
		return info.flags;

	return B_FS_HAS_ATTR;
}


//	#pragma mark - WatchingInterface


class TTracker::WatchingInterface : public BPathMonitor::BWatchingInterface {
public:
	virtual status_t WatchNode(const node_ref* node, uint32 flags,
		const BMessenger& target)
	{
		return TTracker::WatchNode(node, flags, target);
	}

	virtual status_t WatchNode(const node_ref* node, uint32 flags,
		const BHandler* handler, const BLooper* looper = NULL)
	{
		return TTracker::WatchNode(node, flags, BMessenger(handler, looper));
	}
};


//	#pragma mark - TTracker


TTracker::TTracker()
	:
	BApplication(kTrackerSignature),
	fMimeTypeList(NULL),
	fClipboardRefsWatcher(NULL),
	fTrashWatcher(NULL),
	fTaskLoop(NULL),
	fNodeMonitorCount(-1),
	fWatchingInterface(new WatchingInterface),
	fSettingsWindow(NULL)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	debug_printf("R5 tracker: Tracker from distro\n");
// SPDX-SnippetEnd
	BPathMonitor::SetWatchingInterface(fWatchingInterface);

	// set the cwd to /boot/home, anything that's launched
	// from Tracker will automatically inherit this
	BPath homePath;

	if (find_directory(B_USER_DIRECTORY, &homePath) == B_OK)
		chdir(homePath.Path());

	// ask for a bunch more file descriptors so that nested copying works well
	struct rlimit rl;
	rl.rlim_cur = 512;
	rl.rlim_max = RLIM_SAVED_MAX;
	setrlimit(RLIMIT_NOFILE, &rl);

	fNodeMonitorCount = DEFAULT_MON_NUM;

	gLocalizedNamePreferred
		= BLocaleRoster::Default()->IsFilesystemTranslationPreferred();

#ifdef CHECK_OPEN_MODEL_LEAKS
	InitOpenModelDumping();
#endif

	InitIconPreloader();

#ifdef LEAK_CHECKING
	SetNewLeakChecking(true);
	SetMallocLeakChecking(true);
#endif

	// This is how often it should update the free space bar on the
	// volume icons
	SetPulseRate(1000000);

	gLaunchLooper = new LaunchLooper();
	gLaunchLooper->Run();

	// create Desktop window and lock it
	AutoLock<WindowList> lock(&fWindowList);
	BContainerWindow* deskWindow = new BDeskWindow(&fWindowList);
	AutoLock<BWindow> windowLock(deskWindow);

	// init Desktop now that pose view is created and window is locked
	deskWindow->Init();

	// create this before ReadyToRun() so that the Trash icon gets set
	fTrashWatcher = new BTrashWatcher();
}


TTracker::~TTracker()
{
	gLaunchLooper->Lock();
	gLaunchLooper->Quit();

	BPathMonitor::SetWatchingInterface(NULL);
	delete fWatchingInterface;

	delete fMimeTypeList;
}


bool
TTracker::QuitRequested()
{
	// don't allow user quitting
	if (CurrentMessage() != NULL && CurrentMessage()->FindBool("shortcut")) {
		// but allow quitting to hide fSettingsWindow
		int32 index = 0;
		BWindow* window = NULL;
		while ((window = WindowAt(index++)) != NULL) {
			if (window == fSettingsWindow) {
				if (fSettingsWindow->Lock()) {
					if (!fSettingsWindow->IsHidden()
						&& fSettingsWindow->IsActive()) {
						fSettingsWindow->Hide();
					}
					fSettingsWindow->Unlock();
				}
				break;
			}
		}

		return false;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// quit only after every copy/move/empty trash thread has finished its
	// cancel cleanup; leaving earlier kills a thread mid-file (#4621).
	// Do not wait here: those threads need be_app, which is locked now.
	// Ask again in a tenth of a second instead.
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Asked first: the window list is saved and the windows stop saving
	// their state only when Tracker really quits (#4931, B6).
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (!gStatusWindow->AttemptToQuit()) {
		BMessage quitMessage(B_QUIT_REQUESTED);
		BMessageRunner::StartSending(be_app_messenger, &quitMessage, 100000,
			1);
		return false;
	}
// SPDX-SnippetEnd

	BMessage message;
	AutoLock<WindowList> lock(&fWindowList);
	// save open windows in a message inside an attribute of the desktop
	int32 count = fWindowList.CountItems();
	for (int32 i = 0; i < count; i++) {
		BContainerWindow* window
			= dynamic_cast<BContainerWindow*>(fWindowList.ItemAt(i));

		if (window != NULL && window->Lock()) {
			if (window->TargetModel() != NULL && window->PoseView() != NULL
				&& !window->PoseView()->IsDesktopView()) {
				if (window->TargetModel()->IsRoot()) {
					message.AddBool("open_disks_window", true);
				} else {
					BEntry entry;
					BPath path;
					const entry_ref* ref = window->TargetModel()->EntryRef();
					if (entry.SetTo(ref) == B_OK
						&& entry.GetPath(&path) == B_OK) {
						int8 flags = window->IsMinimized()
							? kOpenWindowMinimized : kOpenWindowNoFlags;
						uint32 deviceFlags
							= GetVolumeFlags(window->TargetModel());

						// save state for every window which is
						//	a) already open on another workspace
						//	b) on a volume not capable of writing attributes
						if (window != FindContainerWindow(ref)
							|| (deviceFlags
								& (B_FS_HAS_ATTR | B_FS_IS_READONLY))
									!= B_FS_HAS_ATTR) {
							BMessage stateMessage;
							window->SaveState(stateMessage);
							window->SetSaveStateEnabled(false);
								// This is to prevent its state to be saved
								// to the node when closed.
							message.AddMessage("window state", &stateMessage);
							flags |= kOpenWindowHasState;
						}
						const char* target;
						bool pathAlreadyExists = false;
						for (int32 index = 0;
								message.FindString("paths", index, &target)
									== B_OK; index++) {
							if (!strcmp(target,path.Path())) {
								pathAlreadyExists = true;
								break;
							}
						}
						if (!pathAlreadyExists)
							message.AddString("paths", path.Path());

						message.AddInt8(path.Path(), flags);
					}
				}
			}
			window->Unlock();
		}
	}
	lock.Unlock();

	// write windows to open on disk
	BDirectory deskDir;
	if (!BootedInSafeMode() && FSGetDeskDir(&deskDir) == B_OK) {
		// if message is empty, delete the corresponding attribute
		if (message.CountNames(B_ANY_TYPE)) {
			ssize_t size = message.FlattenedSize();
			if (size > 0) {
				char* buffer = new char[size];
				message.Flatten(buffer, size);
				deskDir.WriteAttr(kAttrOpenWindows, B_MESSAGE_TYPE, 0, buffer,
					size);
				delete[] buffer;
			}
		} else
			deskDir.RemoveAttr(kAttrOpenWindows);
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A window that refuses (a canceled shutdown) keeps Tracker running:
	// then every window saves its own state again (#4931, B6).
	bool quit = _inherited::QuitRequested();
	if (!quit) {
		AutoLock<WindowList> windowsLock(&fWindowList);
		for (int32 i = 0; i < fWindowList.CountItems(); i++) {
			BContainerWindow* window
				= dynamic_cast<BContainerWindow*>(fWindowList.ItemAt(i));
			if (window != NULL && window->Lock()) {
				window->SetSaveStateEnabled(true);
				window->Unlock();
			}
		}
	}
	return quit;
// SPDX-SnippetEnd
}


void
TTracker::Quit()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// no count thread may post to Tracker while it goes (#4931, A17)
	FolderSizes::Stop();
// SPDX-SnippetEnd
	TrackerSettings().SaveSettings(false);

	fClipboardRefsWatcher->Lock();
	fClipboardRefsWatcher->Quit();

	fTrashWatcher->Lock();
	fTrashWatcher->Quit();

	WellKnowEntryList::Quit();

	delete gPreloader;
	delete fTaskLoop;
	delete IconCache::sIconCache;

	_inherited::Quit();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The Settings page Tracker (kTrackerSettingsMessage, TrackerDefaults.h).
// Each value goes the way Tracker's own preferences window sends it
// (SettingsViews.cpp), so every window and file panel follows at once.


static void
notify_bool(TTracker* tracker, uint32 what, const char* name, bool value)
{
	BMessage notice;
	notice.AddBool(name, value);
	tracker->SendNotices(what, &notice);
}


struct tracker_bool_setting {
	const char*	name;
	bool		(TrackerSettings::*get)();
	void		(TrackerSettings::*set)(bool);
	uint32		notice;
		// sent with the bool under "name"; 0 for the ones handled apart
};


static const tracker_bool_setting kBoolSettings[] = {
	{ "ShowDisksIcon", &TrackerSettings::ShowDisksIcon,
		&TrackerSettings::SetShowDisksIcon, 0 },
	{ "MountVolumesOntoDesktop", &TrackerSettings::MountVolumesOntoDesktop,
		&TrackerSettings::SetMountVolumesOntoDesktop, 0 },
	{ "MountSharedVolumesOntoDesktop",
		&TrackerSettings::MountSharedVolumesOntoDesktop,
		&TrackerSettings::SetMountSharedVolumesOntoDesktop, 0 },
	{ "ShowFullPathInTitleBar", &TrackerSettings::ShowFullPathInTitleBar,
		&TrackerSettings::SetShowFullPathInTitleBar, 0 },
	{ "SingleWindowBrowse", &TrackerSettings::SingleWindowBrowse,
		&TrackerSettings::SetSingleWindowBrowse, 0 },
	{ "ShowNavigator", &TrackerSettings::ShowNavigator,
		&TrackerSettings::SetShowNavigator, 0 },
	{ "TransparentSelection", &TrackerSettings::TransparentSelection,
		&TrackerSettings::SetTransparentSelection,
		kTransparentSelectionChanged },
	{ "SortFolderNamesFirst", &TrackerSettings::SortFolderNamesFirst,
		&TrackerSettings::SetSortFolderNamesFirst,
		kSortFolderNamesFirstChanged },
	{ "HideDotFiles", &TrackerSettings::HideDotFiles,
		&TrackerSettings::SetHideDotFiles, kHideDotFilesChanged },
	{ "TypeAheadFiltering", &TrackerSettings::TypeAheadFiltering,
		&TrackerSettings::SetTypeAheadFiltering, kTypeAheadFilteringChanged },
	{ "GenerateImageThumbnails", &TrackerSettings::GenerateImageThumbnails,
		&TrackerSettings::SetGenerateImageThumbnails,
		kGenerateImageThumbnailsChanged },
	{ "ShowFolderSizes", &TrackerSettings::ShowFolderSizes,
		&TrackerSettings::SetShowFolderSizes, kShowFolderSizesChanged },
	{ "AlignToGrid", &TrackerSettings::AlignToGrid,
		&TrackerSettings::SetAlignToGrid, kAlignToGridChanged },
	{ "AutoArrange", &TrackerSettings::AutoArrange,
		&TrackerSettings::SetAutoArrange, kAutoArrangeChanged },
	{ "ShowFileExtensions", &TrackerSettings::ShowFileExtensions,
		&TrackerSettings::SetShowFileExtensions, kShowFileExtensionsChanged },
	{ "ShowVolumeSpaceBar", &TrackerSettings::ShowVolumeSpaceBar,
		&TrackerSettings::SetShowVolumeSpaceBar, 0 },
};


struct tracker_color_setting {
	const char*	name;
	rgb_color	(TrackerSettings::*get)();
	void		(TrackerSettings::*set)(rgb_color);
};


static const tracker_color_setting kColorSettings[] = {
	{ "UsedSpaceColor", &TrackerSettings::UsedSpaceColor,
		&TrackerSettings::SetUsedSpaceColor },
	{ "FreeSpaceColor", &TrackerSettings::FreeSpaceColor,
		&TrackerSettings::SetFreeSpaceColor },
	{ "WarningSpaceColor", &TrackerSettings::WarningSpaceColor,
		&TrackerSettings::SetWarningSpaceColor },
};


static void
apply_tracker_settings(TTracker* tracker, BMessage* message)
{
	TrackerSettings settings;
	const int32 boolCount = (int32)B_COUNT_OF(kBoolSettings);
	bool changed[B_COUNT_OF(kBoolSettings)];
	bool anyChange = false;

	for (int32 i = 0; i < boolCount; i++) {
		bool value;
		changed[i] = message->FindBool(kBoolSettings[i].name, &value) == B_OK
			&& value != (settings.*kBoolSettings[i].get)();
		if (changed[i]) {
			(settings.*kBoolSettings[i].set)(value);
			anyChange = true;
		}
	}

	// Desktop: the Disks icon or the volumes, not both
	// (DesktopSettingsView)
	if (changed[0] && settings.ShowDisksIcon())
		settings.SetMountVolumesOntoDesktop(false);
	else if (changed[1] && settings.MountVolumesOntoDesktop())
		settings.SetShowDisksIcon(false);
	// the navigator is only there with single window navigation
	// (WindowsSettingsView)
	if (changed[4] && !settings.SingleWindowBrowse())
		settings.SetShowNavigator(false);

	bool colorChange = false;
	for (int32 i = 0; i < (int32)B_COUNT_OF(kColorSettings); i++) {
		rgb_color color;
		if (message->FindColor(kColorSettings[i].name, &color) != B_OK)
			continue;
		color.alpha = kDefaultSpaceBarAlpha;
			// as SpaceBarSettingsView stores it
		if (color != (settings.*kColorSettings[i].get)()) {
			(settings.*kColorSettings[i].set)(color);
			colorChange = true;
		}
	}

	if (changed[0] || changed[1] || changed[2]) {
		BMessage notice;
		notice.AddBool("ShowDisksIcon", settings.ShowDisksIcon());
		notice.AddBool("MountVolumesOntoDesktop",
			settings.MountVolumesOntoDesktop());
		notice.AddBool("MountSharedVolumesOntoDesktop",
			settings.MountSharedVolumesOntoDesktop());
		tracker->SendNotices(kVolumesOnDesktopChanged, &notice);
		tracker->SendNotices(kDesktopIntegrationChanged, &notice);
	}
	if (changed[3])
		tracker->SendNotices(kWindowsShowFullPathChanged);
	if (changed[4] || changed[5])
		tracker->SendNotices(kShowNavigatorChanged);
	if (changed[4])
		tracker->SendNotices(kSingleWindowBrowseChanged);
	for (int32 i = 0; i < boolCount; i++) {
		if (changed[i] && kBoolSettings[i].notice != 0) {
			notify_bool(tracker, kBoolSettings[i].notice,
				kBoolSettings[i].name, (settings.*kBoolSettings[i].get)());
		}
	}
	if (changed[boolCount - 1] || colorChange) {
		// the space bars, as kShowVolumeSpaceBar and kSpaceBarColorChanged
		notify_bool(tracker, kShowVolumeSpaceBar, "ShowVolumeSpaceBar",
			settings.ShowVolumeSpaceBar());
		if (colorChange)
			tracker->SendNotices(kSpaceBarColorChanged);
		gPeriodicUpdatePoses.DoPeriodicUpdate(true);
	}

	int32 rowHeight;
	if (message->FindInt32("ListRowHeight", &rowHeight) == B_OK
		&& rowHeight >= kListRowsCompact && rowHeight <= kListRowsSpacious
		&& rowHeight != settings.ListRowHeight()) {
		settings.SetListRowHeight(rowHeight);
		BMessage notice;
		notice.AddInt32("ListRowHeight", rowHeight);
		tracker->SendNotices(kListRowHeightChanged, &notice);
		anyChange = true;
	}

	if (anyChange || colorChange)
		settings.SaveSettings(false);

	if (message->IsSourceWaiting()) {
		BMessage reply(B_REPLY);
		for (int32 i = 0; i < boolCount; i++) {
			reply.AddBool(kBoolSettings[i].name,
				(settings.*kBoolSettings[i].get)());
		}
		for (int32 i = 0; i < (int32)B_COUNT_OF(kColorSettings); i++) {
			reply.AddColor(kColorSettings[i].name,
				(settings.*kColorSettings[i].get)());
		}
		reply.AddInt32("ListRowHeight", settings.ListRowHeight());
		message->SendReply(&reply);
	}
}
// SPDX-SnippetEnd


void
TTracker::MessageReceived(BMessage* message)
{
	if (HandleScriptingMessage(message))
		return;

	switch (message->what) {
		case kGetInfo:
			OpenInfoWindows(message);
			break;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
		{
			// app_server tells the program, not its windows
			AutoLock<WindowList> lock(&fWindowList);
			for (int32 i = 0; i < fWindowList.CountItems(); i++) {
				BContainerWindow* window
					= dynamic_cast<BContainerWindow*>(fWindowList.ItemAt(i));
				if (window != NULL)
					window->PostMessage(message);
			}
			break;
		}

		case kArchiveWindowGone:
		{
			// The last window on an archive is gone: let the mount server
			// unmount it once no file in it is open (TRACKER-2027.md, 3a).
			int32 device;
			void* closing = NULL;
			if (message->FindInt32("device", &device) != B_OK)
				break;
			message->FindPointer("window", &closing);
			bool shown = false;
			AutoLock<WindowList> lock(&fWindowList);
			int32 count = fWindowList.CountItems();
			for (int32 i = 0; i < count && !shown; i++) {
				BContainerWindow* window = dynamic_cast<BContainerWindow*>(
					fWindowList.ItemAt(i));
				if (window == NULL || window == closing
					|| window->TargetModel() == NULL)
					continue;
				node_ref windowNode;
				entry_ref windowRef;
				window->PoseView()->GetTarget(&windowNode, &windowRef);
				shown = windowNode.device == device;
			}
			if (!shown)
				ReleaseArchiveVolume(device);
			break;
		}
// SPDX-SnippetEnd

		case kMoveSelectionToTrash:
			MoveRefsToTrash(message);
			break;

		case kSelect:
			SelectRefs(message);
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kSelectChildSoon:
		{
			entry_ref parent;
			const node_ref* child;
			ssize_t size;
			if (message->FindRef("parent", &parent) == B_OK
				&& message->FindData("child", B_RAW_TYPE,
					(const void**)&child, &size) == B_OK
				&& size == (ssize_t)sizeof(node_ref)) {
				SelectChildInParentSoon(&parent, child);
			}
			break;
		}
// SPDX-SnippetEnd

		case kCloseWindowAndChildren:
		{
			const node_ref* itemNode;
			ssize_t bytes;
			if (message->FindData("node_ref", B_RAW_TYPE,
					(const void**)&itemNode, &bytes) == B_OK) {
				CloseWindowAndChildren(itemNode);
			}
			break;
		}

		case kCloseAllWindows:
			CloseAllWindows();
			break;

		case kCloseAllInWorkspace:
			CloseAllInWorkspace();
			break;

		case kFindButton:
			(new FindWindow())->Show();
			break;

		case kEditQuery:
			EditQueries(message);
			break;

		case kShowSplash:
			run_be_about();
			break;

		case kAddPrinter:
			// show the addprinter window
			run_add_printer_panel();
			break;

		case kMakeActivePrinter:
			// get the current selection
			SetDefaultPrinter(message);
			break;

#ifdef MOUNT_MENU_IN_DESKBAR
		case 'gmtv':
		{
			// Someone (probably the deskbar) has requested a list of
			// mountable volumes.
			BMessage reply;
			AutoMounterLoop()->EachMountableItemAndFloppy(
				&AddMountableItemToMessage, &reply);
			message->SendReply(&reply);
			break;
		}
#endif

		case kUnmountVolume:
			// When the user attempts to unmount a volume from the mount
			// context menu, this is where the message gets received.
			// Save pose locations and forward this to the automounter
			SaveAllPoseLocations();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// a folder count on that disk would keep it busy (#4931, A14)
			if (message->what == kUnmountVolume) {
				int32 device;
				if (message->FindInt32("device_id", &device) == B_OK)
					FolderSizes::ForgetDevice(device);
			}
// SPDX-SnippetEnd
			// Fall through...
		case kMountVolume:
		case kMountAllNow:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// On the mount server's admin port (root services audit R11). A
			// disk that is not the person's own asks an administrator first.
			send_mount_server_request_async(*message,
				message->what == kUnmountVolume
					? B_TRANSLATE("Unmount a disk")
					: B_TRANSLATE("Mount a disk"));
// SPDX-SnippetEnd
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case kMountNetworkShare:
		{
			// how that went is known when the server has answered, on its
			// admin port since 9 Dec 2026 (root services audit R11)
			BMessenger replyTo(this);
			send_mount_server_request_async(*message, NULL, &replyTo);
			break;
		}

		case kNetworkShareReply:
		{
			status_t error = message->GetInt32("error", B_OK);
			if (error == B_OK)
				break;

			BString text(B_TRANSLATE("The share \"%name%\" could not be "
				"mounted:\n\n%error%"));
			text.ReplaceFirst("%name%", message->GetString("name", ""));
			text.ReplaceFirst("%error%", strerror(error));

			// not waited for, there is more to Tracker than this
			BAlert* alert = new BAlert(B_TRANSLATE("Mount error"), text,
				B_TRANSLATE("Network shares" B_UTF8_ELLIPSIS),
				B_TRANSLATE("OK"), NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetShortcut(1, B_ESCAPE);
			alert->Go(new BInvoker(new BMessage(kMountErrorAlertClosed),
				this));
			break;
		}

		case kMountErrorAlertClosed:
			if (message->GetInt32("which", 1) == 0)
				open_tracker_settings("network-shares");
			break;
// SPDX-SnippetEnd

		case B_RESTORE_BACKGROUND_IMAGE:
		{
			BDeskWindow* desktop = GetDeskWindow();
			AutoLock<BWindow> lock(desktop);
			desktop->PostMessage(message, desktop);
			break;
		}

		case kRunAutomounterSettings:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			open_tracker_settings("disk-mount");
// SPDX-SnippetEnd
			break;

		case kShowSettingsWindow:
			ShowSettingsWindow();
			break;

		case kFavoriteCountChangedExternally:
			SendNotices(kFavoriteCountChangedExternally, message);
			break;

		case kStartWatchClipboardRefs:
		{
			BMessenger messenger;
			message->FindMessenger("target", &messenger);
			if (messenger.IsValid())
				fClipboardRefsWatcher->AddToNotifyList(messenger);
			break;
		}

		case kStopWatchClipboardRefs:
		{
			BMessenger messenger;
			if (message->FindMessenger("target", &messenger) == B_OK
				&& messenger.IsValid()) {
				fClipboardRefsWatcher->RemoveFromNotifyList(messenger);
			}
			break;
		}

		case kFSClipboardChanges:
			fClipboardRefsWatcher->UpdatePoseViews(message);
			break;

		case kShowVolumeSpaceBar:
		case kSpaceBarColorChanged:
			gPeriodicUpdatePoses.DoPeriodicUpdate(true);
			break;

		case B_LOCALE_CHANGED:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Apply the message after the file. A missing file must not
			// put English back on top of the language the user just chose.
// SPDX-SnippetEnd
			BLocaleRoster::Default()->Refresh();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			BLocaleRoster::Default()->ApplySettings(message);
			BPrivate::ForceUnloadCatalog();
			gLocalizedNamePreferred
				= BLocaleRoster::Default()->IsFilesystemTranslationPreferred();

			bool languageChanged = message->HasString("language");
			AutoLock<WindowList> lock(&fWindowList);
			int32 count = fWindowList.CountItems();
			for (int32 index = 0; index < count; index++) {
				BContainerWindow* window = dynamic_cast<BContainerWindow*>(
					fWindowList.ItemAt(index));
				if (window == NULL)
					continue;

				AutoLock<BWindow> windowLock(window);
				if (!windowLock.IsLocked())
					continue;

				window->LocaleChanged(languageChanged);
			}
// SPDX-SnippetEnd
			break;
		}

		case kUpdateThumbnail:
		{
			// message passed from generator thread
			// update icon on passed-in node_ref
			node_ref noderef;
			if (message->FindNodeRef("noderef", &noderef) == B_OK) {
				// cycle through open windows to find the node's pose
				// TODO find a faster way
				AutoLock<WindowList> lock(&fWindowList);
				int32 count = fWindowList.CountItems();
				for (int32 index = 0; index < count; index++) {
					BContainerWindow* window = dynamic_cast<BContainerWindow*>(
						fWindowList.ItemAt(index));
					if (window == NULL)
						continue;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					// Posted without taking the window's lock: a window that
					// shows an alert keeps it, and Tracker would wait for
					// that alert. Each window updates the pose itself, every
					// open window of that folder (#4628), (#4931, A16).
					if (window->PoseView() != NULL)
						window->PostMessage(message, window->PoseView());
// SPDX-SnippetEnd
				}
			}
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kFolderSizeReady:
		{
			// a folder size was counted: every window that shows that
			// folder reads it again, as on a stat change
			node_ref folder;
			if (message->FindNodeRef("node", &folder) != B_OK)
				break;
			BMessage notice(B_NODE_MONITOR);
			notice.AddInt32("opcode", B_STAT_CHANGED);
			notice.AddInt32("device", folder.device);
			notice.AddInt64("node", folder.node);
			notice.AddInt32("fields", B_STAT_SIZE);
			notice.AddBool(kFolderSizeNoticeField, true);

			// Posted without taking the window's lock: a window that shows
			// an alert keeps it, and Tracker would wait for that alert. The
			// window ignores a folder it does not show (#4931, A16).
			AutoLock<WindowList> lock(&fWindowList);
			int32 count = fWindowList.CountItems();
			for (int32 index = 0; index < count; index++) {
				BContainerWindow* window = dynamic_cast<BContainerWindow*>(
					fWindowList.ItemAt(index));
				if (window == NULL || window->PoseView() == NULL)
					continue;
				window->PostMessage(&notice, window->PoseView());
			}
			break;
		}
// SPDX-SnippetEnd

		default:
			_inherited::MessageReceived(message);
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kTrackerSettingsMessage:
			apply_tracker_settings(this, message);
			break;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kGridSettings:
		{
			TrackerSettings settings;
			bool changed = false;
			bool value;
			if (message->FindBool("AlignToGrid", &value) == B_OK
				&& value != settings.AlignToGrid()) {
				settings.SetAlignToGrid(value);
				BMessage notice;
				notice.AddBool("AlignToGrid", value);
				SendNotices(kAlignToGridChanged, &notice);
				changed = true;
			}
			if (message->FindBool("AutoArrange", &value) == B_OK
				&& value != settings.AutoArrange()) {
				settings.SetAutoArrange(value);
				BMessage notice;
				notice.AddBool("AutoArrange", value);
				SendNotices(kAutoArrangeChanged, &notice);
				changed = true;
			}
			if (changed)
				settings.SaveSettings(false);

			if (message->IsSourceWaiting()) {
				BMessage reply(B_REPLY);
				reply.AddBool("AlignToGrid", settings.AlignToGrid());
				reply.AddBool("AutoArrange", settings.AutoArrange());
				message->SendReply(&reply);
			}
			break;
		}

// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case 'R5db':
		{
			BDeskWindow* desktop = GetDeskWindow();
			if (desktop != NULL && desktop->Lock()) {
				if (desktop->PoseView() != NULL)
					desktop->PostMessage(message, desktop->PoseView());
				desktop->Unlock();
			}
			break;
		}
// SPDX-SnippetEnd
	}
}


void
TTracker::Pulse()
{
	if (!TrackerSettings().ShowVolumeSpaceBar())
		return;

	// update the volume icon's free space bars
	gPeriodicUpdatePoses.DoPeriodicUpdate(false);
}


void
TTracker::SetDefaultPrinter(const BMessage* message)
{
	// get the first item selected
	int32 count = 0;
	uint32 type = 0;
	message->GetInfo("refs", &type, &count);

	if (count <= 0)
		return;

	// will make the first item the default printer, disregards any
	// other files
	entry_ref ref;
	ASSERT(message->FindRef("refs", 0, &ref) == B_OK);
	if (message->FindRef("refs", 0, &ref) != B_OK)
		return;

#if B_BEOS_VERSION_DANO
	set_default_printer(ref.name);
#else
	// 	create a message for the print server
	BMessenger messenger("application/x-vnd.Be-PSRV", -1);
	if (!messenger.IsValid())
		return;

	//	send the selection to the print server
	BMessage makeActiveMessage(PSV_MAKE_PRINTER_ACTIVE_QUIETLY);
	makeActiveMessage.AddString("printer", ref.name);

	BMessage reply;
	messenger.SendMessage(&makeActiveMessage, &reply);
#endif
}


void
TTracker::MoveRefsToTrash(const BMessage* message)
{
	int32 count;
	uint32 type;
	message->GetInfo("refs", &type, &count);

	if (count <= 0)
		return;

	BObjectList<entry_ref, true>* srcList = new BObjectList<entry_ref, true>(count);

	for (int32 index = 0; index < count; index++) {
		entry_ref ref;
		ASSERT(message->FindRef("refs", index, &ref) == B_OK);
		if (message->FindRef("refs", index, &ref) != B_OK)
			continue;

		AutoLock<WindowList> lock(&fWindowList);
		BContainerWindow* window = FindParentContainerWindow(&ref);
		if (window != NULL) {
			// if we have a window open for this entry, ask the pose to
			// delete it, this will select the next entry
			window->PoseView()->MoveEntryToTrash(&ref);
		} else {
			// add all others to a list that gets deleted separately
			srcList->AddItem(new entry_ref(ref));
		}
	}

	// async move to trash
	FSMoveToTrash(srcList);
}


void
TTracker::SelectRefs(const BMessage* message)
{
	uint32 type = 0;
	int32 count = 0;
	message->GetInfo("refs", &type, &count);

	for (int32 index = 0; index < count; index++) {
		entry_ref ref;
		message->FindRef("refs", index, &ref);
		BEntry entry(&ref, true);
		if (entry.InitCheck() != B_OK || !entry.Exists())
			continue;

		AutoLock<WindowList> lock(&fWindowList);
		BContainerWindow* window = FindParentContainerWindow(&ref);
		if (window == NULL)
			continue;

		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) != B_OK)
			continue;

		BString expression;
		expression << "^";
		expression << name;
		expression << "$";

		BMessage* selectMessage = new BMessage(kSelectMatchingEntries);
		selectMessage->AddInt32("ExpressionType", kRegexpMatch);
		selectMessage->AddString("Expression", expression);
		selectMessage->AddBool("InvertSelection", false);
		selectMessage->AddBool("IgnoreCase", false);

		window->Activate();
			// must be activated to populate the pose list

		snooze(100000);
			// wait a bit for the pose list to be populated
			// ToDo: figure out why this is necessary

		window->PostMessage(selectMessage);
	}
}


template <class T, class FT>
class EntryAndNodeDoSoonWithMessageFunctor : public
	FunctionObjectWithResult<bool> {
public:
	EntryAndNodeDoSoonWithMessageFunctor(FT func, T* target,
		const entry_ref* child, const node_ref* parent,
		const BMessage* message)
		:
		fFunc(func),
		fTarget(target),
		fNode(*parent),
		fEntry(*child)
	{
		fSendMessage = message != NULL;
		if (message != NULL)
			fMessage = *message;
	}

	virtual ~EntryAndNodeDoSoonWithMessageFunctor() {}
	virtual void operator()()
	{
		result = (fTarget->*fFunc)(&fEntry, &fNode,
			fSendMessage ? &fMessage : NULL);
	}

protected:
	FT fFunc;
	T* fTarget;
	node_ref fNode;
	entry_ref fEntry;
	BMessage fMessage;
	bool fSendMessage;
};


bool
TTracker::LaunchAndCloseParentIfOK(const entry_ref* launchThis,
	const node_ref* closeThis, const BMessage* messageToBundle)
{
	BMessage refsReceived(B_REFS_RECEIVED);
	if (messageToBundle != NULL) {
		refsReceived = *messageToBundle;
		refsReceived.what = B_REFS_RECEIVED;
	}
	refsReceived.AddRef("refs", launchThis);
	// synchronous launch, we are already in our own thread
	if (TrackerLaunch(&refsReceived, false) == B_OK) {
		// if launched fine, close parent window in a bit
		fTaskLoop->RunLater(NewMemberFunctionObject(&TTracker::CloseParent,
			this, *closeThis), 1000000);
	}

	return false;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// In a thread of its own: in Tracker's own thread the alert held up
// everything opened after it.
static status_t
ShowBrokenLinkAlert(entry_ref ref)
{
	BAlert* alert = new BAlert("",
		B_TRANSLATE("There was an error resolving the link."),
		B_TRANSLATE_COMMENT("Get info", "Tracker's 'Get info' panel [ALT+I]"),
		B_TRANSLATE("Cancel"), 0, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	if (alert->Go() == 0) {
		BMessage message(kGetInfo);
		message.AddRef("refs", &ref);
		BMessenger(kTrackerSignature).SendMessage(&message);
	}
	return B_OK;
}
// SPDX-SnippetEnd


status_t
TTracker::OpenRef(const entry_ref* ref, const node_ref* nodeToClose,
	const node_ref* nodeToSelect, OpenSelector selector,
	const BMessage* messageToBundle)
{
	Model* model = NULL;
	BEntry entry(ref, true);
	status_t result = entry.InitCheck();

	if (result != B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		LaunchInNewThread("broken link alert", B_NORMAL_PRIORITY,
			&ShowBrokenLinkAlert, *ref);
// SPDX-SnippetEnd
		return result;
	} else
		model = new Model(&entry);

	result = model->InitCheck();
	if (result != B_OK) {
		delete model;
		return result;
	}

	bool openAsContainer = model->IsContainer();

	if (openAsContainer && selector != kOpenWith) {
		// if folder or query has a preferred handler and it's not the
		// Tracker, open it by sending refs to the handling app

		// if we are responding to the final open of OpenWith, just
		// skip this and proceed to opening the container with Tracker
		model->OpenNode();
		BNodeInfo nodeInfo(model->Node());
		char preferredApp[B_MIME_TYPE_LENGTH];
		if (nodeInfo.GetPreferredApp(preferredApp) == B_OK
			&& strcasecmp(preferredApp, kTrackerSignature) != 0) {
			openAsContainer = false;
		}
		model->CloseNode();
	}

	if (openAsContainer || selector == kRunOpenWithWindow) {
		// special case opening plain folders, queries or using open with
		OpenContainerWindow(model, NULL, selector, kRestoreDecor);
			// window adopts model
		if (nodeToClose)
			CloseParentWaitingForChildSoon(ref, nodeToClose);
	} else if (model->IsQueryTemplate()) {
		// query template - open new find window
		(new FindWindow(model->EntryRef()))->Show();

		delete model;
		if (nodeToClose)
			CloseParentWaitingForChildSoon(ref, nodeToClose);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	} else if (selector == kOpen
		&& OpenArchiveAsFolder(model->EntryRef(), model->MimeType())) {
		// A zip opens as a read-only folder (TRACKER-2027.md, 3a), before
		// its preferred program, as a package file does; Open with still
		// lists Expander. A double-click bundles the window it came from
		// ("TrackerViewToken"), which only a program being launched uses.
		delete model;
// SPDX-SnippetEnd
	} else {
		delete model;
		// run Launch in a separate thread and close parent if successful
		if (nodeToClose) {
			Thread::Launch(new EntryAndNodeDoSoonWithMessageFunctor<TTracker,
				bool (TTracker::*)(const entry_ref*, const node_ref*,
				const BMessage*)>(&TTracker::LaunchAndCloseParentIfOK, this,
				ref, nodeToClose, messageToBundle));
		} else {
			BMessage refsReceived(B_REFS_RECEIVED);
			if (messageToBundle) {
				refsReceived = *messageToBundle;
				refsReceived.what = B_REFS_RECEIVED;
			}
			refsReceived.AddRef("refs", ref);
			TrackerLaunch(&refsReceived, true);
		}
	}

	if (nodeToSelect)
		SelectChildInParentSoon(ref, nodeToSelect);

	return B_OK;
}


void
TTracker::RefsReceived(BMessage* message)
{
	OpenSelector selector = kOpen;
	if (message->HasInt32("launchUsingSelector"))
		selector = kRunOpenWithWindow;

	entry_ref handlingApp;
	if (message->FindRef("handler", &handlingApp) == B_OK)
		selector = kOpenWith;

	int32 count;
	uint32 type;
	message->GetInfo("refs", &type, &count);

	switch (selector) {
		case kRunOpenWithWindow:
			OpenContainerWindow(NULL, message, selector);
				// window adopts model
			break;

		case kOpenWith:
		{
			// Open With resulted in passing refs and a handler,
			// open the files with the handling app
			message->RemoveName("handler");

			// have to find out if handling app is the Tracker
			// if it is, just pass it to the active Tracker,
			// no matter which Tracker was chosen to handle the refs
			char signature[B_MIME_TYPE_LENGTH];
			signature[0] = '\0';
			{
				BFile handlingNode(&handlingApp, O_RDONLY);
				BAppFileInfo appInfo(&handlingNode);
				appInfo.GetSignature(signature);
			}

			if (strcasecmp(signature, kTrackerSignature) != 0) {
				// handling app not Tracker, pass entries to the apps
				// RefsReceived
				TrackerLaunch(&handlingApp, message, true);
				break;
			}
		}
		// fall thru, opening refs by the Tracker as if they were
		// double-clicked
		case kOpen:
		{
			// copy over "Poses" messenger so that refs received
			// recipients know where the open came from
			BMessage* bundleThis = NULL;
			BMessage stackBundleThis;
			BMessenger messenger;
			if (message->FindMessenger("TrackerViewToken", &messenger)
					== B_OK) {
				bundleThis = &stackBundleThis;
				bundleThis->AddMessenger("TrackerViewToken", messenger);
			} else {
				// copy over any "be:*" fields -- e.g. /bin/open may include
				// "be:line" and "be:column"
				for (int32 i = 0;; i++) {
					char* name;
					type_code type;
					int32 count;
					status_t error = message->GetInfo(B_ANY_TYPE, i, &name,
						&type, &count);
					if (error != B_OK)
						break;

					if (strncmp(name, "be:", 3) != 0)
						continue;

					for (int32 k = 0; k < count; k++) {
						const void* data;
						ssize_t size;
						if (message->FindData(name, type, k, &data, &size)
								!= B_OK) {
							break;
						}
						if (stackBundleThis.AddData(name, type, data, size)
								!= B_OK) {
							break;
						}
						bundleThis = &stackBundleThis;
					}
				}
			}

			for (int32 index = 0; index < count; index++) {
				entry_ref ref;
				message->FindRef("refs", index, &ref);

				const node_ref* nodeToClose = NULL;
				const node_ref* nodeToSelect = NULL;
				ssize_t numBytes;

				message->FindData("nodeRefsToClose", B_RAW_TYPE, index,
					(const void**)&nodeToClose, &numBytes);
				message->FindData("nodeRefToSelect", B_RAW_TYPE, index,
					(const void**)&nodeToSelect, &numBytes);

				OpenRef(&ref, nodeToClose, nodeToSelect, selector,
					bundleThis);
			}

			break;
		}
	}
}


void
TTracker::ArgvReceived(int32 argc, char** argv)
{
	BMessage* message = CurrentMessage();
	const char* currentWorkingDirectoryPath = NULL;
	entry_ref ref;

	if (message->FindString("cwd", &currentWorkingDirectoryPath) == B_OK) {
		BDirectory workingDirectory(currentWorkingDirectoryPath);
		for (int32 index = 1; index < argc; index++) {
			BEntry entry;
			if (entry.SetTo(&workingDirectory, argv[index]) == B_OK
				&& entry.GetRef(&ref) == B_OK) {
				OpenRef(&ref);
			} else if (get_ref_for_path(argv[index], &ref) == B_OK)
				OpenRef(&ref);
		}
	}
}


void
TTracker::OpenContainerWindow(Model* model, BMessage* originalRefsList,
	OpenSelector openSelector, uint32 openFlags, bool checkAlreadyOpen,
	const BMessage* stateMessage)
{
	AutoLock<WindowList> lock(&fWindowList);
	BContainerWindow* window = NULL;
	const node_ref* modelNodeRef = model->NodeRef();
	if (checkAlreadyOpen && openSelector != kRunOpenWithWindow) {
		// find out if window already open
		window = FindContainerWindow(modelNodeRef);
	}

	bool someWindowActivated = false;

	uint32 workspace = (uint32)(1 << current_workspace());
	int32 windowCount = 0;
	while (window != NULL) {
		if ((window->Workspaces() & workspace) != 0
			&& (!model->IsDesktop() || !TrackerSettings().SingleWindowBrowse())) {
			// We found at least one window that is open and is not Desktop
			// or we're in spatial mode, activate it and make sure we don't
			// jerk the workspaces around.
			window->Activate();
			someWindowActivated = true;
		}
		window = FindContainerWindow(model->NodeRef(), ++windowCount);
	}

	if (someWindowActivated) {
		delete model;
		return;
	}

	// If no window was activated (none in the current workspace),
	// we open a new one.

	if (openSelector == kRunOpenWithWindow) {
		BMessage* refList = NULL;
		if (originalRefsList == NULL) {
			// when passing just a single model, stuff it's entry in a single
			// element list anyway
			ASSERT(model != NULL);
			refList = new BMessage;
			refList->AddRef("refs", model->EntryRef());
			delete model;
			model = NULL;
		} else {
			// clone the message, window adopts it for it's own use
			refList = new BMessage(*originalRefsList);
		}
		window = new OpenWithContainerWindow(refList, &fWindowList);
	} else if (model->IsQuery()) {
		// window will adopt the model
		window = new BQueryContainerWindow(&fWindowList, openFlags);
	} else if (model->IsVirtualDirectory()) {
		// window will adopt the model
		window = new VirtualDirectoryWindow(&fWindowList, openFlags);
	} else {
		// window will adopt the model
		window = new BContainerWindow(&fWindowList, openFlags);
	}

	if (model != NULL && window != NULL && window->LockLooper()) {
		window->CreatePoseView(model);
		if (window->PoseView() == NULL) {
			// Failed initialization.
			window->PostMessage(B_QUIT_REQUESTED);
			window->UnlockLooper();
			return;
		}
		window->UnlockLooper();
	}

	BMessage restoreStateMessage(kRestoreState);

	if (stateMessage != NULL)
		restoreStateMessage.AddMessage("state", stateMessage);

	window->PostMessage(&restoreStateMessage);
}


void
TTracker::EditQueries(const BMessage* message)
{
	bool editOnlyIfTemplate;
	if (message->FindBool("editQueryOnPose", &editOnlyIfTemplate) != B_OK)
		editOnlyIfTemplate = false;

	type_code type;
	int32 count;
	message->GetInfo("refs", &type, &count);
	for (int32 index = 0; index < count; index++) {
		entry_ref ref;
		message->FindRef("refs", index, &ref);
		BEntry entry(&ref, true);
		if (entry.InitCheck() == B_OK && entry.Exists())
			(new FindWindow(&ref, editOnlyIfTemplate))->Show();
	}
}


void
TTracker::OpenInfoWindows(BMessage* message)
{
	type_code type;
	int32 count;
	message->GetInfo("refs", &type, &count);

	for (int32 index = 0; index < count; index++) {
		entry_ref ref;
		message->FindRef("refs", index, &ref);
		BEntry entry;
		if (entry.SetTo(&ref) == B_OK) {
			Model* model = new Model(&entry);
			if (model->InitCheck() != B_OK) {
				delete model;
				continue;
			}

			AutoLock<WindowList> lock(&fWindowList);
			BInfoWindow* wind = FindInfoWindow(model->NodeRef());

			if (wind) {
				wind->Activate();
				delete model;
			} else {
				model->SniffMimeIfNeeded();
				wind = new BInfoWindow(model, index, &fWindowList);
				wind->PostMessage(kRestoreState);
			}
		}
	}
}


BDeskWindow*
TTracker::GetDeskWindow() const
{
	int32 count = fWindowList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BDeskWindow* window = dynamic_cast<BDeskWindow*>(
			fWindowList.ItemAt(index));
		if (window != NULL)
			return window;
	}
	TRESPASS();

	return NULL;
}


void
TTracker::PostMessageToAllContainerWindows(BMessage& message) const
{
	ASSERT(fWindowList.IsLocked());

	int32 count = fWindowList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BContainerWindow* window = dynamic_cast<BContainerWindow*>(
			fWindowList.ItemAt(index));

		if (window != NULL)
			window->PostMessage(&message);
	}
}


BContainerWindow*
TTracker::FindContainerWindow(const node_ref* node, int32 number) const
{
	ASSERT(fWindowList.IsLocked());

	int32 count = fWindowList.CountItems();
	int32 windowsFound = 0;
	for (int32 index = 0; index < count; index++) {
		BContainerWindow* window = dynamic_cast<BContainerWindow*>(
			fWindowList.ItemAt(index));

		if (window != NULL && window->IsShowing(node)
			&& number == windowsFound++) {
			return window;
		}
	}

	return NULL;
}


BContainerWindow*
TTracker::FindContainerWindow(const entry_ref* entry, int32 number) const
{
	ASSERT(fWindowList.IsLocked());

	int32 count = fWindowList.CountItems();

	int32 windowsFound = 0;

	for (int32 index = 0; index < count; index++) {
		BContainerWindow* window = dynamic_cast<BContainerWindow*>
			(fWindowList.ItemAt(index));

		if (window && window->IsShowing(entry) && number == windowsFound++)
			return window;
	}

	return NULL;
}


bool
TTracker::EntryHasWindowOpen(const entry_ref* entry)
{
	AutoLock<WindowList> lock(&fWindowList);
	return FindContainerWindow(entry) != NULL;
}


BContainerWindow*
TTracker::FindParentContainerWindow(const entry_ref* ref) const
{
	BEntry entry(ref);
	BEntry parent;

	if (entry.GetParent(&parent) != B_OK)
		return NULL;

	entry_ref parentRef;
	parent.GetRef(&parentRef);

	ASSERT(fWindowList.IsLocked());

	int32 count = fWindowList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BContainerWindow* window = dynamic_cast<BContainerWindow*>(
			fWindowList.ItemAt(index));
		if (window != NULL && window->IsShowing(&parentRef))
			return window;
	}

	return NULL;
}


BInfoWindow*
TTracker::FindInfoWindow(const node_ref* node) const
{
	ASSERT(fWindowList.IsLocked());

	int32 count = fWindowList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BInfoWindow* window = dynamic_cast<BInfoWindow*>(
			fWindowList.ItemAt(index));
		if (window != NULL && window->IsShowing(node))
			return window;
	}

	return NULL;
}


bool
TTracker::QueryActiveForDevice(dev_t device)
{
	AutoLock<WindowList> lock(&fWindowList);
	int32 count = fWindowList.CountItems();
	for (int32 index = 0; index < count; index++) {
		BQueryContainerWindow* window = dynamic_cast<BQueryContainerWindow*>(
			fWindowList.ItemAt(index));
		if (window != NULL) {
			AutoLock<BWindow> lock(window);
			if (window->ActiveOnDevice(device))
				return true;
		}
	}

	return false;
}


void
TTracker::CloseActiveQueryWindows(dev_t device)
{
	// used when trying to unmount a volume - an active query would prevent
	// that from happening
	bool closed = false;
	AutoLock<WindowList> lock(fWindowList);
	for (int32 index = fWindowList.CountItems(); index >= 0; index--) {
		BQueryContainerWindow* window
			= dynamic_cast<BQueryContainerWindow*>(fWindowList.ItemAt(index));
		if (window != NULL) {
			AutoLock<BWindow> lock(window);
			if (window->ActiveOnDevice(device)) {
				window->PostMessage(B_QUIT_REQUESTED);
				closed = true;
			}
		}
	}

	lock.Unlock();

	if (closed) {
		for (int32 timeout = 30; timeout; timeout--) {
			// wait a bit for windows to fully close
			if (!QueryActiveForDevice(device))
				return;

			snooze(100000);
		}
	}
}


void
TTracker::SaveAllPoseLocations()
{
	int32 numWindows = fWindowList.CountItems();
	for (int32 windowIndex = 0; windowIndex < numWindows; windowIndex++) {
		BContainerWindow* window = dynamic_cast<BContainerWindow*>(
			fWindowList.ItemAt(windowIndex));
		if (window != NULL) {
			AutoLock<BWindow> lock(window);
			BDeskWindow* deskWindow = dynamic_cast<BDeskWindow*>(window);
			if (deskWindow != NULL)
				deskWindow->SaveDesktopPoseLocations();
			else
				window->PoseView()->SavePoseLocations();
		}
	}
}


void
TTracker::CloseWindowAndChildren(const node_ref* node)
{
	BDirectory dir(node);
	if (dir.InitCheck() != B_OK)
		return;

	AutoLock<WindowList> lock(&fWindowList);
	BObjectList<BContainerWindow> closeList;

	// make a list of all windows to be closed
	// count from end to beginning so we can remove items safely
	for (int32 index = fWindowList.CountItems() - 1; index >= 0; index--) {
		BContainerWindow* window = dynamic_cast<BContainerWindow*>(
			fWindowList.ItemAt(index));
		if (window && window->TargetModel()) {
			BEntry wind_entry;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			node_ref windowNode;
			entry_ref windowRef;
			window->PoseView()->GetTarget(&windowNode, &windowRef);
			wind_entry.SetTo(&windowRef);
			const bool inside = windowNode == *node
				|| dir.Contains(&wind_entry);
			if (inside) {
				// ToDo:
				// get rid of the Remove here, BContainerWindow::Quit does it
				fWindowList.RemoveItemAt(index);
				closeList.AddItem(window);
			}
			// SPDX-SnippetEnd
		}
	}

	// now really close the windows
	int32 numItems = closeList.CountItems();
	for (int32 index = 0; index < numItems; index++) {
		BContainerWindow* window = closeList.ItemAt(index);
		window->PostMessage(B_QUIT_REQUESTED);
	}
}


void
TTracker::CloseAllInWorkspace()
{
	AutoLock<WindowList> lock(&fWindowList);

	int32 currentWorkspace = 1 << current_workspace();
	// count from end to beginning so we can remove items safely
	for (int32 index = fWindowList.CountItems() - 1; index >= 0; index--) {
		BWindow* window = fWindowList.ItemAt(index);
		if (window != NULL && (window->Workspaces() & currentWorkspace) != 0) {
			// avoid the desktop
			if (dynamic_cast<BDeskWindow*>(window) == NULL
				&& dynamic_cast<BStatusWindow*>(window) == NULL) {
				window->PostMessage(B_QUIT_REQUESTED);
			}
		}
	}
}


void
TTracker::CloseAllWindows()
{
	// this is a response to the DeskBar sending us a B_QUIT, when it really
	// means to say close all your windows. It might be better to have it
	// send a kCloseAllWindows message and have windowless apps stay running,
	// which is what we will do for the Tracker
	AutoLock<WindowList> lock(&fWindowList);

	int32 count = CountWindows();
	for (int32 index = 0; index < count; index++) {
		BWindow* window = WindowAt(index);
		// avoid the desktop
		if (dynamic_cast<BDeskWindow*>(window) == NULL
			&& dynamic_cast<BStatusWindow*>(window) == NULL) {
			window->PostMessage(B_QUIT_REQUESTED);
		}
	}

	// count from end to beginning so we can remove items safely
	for (int32 index = fWindowList.CountItems() - 1; index >= 0; index--) {
		BWindow* window = fWindowList.ItemAt(index);
		if (dynamic_cast<BDeskWindow*>(window) == NULL
			&& dynamic_cast<BStatusWindow*>(window) == NULL) {
			// ToDo: get rid of the Remove here, BContainerWindow::Quit()
			// does it
			fWindowList.RemoveItemAt(index);
		}
	}
}


void
TTracker::_OpenPreviouslyOpenedWindows(const char* pathFilter)
{
	size_t filterLength = 0;
	if (pathFilter != NULL)
		filterLength = strlen(pathFilter);

	BDirectory deskDir;
	attr_info attrInfo;
	if (FSGetDeskDir(&deskDir) != B_OK
		|| deskDir.GetAttrInfo(kAttrOpenWindows, &attrInfo) != B_OK) {
		return;
	}

	BStackOrHeapArray<char, 512> buffer(attrInfo.size);
	BMessage message;
	if (!buffer.IsValid() || deskDir.ReadAttr(kAttrOpenWindows, B_MESSAGE_TYPE, 0, buffer,
			(size_t)attrInfo.size) != attrInfo.size
		|| message.Unflatten(buffer, attrInfo.size) != B_OK) {
		return;
	}

	node_ref nodeRef;
	deskDir.GetNodeRef(&nodeRef);

	int32 stateMessageCounter = 0;
	const char* path;
	for (int32 i = 0; message.FindString("paths", i, &path) == B_OK; i++) {
		if (strncmp(path, pathFilter, filterLength) != 0)
			continue;

		BEntry entry(path, true);
		if (entry.InitCheck() != B_OK)
			continue;

		int8 flags = 0;
		for (int32 j = 0; message.FindInt8(path, j, &flags) == B_OK; j++) {
			Model* model = new Model(&entry);
			if (model->InitCheck() == B_OK && model->IsContainer()) {
				BMessage state;
				bool restoreStateFromMessage = false;
				if ((flags & kOpenWindowHasState) != 0
					&& message.FindMessage("window state",
						stateMessageCounter++, &state) == B_OK) {
					restoreStateFromMessage = true;
				}

				if (restoreStateFromMessage) {
					OpenContainerWindow(model, 0, kOpen, kRestoreWorkspace
						| (flags & kOpenWindowMinimized ? kIsHidden : 0U)
						| kRestoreDecor, false, &state);
				} else {
					OpenContainerWindow(model, 0, kOpen, kRestoreWorkspace
						| (flags & kOpenWindowMinimized ? kIsHidden : 0U)
						| kRestoreDecor);
				}
			} else
				delete model;
		}
	}

	// open disks window if needed

	if (pathFilter == NULL && TrackerSettings().ShowDisksIcon()
		&& message.HasBool("open_disks_window")) {
		BEntry entry("/");
		Model* model = new Model(&entry);
		if (model->InitCheck() == B_OK)
			OpenContainerWindow(model, 0, kOpen, kRestoreWorkspace);
		else
			delete model;
	}
}


void
TTracker::ReadyToRun()
{
	gStatusWindow = new BStatusWindow();
	InitMimeTypes();
	InstallDefaultTemplates();
	InstallIndices();
	InstallTemporaryBackgroundImages();

	fTrashWatcher->Run();

	fClipboardRefsWatcher = new BClipboardRefsWatcher();
	fClipboardRefsWatcher->Run();

	fTaskLoop = new StandAloneTaskLoop(true);

	// kick off building the mime type list for find panels, etc.
	fMimeTypeList = new MimeTypeList();

	if (!BootedInSafeMode()) {
		// kick of transient query killer
		DeleteTransientQueriesTask::StartUpTransientQueryCleaner();
		// the mount_server will have mounted the previous volumes already.
		_OpenPreviouslyOpenedWindows();
	}
}


MimeTypeList*
TTracker::MimeTypes() const
{
	return fMimeTypeList;
}


void
TTracker::SelectChildInParentSoon(const entry_ref* parent,
	const node_ref* child)
{
	fTaskLoop->RunLater(NewMemberFunctionObjectWithResult
		(&TTracker::SelectChildInParent, this, parent, child),
		100000, 200000, 5000000);
}


void
TTracker::CloseParentWaitingForChildSoon(const entry_ref* child,
	const node_ref* parent)
{
	fTaskLoop->RunLater(NewMemberFunctionObjectWithResult
		(&TTracker::CloseParentWaitingForChild, this, child, parent),
		200000, 100000, 5000000);
}


void
TTracker::SelectPoseAtLocationSoon(node_ref parent, BPoint pointInPose)
{
	fTaskLoop->RunLater(NewMemberFunctionObject
		(&TTracker::SelectPoseAtLocationInParent, this, parent, pointInPose),
		100000);
}


void
TTracker::SelectPoseAtLocationInParent(node_ref parent, BPoint pointInPose)
{
	AutoLock<WindowList> lock(&fWindowList);
	BContainerWindow* parentWindow = FindContainerWindow(&parent);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// This runs with the lock of the task loop held, and a window that
	// starts a task waits for that lock, for example a query's. So a task
	// never waits for a window: when it is busy, the task runs again later.
	if (parentWindow != NULL) {
		if (parentWindow->LockWithTimeout(0) != B_OK) {
			SelectPoseAtLocationSoon(parent, pointInPose);
			return;
		}
		parentWindow->PoseView()->SelectPoseAtLocation(pointInPose);
		parentWindow->Unlock();
	}
// SPDX-SnippetEnd
}


bool
TTracker::CloseParentWaitingForChild(const entry_ref* child,
	const node_ref* parent)
{
	AutoLock<WindowList> lock(&fWindowList);

	BContainerWindow* parentWindow = FindContainerWindow(parent);
	if (parentWindow == NULL) {
		// parent window already closed, give up
		return true;
	}

	// If child is a symbolic link, dereference it, so that
	// FindContainerWindow will succeed.
	BEntry entry(child, true);
	entry_ref resolvedChild;
	if (entry.GetRef(&resolvedChild) != B_OK)
		resolvedChild = *child;

	BContainerWindow* window = FindContainerWindow(&resolvedChild);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// not a wait, see SelectPoseAtLocationInParent()
	if (window != NULL && window->LockWithTimeout(0) == B_OK) {
		bool hidden = window->IsHidden();
		window->Unlock();
		if (!hidden)
			return CloseParentWindowCommon(parentWindow);
	}
// SPDX-SnippetEnd

	return false;
}


void
TTracker::CloseParent(node_ref parent)
{
	AutoLock<WindowList> lock(&fWindowList);
	if (!lock)
		return;

	CloseParentWindowCommon(FindContainerWindow(&parent));
}


void
TTracker::ShowSettingsWindow()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// the Settings page Tracker; TrackerSettingsWindow stays in the
	// library but is no longer opened
	open_tracker_settings(NULL);
// SPDX-SnippetEnd
}


bool
TTracker::CloseParentWindowCommon(BContainerWindow* window)
{
	ASSERT(fWindowList.IsLocked());

	if (dynamic_cast<BDeskWindow*>(window) != NULL) {
		// don't close the desktop
		return false;
	}

	window->PostMessage(B_QUIT_REQUESTED);
	return true;
}


bool
TTracker::SelectChildInParent(const entry_ref* parent, const node_ref* child)
{
	AutoLock<WindowList> lock(&fWindowList);

	BContainerWindow* window = FindContainerWindow(parent);
	if (window == NULL) {
		// parent window already closed, give up
		return false;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// not a wait, see SelectPoseAtLocationInParent()
	if (window->LockWithTimeout(0) != B_OK)
		return false;

	BPoseView* view = window->PoseView();
	int32 index;
	BPose* pose = view->FindPose(child, &index);
	if (pose != NULL)
		view->SelectPose(pose, index);
	window->Unlock();

	return pose != NULL;
// SPDX-SnippetEnd
}


status_t
TTracker::NeedMoreNodeMonitors()
{
	fNodeMonitorCount += kNodeMonitorBumpValue;
	PRINT(("bumping nodeMonitorCount to %" B_PRId32 "\n", fNodeMonitorCount));

	struct rlimit rl;
	rl.rlim_cur = fNodeMonitorCount;
	rl.rlim_max = RLIM_SAVED_MAX;
	if (setrlimit(RLIMIT_NOVMON, &rl) < 0) {
		fNodeMonitorCount -= kNodeMonitorBumpValue;
		return errno;
	}

	return B_OK;
}


status_t
TTracker::WatchNode(const node_ref* node, uint32 flags, BMessenger target)
{
	status_t result = watch_node(node, flags, target);
	if (result == B_OK || result != B_NO_MEMORY) {
		// need to make sure this uses the same error value as
		// the node monitor code
		return result;
	}

	PRINT(("failed to start monitoring, trying to allocate more "
		"node monitors\n"));

	TTracker* tracker = dynamic_cast<TTracker*>(be_app);
	if (tracker == NULL) {
		// we are the file panel only, just fail
		return result;
	}

	result = tracker->NeedMoreNodeMonitors();

	if (result != B_OK) {
		PRINT(("failed to allocate more node monitors, %s\n",
			strerror(result)));
		return result;
	}

	// try again, this time with more node monitors
	return watch_node(node, flags, target);
}


BMessenger
TTracker::MountServer() const
{
	return BMessenger(kMountServerSignature);
}


bool
TTracker::TrashFull() const
{
	return fTrashWatcher->CheckTrashDirs();
}


bool
TTracker::IsTrashNode(const node_ref* node) const
{
	return fTrashWatcher->IsTrashNode(node);
}

bool
TTracker::InTrashNode(const entry_ref* ref) const
{
	return FSInTrashDir(ref);
}
