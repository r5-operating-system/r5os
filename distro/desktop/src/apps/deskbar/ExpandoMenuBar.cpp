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



#include "ExpandoMenuBar.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "DeskbarStyle.h"
// SPDX-SnippetEnd

#include <strings.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <syslog.h>

#include <driver_settings.h>
// SPDX-SnippetEnd

#include <map>

#include <Autolock.h>
#include <Bitmap.h>
#include <Collator.h>
#include <ControlLook.h>
#include <Debug.h>
#include <MenuPrivate.h>
#include <MessengerPrivate.h>
#include <NodeInfo.h>
#include <Roster.h>
#include <Screen.h>
#include <Thread.h>
#include <Window.h>

#include "icons.h"

#include "BarApp.h"
#include "BarMenuBar.h"
#include "BarView.h"
#include "BarWindow.h"
#include "DeskbarMenu.h"
#include "DeskbarUtils.h"
#include "InlineScrollView.h"
#include "ResourceSet.h"
#include "ShowHideMenuItem.h"
#include "StatusView.h"
#include "TeamMenu.h"
#include "TeamMenuItem.h"
#include "WindowMenu.h"
#include "WindowMenuItem.h"


bool TExpandoMenuBar::sDoMonitor = false;
thread_id TExpandoMenuBar::sMonThread = B_ERROR;
BLocker TExpandoMenuBar::sMonLocker("expando monitor");

typedef std::map<BString, TTeamMenuItem*> TeamMenuItemMap;


//	#pragma mark - TExpandoMenuBar


TExpandoMenuBar::TExpandoMenuBar(menu_layout layout, TBarView* barView)
	:
	BMenuBar(BRect(0, 0, 0, 0), "ExpandoMenuBar", B_FOLLOW_NONE, layout),
	fBarView(barView),
	fOverflow(false),
	fUnderflow(false),
	fFirstBuild(true),
	fPreviousDragTargetItem(NULL),
	fLastMousedOverItem(NULL),
	fLastClickedItem(NULL),
	fLastClickTime(0)
{
	SetItemMargins(0.0f, 0.0f, 0.0f, 0.0f);
	SetFont(be_plain_font);
}


void
TExpandoMenuBar::AllAttached()
{
	BMenuBar::AllAttached();

	SizeWindow(0);
}


void
TExpandoMenuBar::AttachedToWindow()
{
	BMenuBar::AttachedToWindow();

	fTeamList.MakeEmpty();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// also Default (R5) Horizontal (its window count)
	if (R5Deskbar::WatchWindows(Vertical()))
		StartMonitoringWindows();
// SPDX-SnippetEnd

}


void
TExpandoMenuBar::DetachedFromWindow()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	StopMonitoringWindows();

	BMenuBar::DetachedFromWindow();
// SPDX-SnippetEnd

	BMessenger self(this);
	BMessage message(kUnsubscribe);
	message.AddMessenger("messenger", self);
	be_app->PostMessage(&message);

	RemoveItems(0, CountItems(), true);
}


void
TExpandoMenuBar::MessageReceived(BMessage* message)
{
	int32 index;
	TTeamMenuItem* item;

	switch (message->what) {
		case B_SOME_APP_LAUNCHED:
		{
			BList* teams = NULL;
			message->FindPointer("teams", (void**)&teams);

			BBitmap* icon = NULL;
			message->FindPointer("icon", (void**)&icon);

			const char* signature = NULL;
			message->FindString("sig", &signature);

			uint32 flags = 0;
			message->FindInt32("flags", ((int32*) &flags));

			const char* name = NULL;
			message->FindString("name", &name);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// BuildItems() may have read the list with this application in it
			// while this message was waiting.
			if (teams == NULL || _HasTeamOf(*teams)) {
				delete teams;
				delete icon;
				break;
			}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			AddTeam(teams, icon, const_cast<char*>(name), strdup(signature));
// SPDX-SnippetEnd
			break;
		}

		case B_MOUSE_WHEEL_CHANGED:
		{
			float deltaY = 0;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// a finger on a touch screen says how far it moved
			if (message->FindFloat("be:wheel_pixel_delta_y", &deltaY)
					== B_OK) {
				TInlineScrollView* scroller
					= dynamic_cast<TInlineScrollView*>(Parent());
				if (scroller != NULL && scroller->HasScrollers()
					&& deltaY != 0)
					scroller->ScrollBy(deltaY);
				return;
			}
			// SPDX-SnippetEnd
			message->FindFloat("be:wheel_delta_y", &deltaY);
			if (deltaY == 0)
				return;

			TInlineScrollView* scrollView
				= dynamic_cast<TInlineScrollView*>(Parent());
			if (scrollView == NULL || !scrollView->HasScrollers())
				return;

			float largeStep;
			float smallStep;
			scrollView->GetSteps(&smallStep, &largeStep);

			// pressing the option/command/control key scrolls faster
			if (modifiers() & (B_OPTION_KEY | B_COMMAND_KEY | B_CONTROL_KEY))
				deltaY *= largeStep;
			else
				deltaY *= smallStep;

			scrollView->ScrollBy(deltaY);
			break;
		}

		case kAddTeam:
			AddTeam(message->FindInt32("team"), message->FindString("sig"));
			break;

		case kRemoveTeam:
		{
			team_id team = -1;
			message->FindInt32("team", &team);

			RemoveTeam(team, true);
			break;
		}

		case B_SOME_APP_QUIT:
		{
			team_id team = -1;
			message->FindInt32("team", &team);

			RemoveTeam(team, false);
			break;
		}

		case kMinimizeTeam:
		{
			index = message->FindInt32("itemIndex");
			item = dynamic_cast<TTeamMenuItem*>(ItemAt(index));
			if (item == NULL)
				break;

			TShowHideMenuItem::TeamShowHideCommon(B_MINIMIZE_WINDOW,
				item->Teams(), item->Menu()->ConvertToScreen(item->Frame()),
				true);
			break;
		}

		case kBringTeamToFront:
		{
			index = message->FindInt32("itemIndex");
			item = dynamic_cast<TTeamMenuItem*>(ItemAt(index));
			if (item == NULL)
				break;

			TShowHideMenuItem::TeamShowHideCommon(B_BRING_TO_FRONT,
				item->Teams(), item->Menu()->ConvertToScreen(item->Frame()),
				true);
			break;
		}

		default:
			BMenuBar::MessageReceived(message);
			break;
	}
}


void
TExpandoMenuBar::MouseDown(BPoint where)
{
	if (fBarView == NULL || fBarView->Dragging())
		return BMenuBar::MouseDown(where);

	BMessage* message = Window()->CurrentMessage();
	BMenuItem* item = ItemAtPoint(where);
	fLastClickedItem = item;
	if (message == NULL || item == NULL)
		return BMenuBar::MouseDown(where);

	int32 modifiers = 0;
	int32 buttons = 0;
	message->FindInt32("modifiers", &modifiers);
	message->FindInt32("buttons", &buttons);

	// close window item
	if ((modifiers & B_SHIFT_KEY) != 0
		&& (buttons & B_TERTIARY_MOUSE_BUTTON) != 0) {
		TWindowMenuItem* wItem = dynamic_cast<TWindowMenuItem*>(item);
		if (wItem != NULL) {
			// we have a window item
			BMessenger messenger;
			client_window_info* info = get_window_info(wItem->ID());
			if (info != NULL) {
				BMessenger::Private(messenger).SetTo(info->team,
					info->client_port, info->client_token);
				messenger.SendMessage(B_QUIT_REQUESTED);
				free(info);
				return;
					// absorb the message
			}
		}
	}

	// below depends on item being a team item

	TTeamMenuItem* teamItem = dynamic_cast<TTeamMenuItem*>(item);
	if (teamItem == NULL)
		return BMenuBar::MouseDown(where);

	// check for three finger salute, a.k.a. Vulcan Death Grip
	if (teamItem->HandleMouseDown(where))
		return;
			// absorb the message
	// check if within expander bounds to expand window items
	if (Vertical() && static_cast<TBarApp*>(be_app)->Settings()->superExpando
		&& teamItem->ExpanderBounds().Contains(where)) {
		// start the animation here, finish on mouse up
		teamItem->SetArrowDirection(BControlLook::B_RIGHT_DOWN_ARROW);
		SetMouseEventMask(B_POINTER_EVENTS, B_NO_POINTER_HISTORY);
		Invalidate(teamItem->ExpanderBounds());
		return;
			// absorb the message
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (Vertical() && static_cast<TBarApp*>(be_app)->Settings()->superExpando
		&& (buttons & B_PRIMARY_MOUSE_BUTTON) != 0) {
		app_info info;
		if (be_roster->GetActiveAppInfo(&info) == B_OK
			&& teamItem->Teams()->HasItem((void*)(addr_t)info.team)) {
			TShowHideMenuItem::TeamShowHideCommon(B_MINIMIZE_WINDOW,
				teamItem->Teams());
			return;
		}
		if (teamItem->Teams()->CountItems() > 0)
			be_roster->ActivateApp((addr_t)teamItem->Teams()->ItemAt(0));
		return;
	}
// SPDX-SnippetEnd

	// double-click on an item brings the team to front
	int32 clicks;
	bigtime_t clickSpeed = 0;
	get_click_speed(&clickSpeed);
	bigtime_t delta = system_time() - fLastClickTime;
	if (message->FindInt32("clicks", &clicks) == B_OK && clicks > 1
		&& item == fLastClickedItem && delta <= clickSpeed
		&& teamItem->Teams()->CountItems() > 0) {
		be_roster->ActivateApp((addr_t)teamItem->Teams()->ItemAt(0));
			// activate this team
		return;
			// absorb the message
	}

	// Update fLastClickTime only if we are not already triggering the
	// double-click action. Otherwise the delay is renewed at every subsequent
	// click and they keep triggering the double click action
	fLastClickTime = system_time();

	BMenuBar::MouseDown(where);
}


void
TExpandoMenuBar::MouseMoved(BPoint where, uint32 code, const BMessage* message)
{
	int32 buttons;
	BMessage* currentMessage = Window()->CurrentMessage();
	if (currentMessage == NULL
		|| currentMessage->FindInt32("buttons", &buttons) != B_OK) {
		buttons = 0;
	}

	if (message == NULL) {
		// force a cleanup
		_FinishedDrag();

		if (Vertical() && buttons != 0
				&& static_cast<TBarApp*>(be_app)->Settings()->superExpando) {
			TTeamMenuItem* lastItem
				= dynamic_cast<TTeamMenuItem*>(fLastClickedItem);
			if (lastItem != NULL) {
				if (lastItem->ExpanderBounds().Contains(where))
					lastItem->SetArrowDirection(
						BControlLook::B_RIGHT_DOWN_ARROW);
				else {
					lastItem->SetArrowDirection(lastItem->IsExpanded()
						? BControlLook::B_DOWN_ARROW
						: BControlLook::B_RIGHT_ARROW);
				}

				Invalidate(lastItem->ExpanderBounds());
			}
		}

		if (code == B_INSIDE_VIEW) {
			TTruncatableMenuItem* item;
			TTeamMenuItem* teamItem = TeamItemAtPoint(where, (BMenuItem**)&item);

			if (item == NULL) {
				SetHoverItem(NULL);
				SetToolTip((const char*)NULL);
			} else if (item != fLastMousedOverItem) {
				if ((static_cast<TBarApp*>(be_app)->Settings()->hideLabels
						&& teamItem != NULL)
					|| strcasecmp(item->TruncatedLabel(), item->Label()) > 0) {
					SetToolTip(item->Label());
				} else
					SetToolTip((const char*)NULL);

				SetHoverItem(item);
			}
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// Default (R5): no hover shade once the mouse left
		if (code == B_EXITED_VIEW && R5Deskbar::Modern())
			SetHoverItem(NULL);
// SPDX-SnippetEnd

		BMenuBar::MouseMoved(where, code, message);
		return;
	}

	if (buttons == 0)
		return;

	switch (code) {
		case B_ENTERED_VIEW:
			// fPreviousDragTargetItem should always be NULL here anyways.
			if (fPreviousDragTargetItem != NULL)
				_FinishedDrag();

			fBarView->CacheDragData(message);
			fPreviousDragTargetItem = NULL;
			break;

		case B_OUTSIDE_VIEW:
			// NOTE: Should not be here, but for the sake of defensive
			// programming... fall-through
		case B_EXITED_VIEW:
			_FinishedDrag();
			break;

		case B_INSIDE_VIEW:
			if (fBarView != NULL && fBarView->Dragging()) {
				TTeamMenuItem* item = NULL;
				int32 itemCount = CountItems();
				for (int32 i = 0; i < itemCount; i++) {
					BMenuItem* _item = ItemAt(i);
					if (_item->Frame().Contains(where)) {
						item = dynamic_cast<TTeamMenuItem*>(_item);
						break;
					}
				}
				if (item == fPreviousDragTargetItem)
					break;
				if (fPreviousDragTargetItem != NULL)
					fPreviousDragTargetItem->SetOverrideSelected(false);
				if (item != NULL)
					item->SetOverrideSelected(true);
				fPreviousDragTargetItem = item;
			}
			break;
	}
}


void
TExpandoMenuBar::MouseUp(BPoint where)
{
	if (fBarView != NULL && fBarView->Dragging()) {
		_FinishedDrag(true);
		return;
			// absorb the message
	}

	if (fLastClickedItem == NULL)
		return BMenuBar::MouseUp(where);

	TTeamMenuItem* lastItem = dynamic_cast<TTeamMenuItem*>(fLastClickedItem);
	fLastClickedItem = NULL;

	if (Vertical() && static_cast<TBarApp*>(be_app)->Settings()->superExpando
		&& lastItem != NULL && lastItem->ExpanderBounds().Contains(where)) {
		lastItem->ToggleExpandState(true);
		lastItem->SetArrowDirection(lastItem->IsExpanded()
			? BControlLook::B_DOWN_ARROW
			: BControlLook::B_RIGHT_ARROW);

		Invalidate(lastItem->ExpanderBounds());
	}

	BMenuBar::MouseUp(where);
}


void
TExpandoMenuBar::BuildItems()
{
	BMessenger self(this);
	TBarApp::Subscribe(self, &fTeamList);

	desk_settings* settings = static_cast<TBarApp*>(be_app)->Settings();

	float itemWidth = -1.0f;
	if (Vertical() && (fBarView->ExpandoState() || fBarView->FullState())) {
		itemWidth = settings->width;
	}
	SetMaxContentWidth(itemWidth);

	TeamMenuItemMap items;
	int32 itemCount = CountItems();
	BList itemList(itemCount);
	for (int32 i = 0; i < itemCount; i++) {
		BMenuItem* menuItem = RemoveItem((int32)0);
		itemList.AddItem(menuItem);
		TTeamMenuItem* item = dynamic_cast<TTeamMenuItem*>(menuItem);
		if (item != NULL)
			items[BString(item->Signature()).ToLower()] = item;
	}

	if (settings->sortRunningApps)
		fTeamList.SortItems(TTeamMenu::CompareByName);

	int32 teamCount = fTeamList.CountItems();
	for (int32 i = 0; i < teamCount; i++) {
		BarTeamInfo* barInfo = (BarTeamInfo*)fTeamList.ItemAt(i);
		TeamMenuItemMap::const_iterator iter
			= items.find(BString(barInfo->sig).ToLower());
		if (iter == items.end()) {
			// new team
			TTeamMenuItem* item = new TTeamMenuItem(barInfo->teams,
				barInfo->icon, barInfo->name, barInfo->sig, itemWidth);

			if (settings->trackerAlwaysFirst
				&& strcasecmp(barInfo->sig, kTrackerSignature) == 0) {
				AddItem(item, 0);
			} else
				AddItem(item);

			if (fFirstBuild && Vertical() && settings->expandNewTeams)
				item->ToggleExpandState(true);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

			barInfo->teams = NULL;
			barInfo->icon = NULL;
			barInfo->sig = NULL;
			delete barInfo;
// SPDX-SnippetEnd
		} else {
			// existing team, update info and add it
			TTeamMenuItem* item = iter->second;
			item->SetIcon(barInfo->icon);
			item->SetOverrideWidth(itemWidth);

			if (settings->trackerAlwaysFirst
				&& strcasecmp(barInfo->sig, kTrackerSignature) == 0) {
				AddItem(item, 0);
			} else
				AddItem(item);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

			barInfo->icon = NULL;
			delete barInfo;
// SPDX-SnippetEnd

			// add window items back
			int32 index = itemList.IndexOf(item);
			TWindowMenuItem* windowItem;
			TWindowMenu* submenu = dynamic_cast<TWindowMenu*>(item->Submenu());
			bool hasWindowItems = false;
			while ((windowItem = dynamic_cast<TWindowMenuItem*>(
					(BMenuItem*)(itemList.ItemAt(++index)))) != NULL) {
				if (Vertical())
					AddItem(windowItem);
				else {
					delete windowItem;
					hasWindowItems = submenu != NULL;
				}
			}

			// unexpand if turn off show team expander
			if (Vertical() && !settings->superExpando && item->IsExpanded())
				item->ToggleExpandState(false);

			if (hasWindowItems) {
				// add (new) window items in submenu
				submenu->SetExpanded(false, 0);
				submenu->AttachedToWindow();
			}
		}
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fTeamList.MakeEmpty();
// SPDX-SnippetEnd

	if (CountItems() == 0) {
		// If we're empty, BMenuBar::AttachedToWindow() resizes us to some
		// weird value - we just override it again
		ResizeTo(gMinimumWindowWidth, 0);
	} else {
		// first build isn't complete until we've gotten here with an item
		fFirstBuild = false;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	The items measured their labels when they were made.
void
TExpandoMenuBar::FontsChanged()
{
	for (int32 i = 0; i < CountItems(); i++) {
		BMenuItem* item = ItemAt(i);
		if (TTeamMenuItem* team = dynamic_cast<TTeamMenuItem*>(item))
			team->FontsChanged();
		else if (TWindowMenuItem* window
				= dynamic_cast<TWindowMenuItem*>(item)) {
			window->FontsChanged();
		}
	}
	InvalidateLayout();
}
// SPDX-SnippetEnd


bool
TExpandoMenuBar::InDeskbarMenu(BPoint loc) const
{
	TBarWindow* window = dynamic_cast<TBarWindow*>(Window());
	if (window != NULL) {
		if (TDeskbarMenu* bemenu = window->DeskbarMenu()) {
			bool inDeskbarMenu = false;
			if (bemenu->LockLooper()) {
				inDeskbarMenu = bemenu->Frame().Contains(loc);
				bemenu->UnlockLooper();
			}
			return inDeskbarMenu;
		}
	}

	return false;
}


BMenuItem*
TExpandoMenuBar::ItemAtPoint(BPoint point)
{
	int32 itemCount = CountItems();
	for (int32 index = 0; index < itemCount; index++) {
		BMenuItem* item = ItemAt(index);
		if (item != NULL && item->Frame().Contains(point))
			return item;
	}

	// no item found
	return NULL;
}


/*!	Returns the team menu item that belongs to the item under the
	specified \a point.
	If \a _item is given, it will return the exact menu item under
	that point (which might be a window item when the expander is on).
*/
TTeamMenuItem*
TExpandoMenuBar::TeamItemAtPoint(BPoint point, BMenuItem** _item)
{
	TTeamMenuItem* lastApp = NULL;
	int32 itemCount = CountItems();

	for (int32 index = 0; index < itemCount; index++) {
		BMenuItem* item = ItemAt(index);
		if (item != NULL && item->Frame().Contains(point)) {
			if (dynamic_cast<TTeamMenuItem*>(item) != NULL)
				lastApp = (TTeamMenuItem*)item;

			if (_item != NULL)
				*_item = item;

			return lastApp;
		}
	}

	// no item found

	if (_item != NULL)
		*_item = NULL;

	return NULL;
}


void
TExpandoMenuBar::AddTeam(BList* team, BBitmap* icon, char* name,
	char* signature)
{
	TTeamMenuItem* item = new TTeamMenuItem(team, icon, name, signature);

	desk_settings* settings = static_cast<TBarApp*>(be_app)->Settings();
	if (settings != NULL && settings->trackerAlwaysFirst
		&& strcasecmp(signature, kTrackerSignature) == 0) {
		AddItem(item, 0);
	} else if (settings->sortRunningApps) {
		TTeamMenuItem* teamItem = dynamic_cast<TTeamMenuItem*>(ItemAt(0));
		int32 firstApp = 0;

		// if Tracker should always be the first item, we need to skip it
		// when sorting in the current item
		if (settings->trackerAlwaysFirst && teamItem != NULL
			&& strcasecmp(teamItem->Signature(), kTrackerSignature) == 0) {
			firstApp++;
		}

		BCollator collator;
		BLocale::Default()->GetCollator(&collator);

		int32 i = firstApp;
		int32 itemCount = CountItems();
		while (i < itemCount) {
			teamItem = dynamic_cast<TTeamMenuItem*>(ItemAt(i));
			if (teamItem != NULL && collator.Compare(teamItem->Label(), name)
					> 0) {
				AddItem(item, i);
				break;
			}
			i++;
		}
		// was the item added to the list yet?
		if (i == itemCount)
			AddItem(item);
	} else
		AddItem(item);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// the pill grows and the new icon pops in
	fBarView->StartGrow(item);
// SPDX-SnippetEnd

	if (Vertical() && settings != NULL && settings->superExpando
		&& settings->expandNewTeams) {
		item->ToggleExpandState(false);
	}

	SizeWindow(1);
	Window()->UpdateIfNeeded();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Whether one of these teams has an item already.
bool
TExpandoMenuBar::_HasTeamOf(const BList& teams) const
{
	for (int32 i = CountItems() - 1; i >= 0; i--) {
		TTeamMenuItem* item = dynamic_cast<TTeamMenuItem*>(ItemAt(i));
		if (item == NULL)
			continue;
		for (int32 j = teams.CountItems() - 1; j >= 0; j--) {
			if (item->Teams()->HasItem(teams.ItemAt(j)))
				return true;
		}
	}
	return false;
}
// SPDX-SnippetEnd


void
TExpandoMenuBar::AddTeam(team_id team, const char* signature)
{
	int32 itemCount = CountItems();
	for (int32 i = 0; i < itemCount; i++) {
		// Only add to team menu items
		TTeamMenuItem* item = dynamic_cast<TTeamMenuItem*>(ItemAt(i));
		if (item != NULL && strcasecmp(item->Signature(), signature) == 0
			&& !(item->Teams()->HasItem((void*)(addr_t)team))) {
			item->Teams()->AddItem((void*)(addr_t)team);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			item->UpdateHasListedWindows();
// SPDX-SnippetEnd
			break;
		}
	}
}


void
TExpandoMenuBar::RemoveTeam(team_id team, bool partial)
{
	TWindowMenuItem* windowItem = NULL;

	for (int32 i = CountItems() - 1; i >= 0; i--) {
		TTeamMenuItem* item = dynamic_cast<TTeamMenuItem*>(ItemAt(i));
		if (item != NULL && item->Teams()->HasItem((void*)(addr_t)team)) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			item->Teams()->RemoveItem((void*)(addr_t)team);
			if (partial) {
				item->UpdateHasListedWindows();
				return;
			}
// SPDX-SnippetEnd

			BAutolock locker(sMonLocker);
				// make the update thread wait
			RemoveItem(i);
			if (item == fPreviousDragTargetItem)
				fPreviousDragTargetItem = NULL;

			if (item == fLastMousedOverItem)
				fLastMousedOverItem = NULL;

			if (item == fLastClickedItem)
				fLastClickedItem = NULL;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (fBarView != NULL)
				fBarView->StopGrow(item);
// SPDX-SnippetEnd

			delete item;
			while ((windowItem = dynamic_cast<TWindowMenuItem*>(
					ItemAt(i))) != NULL) {
				// Also remove window items (if there are any)
				RemoveItem(i);
				if (windowItem == fLastMousedOverItem)
					fLastMousedOverItem = NULL;

				if (windowItem == fLastClickedItem)
					fLastClickedItem = NULL;

				delete windowItem;
			}
			SizeWindow(-1);
			Window()->UpdateIfNeeded();
			return;
		}
	}
}


void
TExpandoMenuBar::CheckItemSizes(int32 delta, bool reset)
{
	// horizontal only
	if (fBarView == NULL || Vertical())
		return;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Default (R5): every item has its own width (board C) or the
	// pill's button (board B)
	if (R5Deskbar::Modern())
		return;
// SPDX-SnippetEnd


	// minimum two items before size overrun can occur
	int32 itemCount = CountItems();
	if (itemCount < 2)
		return;

	float minItemWidth = MinHorizontalItemWidth();
	float maxItemWidth = MaxHorizontalItemWidth();
	float maxMenuWidth = maxItemWidth * itemCount;
	float maxWidth = MaxHorizontalWidth();
	bool tooWide = maxMenuWidth > maxWidth;

	// start at max width
	float newItemWidth = maxItemWidth;

	if (delta < 0 && fOverflow) {
		// removing an item, check if menu is still too wide
		if (tooWide)
			newItemWidth = floorf(maxWidth / itemCount);
		else
			newItemWidth = maxItemWidth;
	} else if (tooWide) {
		fOverflow = true;
		newItemWidth = std::min(floorf(maxWidth / itemCount), maxItemWidth);
	}

	// see if we should grow items
	fUnderflow = delta < 0 && newItemWidth < maxItemWidth;

	if (fOverflow || fUnderflow || fFirstBuild || reset) {
		// clip within limits
		if (newItemWidth > maxItemWidth)
			newItemWidth = maxItemWidth;
		else if (newItemWidth < minItemWidth)
			newItemWidth = minItemWidth;

		SetMaxContentWidth(newItemWidth);
		if (newItemWidth == maxItemWidth)
			fOverflow = false;

		for (int32 index = 0; ; index++) {
			TTeamMenuItem* item = (TTeamMenuItem*)ItemAt(index);
			if (item == NULL)
				break;

			item->SetOverrideWidth(newItemWidth);
		}

		InvalidateLayout();

		ResizeTo(newItemWidth * itemCount, Frame().Height());
	}
}


float
TExpandoMenuBar::MinHorizontalItemWidth()
{
	const int32 iconSize = static_cast<TBarApp*>(be_app)->TeamIconSize();
	const float iconPadding = be_control_look->ComposeSpacing(kIconPadding);
	float iconOnlyWidth = iconSize + iconPadding;
	const int32 min = be_control_look->ComposeIconSize(kMinimumIconSize)
		.IntegerWidth() + 1;

	return static_cast<TBarApp*>(be_app)->Settings()->hideLabels
		? iconOnlyWidth
		: (iconSize - min) + gMinimumWindowWidth
			+ (be_plain_font->Size() - 12) * 4;
}


float
TExpandoMenuBar::MaxHorizontalItemWidth()
{
	const int32 iconSize = static_cast<TBarApp*>(be_app)->TeamIconSize();
	const float iconPadding = be_control_look->ComposeSpacing(kIconPadding);
	float iconOnlyWidth = iconSize + iconPadding;

	// hide labels
	if (static_cast<TBarApp*>(be_app)->Settings()->hideLabels)
		return iconOnlyWidth + iconPadding; // add an extra icon padding

	// set max item width to 1.25x min item width
	return floorf(MinHorizontalItemWidth() * 1.25);
}


menu_layout
TExpandoMenuBar::MenuLayout() const
{
	return Layout();
}


void
TExpandoMenuBar::SetMenuLayout(menu_layout layout)
{
	BPrivate::MenuPrivate(this).SetLayout(layout);
	InvalidateLayout();
}


void
TExpandoMenuBar::Draw(BRect updateRect)
{
	BMenu::Draw(updateRect);
}


void
TExpandoMenuBar::DrawBackground(BRect updateRect)
{
	if (Vertical())
		return;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (R5Deskbar::Modern())
		return;
// SPDX-SnippetEnd


	SetHighColor(tint_color(ui_color(B_MENU_BACKGROUND_COLOR), 1.22));
	StrokeLine(Bounds().RightTop(), Bounds().RightBottom());
}


/*!	Some methods to help determine if we are showing too many apps
	and need to add or remove in scroll arrows.
*/
bool
TExpandoMenuBar::CheckForSizeOverrun()
{
	if (Vertical())
		return CheckForSizeOverrunVertical();
	else
		return CheckForSizeOverrunHorizontal();
}


bool
TExpandoMenuBar::CheckForSizeOverrunVertical()
{
	if (Window() == NULL || !Vertical())
		return false;

	return Window()->Frame().bottom > (BScreen(Window())).Frame().bottom;

}


bool
TExpandoMenuBar::CheckForSizeOverrunHorizontal()
{
	if (fBarView == NULL || Vertical())
		return false;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (R5Deskbar::Modern())
		return false;
// SPDX-SnippetEnd


	// minimum two items before size overrun can occur
	int32 itemCount = CountItems();
	if (itemCount < 2)
		return false;

	float minMenuWidth = MinHorizontalItemWidth() * itemCount;
	float maxWidth = MaxHorizontalWidth();

	return minMenuWidth > maxWidth;
}


float
TExpandoMenuBar::MaxHorizontalWidth()
{
	return (BScreen(Window())).Frame().Width()
		- fBarView->DragRegion()->Frame().Width() - 1
		- fBarView->BarMenuBar()->Frame().Width();
}


void
TExpandoMenuBar::SizeWindow(int32 delta)
{
	// instead of resizing the window here and there in the
	// code the resize method will be centered in one place
	// thus, the same behavior (good or bad) will be used
	// wherever window sizing is done
	if (fBarView == NULL || Window() == NULL)
		return;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (R5Deskbar::Compact())
		fBarView->SyncCompactApps();
// SPDX-SnippetEnd

	BRect screenFrame = (BScreen(Window())).Frame();
	fBarView->SizeWindow(screenFrame);
	fBarView->PositionWindow(screenFrame);

	if (!Vertical())
		CheckItemSizes(delta);

	fBarView->CheckForScrolling();
	Window()->UpdateIfNeeded();
	Invalidate();
}


void
TExpandoMenuBar::StartMonitoringWindows()
{
	if (sMonThread != B_ERROR)
		return;

	sDoMonitor = true;
	sMonThread = spawn_thread(monitor_team_windows,
		"Expando Window Watcher", B_LOW_PRIORITY, this);
	resume_thread(sMonThread);
}


void
TExpandoMenuBar::StopMonitoringWindows()
{
	if (sMonThread == B_ERROR)
		return;

	sDoMonitor = false;
	status_t returnCode;
	wait_for_thread(sMonThread, &returnCode);

	sMonThread = B_ERROR;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// What the window watcher knows about one window, so a pass does not ask the
// app_server again for a window it already knows (#4637).
struct WatchedWindow {
	// same names as in client_window_info
	BString		name;
	int32		server_token;
	uint32		workspaces;
	bool		is_mini;
	bool		listed;
};

typedef std::map<int32, WatchedWindow> WatchedWindowMap;
	// by server token

struct WatchedTeam {
	bool				expanded;
		// the team's item was expanded when this was fetched
	WatchedWindowMap	windows;
};

typedef std::map<team_id, WatchedTeam> WatchedTeamMap;

static const int32 kWatcherRefreshPasses = 4;
	// an expanded team asks again for windows it already knows every 4th
	// pass (600 ms): titles, minimized and hidden change without a new token


// Outside the Deskbar window lock (#4636): asks the app_server for the token
// list of every team in "teams", and for window info only of tokens it did
// not know, or, for an expanded team, every kWatcherRefreshPasses passes.
static void
fetch_watched_windows(const std::map<team_id, bool>& teams,
	WatchedTeamMap& cache, bool refreshDue)
{
	WatchedTeamMap fresh;
	std::map<team_id, bool>::const_iterator teamIt = teams.begin();
	for (; teamIt != teams.end(); teamIt++) {
		team_id team = teamIt->first;
		bool expanded = teamIt->second;

		WatchedTeamMap::iterator old = cache.find(team);
		bool known = old != cache.end();
		bool refresh = expanded
			&& (refreshDue || !known || !old->second.expanded);

		WatchedTeam& watched = fresh[team];
		watched.expanded = expanded;

		int32 count = 0;
		int32* tokens = get_token_list(team, &count);
		if (tokens == NULL)
			continue;

		for (int32 k = 0; k < count; k++) {
			if (known && !refresh) {
				WatchedWindowMap::iterator window
					= old->second.windows.find(tokens[k]);
				if (window != old->second.windows.end()) {
					watched.windows[tokens[k]] = window->second;
					continue;
				}
			}

			client_window_info* wInfo = get_window_info(tokens[k]);
			if (wInfo == NULL)
				continue;

			WatchedWindow& window = watched.windows[tokens[k]];
			window.name = wInfo->name;
			window.server_token = wInfo->server_token;
			window.workspaces = wInfo->workspaces;
			window.is_mini = wInfo->is_mini;
			window.listed = TWindowMenu::WindowShouldBeListed(wInfo);
			free(wInfo);
		}
		free(tokens);
	}
	cache.swap(fresh);
}


// True when every team of the item was fetched in the state it has now.
static bool
watched_teams_ready(TTeamMenuItem* teamItem, const WatchedTeamMap& cache)
{
	int32 teamCount = teamItem->Teams()->CountItems();
	for (int32 j = 0; j < teamCount; j++) {
		team_id team = (addr_t)teamItem->Teams()->ItemAt(j);
		WatchedTeamMap::const_iterator it = cache.find(team);
		if (it == cache.end() || it->second.expanded != teamItem->IsExpanded())
			return false;
	}
	return true;
}
// SPDX-SnippetEnd


int32
TExpandoMenuBar::monitor_team_windows(void* arg)
{
	TExpandoMenuBar* teamMenu = (TExpandoMenuBar*)arg;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Opt-in measurement of Deskbar's 150 ms window watcher (kernel setting:
	// r5_deskbar_stats true). Measurement only; polling interval unchanged.
	bool logStats = false;
	if (void* settings = load_driver_settings("kernel")) {
		logStats = get_driver_boolean_parameter(settings, "r5_deskbar_stats",
			false, false);
		unload_driver_settings(settings);
	}
	int32 statIters = 0;
	int32 statModified = 0;
	bigtime_t statStart = system_time();
	bigtime_t statCpuStart = 0;
	if (logStats) {
		thread_info info;
		if (get_thread_info(find_thread(NULL), &info) == B_OK)
			statCpuStart = info.user_time + info.kernel_time;
	}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The teams on the bar (and whether their item is expanded), taken under
	// the lock at the end of a pass for the fetch of the next one.
	std::map<team_id, bool> watchedTeams;
	WatchedTeamMap windowCache;
	int32 pass = 0;
// SPDX-SnippetEnd

	while (teamMenu->sDoMonitor) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// No app_server window queries while the Deskbar window is locked
		// (#4636): fetch first, then apply what was fetched under the lock.
		fetch_watched_windows(watchedTeams, windowCache,
			++pass % kWatcherRefreshPasses == 0);

		// Lock Window() before sMonLocker to match RemoveTeam()'s lock order,
		// and check Window() != NULL in case Deskbar is closing (Haiku #6846).
		BWindow* window = teamMenu->Window();
		if (window != NULL && window->LockWithTimeout(50000) == B_OK) {
			sMonLocker.Lock();
// SPDX-SnippetEnd
			int32 totalItems = teamMenu->CountItems();

			// Set all WindowMenuItems to require an update.
			TWindowMenuItem* item = NULL;
			for (int32 i = 0; i < totalItems; i++) {
				if (!teamMenu->SubmenuAt(i)) {
					item = static_cast<TWindowMenuItem*>(teamMenu->ItemAt(i));
					item->SetRequireUpdate(true);
				}
			}

			// Perform SetTo() on all the items that still exist as well as add
			// new items.
			bool itemModified = false;
			bool resize = false;
			TTeamMenuItem* teamItem = NULL;

			for (int32 i = 0; i < totalItems; i++) {
				if (teamMenu->SubmenuAt(i) == NULL)
					continue;

				teamItem = static_cast<TTeamMenuItem*>(teamMenu->ItemAt(i));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				if (!watched_teams_ready(teamItem, windowCache)) {
					// expanded or collapsed after the fetch: keep what the
					// item shows until the next pass has fetched it
					if (teamItem->IsExpanded()) {
						for (int32 w = i + 1; w < totalItems
								&& teamMenu->SubmenuAt(w) == NULL; w++) {
							static_cast<TWindowMenuItem*>(teamMenu->ItemAt(w))
								->SetRequireUpdate(false);
						}
					}
					continue;
				}
// SPDX-SnippetEnd
				if (teamItem->IsExpanded()) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
					bool hasListed = false;
// SPDX-SnippetEnd
					int32 teamCount = teamItem->Teams()->CountItems();
					for (int32 j = 0; j < teamCount; j++) {
						// The following code is almost a copy/paste from
						// WindowMenu.cpp
						team_id theTeam = (addr_t)teamItem->Teams()->ItemAt(j);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
						// from the fetch outside the lock (#4636, #4637)
						const WatchedWindowMap& windows
							= windowCache[theTeam].windows;
						WatchedWindowMap::const_iterator windowIt
							= windows.begin();
						for (; windowIt != windows.end(); windowIt++) {
							const WatchedWindow* wInfo = &windowIt->second;

							BString windowName(wInfo->name);
// SPDX-SnippetEnd

							BString teamPrefix(teamItem->Label());
							teamPrefix.Append(": ");

							BString teamSuffix(" - ");
							teamSuffix.Append(teamItem->Label());

							if (windowName.StartsWith(teamPrefix))
								windowName.RemoveFirst(teamPrefix);
							if (windowName.EndsWith(teamSuffix))
								windowName.RemoveLast(teamSuffix);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
							if (wInfo->listed) {
								hasListed = true;
// SPDX-SnippetEnd
								// Check if we have a matching window item...
								item = teamItem->ExpandedWindowItem(
									wInfo->server_token);
								if (item != NULL) {
									item->SetTo(windowName,
										wInfo->server_token, wInfo->is_mini,
										((1 << current_workspace())
											& wInfo->workspaces) != 0);

									if (strcasecmp(item->Label(), windowName)
											> 0) {
										item->SetLabel(windowName);
									}
									if (item->Modified())
										itemModified = true;
								} else if (teamItem->IsExpanded()) {
									// Add the item
									item = new TWindowMenuItem(windowName,
										wInfo->server_token, wInfo->is_mini,
										((1 << current_workspace())
											& wInfo->workspaces) != 0, false);
									item->SetExpanded(true);
									teamMenu->AddItem(item,
										TWindowMenuItem::InsertIndexFor(
											teamMenu, i + 1, item));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
									totalItems++;
// SPDX-SnippetEnd
									resize = true;
								}
							}
						}
					}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
					if (teamItem->HasListedWindows() != hasListed) {
						teamItem->SetHasListedWindows(hasListed);
						itemModified = true;
					}
				} else {
					// from the fetch outside the lock (#4636); the count as
					// RefreshListedWindowsIfChanged() made it
					bool hadListed = teamItem->HasListedWindows();
					int32 hadCount = teamItem->ListedWindowCount();
					int32 listedCount = 0;
					int32 teamCount = teamItem->Teams()->CountItems();
					for (int32 j = 0; j < teamCount; j++) {
						team_id theTeam = (addr_t)teamItem->Teams()->ItemAt(j);
						const WatchedWindowMap& windows
							= windowCache[theTeam].windows;
						WatchedWindowMap::const_iterator windowIt
							= windows.begin();
						for (; windowIt != windows.end(); windowIt++) {
							if (windowIt->second.listed)
								listedCount++;
						}
					}
					if (!R5Deskbar::Modern() && listedCount > 1)
						listedCount = 1;
					if ((listedCount > 0) != hadListed
						|| listedCount != hadCount) {
						teamItem->SetHasListedWindows(listedCount > 0);
						teamItem->SetListedWindowCount(listedCount);
						itemModified = true;
						// Default (R5) Horizontal: the count widens the
						// item (QEMU, 23 Nov 2026: "Style… 2")
						if (!teamMenu->Vertical()
							&& teamItem->ListedWindowCount() != hadCount) {
							teamMenu->InvalidateLayout();
							resize = true;
						}
					}
				}
// SPDX-SnippetEnd
			}

			// Remove any remaining items which require an update.
			for (int32 i = 0; i < totalItems; i++) {
				if (!teamMenu->SubmenuAt(i)) {
					item = static_cast<TWindowMenuItem*>(teamMenu->ItemAt(i));
					if (item && item->RequiresUpdate()) {
						item = static_cast<TWindowMenuItem*>
							(teamMenu->RemoveItem(i));
						delete item;
						totalItems--;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
						i--;
// SPDX-SnippetEnd

						resize = true;
					}
				}
			}

			// If any of the WindowMenuItems changed state, we need to force a
			// repaint.
			if (itemModified || resize) {
				teamMenu->Invalidate();
				if (resize)
					teamMenu->SizeWindow(1);
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (logStats) {
				statIters++;
				if (itemModified || resize)
					statModified++;
				bigtime_t now = system_time();
				if (now - statStart >= 30000000LL) {
					bigtime_t cpuNow = statCpuStart;
					thread_info info;
					if (get_thread_info(find_thread(NULL), &info) == B_OK)
						cpuNow = info.user_time + info.kernel_time;
					syslog(LOG_INFO, "Deskbar: window watcher iters %" B_PRId32
						" changed %" B_PRId32 " cpu %" B_PRId64 " us per 30 s\n",
						statIters, statModified, cpuNow - statCpuStart);
					statIters = 0;
					statModified = 0;
					statStart = now;
					statCpuStart = cpuNow;
				}
			}
			// the teams for the next fetch, taken while the items are locked
			watchedTeams.clear();
			for (int32 i = 0; i < totalItems; i++) {
				if (teamMenu->SubmenuAt(i) == NULL)
					continue;
				teamItem = static_cast<TTeamMenuItem*>(teamMenu->ItemAt(i));
				int32 teamCount = teamItem->Teams()->CountItems();
				for (int32 j = 0; j < teamCount; j++) {
					watchedTeams[(addr_t)teamItem->Teams()->ItemAt(j)]
						= teamItem->IsExpanded();
				}
			}

			sMonLocker.Unlock();
			window->Unlock();
		}
// SPDX-SnippetEnd

		// sleep for a bit...
		snooze(150000);
	}
	return B_OK;
}


void
TExpandoMenuBar::_FinishedDrag(bool invoke)
{
	if (fPreviousDragTargetItem != NULL) {
		if (invoke)
			fPreviousDragTargetItem->Invoke();

		fPreviousDragTargetItem->SetOverrideSelected(false);
		fPreviousDragTargetItem = NULL;
	}

	if (!invoke && fBarView != NULL && fBarView->Dragging())
		fBarView->DragStop(true);
}
