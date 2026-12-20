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

#ifndef BAR_SETTINGS_H
#define BAR_SETTINGS_H


struct desk_settings {
	bool vertical;
	bool left;
	bool top;
	int32 state;
	float width;
	BPoint switcherLoc;
	bool showClock;
	// applications
	bool trackerAlwaysFirst;
	bool sortRunningApps;
	bool superExpando;
	bool expandNewTeams;
	bool hideLabels;
	int32 iconSize;
	// recent items
	bool recentDocsEnabled;
	bool recentFoldersEnabled;
	bool recentAppsEnabled;
	int32 recentDocsCount;
	int32 recentFoldersCount;
	int32 recentAppsCount;
	// window
	bool alwaysOnTop;
	bool autoRaise;
	bool autoHide;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Deskbar styles (DeskbarStyle.h): Default (R5) or Classic (Haiku),
	// the layout of Default (R5), round corners, floating
	int32 style;
	int32 layout;
	bool rounded;
	bool floating;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The Deskbar menu (docs/design/DESKBAR-MENU.md): the desktop applets
	// in All apps
	bool allAppsApplets;
// SPDX-SnippetEnd
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
const uint32 kShowDesktop = 'ShDt';
const uint32 kCheckHungApp = 'HgAp';
const uint32 kForceQuitTeam = 'FrQt';
const uint32 kLogoutSession = 'lout';
const uint32 kLockSession = 'lokc';
const uint32 kSwitchUserSession = 'swtu';
const uint32 kOpenSharedFolder = 'ShFd';
const uint32 kOpenSettings = 'r5St';
const uint32 kSaveSettings = 'SvSt';

// SPDX-SnippetEnd
struct clock_settings {
	bool showSeconds;
	bool showDayOfWeek;
	bool showTimeZone;
};


#endif	// BAR_SETTINGS_H
