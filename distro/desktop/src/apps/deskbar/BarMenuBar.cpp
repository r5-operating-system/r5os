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



#include "BarMenuBar.h"

#include <algorithm>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Application.h>

// SPDX-SnippetEnd
#include <Bitmap.h>
#include <ControlLook.h>
#include <Debug.h>
#include <IconUtils.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <TranslatorFormats.h>
#include <TranslationUtils.h>
// SPDX-SnippetEnd
#include <NodeInfo.h>

#include "icons.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Pebble.h>
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "BarApp.h"
// SPDX-SnippetEnd
#include "BarMenuTitle.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "BarSettings.h"
#include "DeskbarStyle.h"
// SPDX-SnippetEnd
#include "BarView.h"
#include "BarWindow.h"
#include "DeskbarMenu.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "DeskbarMenuPanel.h"
// SPDX-SnippetEnd
#include "DeskbarUtils.h"
#include "ResourceSet.h"
#include "StatusView.h"
#include "TeamMenu.h"


const float kSepItemWidth = 5.0f;

const float kTeamIconBitmapHeight = 19.f;


//	#pragma mark - TSeparatorItem


TSeparatorItem::TSeparatorItem()
	:
	BSeparatorItem()
{
}


void
TSeparatorItem::Draw()
{
	BMenu* menu = Menu();
	if (menu == NULL)
		return;

	BRect frame(Frame());
	frame.right = frame.left + kSepItemWidth;
	rgb_color base = ui_color(B_MENU_BACKGROUND_COLOR);

	menu->PushState();

	menu->SetHighColor(tint_color(base, 1.22));
	frame.top--;
		// need to expand the frame for some reason

	// stroke a darker line on the left edge
	menu->StrokeLine(frame.LeftTop(), frame.LeftBottom());
	frame.left++;

	// fill in background
	be_control_look->DrawButtonBackground(menu, frame, frame, base);

	menu->PopState();
}


//	#pragma mark - TBarMenuBar


TBarMenuBar::TBarMenuBar(BRect frame, const char* name, TBarView* barView)
	:
	BMenuBar(frame, name, B_FOLLOW_NONE, B_ITEMS_IN_ROW, false),
	fBarView(barView),
	fAppListMenuItem(NULL),
	fSeparatorItem(NULL),
	fTeamIconData(NULL),
	fTeamIconSize(0),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fSymbolWidth(0)
// SPDX-SnippetEnd
{
	SetItemMargins(0.0f, 0.0f, 0.0f, 0.0f);
	SetFont(be_bold_font);

	TDeskbarMenu* beMenu = new TDeskbarMenu(barView);
	TBarWindow::SetDeskbarMenu(beMenu);

	BBitmap* icon = NULL;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#ifdef HAIKU_DISTRO_COMPATIBILITY_OFFICIAL
// SPDX-SnippetEnd
	size_t dataSize;
	const void* data = AppResSet()->FindResource(B_VECTOR_ICON_TYPE,
		R_LeafLogoBitmap, &dataSize);
	if (data != NULL) {
		// seems valid, scale bitmap according to be_bold_font size
		float width = std::max(63.f, ceilf(63 * be_bold_font->Size() / 12.f));
		float height = std::max(22.f, ceilf(22 * be_bold_font->Size() / 12.f));
		icon = new BBitmap(BRect(0, 0, width - 1, height - 1), B_RGBA32);
		if (icon->InitCheck() != B_OK
			|| BIconUtils::GetVectorIcon((const uint8*)data, dataSize, icon)
					!= B_OK) {
			delete icon;
			icon = NULL;
		}
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#else
	// The one pebble (R5Pebble.h), drawn at its own size so it stays sharp
	// at every font size; it was the fixed 28 x 22 r5_deskbar_logo.png
	// (22 pixels of pebble, 3 on each side).
	icon = r5_pebble_bitmap(R5Deskbar::Size(22));
	if (icon != NULL)
		fSymbolWidth = icon->Bounds().Width() + 1 + 2 * R5Deskbar::Size(3);
#endif
// SPDX-SnippetEnd

	fDeskbarMenuItem = new TBarMenuTitle(0.0f, 0.0f, icon, beMenu, fBarView);
	AddItem(fDeskbarMenuItem);
}


TBarMenuBar::~TBarMenuBar()
{
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	The pebble and the team icon, sharp for the scale the desktop has now.
void
TBarMenuBar::RenewIcons()
{
	// the same size as in the constructor
	BBitmap* icon = r5_pebble_bitmap(R5Deskbar::Size(22));
	if (icon != NULL)
		fSymbolWidth = icon->Bounds().Width() + 1 + 2 * R5Deskbar::Size(3);
	if (fDeskbarMenuItem != NULL)
		fDeskbarMenuItem->RenewIcon(icon);
	else
		delete icon;
	if (fAppListMenuItem != NULL)
		fAppListMenuItem->RenewIcon(FetchTeamIcon());
	Invalidate();
}
// SPDX-SnippetEnd


void
TBarMenuBar::SmartResize(float width, float height)
{
	if (width == -1.0f && height == -1.0f) {
		BRect frame = Frame();
		width = frame.Width();
		height = frame.Height();
	} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// The button is only the mark. Do not stretch it to the wide slot.
		// A vertical bar and the mini team menu keep the width they were given.
		if (fSymbolWidth > 0 && fAppListMenuItem == NULL
			&& fBarView != NULL && !fBarView->Vertical()
			&& !R5Deskbar::Modern()) {
			width = fSymbolWidth;
			if (fSeparatorItem != NULL)
				width += kSepItemWidth;
		}
// SPDX-SnippetEnd
		ResizeTo(width, height);
	}

	if (fSeparatorItem != NULL)
		fDeskbarMenuItem->SetContentSize(width - kSepItemWidth, height);
	else {
		int32 count = CountItems();
		if (fDeskbarMenuItem != NULL)
			fDeskbarMenuItem->SetContentSize(floorf(width / count), height);
		if (fAppListMenuItem != NULL)
			fAppListMenuItem->SetContentSize(floorf(width / count), height);
	}

	InvalidateLayout();
}


bool
TBarMenuBar::AddTeamMenu()
{
	if (CountItems() > 1)
		return false;

	BRect frame(Frame());

	delete fAppListMenuItem;
	fAppListMenuItem = new TBarMenuTitle(0.0f, 0.0f, FetchTeamIcon(),
		new TTeamMenu(fBarView), fBarView);

	bool added = AddItem(fAppListMenuItem, fBarView->Left() ? 0 : 1);

	if (added)
		SmartResize(frame.Width() - 1.0f, frame.Height());
	else
		SmartResize(frame.Width(), frame.Height());

	return added;
}


bool
TBarMenuBar::RemoveTeamMenu()
{
	if (CountItems() < 2)
		return false;

	bool removed = false;

	if (fAppListMenuItem != NULL && RemoveItem(fAppListMenuItem)) {
		delete fAppListMenuItem;
		fAppListMenuItem = NULL;
		SmartResize(-1, -1);
		removed = true;
	}

	return removed;
}


bool
TBarMenuBar::AddSeparatorItem()
{
	if (CountItems() > 1)
		return false;

	BRect frame(Frame());

	delete fSeparatorItem;
	fSeparatorItem = new TSeparatorItem();

	bool added = AddItem(fSeparatorItem);

	if (added)
		SmartResize(frame.Width() - 1.0f, frame.Height());
	else
		SmartResize(frame.Width(), frame.Height());

	return added;
}


bool
TBarMenuBar::RemoveSeperatorItem()
{
	if (CountItems() < 2)
		return false;

	bool removed = false;

	if (fSeparatorItem != NULL && RemoveItem(fSeparatorItem)) {
		delete fSeparatorItem;
		fSeparatorItem = NULL;
		SmartResize(-1, -1);
		removed = true;
	}

	return removed;
}


void
TBarMenuBar::Draw(BRect updateRect)
{
	// skip the fancy BMenuBar drawing code
	BMenu::Draw(updateRect);
}


void
TBarMenuBar::DrawBackground(BRect updateRect)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Default (R5): the view's own colour (or glass) is the background
	if (R5Deskbar::Modern())
		return;
// SPDX-SnippetEnd
	BMenu::DrawBackground(updateRect);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
}


void
TBarMenuBar::MouseDown(BPoint where)
{
	BMessage* currentMessage = Window() != NULL
		? Window()->CurrentMessage() : NULL;
	int32 buttons = 0;
	if (currentMessage != NULL)
		currentMessage->FindInt32("buttons", &buttons);
	if (fDeskbarMenuItem != NULL
		&& fDeskbarMenuItem->Frame().Contains(where)
		&& (buttons & B_TERTIARY_MOUSE_BUTTON) != 0) {
		be_app->PostMessage(kShowDesktop);
		return;
	}
	// The R5 styles: the Deskbar menu panel (docs/design/DESKBAR-MENU.md).
	// A drag onto the pebble keeps Haiku's menu, to drop into a menu
	// folder (owner, 18 Dec 2026).
	if (fDeskbarMenuItem != NULL
		&& fDeskbarMenuItem->Frame().Contains(where)
		&& R5Deskbar::UseMenuPanel() && !fBarView->Dragging()) {
		R5Deskbar::ToggleMenuPanel(fBarView);
		return;
	}
	BMenuBar::MouseDown(where);
// SPDX-SnippetEnd
}


void
TBarMenuBar::MouseMoved(BPoint where, uint32 code, const BMessage* message)
{
	// the following code parallels that in ExpandoMenuBar for DnD tracking
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Default (R5): the hover shade on the wave pebble
	if (R5Deskbar::Modern() && message == NULL) {
		SetHoverAt(code == B_EXITED_VIEW || code == B_OUTSIDE_VIEW
			? BPoint(-1, -1) : where);
	}
// SPDX-SnippetEnd
	if (!message) {
		// force a cleanup
		fBarView->DragStop(true);
		BMenuBar::MouseMoved(where, code, message);
		return;
	}

	switch (code) {
		case B_ENTERED_VIEW:
		{
			BPoint loc;
			uint32 buttons;
			GetMouse(&loc, &buttons);
			if (message != NULL && buttons != 0) {
				// attempt to start DnD tracking
				fBarView->CacheDragData(const_cast<BMessage*>(message));
				MouseDown(loc);
			}
			break;
		}
	}

	BMenuBar::MouseMoved(where, code, message);
}


static void
init_tracking_hook(BMenuItem* item, bool (*hookFunction)(BMenu*, void*),
	void* state)
{
	if (!item)
		return;

	BMenu* windowMenu = item->Submenu();
	if (windowMenu) {
		// have a menu, set the tracking hook
		windowMenu->SetTrackingHook(hookFunction, state);
	}
}


void
TBarMenuBar::InitTrackingHook(bool (*hookFunction)(BMenu*, void*),
	void* state, bool both)
{
	BPoint loc;
	uint32 buttons;
	GetMouse(&loc, &buttons);
	// set the hook functions for the two menus
	// will always have the deskbar menu
	// may have the app menu as well (mini mode)
	if (fDeskbarMenuItem->Frame().Contains(loc) || both)
		init_tracking_hook(fDeskbarMenuItem, hookFunction, state);

	if (fAppListMenuItem && (fAppListMenuItem->Frame().Contains(loc) || both))
		init_tracking_hook(fAppListMenuItem, hookFunction, state);
}


const BBitmap*
TBarMenuBar::FetchTeamIcon()
{
	const BBitmap* teamIcon = NULL;

	if (fTeamIconData == NULL || fTeamIconSize == 0) {
		// we haven't fetched vector icon data yet, fetch it
		fTeamIconData = (const uint8*)AppResSet()->FindResource(
			B_VECTOR_ICON_TYPE, R_TeamIcon, &fTeamIconSize);
	}

	if (fTeamIconData != NULL && fTeamIconSize > 0) {
		// seems valid, scale bitmap according to be_bold_font size
		float iconHeight = std::max(kTeamIconBitmapHeight,
			ceilf(kTeamIconBitmapHeight * be_bold_font->Size() / 12.f));
		BRect iconRect = BRect(0, 0, iconHeight, iconHeight);
		iconRect.InsetBy(-1, -1);
			// grow icon by 1px so that it renders nicely at 12pt font size
		BBitmap* icon = new(std::nothrow) BBitmap(iconRect, B_RGBA32);
		if (icon != NULL && icon->InitCheck() == B_OK
			&& BIconUtils::GetVectorIcon(fTeamIconData, fTeamIconSize, icon)
				== B_OK) {
			// rasterize vector icon into a bitmap at the scaled size
			teamIcon = icon;
		} else if (icon != NULL)
			delete icon;
	}

	return teamIcon;
}
