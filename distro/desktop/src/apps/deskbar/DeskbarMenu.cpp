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

Tracker(TM), Be(R), BeOS(R), and BeIA(TM) are trademarks or registered
trademarks of Be Incorporated in the United States and other countries. Other
brand product names are registered trademarks or trademarks of their respective
holders.
All rights reserved.
*/

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



#include "DeskbarMenu.h"

#include <Debug.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Dragger.h>
#include <Locale.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
#include <pwd.h>
#include <unistd.h>
// SPDX-SnippetEnd
#include <Menu.h>
#include <MenuItem.h>
#include <Roster.h>

#include "BarApp.h"
#include "BarView.h"
#include "DeskbarUtils.h"
#include "IconMenuItem.h"
#include "MountMenu.h"
#include "RecentItems.h"
#include "StatusView.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "DeskbarStyle.h"
#include "IconColumnMenuItem.h"
#include "InstallerItems.h"
#include <WindowEffects.h>
#include <ControlLook.h>
// SPDX-SnippetEnd

#include "tracker_private.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DeskbarMenu"

#define ROSTER_SIG "application/x-vnd.Be-ROST"

#ifdef MOUNT_MENU_IN_DESKBAR
class DeskbarMountMenu : public BPrivate::MountMenu {
public:
	DeskbarMountMenu(const char* name);
	virtual bool AddDynamicItem(add_state s);
};
#endif	// MOUNT_MENU_IN_DESKBAR

//#define SHOW_RECENT_FIND_ITEMS

namespace BPrivate {
	BMenu* TrackerBuildRecentFindItemsMenu(const char*);
}

using namespace BPrivate;


//	#pragma mark - TDeskbarMenu


TDeskbarMenu::TDeskbarMenu(TBarView* barView)
	:
	BNavMenu("DeskbarMenu", B_REFS_RECEIVED, DefaultTarget()),
	fAddState(kStart),
	fBarView(barView)
{
}


void
TDeskbarMenu::AttachedToWindow()
{
	if (fBarView != NULL && fBarView->LockLooper()) {
		if (fBarView->Dragging()) {
			SetTypesList(fBarView->CachedTypesList());
			SetTarget(BMessenger(fBarView));
			SetTrackingHookDeep(this, fBarView->MenuTrackingHook,
				fBarView->GetTrackingHookData());
			fBarView->DragStart();
		} else {
			SetTypesList(NULL);
			SetTarget(DefaultTarget());
			SetTrackingHookDeep(this, NULL, NULL);
		}

		fBarView->UnlockLooper();
	}

	BNavMenu::AttachedToWindow();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Default (R5): a glass panel with the corners of Deskbar
	if (R5Deskbar::Modern() && Window() != NULL) {
		using namespace BAppearanceKit;
		rgb_color surface = R5Deskbar::SurfaceColor();
		bool glass = R5Deskbar::Glass();
		// with the R5 menu style (the R5 Modern controls) its submenus are
		// opaque in the menu colour: the Deskbar menu is too, so the two
		// match (external review A6)
		float menuInset = 1, top = 1, right = 1, bottom = 1;
		be_control_look->GetBackgroundInsets(BControlLook::B_MENU_BACKGROUND,
			0, menuInset, top, right, bottom);
		if (menuInset > 1) {
			surface = ui_color(B_MENU_BACKGROUND_COLOR);
			glass = false;
		}
		SetViewColor(surface);
		SetLowColor(surface);
		set_view_glass(this, glass);
		if (Parent() != NULL) {
			Parent()->SetViewColor(surface);
			set_view_glass(Parent(), glass);
		}
		R5Deskbar::StyleMenuWindow(Window());
	} else if (Window() != NULL) {
		// Classic: the menu window is the bar's, shared with its other
		// menus; it loses what Default (R5) gave it (review 2)
		if (R5Deskbar::UnstyleMenuWindow(Window())) {
			BAppearanceKit::set_view_glass(this, false);
			SetViewUIColor(B_MENU_BACKGROUND_COLOR);
			SetLowUIColor(B_MENU_BACKGROUND_COLOR);
			if (Parent() != NULL) {
				BAppearanceKit::set_view_glass(Parent(), false);
				Parent()->SetViewUIColor(B_MENU_BACKGROUND_COLOR);
			}
		}
	}
// SPDX-SnippetEnd
}


void
TDeskbarMenu::DetachedFromWindow()
{
	if (fBarView != NULL) {
		BLooper* looper = fBarView->Looper();
		if (looper != NULL && looper->Lock()) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			fBarView->DragStop(true);
// SPDX-SnippetEnd
			looper->Unlock();
		}
	}

	// don't call BNavMenu::DetachedFromWindow
	// it sets the TypesList to NULL
	BMenu::DetachedFromWindow();
}


bool
TDeskbarMenu::StartBuildingItemList()
{
	RemoveItems(0, CountItems(), true);
	fAddState = kStart;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The installer's pebble menu has its three items only, no folder.
	if (R5Deskbar::InstallerMode())
		return true;
// SPDX-SnippetEnd
	return BNavMenu::StartBuildingItemList();
}


void
TDeskbarMenu::DoneBuildingItemList()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (R5Deskbar::InstallerMode()) {
		// BNavMenu did not start: it has no item list
		return;
	}
// SPDX-SnippetEnd
	if (fItemList->CountItems() <= 0) {
		BMenuItem* item
			= new BMenuItem(B_TRANSLATE("<Deskbar folder is empty>"), 0);
		item->SetEnabled(false);
		AddItem(item);
	} else
		BNavMenu::DoneBuildingItemList();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// one icon column for the whole menu: the plain items get the column
	// of the folders, so every label starts at the same x (variant A)
	TIconColumnMenuItem::AlignPlainItems(this,
		TIconColumnMenuItem::ModelColumn());
// SPDX-SnippetEnd
}


bool
TDeskbarMenu::AddNextItem()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Answers 15 and 17: "Try R5 without installing", Terminal and
	// DriveSetup, gray while the disk is written (InstallerItems.cpp).
	if (R5Deskbar::InstallerMode()) {
		if (fAddState == kStart)
			R5Deskbar::AddInstallerMenuItems(this);
		fAddState = kDone;
		return false;
	}
// SPDX-SnippetEnd
	if (fAddState == kStart)
		return AddStandardDeskbarMenuItems();

	TrackingHookData* data = fBarView->GetTrackingHookData();
	if (fAddState == kAddingRecents) {
		static const char* recentTitle[] = {
			B_TRANSLATE_MARK("Recent documents"),
			B_TRANSLATE_MARK("Recent folders"),
			B_TRANSLATE_MARK("Recent applications")};
		const int recentType[] = {kRecentDocuments, kRecentFolders,
			kRecentApplications};
		const int recentTypes = 3;
		TRecentsMenu* recentItem[recentTypes];

		bool enabled = false;

		for (int i = 0; i < recentTypes; i++) {
			recentItem[i]
				= new TRecentsMenu(B_TRANSLATE_NOCOLLECT(recentTitle[i]),
					fBarView, recentType[i]);

			if (recentItem[i])
				enabled |= recentItem[i]->RecentsEnabled();
		}
		if (enabled) {
			AddSeparatorItem();

			for (int i = 0; i < recentTypes; i++) {
				if (!recentItem[i])
					continue;

				if (recentItem[i]->RecentsEnabled()) {
					recentItem[i]->SetTypesList(TypesList());
					recentItem[i]->SetTarget(Target());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
					AddItem(new TIconColumnMenuItem(recentItem[i], NULL,
						TIconColumnMenuItem::ModelColumn()));
// SPDX-SnippetEnd

					if (data && fBarView && fBarView->Dragging()) {
						recentItem[i]->InitTrackingHook(data->fTrackingHook,
							&data->fTarget, data->fDragMessage);
					}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				} else {
					delete recentItem[i];
// SPDX-SnippetEnd
				}
			}
		} else {
			for (int i = 0; i < recentTypes; i++)
				delete recentItem[i];
		}

		AddSeparatorItem();
		fAddState = kAddingDeskbarMenu;
		return true;
	}

	if (fAddState == kAddingDeskbarMenu) {
		// keep reentering and adding items
		// until this returns false
		bool done = BNavMenu::AddNextItem();
		BMenuItem* item = ItemAt(CountItems() - 1);
		if (item) {
			BNavMenu* menu = dynamic_cast<BNavMenu*>(item->Menu());
			if (menu) {
				if (data && fBarView->Dragging()) {
					menu->InitTrackingHook(data->fTrackingHook,
						&data->fTarget, data->fDragMessage);
				} else
					menu->InitTrackingHook(0, NULL, NULL);
			}
		}

		if (!done)
			fAddState = kDone;
		return done;
	}

	return false;
}


bool
TDeskbarMenu::AddStandardDeskbarMenuItems()
{
	bool dragging = false;
	if (fBarView)
		dragging = fBarView->Dragging();

	BMenuItem* item;

// One of them is used if HAIKU_DISTRO_COMPATIBILITY_OFFICIAL, and the other if
// not. However, we want both of them to end up in the catalog, so we have to
// make them visible to collectcatkeys in either case.
B_TRANSLATE_MARK_VOID("About Haiku")
B_TRANSLATE_MARK_VOID("About this system")
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
B_TRANSLATE_MARK_VOID("About R5")
// SPDX-SnippetEnd

	item = new BMenuItem(
#ifdef HAIKU_DISTRO_COMPATIBILITY_OFFICIAL
	B_TRANSLATE_NOCOLLECT("About Haiku")
#else
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	B_TRANSLATE_NOCOLLECT("About R5")
// SPDX-SnippetEnd
#endif
		, new BMessage(kShowSplash));
	item->SetEnabled(!dragging);
	AddItem(item);

	static const char* kFindMenuItemStr
		= B_TRANSLATE_MARK("Find" B_UTF8_ELLIPSIS);

#ifdef SHOW_RECENT_FIND_ITEMS
	item = new BMenuItem(
		TrackerBuildRecentFindItemsMenu(kFindMenuItemStr),
		new BMessage(kFindButton));
#else
	item = new BMenuItem(B_TRANSLATE_NOCOLLECT(kFindMenuItemStr),
		new BMessage(kFindButton));
#endif
	item->SetEnabled(!dragging);
	AddItem(item);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	item = new BMenuItem(B_TRANSLATE("Show replicants handle"),
// SPDX-SnippetEnd
		new BMessage(kToggleDraggers));
	item->SetEnabled(!dragging);
	item->SetMarked(BDragger::AreDraggersDrawn());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	AddItem(item);

	item = new BMenuItem(B_TRANSLATE("Show desktop"),
		new BMessage(kShowDesktop));
	item->SetEnabled(!dragging);
// SPDX-SnippetEnd
	AddItem(item);

	static const char* kMountMenuStr = B_TRANSLATE_MARK("Mount");

#ifdef MOUNT_MENU_IN_DESKBAR
	DeskbarMountMenu* mountMenu = new DeskbarMountMenu(
		B_TRANSLATE_NOCOLLECT(kMountMenuStr));
	mountMenu->SetEnabled(!dragging);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	AddItem(new TIconColumnMenuItem(mountMenu, NULL,
		TIconColumnMenuItem::ModelColumn()));
// SPDX-SnippetEnd
#endif

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The Settings application, with the R5 wave pebble (issue #4615).
	{
		BRect iconRect(BPoint(0, 0),
			be_control_look->ComposeIconSize(B_MINI_ICON));
		const BBitmap* pebble = R5Deskbar::Pebble(iconRect.Width() + 1);
		item = new TIconColumnMenuItem(B_TRANSLATE("Settings"),
			new BMessage(kOpenSettings), TIconColumnMenuItem::ModelColumn(),
			pebble);
		item->SetEnabled(!dragging);
		item->SetTarget(be_app);
		AddItem(item);
	}
// SPDX-SnippetEnd

	BString menuLabel(B_TRANSLATE("%appname% preferences" B_UTF8_ELLIPSIS));
	menuLabel.ReplaceFirst("%appname%", B_TRANSLATE_SYSTEM_NAME("Deskbar"));
	item = new BMenuItem(menuLabel, new BMessage(kConfigShow));
	item->SetTarget(be_app);
	AddItem(item);

	AddSeparatorItem();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Copy the name now: the getpwent() loop below reuses the static buffer
	// of getpwuid(), which made the item read "Log out <last account>".
	BString sessionName;
	if (struct passwd* sessionUser = getpwuid(getuid())) {
		if (sessionUser->pw_name != NULL)
			sessionName = sessionUser->pw_name;
	}
	bool isGuest = r5_admin_is_system_guest(getuid());

	if (isGuest) {
		item = new BMenuItem(B_TRANSLATE("Shared folder"),
			new BMessage(kOpenSharedFolder));
		item->SetEnabled(!dragging);
		item->SetTarget(be_app);
		AddItem(item);

		item = new BMenuItem(
			B_TRANSLATE("Log out Guest and delete files" B_UTF8_ELLIPSIS),
			new BMessage(kLogoutSession));
		item->SetEnabled(!dragging);
		item->SetTarget(be_app);
		AddItem(item);
	} else {
		item = new BMenuItem(B_TRANSLATE("Lock screen"),
			new BMessage(kLockSession));
		item->SetEnabled(!dragging);
		item->SetTarget(be_app);
		AddItem(item);

		// Fast user switching: show "Switch user…" only when more than one
		// listed account exists (matching count_listed_accounts(), not in the
		// guest menu above).
		int32 accountCount = 0;
		setpwent();
		while (struct passwd* pw = getpwent()) {
			if (pw->pw_name == NULL || pw->pw_name[0] == '\0')
				continue;
			if (strcmp(pw->pw_name, "sshd") == 0
				|| strcmp(pw->pw_name, "nobody") == 0
				|| strcmp(pw->pw_name, "ftp") == 0
				|| strcmp(pw->pw_name, "root") == 0
				|| strcmp(pw->pw_name, "guest") == 0) {
				continue;
			}
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Home layout (owner, 9 Dec 2026): a person lives in
			// /boot/home/users/<name>; /boot/home is the administrator of a
			// disk from before, until its first sign-in moves it. The same
			// rule as is_listed_account() in Login.
			if (pw->pw_dir == NULL
				|| (strcmp(pw->pw_dir, "/boot/home") != 0
					&& strncmp(pw->pw_dir, "/boot/home/users/", 17) != 0)) {
				continue;
			}
			// SPDX-SnippetEnd
			if (pw->pw_shell != NULL
				&& (strcmp(pw->pw_shell, "false") == 0
					|| strcmp(pw->pw_shell, "/bin/false") == 0
					|| strcmp(pw->pw_shell, "/sbin/nologin") == 0)) {
				continue;
			}
			if (pw->pw_passwd != NULL && pw->pw_passwd[0] == '!')
				continue;
			accountCount++;
		}
		endpwent();
		struct stat guestSt;
		if (lstat("/boot/system/settings/r5-guest-enabled", &guestSt) == 0
			&& S_ISREG(guestSt.st_mode) && guestSt.st_uid == 0
			&& (guestSt.st_mode & (S_IWGRP | S_IWOTH)) == 0) {
			FILE* gf = fopen("/boot/system/settings/r5-guest-enabled", "r");
			if (gf != NULL) {
				char gbuf[8];
				if (fgets(gbuf, sizeof(gbuf), gf) != NULL && gbuf[0] == '1')
					accountCount++;
				fclose(gf);
			}
		}
		if (accountCount > 1) {
			item = new BMenuItem(B_TRANSLATE("Switch user" B_UTF8_ELLIPSIS),
				new BMessage(kSwitchUserSession));
			item->SetEnabled(!dragging);
			item->SetTarget(be_app);
			AddItem(item);
		}

		BString logoutLabel(B_TRANSLATE("Log out"));
		if (!sessionName.IsEmpty())
			logoutLabel << ' ' << sessionName;
		item = new BMenuItem(logoutLabel.String(),
			new BMessage(kLogoutSession));
		item->SetEnabled(!dragging);
		item->SetTarget(be_app);
		AddItem(item);
	}

	// Same words as the shutdown question (Haiku #18667).
	BMenu* shutdownMenu = new BMenu(B_TRANSLATE("Shut down" B_UTF8_ELLIPSIS));

	item = new BMenuItem(B_TRANSLATE("Shut down"),
// SPDX-SnippetEnd
		new BMessage(kShutdownSystem));
	item->SetEnabled(!dragging);
	shutdownMenu->AddItem(item);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	item = new BMenuItem(B_TRANSLATE("Restart"),
// SPDX-SnippetEnd
		new BMessage(kRebootSystem));
	item->SetEnabled(!dragging);
	shutdownMenu->AddItem(item);

	B_TRANSLATE_MARK_VOID("Suspend");

#ifdef APM_SUPPORT
	if (_kapm_control_(APM_CHECK_ENABLED) == B_OK) {
		item = new BMenuItem(B_TRANSLATE_NOCOLLECT("Suspend"),
			new BMessage(kSuspendSystem));
		item->SetEnabled(!dragging);
		shutdownMenu->AddItem(item);
	}
#endif

	shutdownMenu->SetTargetForItems(be_app);

	BMessage* message = new BMessage(kShutdownSystem);
	message->AddBool("confirm", true);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	AddItem(new TIconColumnMenuItem(shutdownMenu, message,
		TIconColumnMenuItem::ModelColumn()));
// SPDX-SnippetEnd

	fAddState = kAddingRecents;

	return true;
}


void
TDeskbarMenu::ClearMenuBuildingState()
{
	fAddState = kDone;
	fMenuBuilt = false;
		// force the menu to get rebuilt each time
	BNavMenu::ClearMenuBuildingState();
}


void
TDeskbarMenu::ResetTargets()
{
	// This method does not recurse into submenus
	// and does not affect menu items in submenus.
	// (e.g. "Restart System" and "Power Off")

	BNavMenu::ResetTargets();

	// if we are dragging, set the target to whatever was set
	// else set it to the default (Tracker)
	if (!fBarView->Dragging())
		SetTarget(DefaultTarget());

	// now set the target for the menuitems to the currently
	// set target, which may or may not be tracker
	SetTargetForItems(Target());

	for (int32 i = 0; ; i++) {
		BMenuItem* item = ItemAt(i);
		if (item == NULL)
			break;

		if (item->Message()) {
			switch (item->Message()->what) {
				case kFindButton:
					item->SetTarget(BMessenger(kTrackerSignature));
					break;

				case kShowSplash:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				case kShowDesktop:
// SPDX-SnippetEnd
				case kToggleDraggers:
				case kConfigShow:
				case kConfigQuit:
				case kAlwaysTop:
				case kExpandNewTeams:
				case kHideLabels:
				case kResizeTeamIcons:
				case kSortRunningApps:
				case kTrackerFirst:
				case kRebootSystem:
				case kSuspendSystem:
				case kShutdownSystem:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				case kLogoutSession:
				case kLockSession:
				case kSwitchUserSession:
				case kOpenSharedFolder:
				case kOpenSettings:
				case R5Deskbar::kMsgInstallerTryR5:
				case R5Deskbar::kMsgInstallerTerminal:
				case R5Deskbar::kMsgInstallerDriveSetup:
// SPDX-SnippetEnd
				case kRealignReplicants:
				case kShowHideTime:
				case kShowSeconds:
				case kShowDayOfWeek:
				case kShowTimeZone:
				case kGetClockSettings:
					item->SetTarget(be_app);
					break;
			}
		}
	}
}


BPoint
TDeskbarMenu::ScreenLocation()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (R5Deskbar::Modern())
		return _ModernLocation();
// SPDX-SnippetEnd

	bool vertical = fBarView->Vertical();
	int32 expando = fBarView->ExpandoState();
	bool left = fBarView->Left();
	BPoint point;

	BRect rect = Supermenu()->Bounds();
	Supermenu()->ConvertToScreen(&rect);

	if (vertical && expando && left) {
		PRINT(("Left\n"));
		point = rect.RightTop() + BPoint(0, 3);
	} else if (vertical && expando && !left) {
		PRINT(("Right\n"));
		point = rect.LeftTop() - BPoint(Bounds().Width(), 0) + BPoint(0, 3);
	} else
		point = BMenu::ScreenLocation();

	return point;
}


/*static*/
BMessenger
TDeskbarMenu::DefaultTarget()
{
	// if Tracker is not available we target the BarApp
	BMessenger target(kTrackerSignature);
	if (target.IsValid())
		return target;

	return BMessenger(be_app);
}


//	#pragma mark -


TRecentsMenu::TRecentsMenu(const char* name, TBarView* bar, int32 which,
		const char* signature, entry_ref* appRef)
	: BNavMenu(name, B_REFS_RECEIVED, TDeskbarMenu::DefaultTarget()),
	fWhich(which),
	fAppRef(NULL),
	fSignature(NULL),
	fRecentsCount(0),
	fRecentsEnabled(false),
	fItemIndex(0),
	fBarView(bar)
{
	TBarApp* app = dynamic_cast<TBarApp*>(be_app);
	if (app == NULL)
		return;

	switch (which) {
		case kRecentDocuments:
			fRecentsCount = app->Settings()->recentDocsCount;
			fRecentsEnabled = app->Settings()->recentDocsEnabled;
			break;
		case kRecentApplications:
			fRecentsCount = app->Settings()->recentAppsCount;
			fRecentsEnabled = app->Settings()->recentAppsEnabled;
			break;
		case kRecentAppDocuments:
			fRecentsCount = app->Settings()->recentDocsCount;
			fRecentsEnabled = app->Settings()->recentDocsEnabled;
			if (signature != NULL)
				fSignature = strdup(signature);
			if (appRef != NULL)
				fAppRef = new entry_ref(*appRef);
			break;
		case kRecentFolders:
			fRecentsCount = app->Settings()->recentFoldersCount;
			fRecentsEnabled = app->Settings()->recentFoldersEnabled;
			break;
	}
}


TRecentsMenu::~TRecentsMenu()
{
	delete fAppRef;
	free(fSignature);
}


void
TRecentsMenu::DetachedFromWindow()
{
	// BNavMenu::DetachedFromWindow sets the TypesList to NULL
	BMenu::DetachedFromWindow();
}


bool
TRecentsMenu::StartBuildingItemList()
{
	RemoveItems(0, CountItems(), true);

	// !! note: don't call inherited from here
	// the navref is not set for this menu
	// but it still needs to be a draggable navmenu
	// simply return true so that AddNextItem is called
	//
	// return BNavMenu::StartBuildingItemList();
	return true;
}


bool
TRecentsMenu::AddNextItem()
{
	if (fRecentsCount > 0 && fRecentsEnabled && AddRecents(fRecentsCount))
		return true;

	fItemIndex = 0;
	return false;
}


bool
TRecentsMenu::AddRecents(int32 count)
{
	if (fItemIndex == 0) {
		fRecentList.MakeEmpty();
		BRoster roster;

		switch (fWhich) {
			case kRecentDocuments:
				roster.GetRecentDocuments(&fRecentList, count);
				break;
			case kRecentApplications:
				roster.GetRecentApps(&fRecentList, count);
				break;
			case kRecentAppDocuments:
				roster.GetRecentDocuments(&fRecentList, count, NULL,
					fSignature);
				break;
			case kRecentFolders:
				roster.GetRecentFolders(&fRecentList, count);
				break;
			default:
				return false;
		}
	}

	for (;;) {
		entry_ref ref;
		if (fRecentList.FindRef("refs", fItemIndex++, &ref) != B_OK)
			break;

		if (ref.name && strlen(ref.name) > 0) {
			Model model(&ref, true);

			if (fWhich != kRecentApplications) {
				BMessage* message = new BMessage(B_REFS_RECEIVED);
				if (fWhich == kRecentAppDocuments) {
					// add application as handler
					message->AddRef("handler", fAppRef);
				}

				ModelMenuItem* item = BNavMenu::NewModelItem(&model,
					message, Target(), false, NULL, TypesList());

				if (item)
					AddItem(item);
			} else {
				// The application items expand to a list of recent documents
				// for that application - so they must be handled extra
				BFile file(&ref, B_READ_ONLY);
				char signature[B_MIME_TYPE_LENGTH];

				BAppFileInfo appInfo(&file);
				if (appInfo.InitCheck() != B_OK
					|| appInfo.GetSignature(signature) != B_OK)
					continue;

				ModelMenuItem* item = NULL;
				BMessage doc;
				be_roster->GetRecentDocuments(&doc, 1, NULL, signature);
					// ToDo: check if the documents do exist at all to
					//		avoid the creation of the submenu.

				if (doc.CountNames(B_REF_TYPE) > 0) {
					// create recents menu that will contain the recent docs of
					// this app
					TRecentsMenu* docs = new TRecentsMenu(model.Name(),
						fBarView, kRecentAppDocuments, signature, &ref);
					docs->SetTypesList(TypesList());
					docs->SetTarget(Target());

					item = new ModelMenuItem(&model, docs);
				} else
					item = new ModelMenuItem(&model, model.Name(), NULL);

				if (item) {
					// add refs-message so that the recent app can be launched
					BMessage* msg = new BMessage(B_REFS_RECEIVED);
					msg->AddRef("refs", &ref);
					item->SetMessage(msg);
					item->SetTarget(Target());

					AddItem(item);
				}
			}

			// return true so that we know to reenter this list
			return true;
		}
	}

	// return false if we are done with this list
	return false;
}


void
TRecentsMenu::DoneBuildingItemList()
{
	// !! note: don't call inherited here
	// the object list is not built
	// and this list does not need to be sorted
	// BNavMenu::DoneBuildingItemList();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (CountItems() == 0) {
		// An empty menu kept a huge frame and ran off the screen (Haiku #7328).
		BMenuItem* empty = new BMenuItem(B_TRANSLATE("(empty)"), NULL);
		empty->SetEnabled(false);
		AddItem(empty);
	}

// SPDX-SnippetEnd
	if (CountItems() > 0)
		SetTargetForItems(Target());
}


void
TRecentsMenu::ClearMenuBuildingState()
{
	fMenuBuilt = false;
	BNavMenu::ClearMenuBuildingState();
}


void
TRecentsMenu::ResetTargets()
{
	BNavMenu::ResetTargets();

	// if we are dragging, set the target to whatever was set
	// else set it to the default (Tracker)
	if (!fBarView->Dragging())
		SetTarget(TDeskbarMenu::DefaultTarget());

	// now set the target for the menuitems to the currently
	// set target, which may or may not be tracker
	SetTargetForItems(Target());
}


//	#pragma mark - DeskbarMountMenu


#ifdef MOUNT_MENU_IN_DESKBAR
DeskbarMountMenu::DeskbarMountMenu(const char* name)
	: BPrivate::MountMenu(name)
{
}


bool
DeskbarMountMenu::AddDynamicItem(add_state s)
{
	BPrivate::MountMenu::AddDynamicItem(s);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// the volumes are IconMenuItems: Mount all and Settings line up with
	// their labels
	TIconColumnMenuItem::AlignPlainItems(this,
		TIconColumnMenuItem::IconColumn());
// SPDX-SnippetEnd

	SetTargetForItems(BMessenger(kTrackerSignature));

	return false;
}
#endif	// MOUNT_MENU_IN_DESKBAR
