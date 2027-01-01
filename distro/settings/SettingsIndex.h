/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETTINGS_INDEX_H
#define R5_SETTINGS_INDEX_H


#include <SupportDefs.h>


class SettingsManager;


/*!	The index of the pages (docs/design/DESKBAR-MENU.md, decision D2):
	~/config/cache/r5-settings/pages, a flattened BMessage with the string
	"language" (the first preferred language), the int64 "newest" (the
	newest modification time of the add-ons/Settings folders, their files
	and settings-index, in seconds), the floats "icon side" (r5_settings_page_icon_side())
	and "icon scale" (r5_sharp_scale()) and, per page in list order, the
	strings "id", "name", "description" and "keywords" (what the search of
	this window compares) and the message "icon" (the page's icon, an archived
	BBitmap, or empty). On a scaled desktop "icon" also holds the message
	"sharp", its archived sharp picture.
	libr5ui's r5_settings_find_pages() reads it; Deskbar never
	loads a Settings add-on. Written every time Settings has loaded its
	add-ons, and by settings-index (SettingsIndexApp.cpp), the background
	program r5_settings_find_pages() starts.
*/
status_t write_settings_index(SettingsManager* manager);


#endif
