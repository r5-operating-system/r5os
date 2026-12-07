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

// Icons on a grid, as Windows does: a dropped icon lands on the nearest
// free grid spot (Command drops it freely), and "Arrange automatically"
// keeps the icons in the "Arrange by" order. One setting for the Desktop
// and every folder window; the notices carry "AlignToGrid" and
// "AutoArrange".
static const bool kDefaultAlignToGrid = true;
static const bool kDefaultAutoArrange = false;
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
