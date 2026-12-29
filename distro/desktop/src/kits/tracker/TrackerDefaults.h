/*
 * Copyright 2023 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		John Scipione, jscipione@gmail.com
 */
#ifndef _TRACKER_DEFAULTS_H
#define _TRACKER_DEFAULTS_H


static const bool kDefaultShowDisksIcon = false;
static const bool kDefaultMountVolumesOntoDesktop = true;
static const bool kDefaultMountSharedVolumesOntoDesktop = true;
static const bool kDefaultEjectWhenUnmounting = true;

static const bool kDefaultDesktopFilePanelRoot = true;
static const bool kDefaultShowSelectionWhenInactive = true;

static const bool kDefaultShowFullPathInTitleBar = false;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// R5: a folder opens in the same window, with the navigator bar.
static const bool kDefaultSingleWindowBrowse = true;
static const bool kDefaultShowNavigator = true;
// SPDX-SnippetEnd
static const bool kDefaultTransparentSelection = true;
static const bool kDefaultSortFolderNamesFirst = true;
static const bool kDefaultHideDotFiles = false;
static const bool kDefaultTypeAheadFiltering = false;
static const bool kDefaultGenerateImageThumbnails = true;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const bool kDefaultShowFolderSizes = true;
// the notice for it, with the bool "ShowFolderSizes"
static const uint32 kShowFolderSizesChanged = 'R5sF';

// Icons on a grid, as Windows does: a dropped icon lands on the nearest
// free grid spot (Command drops it freely), and "Arrange automatically"
// keeps the icons in the "Arrange by" order. One setting for the Desktop
// and every folder window; the notices carry "AlignToGrid" and
// "AutoArrange".
static const bool kDefaultAlignToGrid = true;
static const bool kDefaultAutoArrange = true;
static const uint32 kAlignToGridChanged = 'R5ag';
static const uint32 kAutoArrangeChanged = 'R5aA';
// the menu items next to Clean up
static const uint32 kToggleAlignToGrid = 'R5gA';
static const uint32 kToggleAutoArrange = 'R5gR';
// From a folder window to its pose view: the window is now wider or
// narrower, arrange again if Arrange automatically is on
static const uint32 kArrangeAfterResize = 'R5gW';
// To Tracker (application/x-vnd.Be-TRAK), also from the Settings page
// Desktop and Deskbar: the bools "AlignToGrid" and "AutoArrange" that
// change. The reply has both values; an empty message only asks.
static const uint32 kGridSettings = 'R5gs';

// File name extensions (#4984, owner 13 Dec 2026): hidden by default. An
// extension is hidden only when it belongs to the file's type and the rest
// of the name does not end in something that looks like an extension
// (WidgetAttributeText.cpp, shown_name_length()). The notice carries the
// bool "ShowFileExtensions".
static const bool kDefaultShowFileExtensions = false;
static const uint32 kShowFileExtensionsChanged = 'R5xc';
// How high a row of list view is: Compact 18, Normal 24, Spacious 30, at the
// plain font's 12 points (owner, 29 Dec 2026). The notice carries the int32
// "ListRowHeight".
enum {
	kListRowsCompact = 0,
	kListRowsNormal = 1,
	kListRowsSpacious = 2
};
static const int32 kDefaultListRowHeight = kListRowsSpacious;
static const uint32 kListRowHeightChanged = 'R5rh';
// To Tracker (application/x-vnd.Be-TRAK), from the Settings page Tracker
// (docs/SETTINGS.md, "Tracker"): any of the values of Tracker's settings
// file by their names there: bools, the int32 ListRowHeight, and the colours
// UsedSpaceColor, FreeSpaceColor and WarningSpaceColor (B_RGB_COLOR_TYPE).
// Tracker applies the ones present, tells its windows as its own preferences
// window does, writes its file, and replies with every value; an empty
// message only asks.
static const uint32 kTrackerSettingsMessage = 'R5ts';
// SPDX-SnippetEnd

static const int32 kDefaultRecentApplications = 10;
static const int32 kDefaultRecentDocuments = 10;
static const int32 kDefaultRecentFolders = 10;

static const bool kDefaultShowVolumeSpaceBar = true;
static const uint8 kDefaultSpaceBarAlpha = 192;
static const rgb_color kDefaultUsedSpaceColor = { 0, 203, 0, kDefaultSpaceBarAlpha };
static const rgb_color kDefaultFreeSpaceColor = { 255, 255, 255, kDefaultSpaceBarAlpha };
static const rgb_color kDefaultWarningSpaceColor = { 203, 0, 0, kDefaultSpaceBarAlpha };


#endif	// _TRACKER_DEFAULTS_H
