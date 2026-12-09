/*
 * Copyright 2010-2017, Haiku, Inc. All Rights Reserved.
 * Copyright 2008-2009, Pier Luigi Fiorini. All Rights Reserved.
 * Copyright 2004-2008, Michael Davidson. All Rights Reserved.
 * Copyright 2004-2007, Mikael Eiman. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Davidson, slaad@bong.com.au
 *		Mikael Eiman, mikael@eiman.tv
 *		Pier Luigi Fiorini, pierluigi.fiorini@gmail.com
 *		Brian Hill, supernova@tycho.email
 */
#include "NotificationWindow.h"

#include <algorithm>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <unistd.h>
// SPDX-SnippetEnd

#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DataIO.h>
// SPDX-SnippetEnd
#include <Deskbar.h>
#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <GroupLayout.h>
#include <NodeMonitor.h>
#include <Notifications.h>
#include <Path.h>
#include <Point.h>
#include <PropertyInfo.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
// SPDX-SnippetEnd
#include <Screen.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <GroupView.h>
#include <InterfacePrivate.h>
#include <MessageRunner.h>
#include <R5UI.h>
#include <syslog.h>
#include <Themes.h>
#include <WindowEffects.h>
// SPDX-SnippetEnd

#include "AppGroupView.h"
#include "AppUsage.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "NotificationStyle.h"


// Every 30 seconds the times on the rows ("now", "1 min")
static const uint32 kTimeTick = 'r5tt';
// Draw the look again (the theme, the colours, the effects)
static const uint32 kRestyle = 'r5st';
// Has the theme or have the effects changed?
static const uint32 kLookTick = 'r5lk';


/*!	The card that holds the groups. In the R5 look it draws the line round
	the card after the groups; the compositor carries it round the corners
	(set_window_edge_line()). Classic draws nothing of its own.
*/
class NotificationCard : public BGroupView {
public:
	NotificationCard()
		:
		BGroupView("card", B_VERTICAL, 0)
	{
		SetFlags(Flags() | B_WILL_DRAW | B_DRAW_ON_CHILDREN
			| B_FULL_UPDATE_ON_RESIZE);
	}

	virtual void DrawAfterChildren(BRect updateRect)
	{
		const NotificationLook& look = notification_look();
		if (!look.IsR5())
			return;
		PushState();
		begin_r5_drawing(this);
		SetHighColor(look.border);
		StrokeRect(Bounds());
		PopState();
	}
};
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "NotificationWindow"


property_info main_prop_list[] = {
	{"message", {B_GET_PROPERTY, 0}, {B_INDEX_SPECIFIER, 0},
		"get a message"},
	{"message", {B_COUNT_PROPERTIES, 0}, {B_DIRECT_SPECIFIER, 0},
		"count messages"},
	{"message", {B_CREATE_PROPERTY, 0}, {B_DIRECT_SPECIFIER, 0},
		"create a message"},
	{"message", {B_SET_PROPERTY, 0}, {B_INDEX_SPECIFIER, 0},
		"modify a message"},

	{ 0 }
};


/**
 * Checks if notification position overlaps with
 * deskbar position
 */
static bool
is_overlapping(deskbar_location deskbar,
		uint32 notification) {
	if (deskbar == B_DESKBAR_RIGHT_TOP
			&& notification == (B_FOLLOW_RIGHT | B_FOLLOW_TOP))
		return true;
	if (deskbar == B_DESKBAR_RIGHT_BOTTOM
			&& notification == (B_FOLLOW_RIGHT | B_FOLLOW_BOTTOM))
		return true;
	if (deskbar == B_DESKBAR_LEFT_TOP
			&& notification == (B_FOLLOW_LEFT | B_FOLLOW_TOP))
		return true;
	if (deskbar == B_DESKBAR_LEFT_BOTTOM
			&& notification == (B_FOLLOW_LEFT | B_FOLLOW_BOTTOM))
		return true;
	if (deskbar == B_DESKBAR_TOP
			&& (notification == (B_FOLLOW_LEFT | B_FOLLOW_TOP)
			|| notification == (B_FOLLOW_RIGHT | B_FOLLOW_TOP)))
		return true;
	if (deskbar == B_DESKBAR_BOTTOM
			&& (notification == (B_FOLLOW_LEFT | B_FOLLOW_BOTTOM)
			|| notification == (B_FOLLOW_RIGHT | B_FOLLOW_BOTTOM)))
		return true;
	return false;
}


NotificationWindow::NotificationWindow()
	:
	BWindow(BRect(0, 0, -1, -1), B_TRANSLATE_MARK("Notification"),
		B_BORDERED_WINDOW_LOOK, B_FLOATING_ALL_WINDOW_FEEL, B_AVOID_FRONT
		| B_AVOID_FOCUS | B_NOT_CLOSABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
		| B_NOT_RESIZABLE | B_NOT_MOVABLE | B_AUTO_UPDATE_SIZE_LIMITS,
		B_ALL_WORKSPACES),
	fShouldRun(true)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	,
	fAdminPort(-1),
	fSessionHidden(0),
	fStyle(kDefaultNotificationStyle),
	fStyleApplied(false),
	fTransitionEdge(-1),
	fCard(NULL),
	fTimeRunner(NULL),
	fLookRunner(NULL),
	fLookEffects(0),
	fLookActive(false)
// SPDX-SnippetEnd
{
	status_t result = find_directory(B_USER_CACHE_DIRECTORY, &fCachePath);
	fCachePath.Append("Notifications");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The copy for the Sign in screen runs as uid 0, and its home is the
	// administrator's: it makes nothing there (root services audit R10).
	// Nothing in this server reads the cache directory.
	if (geteuid() != 0) {
// SPDX-SnippetEnd
	BDirectory cacheDir;
	result = cacheDir.SetTo(fCachePath.Path());
	if (result == B_ENTRY_NOT_FOUND)
		cacheDir.CreateDirectory(fCachePath.Path(), NULL);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	} else {
		// clicks only from the mouse and keys really pressed (R14)
		AddCommonFilter(r5_admin_new_input_filter());
	}
// SPDX-SnippetEnd

	SetLayout(new BGroupLayout(B_VERTICAL, 0));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The window sets its size limits itself (SetPosition()): the limits
	// the layout gave came one change late, and app_server cut every
	// larger size back to them (QEMU, 29 Nov 2026: rows outside the window)
	SetFlags(Flags() & ~B_AUTO_UPDATE_SIZE_LIMITS);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fCard = new NotificationCard();
	GetLayout()->AddView(fCard);
	// the defaults until the settings file says otherwise
	fWidth = -1;
	fIconSize = kDefaultIconSize;
	fTimeout = kDefaultTimeout * 1000000;
	fPosition = kDefaultNotificationPosition;
// SPDX-SnippetEnd

	_LoadSettings(true);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (r5_admin_port_start("r5 notif admin",
			&NotificationWindow::_AdminRequest, this, &fAdminPort) != B_OK) {
		fAdminPort = -1;
	}
	_ApplyStyle();
	BMessage tick(kTimeTick);
	fTimeRunner = new BMessageRunner(BMessenger(this), &tick, 30000000);
	// The theme and the effects are also checked twice a second, but only
	// while a notification shows (_ShowHide() starts and stops the timer):
	// a theme sends B_THEME_CHANGED before app_server has applied its
	// colours, and a control look is loaded on B_COLORS_UPDATED with
	// "r5:control_look" only (QEMU, 29 Nov 2026)
// SPDX-SnippetEnd

	// Start the message loop
	Hide();
	Show();
}


NotificationWindow::~NotificationWindow()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fAdminPort >= 0) {
		r5_admin_port_stop(fAdminPort);
		fAdminPort = -1;
	}
	delete fTimeRunner;
	delete fLookRunner;
// SPDX-SnippetEnd
	appfilter_t::iterator aIt;
	for (aIt = fAppFilters.begin(); aIt != fAppFilters.end(); aIt++)
		delete aIt->second;
}


bool
NotificationWindow::QuitRequested()
{
	appview_t::iterator aIt;
	for (aIt = fAppViews.begin(); aIt != fAppViews.end(); aIt++) {
		aIt->second->RemoveSelf();
		delete aIt->second;
	}

	BMessenger(be_app).SendMessage(B_QUIT_REQUESTED);
	return BWindow::QuitRequested();
}


void
NotificationWindow::WorkspaceActivated(int32 /*workspace*/, bool active)
{
	// Ensure window is in the correct position
	if (active)
		SetPosition();
}


void
NotificationWindow::FrameResized(float width, float height)
{
	SetPosition();
}


void
NotificationWindow::ScreenChanged(BRect frame, color_space mode)
{
	SetPosition();
}


void
NotificationWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_NODE_MONITOR:
		{
			// Re-arm the watch. The file may have just been created
			// by the signed-in user.
			_LoadSettings(true);
			break;
		}
		case kNotificationMessage:
		{
			// Read the file the user just wrote. The directory watch can
			// arrive after this message, and the example would otherwise
			// use the previous place.
			_LoadSettings(false);
			if (!fShouldRun)
				break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Fast user switching (Q5): keep notifications arriving while this
			// session is hidden and show them when the person returns.
			if (atomic_get(&fSessionHidden) != 0) {
				if (fQueuedNotifications.size() < 64)
					fQueuedNotifications.push_back(*message);
				BMessage reply(B_REPLY);
				reply.AddInt32("error", B_OK);
				message->SendReply(&reply);
				break;
			}
			_DeliverNotification(message, true);
// SPDX-SnippetEnd
			break;
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case 'r5sv':
		{
			if (r5_admin_is_local(message))
				_SetSessionHidden(!message->GetBool("visible", true));
			break;
		}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case B_COLORS_UPDATED:
			// after R5's BWindow has loaded a new control look
			BWindow::MessageReceived(message);
			_ApplyStyle();
			break;
		case kRestyle:
		case BAppearanceKit::B_THEME_CHANGED:
		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
			_ApplyStyle();
			break;
		case kLookTick:
			if (!IsHidden())
				_CheckLook();
			break;
		case kTimeTick:
		{
			appview_t::iterator it;
			for (it = fAppViews.begin(); it != fAppViews.end(); ++it)
				it->second->TimeChanged();
			break;
		}
// SPDX-SnippetEnd
		case kRemoveGroupView:
		{
			AppGroupView* view = NULL;
			if (message->FindPointer("view", (void**)&view) != B_OK)
				return;

			// It's possible that between sending this message, and us receiving
			// it, the view has become used again, in which case we shouldn't
			// delete it.
			if (view->HasChildren())
				return;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// A group that was closing (R5 animation) may already have been
			// replaced by a new group of the same name: drop the name only
			// when it still points at this view, and delete the view anyway.
			appview_t::iterator groupIt = fAppViews.find(view->Group());
			if (groupIt != fAppViews.end() && groupIt->second == view)
				fAppViews.erase(groupIt);
			else if (!view->IsClosing())
				break;
// SPDX-SnippetEnd

			view->RemoveSelf();
			delete view;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (!fAppViews.empty())
				SetPosition();
// SPDX-SnippetEnd
			_ShowHide();
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}


int32
NotificationWindow::Timeout()
{
	return fTimeout;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
NotificationWindow::_DeliverNotification(BMessage* message, bool sendReply)
{
	BMessage reply(B_REPLY);
	BNotification* notification = new BNotification(message);
	// the look checks run only while the window shows: a theme changed
	// while it was hidden is taken before it shows again
	if (IsHidden() && fStyleApplied)
		_CheckLook();

	if (notification->InitCheck() == B_OK) {
		bigtime_t timeout;
		if (message->FindInt64("timeout", &timeout) != B_OK)
			timeout = fTimeout;
		BString sourceSignature(notification->SourceSignature());
		BString sourceName(notification->SourceName());

		bool allow = false;
		appfilter_t::iterator it = fAppFilters
			.find(sourceSignature.String());

		AppUsage* appUsage = NULL;
		if (it == fAppFilters.end()) {
			if (sourceSignature.Length() > 0 && sourceName.Length() > 0) {
				appUsage = new AppUsage(sourceName.String(),
					sourceSignature.String(), true);
				fAppFilters[sourceSignature.String()] = appUsage;
			}
			allow = true;
		} else {
			appUsage = it->second;
			allow = appUsage->Allowed();
		}

		if (allow) {
			BString groupName(notification->Group());
			appview_t::iterator aIt = fAppViews.find(groupName);
			AppGroupView* group = NULL;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// a group in its close animation is going away with its rows:
			// a new notification of that app gets a new group
			if (aIt != fAppViews.end() && aIt->second->IsClosing())
				aIt = fAppViews.end();
// SPDX-SnippetEnd
			if (aIt == fAppViews.end()) {
				group = new AppGroupView(this,
					groupName == "" ? NULL : groupName.String());
				fAppViews[groupName] = group;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				fCard->GetLayout()->AddView(group);
				style_notification_view(group);
// SPDX-SnippetEnd
			} else
				group = aIt->second;

			NotificationView* view = new NotificationView(notification,
				timeout);
			group->AddInfo(view);

			SetPosition();
			_ShowHide();

			reply.AddInt32("error", B_OK);
		} else {
			delete notification;
			reply.AddInt32("error", B_NOT_ALLOWED);
		}
	} else {
		delete notification;
		reply.what = B_MESSAGE_NOT_UNDERSTOOD;
		reply.AddInt32("error", B_ERROR);
	}

	if (sendReply)
		message->SendReply(&reply);
}


void
NotificationWindow::_SetSessionHidden(bool hidden)
{
	atomic_set(&fSessionHidden, hidden ? 1 : 0);
	if (hidden)
		return;

	if (fQueuedNotifications.empty())
		return;

	_LoadSettings(false);
	if (!fShouldRun) {
		fQueuedNotifications.clear();
		return;
	}

	std::vector<BMessage> queued;
	queued.swap(fQueuedNotifications);
	for (size_t i = 0; i < queued.size(); i++)
		_DeliverNotification(&queued[i], false);
}


/*static*/ void
NotificationWindow::_AdminRequest(BMessage* request,
	const r5_admin_sender& sender, BMessage* reply, void* cookie)
{
	NotificationWindow* window = static_cast<NotificationWindow*>(cookie);
	if (sender.uid != 0) {
		reply->AddInt32("error", B_PERMISSION_DENIED);
		return;
	}
	if (request->what == 'r5sv') {
		BMessage msg('r5sv');
		msg.AddBool("visible", request->GetBool("visible", true));
		r5_admin_mark_local(&msg);
		window->PostMessage(&msg);
		reply->AddInt32("error", B_OK);
		return;
	}
	reply->AddInt32("error", B_BAD_VALUE);
}
// SPDX-SnippetEnd


float
NotificationWindow::Width()
{
	return fWidth;
}


void
NotificationWindow::_ShowHide()
{
	if (fAppViews.empty() && !IsHidden()) {
		Hide();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		delete fLookRunner;
		fLookRunner = NULL;
// SPDX-SnippetEnd
		return;
	}

	if (IsHidden())
		Show();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (!IsHidden() && fLookRunner == NULL) {
		_CheckLook();
		BMessage look(kLookTick);
		fLookRunner = new BMessageRunner(BMessenger(this), &look, 500000);
	}
// SPDX-SnippetEnd
}


void
NotificationWindow::SetPosition()
{
	Layout(true);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The size the groups need, now: the size limits app_server applies
	// later left the window one change behind, and the borderless R5
	// window not resized at all (QEMU, 29 Nov 2026). The place below is
	// computed from this size. Every row and header has a fixed height,
	// so the sum is taken from them: the layout of a hidden window gave 0
	// (the notification that showed the window was 1 pixel high).
	float wantWidth = fWidth > 0 ? fWidth
		: GetLayout()->PreferredSize().width;
	float wantHeight = -1;
	for (int32 i = 0; i < fCard->CountChildren(); i++) {
		AppGroupView* group = dynamic_cast<AppGroupView*>(
			fCard->ChildAt(i));
		if (group != NULL && !group->IsHidden(group))
			wantHeight += group->WantedHeight();
	}
	if (wantWidth > 0 && wantHeight >= 0
		&& (fabsf(Bounds().Width() - wantWidth) >= 1
			|| fabsf(Bounds().Height() - wantHeight) >= 1)) {
		// app_server holds a window inside its size limits: set them
		// first, or the new size is cut back to the old one
		SetSizeLimits(wantWidth, wantWidth, wantHeight, wantHeight);
		ResizeTo(wantWidth, wantHeight);
		Layout(true);
	}
// SPDX-SnippetEnd

	BRect bounds = DecoratorFrame();
	float width = Bounds().Width() + 1;
	float height = Bounds().Height() + 1;

	float leftOffset = Frame().left - bounds.left;
	float topOffset = Frame().top - bounds.top + 1;
	float rightOffset = bounds.right - Frame().right;
	float bottomOffset = bounds.bottom - Frame().bottom;
		// Size of the borders around the window

	float x = Frame().left;
	float y = Frame().top;
		// If we cant guess, don't move...
	BPoint location(x, y);

	BDeskbar deskbar;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// More than one screen (29 Nov 2026): the corners of the screen that
	// holds the Deskbar, the main screen when none does. A screen that is
	// not connected has an invalid frame.
	BRect screenFrame = BScreen(B_MAIN_SCREEN_ID).Frame();
	{
		BRect bar = deskbar.Frame();
		BPoint inside(floorf((bar.left + bar.right) / 2),
			floorf((bar.top + bar.bottom) / 2));
		BScreen screen(B_MAIN_SCREEN_ID);
		while (screen.IsValid()) {
			BRect frame = screen.Frame();
			if (frame.IsValid() && frame.Contains(inside)) {
				screenFrame = frame;
				break;
			}
			if (screen.SetToNext() != B_OK)
				break;
		}
	}
// SPDX-SnippetEnd

	// If notification and deskbar position are same
	// then follow deskbar position
	bool overlapping = is_overlapping(deskbar.Location(), fPosition);
	uint32 position = overlapping ? B_FOLLOW_DESKBAR : fPosition;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (position == B_FOLLOW_DESKBAR && notification_look().IsR5()) {
		// The R5 card beside the Deskbar, the R5 floating margin between
		// them, level with its edge. Haiku's sums below are for its
		// bordered window; for the borderless card they put it at y 0,
		// where it did not show (QEMU, 29 Nov 2026).
		BRect frame = deskbar.Frame();
		float gap = r5_floating_margin();
		switch (deskbar.Location()) {
			case B_DESKBAR_TOP:
				y = frame.bottom + 1 + gap;
				x = (fPosition == (B_FOLLOW_LEFT | B_FOLLOW_TOP))
					? frame.left : frame.right + 1 - width;
				break;
			case B_DESKBAR_BOTTOM:
				y = frame.top - gap - height;
				x = (fPosition == (B_FOLLOW_LEFT | B_FOLLOW_BOTTOM))
					? frame.left : frame.right + 1 - width;
				break;
			case B_DESKBAR_RIGHT_TOP:
				x = frame.left - gap - width;
				y = frame.top;
				break;
			case B_DESKBAR_LEFT_TOP:
				x = frame.right + 1 + gap;
				y = frame.top;
				break;
			case B_DESKBAR_RIGHT_BOTTOM:
				x = frame.left - gap - width;
				y = frame.bottom + 1 - height;
				break;
			case B_DESKBAR_LEFT_BOTTOM:
				x = frame.right + 1 + gap;
				y = frame.bottom + 1 - height;
				break;
			default:
				break;
		}
		location = BPoint(x, y);
	} else
// SPDX-SnippetEnd
	if (position == B_FOLLOW_DESKBAR) {
		BRect frame = deskbar.Frame();
		switch (deskbar.Location()) {
			case B_DESKBAR_TOP:
				// In case of overlapping here or for bottom
				// use user's notification position
				y = frame.bottom + topOffset;
				x = (fPosition == (B_FOLLOW_LEFT | B_FOLLOW_TOP))
					? frame.left + rightOffset
					: frame.right - width + rightOffset;
				break;
			case B_DESKBAR_BOTTOM:
				y = frame.top - height - bottomOffset;
				x = (fPosition == (B_FOLLOW_LEFT | B_FOLLOW_BOTTOM))
					? frame.left + rightOffset
					: frame.right - width + rightOffset;
				break;
			case B_DESKBAR_RIGHT_TOP:
				y = frame.top - topOffset + 1;
				x = frame.left - width - rightOffset;
				break;
			case B_DESKBAR_LEFT_TOP:
				y = frame.top - topOffset + 1;
				x = frame.right + leftOffset;
				break;
			case B_DESKBAR_RIGHT_BOTTOM:
				y = frame.bottom - height + bottomOffset;
				x = frame.left - width - rightOffset;
				break;
			case B_DESKBAR_LEFT_BOTTOM:
				y = frame.bottom - height + bottomOffset;
				x = frame.right + leftOffset;
				break;
			default:
				break;
		}
		location = BPoint(x, y);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// the corners of screenFrame (was BScreen(), the main screen)
	} else if (position == (B_FOLLOW_RIGHT | B_FOLLOW_BOTTOM)) {
		location = screenFrame.RightBottom();
		location -= BPoint(width, height);
	} else if (position == (B_FOLLOW_LEFT | B_FOLLOW_BOTTOM)) {
		location = screenFrame.LeftBottom();
		location -= BPoint(0, height);
	} else if (position == (B_FOLLOW_RIGHT | B_FOLLOW_TOP)) {
		location = screenFrame.RightTop();
		location -= BPoint(width, 0);
	} else if (position == (B_FOLLOW_LEFT | B_FOLLOW_TOP)) {
		location = screenFrame.LeftTop();
	}
// SPDX-SnippetEnd

	MoveTo(location);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// one line when the place setting changes, not on every new height
	static uint32 sLoggedPosition = 0xffffffff;
	if (position != sLoggedPosition) {
		sLoggedPosition = position;
		syslog(LOG_INFO, "notification_server: position %#" B_PRIx32
			" at %.0f,%.0f size %.0fx%.0f", position, location.x,
			location.y, width, height);
	}
	_SetTransition(position);
// SPDX-SnippetEnd
}


void
NotificationWindow::_LoadSettings(bool startMonitor)
{
	BPath path;
	BMessage settings;

	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return;

	// This server is started by launch_daemon as uid 0. Creating the
	// file here makes settings/system root-owned, and the signed-in
	// user then cannot save (Permission denied). Only read a file the
	// user created.
	BPath settingsDir(path);
	BPath systemDir(path);
	if (systemDir.Append("system") != B_OK)
		return;
	if (path.Append("system") != B_OK || path.Append("notifications") != B_OK)
		return;

	BEntry fileEntry(path.Path());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Read without following a link and without waiting on a FIFO: the
	// person owns the home, and this server may run as uid 0 (root
	// services audit R10).
	BMallocIO file;
	status_t readStatus = r5_admin_read_home_file(NULL,
		"config/settings/system/notifications", file, 256 * 1024);
	if (readStatus != B_ENTRY_NOT_FOUND) {
		if (readStatus == B_OK)
			settings.Unflatten(&file);
// SPDX-SnippetEnd
		_LoadGeneralSettings(settings);
		_LoadDisplaySettings(settings);
		_LoadAppFilters(settings);
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	else {
		// No file yet (this server never creates it): the defaults. Haiku
		// wrote the file at start, so its width, place and timeout were
		// never left unset; here the window stayed 0 wide (QEMU, 29 Nov
		// 2026).
		BMessage defaults;
		_LoadGeneralSettings(defaults);
		_LoadDisplaySettings(defaults);
		_LoadAppFilters(defaults);
	}
// SPDX-SnippetEnd

	if (!startMonitor)
		return;

	static bool sWatching = false;
	static node_ref sWatched;
	if (sWatching) {
		watch_node(&sWatched, B_STOP_WATCHING, BMessenger(this));
		sWatching = false;
	}

	BEntry watchEntry;
	uint32 flags = B_WATCH_DIRECTORY;
	if (fileEntry.Exists()) {
		watchEntry = fileEntry;
		flags = B_WATCH_ALL;
	} else if (BEntry(systemDir.Path()).Exists())
		watchEntry.SetTo(systemDir.Path());
	else
		watchEntry.SetTo(settingsDir.Path());

	node_ref nref;
	if (watchEntry.GetNodeRef(&nref) != B_OK)
		return;
	if (watch_node(&nref, flags, BMessenger(this)) != B_OK) {
		if (!fileEntry.Exists())
			return;
		BAlert* alert = new BAlert(B_TRANSLATE("Warning"),
			B_TRANSLATE("Couldn't start general settings monitor.\n"
				"Live filter changes disabled."), B_TRANSLATE("OK"));
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		return;
	}
	sWatched = nref;
	sWatching = true;
}


void
NotificationWindow::_LoadAppFilters(BMessage& settings)
{
	type_code type;
	int32 count = 0;

	for (appfilter_t::iterator it = fAppFilters.begin();
		it != fAppFilters.end(); it++)
		delete it->second;
	fAppFilters.clear();

	if (settings.GetInfo("app_usage", &type, &count) != B_OK)
		return;

	for (int32 i = 0; i < count; i++) {
		AppUsage* app = new AppUsage();
		if (settings.FindFlat("app_usage", i, app) == B_OK) {
			appfilter_t::iterator it = fAppFilters.find(app->Signature());
			if (it != fAppFilters.end()) {
				delete it->second;
				it->second = app;
			} else
				fAppFilters[app->Signature()] = app;
		} else
			delete app;
	}
}


void
NotificationWindow::_LoadGeneralSettings(BMessage& settings)
{
	if (settings.FindBool(kAutoStartName, &fShouldRun) == B_OK) {
		if (fShouldRun == false) {
			// We should not start. Quit the app!
			be_app_messenger.SendMessage(B_QUIT_REQUESTED);
		}
	} else
		fShouldRun = true;

	if (settings.FindInt32(kTimeoutName, &fTimeout) != B_OK)
		fTimeout = kDefaultTimeout;
	fTimeout *= 1000000;
		// Convert from seconds to microseconds
}


void
NotificationWindow::_LoadDisplaySettings(BMessage& settings)
{
	float originalWidth = fWidth;
	if (settings.FindFloat(kWidthName, &fWidth) != B_OK)
		fWidth = kDefaultWidth * be_plain_font->Size() / 12.0f;
	if (originalWidth != fWidth)
		GetLayout()->SetExplicitSize(BSize(fWidth, B_SIZE_UNSET));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// a new width wraps the open notifications again
	if (originalWidth != fWidth && fStyleApplied) {
		appview_t::iterator it;
		for (it = fAppViews.begin(); it != fAppViews.end(); ++it)
			it->second->ApplyStyle();
	}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	uint32 originalPosition = fPosition;
// SPDX-SnippetEnd
	int32 position;
	if (settings.FindInt32(kNotificationPositionName, &position) != B_OK)
		fPosition = kDefaultNotificationPosition;
	else
		fPosition = position;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	int32 style = kDefaultNotificationStyle;
	if (settings.FindInt32(kNotificationStyleName, &style) != B_OK
		|| (style != kNotificationStyleR5
			&& style != kNotificationStyleClassic)) {
		style = kDefaultNotificationStyle;
	}
	if (style != fStyle) {
		fStyle = style;
		if (fStyleApplied)
			_ApplyStyle();
	}
	// a new width or place applies to the notifications on screen at once
	if (fStyleApplied && !IsHidden()
		&& (originalWidth != fWidth || originalPosition != fPosition)) {
		SetPosition();
	}
// SPDX-SnippetEnd

	// Notify the views about the change
	appview_t::iterator aIt;
	for (aIt = fAppViews.begin(); aIt != fAppViews.end(); ++aIt) {
		AppGroupView* view = aIt->second;
		view->Invalidate();
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
NotificationWindow::_CheckLook()
{
	BString path;
	BPrivate::get_control_look(path);
	if (path != fLookPath) {
		// R5's BWindow loads the look app_server names on this message,
		// then the window draws the style again (B_COLORS_UPDATED below)
		fLookPath = path;
		BMessage reload(B_COLORS_UPDATED);
		reload.AddInt64("r5:control_look", system_time());
		PostMessage(&reload);
		return;
	}
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	uint32 effects = BAppearanceKit::window_effects();
	bool active = BAppearanceKit::window_effects_active();
	if (panel != fLookPanel || accent != fLookAccent
		|| effects != fLookEffects || active != fLookActive) {
		_ApplyStyle();
	}
}


void
NotificationWindow::_ApplyStyle()
{
	update_notification_look(fStyle);
	fStyleApplied = true;
	BPrivate::get_control_look(fLookPath);
	fLookPanel = ui_color(B_PANEL_BACKGROUND_COLOR);
	fLookAccent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	fLookEffects = BAppearanceKit::window_effects();
	fLookActive = BAppearanceKit::window_effects_active();
	const NotificationLook& look = notification_look();
	syslog(LOG_INFO, "notification_server: style %s, %s, glass %d, "
		"animations %d, corners %.0f", look.IsR5() ? "R5" : "Classic",
		look.dark ? "dark" : "light", look.glass, look.animate,
		look.cardRadius);
	style_notification_window(this);
	style_notification_view(fCard);
	appview_t::iterator it;
	for (it = fAppViews.begin(); it != fAppViews.end(); ++it)
		it->second->ApplyStyle();
	fTransitionEdge = -1;
	SetPosition();
	fCard->Invalidate();
}


/*!	The R5 look slides 12 px in from the screen edge the card sits on, and
	fades in 180 ms, ease-out; it fades out in 150 ms (the owner's design,
	generated/NOTIFICATIONS-R5-LOOK-BRIEF.md). Classic has none.
*/
void
NotificationWindow::_SetTransition(uint32 position)
{
	const NotificationLook& look = notification_look();
	if (!look.IsR5())
		return;
	using namespace BAppearanceKit;
	window_slide_edge edge = B_SLIDE_FROM_RIGHT;
	if (position == B_FOLLOW_DESKBAR) {
		switch (BDeskbar().Location()) {
			case B_DESKBAR_TOP:
				edge = B_SLIDE_FROM_TOP;
				break;
			case B_DESKBAR_BOTTOM:
				edge = B_SLIDE_FROM_BOTTOM;
				break;
			case B_DESKBAR_LEFT_TOP:
			case B_DESKBAR_LEFT_BOTTOM:
				edge = B_SLIDE_FROM_LEFT;
				break;
			default:
				edge = B_SLIDE_FROM_RIGHT;
				break;
		}
	} else if (position == (B_FOLLOW_LEFT | B_FOLLOW_BOTTOM)
		|| position == (B_FOLLOW_LEFT | B_FOLLOW_TOP)) {
		edge = B_SLIDE_FROM_LEFT;
	}
	if ((int32)edge == fTransitionEdge)
		return;
	fTransitionEdge = (int32)edge;
	set_window_transition(this, edge, look.Size(12), 180000, 150000);
}
// SPDX-SnippetEnd
