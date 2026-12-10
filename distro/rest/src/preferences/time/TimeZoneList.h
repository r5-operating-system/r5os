/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The time zone list of the Time preference, shared with the installer's
 * location step (issue #5222). Private source: the installer compiles this
 * file, TimeZoneListItem.cpp and TimeZoneListView.cpp from here, as the
 * installer's pill compiles the Keymap preference's Keymap class.
 */
#ifndef TIME_ZONE_LIST_H
#define TIME_ZONE_LIST_H


#include <SupportDefs.h>


class BOutlineListView;
class TimeZoneListItem;


namespace BPrivate {


// Fills the empty list with Time's zones: the regions, the countries and,
// for a country with more than one, its zones, sorted by name. With a
// filter, only the zones whose region, country, zone name or city (the
// last part of the zone's ID, such as "Amsterdam") contains it, case
// ignored, with their region and country open. Returns the item of the
// zone with the ID selectedID, with its region and country open, or NULL
// when it is not in the list.
TimeZoneListItem*	FillTimeZoneList(BOutlineListView* list,
						const char* selectedID, const char* filter = NULL);


}	// namespace BPrivate


#endif	// TIME_ZONE_LIST_H
