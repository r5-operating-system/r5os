/*
 * Copyright 2004-2013 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 * SPDX-License-Identifier: MIT
 *
 * Authors:
 *		Mike Berg, mike@berg-net.us
 *		Adrien Destugues, pulkomandy@pulkomandy.ath.cx
 *		Julun, host.haiku@gmx.de
 *		Hamish Morrison, hamish@lavabit.com
 *		Philippe Saint-Pierre, stpere@gmail.com
 *		John Scipione, jscipione@gmail.com
 *		Oliver Tappe, zooey@hirschkaefer.de
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The list of TimeZoneView::_BuildZoneMenu() (ZoneView.cpp), moved here as it
// was so the installer's location step builds the same list (issue #5222).
// The filter is R5's.
#include "TimeZoneList.h"

#include <string.h>

#include <map>
#include <new>
#include <utility>
#include <vector>

#include <Catalog.h>
#include <Collator.h>
#include <Country.h>
#include <Language.h>
#include <Locale.h>
#include <LocaleRoster.h>
#include <OutlineListView.h>
#include <String.h>
#include <TimeZone.h>

#include "TimeZoneListItem.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Time"


namespace {


bool
contains(const BString& text, const char* filter)
{
	return text.IFindFirst(filter) >= 0;
}


}	// namespace
// SPDX-SnippetEnd


struct TimeZoneItemLess {
	bool operator()(const BString& first, const BString& second) const
	{
		// sort anything starting with '<' behind anything else
		if (first.ByteAt(0) == '<') {
			if (second.ByteAt(0) != '<')
				return false;
		} else if (second.ByteAt(0) == '<')
			return true;
		return fCollator.Compare(first.String(), second.String()) < 0;
	}
private:
	BCollator fCollator;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
namespace BPrivate {


TimeZoneListItem*
FillTimeZoneList(BOutlineListView* list, const char* selectedID,
	const char* filter)
{
	if (filter != NULL && filter[0] == '\0')
		filter = NULL;
	TimeZoneListItem* selectedItem = NULL;
	// The paths (see fullZoneID) of the zones the filter found.
	std::vector<BString> matches;
// SPDX-SnippetEnd

	BLanguage language;
	BLocale::Default()->GetLanguage(&language);

	// Group timezones by regions, but filter out unwanted (duplicate) regions
	// and add an additional region with generic GMT-offset timezones at the end
	typedef std::map<BString, TimeZoneListItem*, TimeZoneItemLess> ZoneItemMap;
	ZoneItemMap zoneItemMap;
	const char* kOtherRegion = B_TRANSLATE_MARK("<Other>");
	const char* kSupportedRegions[] = {
		B_TRANSLATE_MARK("Africa"),		B_TRANSLATE_MARK("America"),
		B_TRANSLATE_MARK("Antarctica"),	B_TRANSLATE_MARK("Arctic"),
		B_TRANSLATE_MARK("Asia"),		B_TRANSLATE_MARK("Atlantic"),
		B_TRANSLATE_MARK("Australia"),	B_TRANSLATE_MARK("Europe"),
		B_TRANSLATE_MARK("Indian"),		B_TRANSLATE_MARK("Pacific"),
		kOtherRegion,
		NULL
	};

	// Since the zone-map contains translated country-names (we get those from
	// ICU), we need to use translated region names in the zone-map, too:
	typedef std::map<BString, BString> TranslatedRegionMap;
	TranslatedRegionMap regionMap;
	for (const char** region = kSupportedRegions; *region != NULL; ++region) {
		BString translatedRegion = B_TRANSLATE_NOCOLLECT(*region);
		regionMap[*region] = translatedRegion;

		TimeZoneListItem* regionItem
			= new TimeZoneListItem(translatedRegion, NULL, NULL);
		regionItem->SetOutlineLevel(0);
		zoneItemMap[translatedRegion] = regionItem;
	}

	// Get all time zones
	BMessage zoneList;
	BLocaleRoster::Default()->GetAvailableTimeZonesWithRegionInfo(&zoneList);

	typedef std::map<BString, std::vector<const char*> > ZonesByCountyMap;
	ZonesByCountyMap zonesByCountryMap;
	const char* zoneID;
	BString timeZoneCode;
	for (int tz = 0; zoneList.FindString("timeZone", tz, &zoneID) == B_OK
			&& zoneList.FindString("region", tz, &timeZoneCode) == B_OK; tz++) {
		// From the global ("001") timezones, we only accept the generic GMT
		// timezones, as all the other world-zones are duplicates of others.
		if (timeZoneCode == "001" && strncmp(zoneID, "Etc/GMT", 7) != 0)
			continue;
		zonesByCountryMap[timeZoneCode].push_back(zoneID);
	}

	ZonesByCountyMap::const_iterator countryIter = zonesByCountryMap.begin();
	for (; countryIter != zonesByCountryMap.end(); ++countryIter) {
		const char* countryCode = countryIter->first.String();
		if (countryCode == NULL)
			continue;

		size_t zoneCountInCountry = countryIter->second.size();
		for (size_t tz = 0; tz < zoneCountInCountry; tz++) {
			BString zoneID(countryIter->second[tz]);
			BTimeZone* timeZone
				= new(std::nothrow) BTimeZone(zoneID, &language);
			if (timeZone == NULL)
				continue;

			int32 slashPos = zoneID.FindFirst('/');
			BString region(zoneID, slashPos);
			if (region == "Etc")
				region = kOtherRegion;

			// just accept timezones from our supported regions, others are
			// aliases and would just make the list even longer
			TranslatedRegionMap::iterator regionIter = regionMap.find(region);
			if (regionIter == regionMap.end())
				continue;

			BString fullCountryID = regionIter->second;
			BCountry* country = new(std::nothrow) BCountry(countryCode);
			if (country == NULL)
				continue;

			BString countryName;
			country->GetName(countryName);
			bool hasUsedCountry = false;
			bool countryIsRegion = countryName == regionIter->second
				|| region == kOtherRegion;
			if (!countryIsRegion)
				fullCountryID << "/" << countryName;

			BString timeZoneName;
			BString fullZoneID = fullCountryID;
			if (zoneCountInCountry > 1) {
				// we can't use the country name as timezone name, since there
				// are more than one timezones in this country - fetch the
				// localized name of the timezone and use that
				timeZoneName = timeZone->Name();
				int32 openParenthesisPos = timeZoneName.FindFirst('(');
				if (openParenthesisPos >= 0) {
					timeZoneName.Remove(0, openParenthesisPos + 1);
					int32 closeParenthesisPos = timeZoneName.FindLast(')');
					if (closeParenthesisPos >= 0)
						timeZoneName.Truncate(closeParenthesisPos);
				}
				fullZoneID << "/" << timeZoneName;
			} else {
				timeZoneName = countryName;
				fullZoneID << "/" << zoneID;
			}

			// skip duplicates
			ZoneItemMap::iterator zoneIter = zoneItemMap.find(fullZoneID);
			if (zoneIter != zoneItemMap.end()) {
				delete timeZone;
				continue;
			}

			TimeZoneListItem* countryItem = NULL;
			TimeZoneListItem* zoneItem = NULL;
			if (zoneCountInCountry > 1) {
				ZoneItemMap::iterator countryIter
					= zoneItemMap.find(fullCountryID);
				if (countryIter == zoneItemMap.end()) {
					countryItem = new TimeZoneListItem(countryName.String(),
						country, NULL);
					countryItem->SetOutlineLevel(1);
					zoneItemMap[fullCountryID] = countryItem;
					hasUsedCountry = true;
				} else
					countryItem = countryIter->second;

				zoneItem = new TimeZoneListItem(timeZoneName.String(),
					NULL, timeZone);
				zoneItem->SetOutlineLevel(countryIsRegion ? 1 : 2);
			} else {
				zoneItem = new TimeZoneListItem(timeZoneName.String(),
					country, timeZone);
				zoneItem->SetOutlineLevel(1);
				hasUsedCountry = true;
			}
			zoneItemMap[fullZoneID] = zoneItem;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			if (filter != NULL) {
				// The city: "America/New_York" is New York.
				BString city(zoneID);
				city.Remove(0, city.FindLast('/') + 1);
				city.ReplaceAll('_', ' ');
				if (contains(regionIter->second, filter)
					|| contains(countryName, filter)
					|| contains(timeZoneName, filter)
					|| contains(city, filter)) {
					matches.push_back(fullZoneID);
				}
			}

			if (selectedID != NULL && timeZone->ID() == selectedID) {
				selectedItem = zoneItem;
// SPDX-SnippetEnd
				if (countryItem != NULL)
					countryItem->SetExpanded(true);

				ZoneItemMap::iterator regionItemIter
					= zoneItemMap.find(regionIter->second);
				if (regionItemIter != zoneItemMap.end())
					regionItemIter->second->SetExpanded(true);
			}

			if (!hasUsedCountry)
				delete country;
		}
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The items in their order, before the filter.
	typedef std::vector<std::pair<BString, TimeZoneListItem*> > ItemList;
	ItemList ordered;
// SPDX-SnippetEnd
	ZoneItemMap::iterator zoneIter;
	bool lastWasCountryItem = false;
	TimeZoneListItem* currentItem = NULL;
	for (zoneIter = zoneItemMap.begin(); zoneIter != zoneItemMap.end();
			++zoneIter) {
		if (zoneIter->second->OutlineLevel() == 2 && lastWasCountryItem) {
			// Some countries (e.g. Spain and Chile) have their timezones
			// spread across different regions. As a result, there might still
			// be country items with only one timezone below them. We manually
			// filter those country items here.
			ZoneItemMap::iterator next = zoneIter;
			++next;
			if (next != zoneItemMap.end()
				&& next->second->OutlineLevel() != 2) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				// currentItem is the last one in the order.
				ordered.pop_back();
// SPDX-SnippetEnd
				zoneIter->second->SetText(currentItem->Text());
				zoneIter->second->SetCountry(currentItem->HasCountry()
					? new(std::nothrow) BCountry(currentItem->Country())
					: NULL);
				if (currentItem->HasTimeZone()) {
					zoneIter->second->SetTimeZone(new(std::nothrow)
						BTimeZone(currentItem->TimeZone()));
				}
				zoneIter->second->SetOutlineLevel(1);
				delete currentItem;
			}
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		ordered.push_back(std::make_pair(zoneIter->first, zoneIter->second));
// SPDX-SnippetEnd
		if (zoneIter->second->OutlineLevel() == 1) {
			lastWasCountryItem = true;
			currentItem = zoneIter->second;
		} else
			lastWasCountryItem = false;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Without a filter every item goes into the list. With one, a zone the
	// filter found, and the region and country above it, open.
	for (size_t i = 0; i < ordered.size(); i++) {
		const BString& path = ordered[i].first;
		TimeZoneListItem* item = ordered[i].second;
		bool keep = filter == NULL;
		for (size_t j = 0; !keep && j < matches.size(); j++) {
			const BString& match = matches[j];
			keep = match == path
				|| (match.Length() > path.Length()
					&& match.ByteAt(path.Length()) == '/'
					&& match.StartsWith(path));
		}
		if (!keep) {
			if (item == selectedItem)
				selectedItem = NULL;
			delete item;
			continue;
		}
		if (filter != NULL)
			item->SetExpanded(true);
		list->AddItem(item);
	}

	return selectedItem;
}


}	// namespace BPrivate
// SPDX-SnippetEnd
