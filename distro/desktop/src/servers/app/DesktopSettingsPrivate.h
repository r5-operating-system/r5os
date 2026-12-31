/*
 * Copyright 2005-2015, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 *		Andrej Spielmann, <andrej.spielmann@seh.ox.ac.uk>
 *		Joseph Groover <looncraz@looncraz.net>
 */
#ifndef DESKTOP_SETTINGS_PRIVATE_H
#define DESKTOP_SETTINGS_PRIVATE_H


#include "DesktopSettings.h"

#include <Locker.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DataIO.h>
// SPDX-SnippetEnd

#include "ServerFont.h"


struct server_read_only_memory;


class DesktopSettingsPrivate {
public:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
								DesktopSettingsPrivate(
									server_read_only_memory* shared,
									uid_t userID = 0);
// SPDX-SnippetEnd
								~DesktopSettingsPrivate();

			bool				DidLoadFontSettings() const
									{ return fFontSettingsLoadStatus == B_OK; }
			status_t			Save(uint32 mask = kAllSettings);

			void				SetDefaultPlainFont(const ServerFont& font);
			const ServerFont&	DefaultPlainFont() const;

			void				SetDefaultBoldFont(const ServerFont& font);
			const ServerFont&	DefaultBoldFont() const;

			void				SetDefaultFixedFont(const ServerFont& font);
			const ServerFont&	DefaultFixedFont() const;

			void				SetScrollBarInfo(const scroll_bar_info &info);
			const scroll_bar_info& ScrollBarInfo() const;

			void				SetMenuInfo(const menu_info &info);
			const menu_info&	MenuInfo() const;

			void				SetMouseMode(mode_mouse mode);
			mode_mouse			MouseMode() const;
			void				SetFocusFollowsMouseMode(
									mode_focus_follows_mouse mode);
			mode_focus_follows_mouse FocusFollowsMouseMode() const;
			bool				NormalMouse() const
									{ return MouseMode() == B_NORMAL_MOUSE; }
			bool				FocusFollowsMouse() const
									{ return MouseMode()
										== B_FOCUS_FOLLOWS_MOUSE; }
			bool				ClickToFocusMouse() const
									{ return MouseMode()
										== B_CLICK_TO_FOCUS_MOUSE; }
			void				SetAcceptFirstClick(bool acceptFirstClick);
			bool				AcceptFirstClick() const;

			void				SetShowAllDraggers(bool show);
			bool				ShowAllDraggers() const;

			void				SetWorkspacesLayout(int32 columns, int32 rows);
			int32				WorkspacesCount() const;
			int32				WorkspacesColumns() const;
			int32				WorkspacesRows() const;

			void				SetWorkspacesMessage(int32 index,
									BMessage& message);
			const BMessage*		WorkspacesMessage(int32 index) const;

			void				SetUIColor(color_which which,
									const rgb_color color,
									bool* changed = NULL);
			void				SetUIColors(const BMessage& colors,
									bool* changed = NULL);
									// changed must be boolean array equal in
									// size to colors' size

			rgb_color			UIColor(color_which which) const;

			void				SetSubpixelAntialiasing(bool subpix);
			bool				SubpixelAntialiasing() const;
			void				SetHinting(uint8 hinting);
			uint8				Hinting() const;
			void				SetSubpixelAverageWeight(uint8 averageWeight);
			uint8				SubpixelAverageWeight() const;
			void				SetSubpixelOrderingRegular(
									bool subpixelOrdering);
			bool				IsSubpixelOrderingRegular() const;

			status_t			SetControlLook(const char* path);
			const BString&		ControlLook() const;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// M11 step 4: <WindowEffects.h>, kept in the appearance file.
			status_t			SetWindowEffects(uint32 effects);
			uint32				WindowEffects() const;
			status_t			SetWindowEffectStrength(int32 strength);
			int32				WindowEffectStrength() const;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Display scaling: the person's choice for a monitor
			// (r5_screen_key()), in percent; 0 is no choice.
			status_t			SetScreenScale(const char* key, int32 percent);
			int32				ScreenScale(const char* key) const;
			// HDR: the person's light of ordinary white for a monitor, in
			// cd/m2; 0 is no choice.
			status_t			SetScreenWhite(const char* key, int32 white);
			int32				ScreenWhite(const char* key) const;
// SPDX-SnippetEnd

private:
			void				_SetDefaults();
			status_t			_Load();
			status_t			_GetPath(BPath& path);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The settings are in a folder the person owns, and app_server
			// is uid 0: no link is followed, nothing blocks, no root file
			// is truncated.
			status_t			_RelativePath(const BPath& path,
									BString& relative);
			status_t			_ReadSettings(const BPath& path,
									BMallocIO& data);
			status_t			_WriteSettings(const BPath& path,
									const BMessage& settings);
// SPDX-SnippetEnd
			void				_ValidateWorkspacesLayout(int32& columns,
									int32& rows) const;

			status_t			fFontSettingsLoadStatus;

			ServerFont			fPlainFont;
			ServerFont			fBoldFont;
			ServerFont			fFixedFont;

			scroll_bar_info		fScrollBarInfo;
			menu_info			fMenuInfo;
			mode_mouse			fMouseMode;
			mode_focus_follows_mouse	fFocusFollowsMouseMode;
			bool				fAcceptFirstClick;
			bool				fShowAllDraggers;
			int32				fWorkspacesColumns;
			int32				fWorkspacesRows;
			BMessage			fWorkspaceMessages[kMaxWorkspaces];
			BString				fControlLook;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			uint32				fWindowEffects;
			int32				fWindowEffectStrength;
			uid_t				fUserID;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			BString				fSettingsHome;
			// "scale": one BMessage per monitor, "monitor" and "percent"
			BMessage			fScreenScales;
// SPDX-SnippetEnd

			server_read_only_memory& fShared;
};

#endif	/* DESKTOP_SETTINGS_PRIVATE_H */
