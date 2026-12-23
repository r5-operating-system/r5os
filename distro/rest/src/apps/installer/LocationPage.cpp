/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "LocationPage.h"

#include <Catalog.h>
#include <CheckBox.h>
#include <Entry.h>
#include <GridLayout.h>
#include <GridView.h>
#include <GroupLayout.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <List.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Message.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringView.h>

#include <TextField.h>

#include "InstallLog.h"
#include "InstallViews.h"
#include "LanguageKeymap.h"
#include "TimeZoneList.h"
#include "TimeZoneListItem.h"
#include "TimeZoneListView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerWindow"


using namespace BAppearanceKit;


// UTC is chosen at first (owner, 10 Dec 2026): the zone of Time's list,
// under <Other>.
static const char* kDefaultZone = "Etc/GMT";


// #pragma mark - LocationPage


LocationPage::LocationPage(BHandler* target)
	:
	BView("location", 0),
	fTarget(target),
	fZoneID(kDefaultZone)
{
	// Mockup n3t and n3s (issue #5222). The list is the Time preference's
	// (TimeZoneList.cpp); the search field keeps only the zones whose city,
	// country or region holds the text.
	fZoneSearch = new BTextField("zoneSearch", NULL);
	fZoneSearch->SetCompact(true);
	fZoneSearch->SetPlaceholder(B_TRANSLATE("Search for a city or country"));
	fZoneSearch->SetModificationMessage(new BMessage(kMsgZoneSearch));
	float fieldHeight = fZoneSearch->MinSize().height;
	fZoneSearch->SetExplicitMaxSize(BSize(B_SIZE_UNSET, fieldHeight));

	fZoneList = new TimeZoneListView();
	fZoneList->SetSelectionMessage(new BMessage(kMsgZoneChosen));
	BScrollView* zoneScroll = new BScrollView("zoneScroll", fZoneList, 0,
		false, true);
	zoneScroll->SetExplicitMinSize(BSize(B_SIZE_UNSET, install_px(186)));
	zoneScroll->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, install_px(186)));
	fZoneLine = install_small_text("zoneLine", "");

	BView* zoneColumn = new BView("zoneColumn", 0);
	BLayoutBuilder::Group<>(zoneColumn, B_VERTICAL, 0)
		.Add(fZoneSearch)
		.AddStrut(install_px(8))
		.Add(zoneScroll)
		.AddStrut(install_px(6))
		.Add(fZoneLine);

	fAutoTime = new BCheckBox("autoTime",
		B_TRANSLATE("Set the time automatically"), NULL);
	BFont tickFont = install_font(13, true);
	fAutoTime->SetFont(&tickFont);
	fAutoTime->SetValue(B_CONTROL_ON);

	BPopUpMenu* keymapMenu = new BPopUpMenu("keymap", true, true);
	fKeymapField = new BMenuField("keymapField", NULL, keymapMenu);
	fKeymapField->SetExplicitMaxSize(BSize(install_px(260), B_SIZE_UNSET));
	FillKeymapMenu();

	BGridView* form = new BGridView(install_px(14), install_px(12));
	BGridLayout* grid = form->GridLayout();
	// The labels as on the account screen: in a box as high as a field, at
	// the top of their row.
	BStringView* labels[2] = {
		install_form_label(B_TRANSLATE("Location")),
		install_form_label(B_TRANSLATE("Keyboard"))
	};
	float labelHeights[2] = {
		fieldHeight,
		fKeymapField->MinSize().height
	};
	BGroupView* labelBoxes[2];
	for (int32 i = 0; i < 2; i++) {
		labels[i]->SetExplicitAlignment(
			BAlignment(B_ALIGN_RIGHT, B_ALIGN_MIDDLE));
		labelBoxes[i] = new BGroupView(B_VERTICAL, 0);
		labelBoxes[i]->GroupLayout()->AddView(labels[i]);
		labelBoxes[i]->SetExplicitMinSize(
			BSize(install_px(150), labelHeights[i]));
		labelBoxes[i]->SetExplicitMaxSize(
			BSize(install_px(150), labelHeights[i]));
		labelBoxes[i]->SetExplicitAlignment(
			BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP));
	}
	grid->AddView(labelBoxes[0], 0, 0);
	grid->AddView(zoneColumn, 1, 0);
	grid->AddView(fAutoTime, 1, 1);
	grid->AddView(labelBoxes[1], 0, 2);
	grid->AddView(fKeymapField, 1, 2);
	grid->SetColumnWeight(0, 0.0f);
	grid->SetColumnWeight(1, 1.0f);
	form->SetExplicitMinSize(BSize(install_px(600), B_SIZE_UNSET));
	form->SetExplicitMaxSize(BSize(install_px(600), B_SIZE_UNSET));

	BLayoutBuilder::Group<>(this, B_VERTICAL, install_px(12))
		.SetInsets(0, install_px(6), 0, 0)
		.AddGroup(B_HORIZONTAL, 0, 0.0f)
			.Add(form)
			.AddGlue()
		.End()
		.AddGlue();
	FillZoneList();
}


void
LocationPage::Shown()
{
	fZoneSearch->MakeFocus(true);
	// Laid out now: the chosen zone in sight, as Time does in
	// DoLayout().
	fZoneList->ScrollToSelection();
}


bool
LocationPage::HasZone() const
{
	return !fZoneID.IsEmpty();
}


/*!	Fills the zone list again for the text of the search field, with the
	chosen zone selected when the search keeps it.
*/
void
LocationPage::FillZoneList()
{
	// The list lets go of its items first: MakeEmpty() still deselects
	// them.
	BList items;
	for (int32 i = 0; i < fZoneList->FullListCountItems(); i++)
		items.AddItem(fZoneList->FullListItemAt(i));
	fZoneList->MakeEmpty();
	for (int32 i = 0; i < items.CountItems(); i++)
		delete (TimeZoneListItem*)items.ItemAt(i);

	BString filter(fZoneSearch->Text());
	filter.Trim();
	TimeZoneListItem* selected = BPrivate::FillTimeZoneList(fZoneList,
		fZoneID.String(), filter.String());
	if (selected != NULL) {
		if (fZoneLabel.IsEmpty())
			_SetZoneLabel(selected);
		fZoneList->Select(fZoneList->IndexOf(selected));
		fZoneList->ScrollToSelection();
	}
	if (fZoneLabel.IsEmpty())
		fZoneLabel = fZoneID;
	fZoneLine->SetText(fZoneLabel.String());
}


void
LocationPage::ZoneChosen()
{
	// A region or a country with more than one zone is no choice: the
	// zone chosen before stays.
	TimeZoneListItem* item = dynamic_cast<TimeZoneListItem*>(
		fZoneList->ItemAt(fZoneList->CurrentSelection()));
	if (item == NULL || !item->HasTimeZone())
		return;
	fZoneID = item->ID();
	_SetZoneLabel(item);
	fZoneLine->SetText(fZoneLabel.String());
}


/*!	The pill's keymap list (LanguageKeymap.cpp), with the keymap in use
	marked.
*/
void
LocationPage::FillKeymapMenu()
{
	BMenu* menu = fKeymapField->Menu();
	while (BMenuItem* item = menu->RemoveItem((int32)0))
		delete item;

	BString current = BPrivate::CurrentKeymapName();
	BPrivate::KeymapChoiceList keymaps(60);
	BPrivate::GetKeymaps(keymaps);
	for (int32 i = 0; i < keymaps.CountItems(); i++) {
		const BPrivate::KeymapChoice* keymap = keymaps.ItemAt(i);
		BMessage* message = new BMessage(kMsgKeymapChosen);
		message->AddRef("ref", &keymap->ref);
		BMenuItem* item = new BMenuItem(keymap->name.String(), message);
		item->SetMarked(current == keymap->ref.name);
		menu->AddItem(item);
	}
	menu->SetTargetForItems(fTarget);
}


void
LocationPage::KeymapChosen(BMessage* message)
{
	// Used at once, as from the pill: root's Key_map, which the
	// installation copies to Sign in and the new account
	// (r5_carry_settings()). The pill shows it through
	// B_KEY_MAP_LOADED.
	entry_ref ref;
	if (message->FindRef("ref", &ref) == B_OK
		&& BPrivate::UseKeymap(ref) != B_OK) {
		install_log("Location: keymap %s could not be used", ref.name);
		FillKeymapMenu();
	}
}


/*!	"Netherlands (Amsterdam) · set automatically" on "Check and install".
*/
BString
LocationPage::LocationLine() const
{
	BString line(fZoneLabel);
	if (fAutoTime->Value() == B_CONTROL_ON) {
		line << " \xc2\xb7 ";
		line << B_TRANSLATE("set automatically");
	}
	return line;
}


// The keymap in use with its name as the keymap list shows it.
BString
LocationPage::KeymapLine() const
{
	BString current = BPrivate::CurrentKeymapName();
	BPrivate::KeymapChoiceList keymaps(60);
	BPrivate::GetKeymaps(keymaps);
	for (int32 i = 0; i < keymaps.CountItems(); i++) {
		if (current == keymaps.ItemAt(i)->ref.name)
			return keymaps.ItemAt(i)->name;
	}
	return current;
}


void
LocationPage::AddChoices(BMessage& choices) const
{
	choices.AddString("timezone", fZoneID.String());
	choices.AddBool("time automatically",
		fAutoTime->Value() == B_CONTROL_ON);
}


void
LocationPage::SaveState(BMessage& state) const
{
	state.AddString("zone", fZoneID);
	state.AddBool("autoTime", fAutoTime->Value() == B_CONTROL_ON);
}


void
LocationPage::RestoreState(const BMessage& state)
{
	fZoneID = state.GetString("zone", kDefaultZone);
	fAutoTime->SetValue(state.GetBool("autoTime", true)
		? B_CONTROL_ON : B_CONTROL_OFF);
	FillZoneList();
}


/*!	The name of the chosen zone, under the list and on "Check and
	install": "Netherlands (Amsterdam)", "United States (New York)", or the
	name in the list alone, such as GMT.
*/
void
LocationPage::_SetZoneLabel(TimeZoneListItem* item)
{
	BString city(item->ID());
	city.Remove(0, city.FindLast('/') + 1);
	city.ReplaceAll('_', ' ');
	TimeZoneListItem* parent = dynamic_cast<TimeZoneListItem*>(
		fZoneList->Superitem(item));
	BString name(item->Text());
	if (item->HasCountry() && city != name)
		fZoneLabel.SetToFormat("%s (%s)", name.String(), city.String());
	else if (!item->HasCountry() && parent != NULL
		&& parent->OutlineLevel() == 1) {
		fZoneLabel.SetToFormat("%s (%s)", parent->Text(), name.String());
	} else
		fZoneLabel = name;
}
