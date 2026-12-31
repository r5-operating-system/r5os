/*
 * Copyright 2005-2015, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Stephan Aßmus <superstippi@gmx.de>
 *		Axel Dörfler, axeld@pinc-software.de
 *		Andrej Spielmann, <andrej.spielmann@seh.ox.ac.uk>
 *		Joseph Groover <looncraz@looncraz.net>
 */


#include "DesktopSettings.h"
#include "DesktopSettingsPrivate.h"

#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Path.h>

#include <DefaultColors.h>
#include <InterfaceDefs.h>
#include <ServerReadOnlyMemory.h>

#include "Desktop.h"
#include "FontCache.h"
#include "FontCacheEntry.h"
#include "GlobalFontManager.h"
#include "GlobalSubpixelSettings.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "R5Scale.h"
// SPDX-SnippetEnd
#include "ServerConfig.h"
#include "SystemPalette.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "WindowEffectLevels.h"

#include <pwd.h>
#include <unistd.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>

#include <stdlib.h>
#include <string.h>
#include <syslog.h>


// M11 step 4: the strength in use, for the R5 decorator's shadow extent.
int32 gWindowEffectStrength = kWindowEffectsBalanced;
// Default (R5 Modern): the effects in use, for its soft look.
uint32 gWindowEffects = kWindowEffectsAll;
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
DesktopSettingsPrivate::DesktopSettingsPrivate(server_read_only_memory* shared,
	uid_t userID)
	:
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Ian (idumych)
// SPDX-License-Identifier: MIT
	fFontSettingsLoadStatus(B_NO_INIT),
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fUserID(userID),
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fSettingsHome(),
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fShared(*shared)
// SPDX-SnippetEnd
{
	// if the on-disk settings are not complete, the defaults will be kept
	_SetDefaults();
	_Load();
}


DesktopSettingsPrivate::~DesktopSettingsPrivate()
{
}


void
DesktopSettingsPrivate::_SetDefaults()
{
	fPlainFont = *gFontManager->DefaultPlainFont();
	fBoldFont = *gFontManager->DefaultBoldFont();
	fFixedFont = *gFontManager->DefaultFixedFont();

	fMouseMode = B_NORMAL_MOUSE;
	fFocusFollowsMouseMode = B_NORMAL_FOCUS_FOLLOWS_MOUSE;
	fAcceptFirstClick = true;
	fShowAllDraggers = true;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M11 step 4: a file without the keys means both on and Balanced;
	// step 4b: animations on too.
	fWindowEffects = kWindowEffectShadow | kWindowEffectFrostedGlass
		| kWindowEffectAnimations;
	fWindowEffectStrength = kWindowEffectsBalanced;
	gWindowEffectStrength = fWindowEffectStrength;
	gWindowEffects = fWindowEffects;
// SPDX-SnippetEnd

	// init scrollbar info
	fScrollBarInfo.proportional = true;
	fScrollBarInfo.double_arrows = false;
	fScrollBarInfo.knob = 0;
		// look of the knob (R5: (0, 1, 2), 1 = default)
		// change default = 0 (no knob) in Haiku
	fScrollBarInfo.min_knob_size = 15;

	// init menu info
	strlcpy(fMenuInfo.f_family, fPlainFont.Family(), B_FONT_FAMILY_LENGTH);
	strlcpy(fMenuInfo.f_style, fPlainFont.Style(), B_FONT_STYLE_LENGTH);
	fMenuInfo.font_size = fPlainFont.Size();
	fMenuInfo.background_color.set_to(216, 216, 216);

	fMenuInfo.separator = 0;
		// look of the separator (R5: (0, 1, 2), default 0)
	fMenuInfo.click_to_open = true; // always true
	fMenuInfo.triggers_always_shown = false;

	fWorkspacesColumns = 2;
	fWorkspacesRows = 2;

	memcpy((void*)&fShared.colormap, SystemColorMap(),
		sizeof(color_map));
	memcpy((void*)fShared.colors, BPrivate::kDefaultColors,
		sizeof(rgb_color) * kColorWhichCount);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Default R5 Light palette from first boot (matches Themes.cpp
	// kModernLightColors + Blue accent so FirstBootPrompt and menus
	// start in R5 Light without waiting for a theme switch).
	static const struct {
		color_which	which;
		rgb_color	color;
	} kR5LightDefaults[] = {
		{ B_PANEL_BACKGROUND_COLOR,			{ 0xee, 0xf1, 0xf5, 255 } },
		{ B_PANEL_TEXT_COLOR,				{ 0x14, 0x14, 0x14, 255 } },
		{ B_DOCUMENT_BACKGROUND_COLOR,		{ 0xff, 0xff, 0xff, 255 } },
		{ B_DOCUMENT_TEXT_COLOR,			{ 0x14, 0x14, 0x14, 255 } },
		{ B_CONTROL_BACKGROUND_COLOR,		{ 0xf7, 0xf8, 0xfa, 255 } },
		{ B_CONTROL_TEXT_COLOR,				{ 0x14, 0x14, 0x14, 255 } },
		{ B_CONTROL_BORDER_COLOR,			{ 0xb4, 0xbc, 0xc8, 255 } },
		{ B_CONTROL_HIGHLIGHT_COLOR,		{ 0x00, 0x84, 0xff, 255 } },
		{ B_CONTROL_MARK_COLOR,				{ 0x00, 0x84, 0xff, 255 } },
		{ B_NAVIGATION_BASE_COLOR,			{ 0x00, 0x84, 0xff, 255 } },
		{ B_MENU_BACKGROUND_COLOR,			{ 0xf7, 0xf8, 0xfa, 255 } },
		{ B_MENU_SELECTED_BACKGROUND_COLOR,	{ 0x00, 0x84, 0xff, 255 } },
		{ B_MENU_ITEM_TEXT_COLOR,			{ 0x14, 0x14, 0x14, 255 } },
		{ B_MENU_SELECTED_ITEM_TEXT_COLOR,	{ 0xff, 0xff, 0xff, 255 } },
		{ B_MENU_SELECTED_BORDER_COLOR,		{ 0x00, 0x84, 0xff, 255 } },
		{ B_LIST_BACKGROUND_COLOR,			{ 0xff, 0xff, 0xff, 255 } },
		{ B_LIST_SELECTED_BACKGROUND_COLOR,	{ 0x00, 0x84, 0xff, 255 } },
		{ B_LIST_ITEM_TEXT_COLOR,			{ 0x14, 0x14, 0x14, 255 } },
		{ B_LIST_SELECTED_ITEM_TEXT_COLOR,	{ 0xff, 0xff, 0xff, 255 } },
		{ B_SCROLL_BAR_THUMB_COLOR,			{ 0xb6, 0xbe, 0xc9, 255 } },
		{ B_STATUS_BAR_COLOR,				{ 0x00, 0x84, 0xff, 255 } }
	};
	for (size_t i = 0; i < sizeof(kR5LightDefaults) / sizeof(kR5LightDefaults[0]);
		i++) {
		int32 index = color_which_to_index(kR5LightDefaults[i].which);
		if (index >= 0 && index < kColorWhichCount)
			fShared.colors[index] = kR5LightDefaults[i].color;
	}
	fMenuInfo.background_color.set_to(0xf7, 0xf8, 0xfa);
// SPDX-SnippetEnd

	gSubpixelAntialiasing = true;
	gDefaultHintingMode = HINTING_MODE_ON;
	gSubpixelAverageWeight = 120;
	gSubpixelOrderingRGB = true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const char* kSettingsFolder = "config/settings/system/app_server";
// SPDX-SnippetEnd


status_t
DesktopSettingsPrivate::_GetPath(BPath& path)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The person's own folder. A desktop of uid 0 (Sign in) uses root's
	// own home: find_directory() gives /boot/system/var/root for uid 0
	// since the home layout of 9 Dec 2026, the folder the registrar uses
	// too (review A, finding 7). Only the name is made here: every
	// file is read and written by r5_admin_read_home_file() and
	// r5_admin_replace_home_file(), which open each folder from the home
	// down without following a link, make missing ones for the owner of the
	// home, and never wait on a FIFO. Nothing here looks at the path first
	// and uses it later.
	BPath home;
	if (fUserID != 0) {
		struct passwd pwd;
		struct passwd* result = NULL;
		char buf[1024];
		if (getpwuid_r(fUserID, &pwd, buf, sizeof(buf), &result) != 0
			|| result == NULL || pwd.pw_dir == NULL || pwd.pw_dir[0] != '/'
			|| home.SetTo(pwd.pw_dir) != B_OK) {
			return B_ENTRY_NOT_FOUND;
		}
	} else {
		status_t status = find_directory(B_USER_DIRECTORY, &home);
		if (status != B_OK)
			return status;
	}

	fSettingsHome = home.Path();
	return path.SetTo(home.Path(), kSettingsFolder);
}


/*!	The part of \a path under the home folder: "config/settings/system/
	app_server/<file>". Anything else is refused.
*/
status_t
DesktopSettingsPrivate::_RelativePath(const BPath& path, BString& relative)
{
	BString prefix(fSettingsHome);
	prefix << "/" << kSettingsFolder << "/";
	if (fSettingsHome.IsEmpty() || path.Path() == NULL
		|| strncmp(path.Path(), prefix.String(), prefix.Length()) != 0
		|| strchr(path.Path() + prefix.Length(), '/') != NULL) {
		return B_BAD_VALUE;
	}
	relative = kSettingsFolder;
	relative << "/" << path.Leaf();
	return B_OK;
}


/*!	Reads one settings file into \a data, through r5_admin_read_home_file():
	no link anywhere from the home folder down, no waiting on a FIFO, only a
	regular file of the owner of the home (or of root), at most 1 MiB.
*/
status_t
DesktopSettingsPrivate::_ReadSettings(const BPath& path, BMallocIO& data)
{
	static const size_t kMaxSize = 1024 * 1024;

	BString relative;
	status_t status = _RelativePath(path, relative);
	if (status != B_OK)
		return status;

	status = r5_admin_read_home_file(fSettingsHome.String(),
		relative.String(), data, kMaxSize);
	if (status == B_NOT_ALLOWED || status == B_BAD_DATA) {
		syslog(LOG_WARNING, "app_server: settings file %s ignored: not a "
			"regular file of its owner\n", path.Path());
	}
	return status;
}


/*!	Writes one settings file through r5_admin_replace_home_file(): a new
	file in the same folder, renamed over the old name, with no link
	followed anywhere from the home folder down. It belongs to the owner of
	the home.
*/
status_t
DesktopSettingsPrivate::_WriteSettings(const BPath& path,
	const BMessage& settings)
{
	BString relative;
	status_t status = _RelativePath(path, relative);
	if (status != B_OK)
		return status;

	ssize_t size = settings.FlattenedSize();
	if (size <= 0)
		return B_BAD_VALUE;
	char* buffer = (char*)malloc(size);
	if (buffer == NULL)
		return B_NO_MEMORY;
	status = settings.Flatten(buffer, size);
	if (status == B_OK) {
		status = r5_admin_replace_home_file(fSettingsHome.String(),
			relative.String(), buffer, size, 0644);
	}
	free(buffer);
	return status;
}
// SPDX-SnippetEnd


status_t
DesktopSettingsPrivate::_Load()
{
	// TODO: add support for old app_server_settings file as well

	fFontSettingsLoadStatus = B_NO_INIT;

	BPath basePath;
	status_t status = _GetPath(basePath);
	if (status < B_OK)
		return status;

	// read workspaces settings

	BPath path(basePath);
	path.Append("workspaces");

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BMallocIO file;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status = _ReadSettings(path, file);
// SPDX-SnippetEnd
	if (status == B_OK) {
		BMessage settings;
		status = settings.Unflatten(&file);
		if (status == B_OK) {
			int32 columns;
			int32 rows;
			if (settings.FindInt32("columns", &columns) == B_OK
				&& settings.FindInt32("rows", &rows) == B_OK) {
				_ValidateWorkspacesLayout(columns, rows);
				fWorkspacesColumns = columns;
				fWorkspacesRows = rows;
			}

			int32 i = 0;
			while (i < kMaxWorkspaces && settings.FindMessage("workspace",
					i, &fWorkspaceMessages[i]) == B_OK) {
				i++;
			}
		}
	}

	// read font settings

	path = basePath;
	path.Append("fonts");

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status = _ReadSettings(path, file);
// SPDX-SnippetEnd
	if (status == B_OK) {
		BMessage settings;
		status = settings.Unflatten(&file);
		if (status != B_OK) {
			fFontSettingsLoadStatus = status;
		} else if (gFontManager->Lock()) {
			const char* family;
			const char* style;
			float size;
			status_t status = B_OK;

			if (settings.FindString("plain family", &family) == B_OK
				&& settings.FindString("plain style", &style) == B_OK
				&& settings.FindFloat("plain size", &size) == B_OK) {
				FontStyle* fontStyle = gFontManager->GetStyle(family, style);
				fPlainFont.SetStyle(fontStyle);
				fPlainFont.SetSize(size);
			} else
				status = B_ERROR;

			if (settings.FindString("bold family", &family) == B_OK
				&& settings.FindString("bold style", &style) == B_OK
				&& settings.FindFloat("bold size", &size) == B_OK) {
				FontStyle* fontStyle = gFontManager->GetStyle(family, style);
				fBoldFont.SetStyle(fontStyle);
				fBoldFont.SetSize(size);
			} else
				status = B_ERROR;

			if (settings.FindString("fixed family", &family) == B_OK
				&& settings.FindString("fixed style", &style) == B_OK
				&& settings.FindFloat("fixed size", &size) == B_OK) {
				FontStyle* fontStyle = gFontManager->GetStyle(family, style);
				if (fontStyle != NULL && (fontStyle->IsFixedWidth()
						|| fontStyle->IsFullAndHalfFixed()))
					fFixedFont.SetStyle(fontStyle);
				fFixedFont.SetSize(size);
			} else
				status = B_ERROR;

			int32 hinting;
			if (settings.FindInt32("hinting", &hinting) == B_OK)
				gDefaultHintingMode = hinting;

			gFontManager->Unlock();

			fFontSettingsLoadStatus = status;
		} else
			fFontSettingsLoadStatus = EWOULDBLOCK;
	} else
		fFontSettingsLoadStatus = status;

	// read mouse settings

	path = basePath;
	path.Append("mouse");

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status = _ReadSettings(path, file);
// SPDX-SnippetEnd
	if (status == B_OK) {
		BMessage settings;
		status = settings.Unflatten(&file);
		if (status == B_OK) {
			int32 mode;
			if (settings.FindInt32("mode", &mode) == B_OK)
				fMouseMode = (mode_mouse)mode;

			int32 focusFollowsMouseMode;
			if (settings.FindInt32("focus follows mouse mode",
					&focusFollowsMouseMode) == B_OK) {
				fFocusFollowsMouseMode
					= (mode_focus_follows_mouse)focusFollowsMouseMode;
			}

			bool acceptFirstClick;
			if (settings.FindBool("accept first click", &acceptFirstClick)
					== B_OK) {
				fAcceptFirstClick = acceptFirstClick;
			}
		}
	}

	// read appearance settings

	path = basePath;
	path.Append("appearance");

	bool hasControlLook = false;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status = _ReadSettings(path, file);
// SPDX-SnippetEnd
	if (status == B_OK) {
		BMessage settings;
		status = settings.Unflatten(&file);
		if (status == B_OK) {
			// menus
			float fontSize;
			if (settings.FindFloat("font size", &fontSize) == B_OK)
				fMenuInfo.font_size = fontSize;

			const char* fontFamily;
			if (settings.FindString("font family", &fontFamily) == B_OK)
				strlcpy(fMenuInfo.f_family, fontFamily, B_FONT_FAMILY_LENGTH);

			const char* fontStyle;
			if (settings.FindString("font style", &fontStyle) == B_OK)
				strlcpy(fMenuInfo.f_style, fontStyle, B_FONT_STYLE_LENGTH);

			rgb_color bgColor;
			if (settings.FindInt32("bg color", (int32*)&bgColor) == B_OK)
				fMenuInfo.background_color = bgColor;

			int32 separator;
			if (settings.FindInt32("separator", &separator) == B_OK)
				fMenuInfo.separator = separator;

			bool clickToOpen;
			if (settings.FindBool("click to open", &clickToOpen) == B_OK)
				fMenuInfo.click_to_open = clickToOpen;

			bool triggersAlwaysShown;
			if (settings.FindBool("triggers always shown", &triggersAlwaysShown)
					 == B_OK) {
				fMenuInfo.triggers_always_shown = triggersAlwaysShown;
			}

			// scrollbars
			bool proportional;
			if (settings.FindBool("proportional", &proportional) == B_OK)
				fScrollBarInfo.proportional = proportional;

			bool doubleArrows;
			if (settings.FindBool("double arrows", &doubleArrows) == B_OK)
				fScrollBarInfo.double_arrows = doubleArrows;

			int32 knob;
			if (settings.FindInt32("knob", &knob) == B_OK)
				fScrollBarInfo.knob = knob;

			int32 minKnobSize;
			if (settings.FindInt32("min knob size", &minKnobSize) == B_OK)
				fScrollBarInfo.min_knob_size = minKnobSize;

			// subpixel font rendering
			bool subpix;
			if (settings.FindBool("subpixel antialiasing", &subpix) == B_OK)
				gSubpixelAntialiasing = subpix;

			int8 averageWeight;
			if (settings.FindInt8("subpixel average weight", &averageWeight)
					== B_OK) {
				gSubpixelAverageWeight = averageWeight;
			}

			bool subpixelOrdering;
			if (settings.FindBool("subpixel ordering", &subpixelOrdering)
					== B_OK) {
				gSubpixelOrderingRGB = subpixelOrdering;
			}

			const char* controlLook;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (settings.FindString("control look", &controlLook) == B_OK
				&& (controlLook[0] == '\0'
					|| r5_add_on_path_is_trusted(controlLook))) {
// SPDX-SnippetEnd
				fControlLook = controlLook;
				hasControlLook = true;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// M11 step 4: <WindowEffects.h>. A missing key keeps the default.
			bool effect;
			if (settings.FindBool("window shadow", &effect) == B_OK) {
				if (effect)
					fWindowEffects |= kWindowEffectShadow;
				else
					fWindowEffects &= ~(uint32)kWindowEffectShadow;
			}
			if (settings.FindBool("window frosted glass", &effect) == B_OK) {
				if (effect)
					fWindowEffects |= kWindowEffectFrostedGlass;
				else
					fWindowEffects &= ~(uint32)kWindowEffectFrostedGlass;
			}
			if (settings.FindBool("window animations", &effect) == B_OK) {
				if (effect)
					fWindowEffects |= kWindowEffectAnimations;
				else
					fWindowEffects &= ~(uint32)kWindowEffectAnimations;
			}
			gWindowEffects = fWindowEffects;
			int32 strength;
			if (settings.FindInt32("window effect strength", &strength)
					== B_OK) {
				fWindowEffectStrength = window_effect_strength_valid(strength);
				gWindowEffectStrength = fWindowEffectStrength;
			}
// SPDX-SnippetEnd

			// colors
			for (int32 i = 0; i < kColorWhichCount; i++) {
				char colorName[12];
				snprintf(colorName, sizeof(colorName), "color%" B_PRId32,
					(int32)index_to_color_which(i));

				if (settings.FindInt32(colorName, (int32*)&fShared.colors[i]) != B_OK) {
					// Set obviously bad value so the Appearance app can detect it
					fShared.colors[i] = B_TRANSPARENT_COLOR;
				}
			}
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Default R5 theme: square modern controls when no control look was saved.
	if (!hasControlLook) {
		BPath lookPath;
		if (find_directory(B_SYSTEM_ADDONS_DIRECTORY, &lookPath) == B_OK
			&& lookPath.Append("control_look/R5ControlLook") == B_OK) {
			fControlLook = lookPath.Path();
		}
	}
// SPDX-SnippetEnd

	// read dragger settings

	path = basePath;
	path.Append("dragger");

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status = _ReadSettings(path, file);
// SPDX-SnippetEnd
	if (status == B_OK) {
		BMessage settings;
		status = settings.Unflatten(&file);
		if (status == B_OK) {
			if (settings.FindBool("show", &fShowAllDraggers) != B_OK)
				fShowAllDraggers = true;
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// display scaling

	path = basePath;
	path.Append("display_scale");

	status = _ReadSettings(path, file);
	if (status == B_OK && fScreenScales.Unflatten(&file) != B_OK)
		fScreenScales.MakeEmpty();
// SPDX-SnippetEnd

	return B_OK;
}


status_t
DesktopSettingsPrivate::Save(uint32 mask)
{
#if TEST_MODE
	return B_OK;
#endif

	BPath basePath;
	status_t status = _GetPath(basePath);
	if (status != B_OK)
		return status;

	if (mask & kWorkspacesSettings) {
		BPath path(basePath);
		if (path.Append("workspaces") == B_OK) {
			BMessage settings('asws');
			settings.AddInt32("columns", fWorkspacesColumns);
			settings.AddInt32("rows", fWorkspacesRows);

			for (int32 i = 0; i < kMaxWorkspaces; i++) {
				settings.AddMessage("workspace", &fWorkspaceMessages[i]);
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status = _WriteSettings(path, settings);
// SPDX-SnippetEnd
		}
	}

	if (mask & kFontSettings) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// chosen now: Desktop does not follow the screen with them any more
		fFontSettingsLoadStatus = B_OK;
// SPDX-SnippetEnd
		BPath path(basePath);
		if (path.Append("fonts") == B_OK) {
			BMessage settings('asfn');

			settings.AddString("plain family", fPlainFont.Family());
			settings.AddString("plain style", fPlainFont.Style());
			settings.AddFloat("plain size", fPlainFont.Size());

			settings.AddString("bold family", fBoldFont.Family());
			settings.AddString("bold style", fBoldFont.Style());
			settings.AddFloat("bold size", fBoldFont.Size());

			settings.AddString("fixed family", fFixedFont.Family());
			settings.AddString("fixed style", fFixedFont.Style());
			settings.AddFloat("fixed size", fFixedFont.Size());

			settings.AddInt32("hinting", gDefaultHintingMode);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status = _WriteSettings(path, settings);
// SPDX-SnippetEnd
		}
	}

	if (mask & kMouseSettings) {
		BPath path(basePath);
		if (path.Append("mouse") == B_OK) {
			BMessage settings('asms');
			settings.AddInt32("mode", (int32)fMouseMode);
			settings.AddInt32("focus follows mouse mode",
				(int32)fFocusFollowsMouseMode);
			settings.AddBool("accept first click", fAcceptFirstClick);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status = _WriteSettings(path, settings);
// SPDX-SnippetEnd
		}
	}

	if (mask & kDraggerSettings) {
		BPath path(basePath);
		if (path.Append("dragger") == B_OK) {
			BMessage settings('asdg');
			settings.AddBool("show", fShowAllDraggers);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status = _WriteSettings(path, settings);
// SPDX-SnippetEnd
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (mask & kDisplayScaleSettings) {
		BPath path(basePath);
		if (path.Append("display_scale") == B_OK)
			status = _WriteSettings(path, fScreenScales);
	}

// SPDX-SnippetEnd
	if (mask & kAppearanceSettings) {
		BPath path(basePath);
		if (path.Append("appearance") == B_OK) {
			BMessage settings('aslk');
			settings.AddFloat("font size", fMenuInfo.font_size);
			settings.AddString("font family", fMenuInfo.f_family);
			settings.AddString("font style", fMenuInfo.f_style);
			settings.AddInt32("bg color",
				(const int32&)fMenuInfo.background_color);
			settings.AddInt32("separator", fMenuInfo.separator);
			settings.AddBool("click to open", fMenuInfo.click_to_open);
			settings.AddBool("triggers always shown",
				fMenuInfo.triggers_always_shown);

			settings.AddBool("proportional", fScrollBarInfo.proportional);
			settings.AddBool("double arrows", fScrollBarInfo.double_arrows);
			settings.AddInt32("knob", fScrollBarInfo.knob);
			settings.AddInt32("min knob size", fScrollBarInfo.min_knob_size);

			settings.AddBool("subpixel antialiasing", gSubpixelAntialiasing);
			settings.AddInt8("subpixel average weight", gSubpixelAverageWeight);
			settings.AddBool("subpixel ordering", gSubpixelOrderingRGB);

			settings.AddString("control look", fControlLook);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			settings.AddBool("window shadow",
				(fWindowEffects & kWindowEffectShadow) != 0);
			settings.AddBool("window frosted glass",
				(fWindowEffects & kWindowEffectFrostedGlass) != 0);
			settings.AddBool("window animations",
				(fWindowEffects & kWindowEffectAnimations) != 0);
			settings.AddInt32("window effect strength", fWindowEffectStrength);
// SPDX-SnippetEnd

			for (int32 i = 0; i < kColorWhichCount; i++) {
				char colorName[12];
				snprintf(colorName, sizeof(colorName), "color%" B_PRId32,
					(int32)index_to_color_which(i));
				settings.AddInt32(colorName, (const int32&)fShared.colors[i]);
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status = _WriteSettings(path, settings);
// SPDX-SnippetEnd
		}
	}

	return status;
}


void
DesktopSettingsPrivate::SetDefaultPlainFont(const ServerFont &font)
{
	fPlainFont = font;
	Save(kFontSettings);
}


const ServerFont &
DesktopSettingsPrivate::DefaultPlainFont() const
{
	return fPlainFont;
}


void
DesktopSettingsPrivate::SetDefaultBoldFont(const ServerFont &font)
{
	fBoldFont = font;
	Save(kFontSettings);
}


const ServerFont &
DesktopSettingsPrivate::DefaultBoldFont() const
{
	return fBoldFont;
}


void
DesktopSettingsPrivate::SetDefaultFixedFont(const ServerFont &font)
{
	fFixedFont = font;
	Save(kFontSettings);
}


const ServerFont &
DesktopSettingsPrivate::DefaultFixedFont() const
{
	return fFixedFont;
}


void
DesktopSettingsPrivate::SetScrollBarInfo(const scroll_bar_info& info)
{
	fScrollBarInfo = info;
	Save(kAppearanceSettings);
}


const scroll_bar_info&
DesktopSettingsPrivate::ScrollBarInfo() const
{
	return fScrollBarInfo;
}


void
DesktopSettingsPrivate::SetMenuInfo(const menu_info& info)
{
	fMenuInfo = info;
	// Also update the ui_color
	SetUIColor(B_MENU_BACKGROUND_COLOR, info.background_color);
		// SetUIColor already saves the settings
}


const menu_info&
DesktopSettingsPrivate::MenuInfo() const
{
	return fMenuInfo;
}


void
DesktopSettingsPrivate::SetMouseMode(const mode_mouse mode)
{
	fMouseMode = mode;
	Save(kMouseSettings);
}


void
DesktopSettingsPrivate::SetFocusFollowsMouseMode(mode_focus_follows_mouse mode)
{
	fFocusFollowsMouseMode = mode;
	Save(kMouseSettings);
}


mode_mouse
DesktopSettingsPrivate::MouseMode() const
{
	return fMouseMode;
}


mode_focus_follows_mouse
DesktopSettingsPrivate::FocusFollowsMouseMode() const
{
	return fFocusFollowsMouseMode;
}


void
DesktopSettingsPrivate::SetAcceptFirstClick(const bool acceptFirstClick)
{
	fAcceptFirstClick = acceptFirstClick;
	Save(kMouseSettings);
}


bool
DesktopSettingsPrivate::AcceptFirstClick() const
{
	return fAcceptFirstClick;
}


void
DesktopSettingsPrivate::SetShowAllDraggers(bool show)
{
	fShowAllDraggers = show;
	Save(kDraggerSettings);
}


bool
DesktopSettingsPrivate::ShowAllDraggers() const
{
	return fShowAllDraggers;
}


void
DesktopSettingsPrivate::SetWorkspacesLayout(int32 columns, int32 rows)
{
	_ValidateWorkspacesLayout(columns, rows);
	fWorkspacesColumns = columns;
	fWorkspacesRows = rows;

	Save(kWorkspacesSettings);
}


int32
DesktopSettingsPrivate::WorkspacesCount() const
{
	return fWorkspacesColumns * fWorkspacesRows;
}


int32
DesktopSettingsPrivate::WorkspacesColumns() const
{
	return fWorkspacesColumns;
}


int32
DesktopSettingsPrivate::WorkspacesRows() const
{
	return fWorkspacesRows;
}


void
DesktopSettingsPrivate::SetWorkspacesMessage(int32 index, BMessage& message)
{
	if (index < 0 || index >= kMaxWorkspaces)
		return;

	fWorkspaceMessages[index] = message;
}


const BMessage*
DesktopSettingsPrivate::WorkspacesMessage(int32 index) const
{
	if (index < 0 || index >= kMaxWorkspaces)
		return NULL;

	return &fWorkspaceMessages[index];
}


void
DesktopSettingsPrivate::SetUIColor(color_which which, const rgb_color color,
									bool* changed)
{
	int32 index = color_which_to_index(which);
	if (index < 0 || index >= kColorWhichCount)
		return;

	if (changed != NULL)
		*changed = fShared.colors[index] != color;

	fShared.colors[index] = color;
	// TODO: deprecate the background_color member of the menu_info struct,
	// otherwise we have to keep this duplication...
	if (which == B_MENU_BACKGROUND_COLOR)
		fMenuInfo.background_color = color;

	Save(kAppearanceSettings);
}


void
DesktopSettingsPrivate::SetUIColors(const BMessage& colors, bool* changed)
{
	int32 count = colors.CountNames(B_RGB_32_BIT_TYPE);
	if (count <= 0)
		return;

	int32 index = 0;
	int32 colorIndex = 0;
	char* name = NULL;
	type_code type;
	rgb_color color;
	color_which which = B_NO_COLOR;

	while (colors.GetInfo(B_RGB_32_BIT_TYPE, index, &name, &type) == B_OK) {
		which = which_ui_color(name);
		colorIndex = color_which_to_index(which);
		if (colorIndex < 0 || colorIndex >= kColorWhichCount
			|| colors.FindColor(name, &color) != B_OK) {
			if (changed != NULL)
				changed[index] = false;

			++index;
			continue;
		}

		if (changed != NULL)
			changed[index] = fShared.colors[colorIndex] != color;

		fShared.colors[colorIndex] = color;

		if (which == (int32)B_MENU_BACKGROUND_COLOR)
			fMenuInfo.background_color = color;

		++index;
	}

	Save(kAppearanceSettings);
}


rgb_color
DesktopSettingsPrivate::UIColor(color_which which) const
{
	static const rgb_color invalidColor = {0, 0, 0, 0};
	int32 index = color_which_to_index(which);
	if (index < 0 || index >= kColorWhichCount)
		return invalidColor;

	return fShared.colors[index];
}


void
DesktopSettingsPrivate::SetSubpixelAntialiasing(bool subpix)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// string widths can change (Desktop.cpp)
	r5_font_generation_changed();
// SPDX-SnippetEnd
	gSubpixelAntialiasing = subpix;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	r5_font_generation_changed();
// SPDX-SnippetEnd
	Save(kAppearanceSettings);
}


bool
DesktopSettingsPrivate::SubpixelAntialiasing() const
{
	return gSubpixelAntialiasing;
}


void
DesktopSettingsPrivate::SetHinting(uint8 hinting)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// string widths can change (Desktop.cpp)
	r5_font_generation_changed();
// SPDX-SnippetEnd
	gDefaultHintingMode = hinting;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	r5_font_generation_changed();
// SPDX-SnippetEnd
	Save(kFontSettings);
}


uint8
DesktopSettingsPrivate::Hinting() const
{
	return gDefaultHintingMode;
}


void
DesktopSettingsPrivate::SetSubpixelAverageWeight(uint8 averageWeight)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// string widths can change (Desktop.cpp)
	r5_font_generation_changed();
// SPDX-SnippetEnd
	gSubpixelAverageWeight = averageWeight;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	r5_font_generation_changed();
// SPDX-SnippetEnd
	Save(kAppearanceSettings);
}


uint8
DesktopSettingsPrivate::SubpixelAverageWeight() const
{
	return gSubpixelAverageWeight;
}


void
DesktopSettingsPrivate::SetSubpixelOrderingRegular(bool subpixelOrdering)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// string widths can change (Desktop.cpp)
	r5_font_generation_changed();
// SPDX-SnippetEnd
	gSubpixelOrderingRGB = subpixelOrdering;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	r5_font_generation_changed();
// SPDX-SnippetEnd
	Save(kAppearanceSettings);
}


bool
DesktopSettingsPrivate::IsSubpixelOrderingRegular() const
{
	return gSubpixelOrderingRGB;
}


status_t
DesktopSettingsPrivate::SetControlLook(const char* path)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Every team on this desktop loads the control look, uid 0 services
	// too (audit R1): only one in the system folders, or Haiku's built-in
	// one (an empty path).
	if (path == NULL)
		return B_BAD_VALUE;
	if (path[0] != '\0' && !r5_add_on_path_is_trusted(path)) {
		syslog(LOG_WARNING, "app_server: control look %s refused: only a "
			"control look in the system folders can be used\n", path);
		return B_NOT_ALLOWED;
	}
// SPDX-SnippetEnd
	fControlLook = path;
	return Save(kAppearanceSettings);
}


const BString&
DesktopSettingsPrivate::ControlLook() const
{
	return fControlLook;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
status_t
DesktopSettingsPrivate::SetWindowEffects(uint32 effects)
{
	fWindowEffects = effects & kWindowEffectsAll;
	gWindowEffects = fWindowEffects;
	return Save(kAppearanceSettings);
}


uint32
DesktopSettingsPrivate::WindowEffects() const
{
	return fWindowEffects;
}


status_t
DesktopSettingsPrivate::SetWindowEffectStrength(int32 strength)
{
	fWindowEffectStrength = window_effect_strength_valid(strength);
	gWindowEffectStrength = fWindowEffectStrength;
	return Save(kAppearanceSettings);
}


int32
DesktopSettingsPrivate::WindowEffectStrength() const
{
	return fWindowEffectStrength;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
DesktopSettingsPrivate::SetScreenScale(const char* key, int32 percent)
{
	BMessage entry;
	for (int32 i = 0; fScreenScales.FindMessage("scale", i, &entry) == B_OK;
			i++) {
		if (strcmp(entry.GetString("monitor", ""), key) == 0)
			fScreenScales.RemoveData("scale", i--);
	}
	if (percent != 0) {
		BMessage scale;
		scale.AddString("monitor", key);
		scale.AddInt32("percent", percent);
		fScreenScales.AddMessage("scale", &scale);
	}
	return Save(kDisplayScaleSettings);
}


int32
DesktopSettingsPrivate::ScreenScale(const char* key) const
{
	BMessage entry;
	for (int32 i = 0; fScreenScales.FindMessage("scale", i, &entry) == B_OK;
			i++) {
		if (strcmp(entry.GetString("monitor", ""), key) != 0)
			continue;
		int32 percent = entry.GetInt32("percent", 0);
		return r5_scale_is_step(percent) ? percent : 0;
	}
	return 0;
}


status_t
DesktopSettingsPrivate::SetScreenWhite(const char* key, int32 white)
{
	// in the same file as the scale
	BMessage entry;
	for (int32 i = 0; fScreenScales.FindMessage("white", i, &entry) == B_OK;
			i++) {
		if (strcmp(entry.GetString("monitor", ""), key) == 0)
			fScreenScales.RemoveData("white", i--);
	}
	if (white != 0) {
		BMessage light;
		light.AddString("monitor", key);
		light.AddInt32("light", white);
		fScreenScales.AddMessage("white", &light);
	}
	return Save(kDisplayScaleSettings);
}


int32
DesktopSettingsPrivate::ScreenWhite(const char* key) const
{
	BMessage entry;
	for (int32 i = 0; fScreenScales.FindMessage("white", i, &entry) == B_OK;
			i++) {
		if (strcmp(entry.GetString("monitor", ""), key) == 0)
			return entry.GetInt32("light", 0);
	}
	return 0;
}
// SPDX-SnippetEnd


void
DesktopSettingsPrivate::_ValidateWorkspacesLayout(int32& columns,
	int32& rows) const
{
	if (columns < 1)
		columns = 1;
	if (rows < 1)
		rows = 1;

	if (columns * rows > kMaxWorkspaces) {
		// Revert to defaults in case of invalid settings
		columns = 2;
		rows = 2;
	}
}


//	#pragma mark - read access


DesktopSettings::DesktopSettings(Desktop* desktop)
	:
	fSettings(desktop->fSettings.Get())
{

}


void
DesktopSettings::GetDefaultPlainFont(ServerFont &font) const
{
	font = fSettings->DefaultPlainFont();
}


void
DesktopSettings::GetDefaultBoldFont(ServerFont &font) const
{
	font = fSettings->DefaultBoldFont();
}


void
DesktopSettings::GetDefaultFixedFont(ServerFont &font) const
{
	font = fSettings->DefaultFixedFont();
}


void
DesktopSettings::GetScrollBarInfo(scroll_bar_info& info) const
{
	info = fSettings->ScrollBarInfo();
}


void
DesktopSettings::GetMenuInfo(menu_info& info) const
{
	info = fSettings->MenuInfo();
}


mode_mouse
DesktopSettings::MouseMode() const
{
	return fSettings->MouseMode();
}


mode_focus_follows_mouse
DesktopSettings::FocusFollowsMouseMode() const
{
	return fSettings->FocusFollowsMouseMode();
}


bool
DesktopSettings::AcceptFirstClick() const
{
	return fSettings->AcceptFirstClick();
}


bool
DesktopSettings::ShowAllDraggers() const
{
	return fSettings->ShowAllDraggers();
}


int32
DesktopSettings::WorkspacesCount() const
{
	return fSettings->WorkspacesCount();
}


int32
DesktopSettings::WorkspacesColumns() const
{
	return fSettings->WorkspacesColumns();
}


int32
DesktopSettings::WorkspacesRows() const
{
	return fSettings->WorkspacesRows();
}


const BMessage*
DesktopSettings::WorkspacesMessage(int32 index) const
{
	return fSettings->WorkspacesMessage(index);
}


rgb_color
DesktopSettings::UIColor(color_which which) const
{
	return fSettings->UIColor(which);
}


bool
DesktopSettings::SubpixelAntialiasing() const
{
	return fSettings->SubpixelAntialiasing();
}


uint8
DesktopSettings::Hinting() const
{
	return fSettings->Hinting();
}


uint8
DesktopSettings::SubpixelAverageWeight() const
{
	return fSettings->SubpixelAverageWeight();
}


bool
DesktopSettings::IsSubpixelOrderingRegular() const
{
	// True corresponds to RGB, false means BGR
	return fSettings->IsSubpixelOrderingRegular();
}


const BString&
DesktopSettings::ControlLook() const
{
	return fSettings->ControlLook();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
uint32
DesktopSettings::WindowEffects() const
{
	return fSettings->WindowEffects();
}


int32
DesktopSettings::WindowEffectStrength() const
{
	return fSettings->WindowEffectStrength();
}
// SPDX-SnippetEnd

//	#pragma mark - write access


LockedDesktopSettings::LockedDesktopSettings(Desktop* desktop)
	:
	DesktopSettings(desktop),
	fDesktop(desktop),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Ian (idumych)
// SPDX-License-Identifier: MIT
	fFontsChanged(false)
// SPDX-SnippetEnd
{
#if DEBUG
	if (desktop->fWindowLock.IsReadLocked())
		debugger("desktop read locked when trying to change settings");
#endif

	fDesktop->LockAllWindows();
}


LockedDesktopSettings::~LockedDesktopSettings()
{
	fDesktop->UnlockAllWindows();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Ian (idumych)
// SPDX-License-Identifier: MIT
	// Not while holding the lock: a window whose port is full can only drain
	// it once it gets the lock itself.
	if (fFontsChanged)
		fDesktop->BroadcastToAllWindows(AS_SYSTEM_FONT_CHANGED);
// SPDX-SnippetEnd
}


void
LockedDesktopSettings::SetDefaultPlainFont(const ServerFont &font)
{
	fSettings->SetDefaultPlainFont(font);
}


void
LockedDesktopSettings::SetDefaultBoldFont(const ServerFont &font)
{
	fSettings->SetDefaultBoldFont(font);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Ian (idumych)
// SPDX-License-Identifier: MIT
	fFontsChanged = true;
// SPDX-SnippetEnd
}


void
LockedDesktopSettings::SetDefaultFixedFont(const ServerFont &font)
{
	fSettings->SetDefaultFixedFont(font);
}


void
LockedDesktopSettings::SetScrollBarInfo(const scroll_bar_info& info)
{
	fSettings->SetScrollBarInfo(info);
}


void
LockedDesktopSettings::SetMenuInfo(const menu_info& info)
{
	fSettings->SetMenuInfo(info);
}


void
LockedDesktopSettings::SetMouseMode(const mode_mouse mode)
{
	fSettings->SetMouseMode(mode);
}


void
LockedDesktopSettings::SetFocusFollowsMouseMode(mode_focus_follows_mouse mode)
{
	fSettings->SetFocusFollowsMouseMode(mode);
}


void
LockedDesktopSettings::SetAcceptFirstClick(const bool acceptFirstClick)
{
	fSettings->SetAcceptFirstClick(acceptFirstClick);
}


void
LockedDesktopSettings::SetShowAllDraggers(bool show)
{
	fSettings->SetShowAllDraggers(show);
}


void
LockedDesktopSettings::SetUIColors(const BMessage& colors, bool* changed)
{
	fSettings->SetUIColors(colors, &changed[0]);
}


void
LockedDesktopSettings::SetSubpixelAntialiasing(bool subpix)
{
	fSettings->SetSubpixelAntialiasing(subpix);
}


void
LockedDesktopSettings::SetHinting(uint8 hinting)
{
	fSettings->SetHinting(hinting);
}


void
LockedDesktopSettings::SetSubpixelAverageWeight(uint8 averageWeight)
{
	fSettings->SetSubpixelAverageWeight(averageWeight);
}

void
LockedDesktopSettings::SetSubpixelOrderingRegular(bool subpixelOrdering)
{
	fSettings->SetSubpixelOrderingRegular(subpixelOrdering);
}


status_t
LockedDesktopSettings::SetControlLook(const char* path)
{
	return fSettings->SetControlLook(path);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
status_t
LockedDesktopSettings::SetWindowEffects(uint32 effects)
{
	return fSettings->SetWindowEffects(effects);
}


status_t
LockedDesktopSettings::SetWindowEffectStrength(int32 strength)
{
	return fSettings->SetWindowEffectStrength(strength);
}
// SPDX-SnippetEnd
