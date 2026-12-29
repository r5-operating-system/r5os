/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The Deskbar menu of the R5 styles (docs/design/DESKBAR-MENU.md, issue
	#5695): a panel beside the Deskbar with a search field, six pinned
	apps, the recent items, All apps and the account card. The Classic
	(Haiku) style keeps Haiku's TDeskbarMenu, and so does a drag onto the
	wave pebble (dropping into a menu folder), and the installer's pill.
*/
#ifndef DESKBAR_MENU_PANEL_H
#define DESKBAR_MENU_PANEL_H


#include <SupportDefs.h>


class BMenu;
class TBarView;


namespace R5Deskbar {


// From Desktop and Deskbar (distro/settings/DeskbarModule.cpp): bool "on",
// the desktop applets in All apps. Deskbar keeps it in its settings file.
const uint32 kMsgAllAppsApplets = 'R5ap';


// Whether a click on the wave pebble opens the panel: the R5 styles, not
// the installer's pill.
bool			UseMenuPanel();

// Starts Settings' page index in the background when it is missing or
// stale, so search finds Settings pages from the first key. Deskbar calls
// it once when it starts.
void			PrepareMenuPanel();

// Opens the panel beside the Deskbar, or closes it when it is open.
// Called in the Deskbar window's thread.
void			ToggleMenuPanel(TBarView* barView);

// Whether Switch user… is offered: more than one account can sign in (the
// rule of the Deskbar menu since fast user switching).
bool			CanSwitchUser();

// A new Mount menu, the Deskbar menu's own (BPrivate::MountMenu from
// libtracker, with Mount all and Settings…), for the panel's Home pin
// (owner, 18 Dec 2026). The caller owns it.
BMenu*			NewMountMenu(const char* label);


}	// namespace R5Deskbar


#endif	// DESKBAR_MENU_PANEL_H
