/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include "LevelWindow.h"

#include <MessageRunner.h>
#include <Screen.h>

#include <InterfacePrivate.h>
#include <OnScreenDisplay.h>

#include "LevelView.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <math.h>

#include <algorithm>

#include <Deskbar.h>
#include <String.h>

#include <Notifications.h>
#include <Themes.h>
#include <WindowEffects.h>

#include "NotificationStyle.h"


using namespace BAppearanceKit;


// the R5 look fades in and out in 150 ms (the approved level, 14 Dec 2026)
static const bigtime_t kFadeTime = 150000;
// above the Deskbar, or this far above the bottom of the screen, at 12 points
static const float kBottomMargin = 48;
static const float kDeskbarMargin = 16;
// SPDX-SnippetEnd

static const uint32 kMsgHide = 'hide';
static const bigtime_t kShowTime = 1500000;
	// as long as macOS shows its volume and brightness


LevelWindow::LevelWindow()
	:
	BWindow(BRect(0, 0, 0, 0), "Level", B_NO_BORDER_WINDOW_LOOK,
		B_FLOATING_ALL_WINDOW_FEEL, B_AVOID_FOCUS | B_NOT_CLOSABLE
			| B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE | B_NOT_RESIZABLE
			| B_NOT_MOVABLE | B_WILL_ACCEPT_FIRST_CLICK, B_ALL_WORKSPACES),
	fHideRunner(NULL)
{
	fView = new LevelView();
	AddChild(fView);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	_ApplyStyle();
// SPDX-SnippetEnd
}


LevelWindow::~LevelWindow()
{
	delete fHideRunner;
}


void
LevelWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgShowLevel:
			_ShowLevel(message);
			break;

		case kMsgHide:
			if (!IsHidden())
				Hide();
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case B_COLORS_UPDATED:
		case B_THEME_CHANGED:
		case B_WINDOW_EFFECTS_CHANGED:
			BWindow::MessageReceived(message);
			_ApplyStyle();
			break;
// SPDX-SnippetEnd

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


void
LevelWindow::_ShowLevel(const BMessage* message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fView->SetLevel(message);
	_FitToLevel();

	// Drawn again once shown: the composited desktop keeps a hidden
	// window's last picture, and a view invalidated while its window was
	// hidden showed that picture again (14 Dec 2026, QEMU: "Microphone on"
	// after setvolume -M muted it, the old bar after setvolume -t).
	if (IsHidden())
		Show();
	fView->Invalidate();
	UpdateIfNeeded();
// SPDX-SnippetEnd

	// a level that keeps changing keeps the window up
	delete fHideRunner;
	BMessage hide(kMsgHide);
	fHideRunner = new BMessageRunner(BMessenger(this), &hide, kShowTime, 1);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	At the bottom in the middle of the screen, above a Deskbar that sits at
	the bottom (the approved level, 14 Dec 2026).
*/
void
LevelWindow::_MoveIntoPlace()
{
	const NotificationLook& look = notification_look();
	BRect screen = BScreen(this).Frame();
	float bottom = screen.bottom - look.Size(kBottomMargin);

	BDeskbar deskbar;
	deskbar_location location = deskbar.Location();
	if (location == B_DESKBAR_BOTTOM || location == B_DESKBAR_LEFT_BOTTOM
		|| location == B_DESKBAR_RIGHT_BOTTOM) {
		BRect bar = deskbar.Frame();
		if (bar.IsValid() && bar.top > screen.top + screen.Height() / 2)
			bottom = std::min(bottom, bar.top - look.Size(kDeskbarMargin));
	}

	BRect frame = Frame();
	MoveTo(roundf(screen.left + (screen.Width() - frame.Width()) / 2),
		roundf(bottom - frame.Height()));
}


/*!	The notifications' look: the R5 card, glass and fade, or Haiku's
	bordered panel while the controls are Haiku's own (Classic (Haiku)).
*/
void
LevelWindow::_ApplyStyle()
{
	BString path;
	bool classic = !BPrivate::get_control_look(path) || path.IsEmpty();
	update_notification_look(classic
		? kNotificationStyleClassic : kNotificationStyleR5);
	const NotificationLook& look = notification_look();

	style_notification_window(this);
	if (look.IsR5())
		set_window_transition(this, B_SLIDE_NONE, 0, kFadeTime, kFadeTime);

	fView->StyleChanged();
	_FitToLevel();
}


/*!	The size the level asks for (the microphone's panel is narrower than
	the bar's), at the bottom in the middle.
*/
void
LevelWindow::_FitToLevel()
{
	float width, height;
	fView->GetPreferredSize(&width, &height);
	if (Bounds().Width() != width - 1 || Bounds().Height() != height - 1) {
		ResizeTo(width - 1, height - 1);
		fView->ResizeTo(width - 1, height - 1);
	}
	_MoveIntoPlace();
}
// SPDX-SnippetEnd
