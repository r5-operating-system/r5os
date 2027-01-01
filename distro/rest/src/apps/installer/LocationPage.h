/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef LOCATION_PAGE_H
#define LOCATION_PAGE_H


#include <String.h>
#include <View.h>

class BCheckBox;
class BMenuField;
class BMessage;
class BOutlineListView;
class BStringView;
class TimeZoneListItem;

namespace BAppearanceKit {
	class BTextField;
}


// What the controls send to the window; it calls the matching function here
// and then looks at its Next button.
enum {
	kMsgZoneSearch		= 'r5zs',
	kMsgZoneChosen		= 'r5zc',
	kMsgKeymapChosen	= 'r5km'
};


/*!	"Choose your location and keyboard" (issue #5222): the zone list as in
	Time with a search field, the chosen zone's name under it, automatic
	time and the keyboard. The zone is only written to the new disk; the
	keyboard is used at once, as the pill's.
*/
class LocationPage : public BView {
public:
								LocationPage(BHandler* target);

			void				Shown();
			bool				HasZone() const;

			void				FillZoneList();
			void				ZoneChosen();
			void				FillKeymapMenu();
			void				KeymapChosen(BMessage* message);

			BString				LocationLine() const;
			BString				KeymapLine() const;
			void				AddChoices(BMessage& choices) const;

			void				SaveState(BMessage& state) const;
			void				RestoreState(const BMessage& state);

private:
			void				_SetZoneLabel(TimeZoneListItem* item);

			// The window: the keymap menu is filled before the page is in it.
			BHandler*			fTarget;
			BAppearanceKit::BTextField* fZoneSearch;
			BOutlineListView*	fZoneList;
			BStringView*		fZoneLine;
			BCheckBox*			fAutoTime;
			BMenuField*			fKeymapField;
			BString				fZoneID;
			BString				fZoneLabel;
};


#endif	// LOCATION_PAGE_H
