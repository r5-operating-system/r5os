/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "WritanSettingsWindow.h"

#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ColumnListView.h>
#include <ColumnTypes.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Resources.h>
#include <StringView.h>
#include <TextControl.h>

#include <R5Icons.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <utility>
#include <vector>

#include "AutoCorrect.h"
#include "WritanDefs.h"
#include "SidePanel.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "WritanSettingsWindow"


namespace Writan {


enum {
	kMsgPaper		= 'qsPp',
	kMsgUnits		= 'qsUn',
	kMsgFont		= 'qsFn',
	kMsgSize		= 'qsSz',
	kMsgAutosave	= 'qsAs',
	kMsgAuthor		= 'qsAu',
	kMsgReplaceText	= 'qsRt',
	kMsgSmartQuotes	= 'qsSq',
	kMsgEntry		= 'qsEn',
	kMsgAdd			= 'qsAd',
	kMsgDelete		= 'qsDl',
	kMsgChosen		= 'qsCh'
};


WritanSettingsWindow::WritanSettingsWindow()
	:
	BSettingsWindow(B_TRANSLATE("Writan settings"),
		B_TRANSLATE_SYSTEM_NAME("Writan")),
	fOriginal(writan_preferences())
{
	AddPage("general", B_TRANSLATE("General"),
		B_TRANSLATE("Page size, units, default font and author name"),
		_GeneralPage());
	AddPage("files", B_TRANSLATE("Files"),
		B_TRANSLATE("Saving"), _FilesPage());
	AddPage("autocorrect", B_TRANSLATE("AutoCorrect"),
		B_TRANSLATE("Replace text as you type and smart quotes"),
		_AutoCorrectPage());
	_Show(fOriginal);
}


// The width of a field at the standard font size (12); it grows with the
// font.
static const float kFieldWidth = 220;


static float
field_width()
{
	return roundf(kFieldWidth * be_plain_font->Size() / 12);
}


// A bold heading over a group of settings, like a box title.
static BStringView*
group_heading(const char* label)
{
	BStringView* heading = new BStringView(NULL, label);
	heading->SetFont(be_bold_font);
	return heading;
}


BView*
WritanSettingsWindow::_GeneralPage()
{
	BPopUpMenu* paperMenu = new BPopUpMenu("paper");
	BMessage* a4 = new BMessage(kMsgPaper);
	a4->AddBool("letter", false);
	paperMenu->AddItem(new BMenuItem(B_TRANSLATE("A4"), a4));
	BMessage* letter = new BMessage(kMsgPaper);
	letter->AddBool("letter", true);
	paperMenu->AddItem(new BMenuItem(B_TRANSLATE("Letter"), letter));
	fPaper = new BMenuField("paper", B_TRANSLATE("Page size"), paperMenu);

	BPopUpMenu* unitsMenu = new BPopUpMenu("units");
	const char* units[] = {
		B_TRANSLATE("Centimeters"), B_TRANSLATE("Inches"),
		B_TRANSLATE("Points")
	};
	for (int32 i = 0; i < 3; i++) {
		BMessage* message = new BMessage(kMsgUnits);
		message->AddInt32("units", i);
		unitsMenu->AddItem(new BMenuItem(units[i], message));
	}
	fUnits = new BMenuField("units", B_TRANSLATE("Units"), unitsMenu);

	BPopUpMenu* fontMenu = new BPopUpMenu("font");
	fill_font_menu(fontMenu, kMsgFont, NULL);
	fFont = new BMenuField("font", B_TRANSLATE("Font"), fontMenu);

	BPopUpMenu* sizeMenu = new BPopUpMenu("size");
	for (int32 i = 0; i < kFontSizeCount; i++) {
		BMessage* message = new BMessage(kMsgSize);
		message->AddFloat("size", kFontSizes[i]);
		sizeMenu->AddItem(new BMenuItem(
			writan_format_point_size(kFontSizes[i], true), message));
	}
	fSize = new BMenuField("size", B_TRANSLATE("Size"), sizeMenu);

	// Round 6: the name on tracked changes and comments; empty is the name
	// of the account.
	fAuthor = new BTextControl("author", B_TRANSLATE("Name"), "",
		new BMessage(kMsgAuthor));
	fAuthor->SetModificationMessage(new BMessage(kMsgAuthor));
	fAuthor->TextView()->SetExplicitMaxSize(BSize(field_width(),
		B_SIZE_UNSET));

	BMenuField* fields[] = { fPaper, fUnits, fFont, fSize };
	for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		fields[i]->CreateMenuBarLayoutItem()->SetExplicitMaxSize(
			BSize(field_width(), B_SIZE_UNSET));
	}

	// Two groups, as in the design (PR #4802): the page of a new document,
	// and its text.
	BView* page = new BView("general", 0);
	BLayoutBuilder::Grid<>(page, B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
		.Add(group_heading(B_TRANSLATE("New documents")), 0, 0, 3)
		.AddMenuField(fPaper, 0, 1, B_ALIGN_RIGHT)
		.AddMenuField(fUnits, 0, 2, B_ALIGN_RIGHT)
		.Add(group_heading(B_TRANSLATE("Text")), 0, 3, 3)
		.AddMenuField(fFont, 0, 4, B_ALIGN_RIGHT)
		.AddMenuField(fSize, 0, 5, B_ALIGN_RIGHT)
		.Add(group_heading(B_TRANSLATE("Changes and comments")), 0, 6, 3)
		.AddTextControl(fAuthor, 0, 7, B_ALIGN_RIGHT)
		.AddGlue(2, 0, 1, 8)
		.AddGlue(0, 8, 3);
	return page;
}


BView*
WritanSettingsWindow::_FilesPage()
{
	fAutosave = new BCheckBox("autosave", B_TRANSLATE("Save automatically"),
		new BMessage(kMsgAutosave));
	BView* page = new BView("files", 0);
	BLayoutBuilder::Group<>(page, B_VERTICAL, B_USE_SMALL_SPACING)
		.Add(group_heading(B_TRANSLATE("Autosave")))
		.Add(fAutosave)
		.AddGlue();
	return page;
}


// Round 7: Word's AutoCorrect tab and its "AutoFormat As You Type" quotes.
BView*
WritanSettingsWindow::_AutoCorrectPage()
{
	fReplaceText = new BCheckBox("replace text",
		B_TRANSLATE("Replace text as you type"),
		new BMessage(kMsgReplaceText));
	fReplace = new BTextControl("replace", B_TRANSLATE("Replace"), "",
		new BMessage(kMsgAdd));
	fReplace->SetModificationMessage(new BMessage(kMsgEntry));
	fWith = new BTextControl("with", B_TRANSLATE("With"), "",
		new BMessage(kMsgAdd));
	fWith->SetModificationMessage(new BMessage(kMsgEntry));
	fAdd = new BButton("add", B_TRANSLATE("Add"), new BMessage(kMsgAdd));
	fDelete = new BButton("delete", B_TRANSLATE("Delete"),
		new BMessage(kMsgDelete));

	fList = new BColumnListView("list", B_NAVIGABLE, B_FANCY_BORDER, true);
	fList->SetSelectionMode(B_SINGLE_SELECTION_LIST);
	fList->SetSelectionMessage(new BMessage(kMsgChosen));
	// The widths follow the font, as in Haiku's own column lists.
	float em = be_plain_font->StringWidth("M");
	fList->AddColumn(new BStringColumn(B_TRANSLATE("Replace"), em * 12,
		em * 5, em * 34, B_TRUNCATE_END), 0);
	fList->AddColumn(new BStringColumn(B_TRANSLATE("With"), em * 20, em * 5,
		em * 68, B_TRUNCATE_END), 1);
	font_height height;
	be_plain_font->GetHeight(&height);
	fList->SetExplicitMinSize(BSize(B_SIZE_UNSET,
		ceilf(height.ascent + height.descent + height.leading) * 9));

	fSmartQuotes = new BCheckBox("smart quotes",
		B_TRANSLATE("\"Straight quotes\" with \xe2\x80\x9csmart quotes\xe2\x80\x9d"),
		new BMessage(kMsgSmartQuotes));

	BView* page = new BView("autocorrect", 0);
	BLayoutBuilder::Group<>(page, B_VERTICAL, B_USE_SMALL_SPACING)
		.Add(group_heading(B_TRANSLATE("AutoCorrect")))
		.Add(fReplaceText)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
			.Add(fReplace)
			.Add(fWith)
			.Add(fAdd)
			.Add(fDelete)
		.End()
		.Add(fList, 1)
		.AddStrut(B_USE_DEFAULT_SPACING)
		.Add(group_heading(B_TRANSLATE("AutoFormat as you type")))
		.Add(fSmartQuotes);
	return page;
}


void
WritanSettingsWindow::_ShowAutoCorrect(const WritanPreferences& preferences)
{
	fReplaceText->SetValue(preferences.replaceText);
	fSmartQuotes->SetValue(preferences.smartQuotes);

	std::vector<AutoCorrectEntry> list = writan_autocorrect_list(preferences);
	// Review 5.9: typing in the fields only updates the buttons; the list
	// is filled again when an entry changed.
	bool same = list.size() == fShownList.size();
	for (size_t i = 0; same && i < list.size(); i++) {
		same = list[i].from == fShownList[i].from
			&& list[i].to == fShownList[i].to;
	}
	if (!same) {
		BString chosen;
		BRow* selected = fList->CurrentSelection();
		if (selected != NULL)
			chosen = ((BStringField*)selected->GetField(0))->String();
		fList->Clear();
		for (size_t i = 0; i < list.size(); i++) {
			BRow* row = new BRow();
			row->SetField(new BStringField(list[i].from.String()), 0);
			row->SetField(new BStringField(list[i].to.String()), 1);
			fList->AddRow(row);
			if (list[i].from == chosen)
				fList->AddToSelection(row);
		}
		fShownList = list;
	}

	bool known = false;
	for (size_t i = 0; i < list.size(); i++) {
		if (list[i].from == fReplace->Text())
			known = true;
	}
	// As in Word: Add becomes Replace for a word already in the list.
	fAdd->SetLabel(known ? B_TRANSLATE("Replace") : B_TRANSLATE("Add"));
	fAdd->SetEnabled(fReplace->Text()[0] != '\0');
	fDelete->SetEnabled(fList->CurrentSelection() != NULL);
	bool enabled = preferences.replaceText;
	fReplace->SetEnabled(enabled);
	fWith->SetEnabled(enabled);
	if (!enabled) {
		fAdd->SetEnabled(false);
		fDelete->SetEnabled(false);
	}
}


static void
mark(BMenuField* field, int32 index)
{
	BMenuItem* item = field->Menu()->ItemAt(index);
	if (item != NULL)
		item->SetMarked(true);
}


void
WritanSettingsWindow::_Show(const WritanPreferences& preferences)
{
	mark(fPaper, preferences.letter ? 1 : 0);
	mark(fUnits, preferences.units);
	BMenuItem* font = fFont->Menu()->FindItem(preferences.fontFamily);
	if (font != NULL)
		font->SetMarked(true);
	BString size = writan_format_point_size(preferences.fontSize, true);
	BMenuItem* sizeItem = fSize->Menu()->FindItem(size);
	if (sizeItem != NULL)
		sizeItem->SetMarked(true);
	fAutosave->SetValue(preferences.autosave);
	// No name of its own: the account's, shown in the field.
	BString author = preferences.author.IsEmpty() ? writan_account_name()
		: preferences.author;
	if (!fAuthor->TextView()->IsFocus() && author != fAuthor->Text())
		fAuthor->SetText(author);
	_ShowAutoCorrect(preferences);

	WritanPreferences defaults;
	SetRevertEnabled(!preferences.SettingsEqual(fOriginal));
	SetDefaultsEnabled(!preferences.SettingsEqual(defaults));
}


void
WritanSettingsWindow::_Apply(
	const std::function<void(WritanPreferences&)>& change)
{
	// Only the fields this window changes: a document window may change
	// others (the window frame, the ruler) at the same time.
	WritanPreferences preferences = writan_change_preferences(change);
	_Show(preferences);
	be_app->PostMessage(MSG_SETTINGS_CHANGED);
}


void
WritanSettingsWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgPaper:
		{
			bool letter = message->GetBool("letter", false);
			_Apply([=](WritanPreferences& preferences) {
				preferences.letter = letter;
			});
			break;
		}
		case kMsgUnits:
		{
			int32 units = message->GetInt32("units", 0);
			_Apply([=](WritanPreferences& preferences) {
				preferences.units = units;
			});
			break;
		}
		case kMsgFont:
		{
			const char* family = message->GetString("family", NULL);
			if (family == NULL)
				break;
			BString chosen(family);
			_Apply([=](WritanPreferences& preferences) {
				preferences.fontFamily = chosen;
			});
			break;
		}
		case kMsgSize:
		{
			float size;
			if (message->FindFloat("size", &size) != B_OK)
				break;
			_Apply([=](WritanPreferences& preferences) {
				preferences.fontSize = size;
			});
			break;
		}
		case kMsgAutosave:
		{
			bool autosave = fAutosave->Value() == B_CONTROL_ON;
			_Apply([=](WritanPreferences& preferences) {
				preferences.autosave = autosave;
			});
			break;
		}
		case kMsgReplaceText:
		{
			bool on = fReplaceText->Value() == B_CONTROL_ON;
			_Apply([=](WritanPreferences& preferences) {
				preferences.replaceText = on;
			});
			break;
		}
		case kMsgSmartQuotes:
		{
			bool on = fSmartQuotes->Value() == B_CONTROL_ON;
			_Apply([=](WritanPreferences& preferences) {
				preferences.smartQuotes = on;
			});
			break;
		}
		case kMsgEntry:
			_ShowAutoCorrect(writan_preferences());
			break;
		case kMsgChosen:
		{
			BRow* row = fList->CurrentSelection();
			if (row != NULL) {
				fReplace->SetText(static_cast<BStringField*>(
					row->GetField(0))->String());
				fWith->SetText(static_cast<BStringField*>(
					row->GetField(1))->String());
			}
			_ShowAutoCorrect(writan_preferences());
			break;
		}
		case kMsgAdd:
		{
			BString from(fReplace->Text());
			BString to(fWith->Text());
			if (from.IsEmpty() || from.Length() > 255 || to.Length() > 2000
				|| from.FindFirst('\n') >= 0 || to.FindFirst('\n') >= 0)
				break;
			_Apply([=](WritanPreferences& preferences) {
				std::vector<std::pair<BString, BString> >& entries
					= preferences.autoCorrectEntries;
				for (size_t i = 0; i < entries.size(); i++) {
					if (entries[i].first == from) {
						entries.erase(entries.begin() + i);
						break;
					}
				}
				if (entries.size() < 10000)
					entries.push_back(std::make_pair(from, to));
			});
			break;
		}
		case kMsgDelete:
		{
			BRow* row = fList->CurrentSelection();
			if (row == NULL)
				break;
			BString from(static_cast<BStringField*>(
				row->GetField(0))->String());
			fReplace->SetText("");
			fWith->SetText("");
			_Apply([=](WritanPreferences& preferences) {
				std::vector<std::pair<BString, BString> >& entries
					= preferences.autoCorrectEntries;
				bool own = false;
				for (size_t i = 0; i < entries.size(); i++) {
					if (entries[i].first == from) {
						entries.erase(entries.begin() + i);
						own = true;
						break;
					}
				}
				// A built-in entry stays deleted; one of the person's that
				// replaced a built-in one gives that one back.
				std::vector<AutoCorrectEntry> list
					= writan_autocorrect_list(preferences);
				for (size_t i = 0; i < list.size(); i++) {
					if (list[i].from == from && list[i].builtIn && !own)
						preferences.autoCorrectRemoved.push_back(from);
				}
			});
			break;
		}
		case kMsgAuthor:
		{
			BString author = fAuthor->Text();
			author.Trim();
			if (author == writan_account_name())
				author = "";
			if (writan_preferences().author == author)
				break;
			_Apply([=](WritanPreferences& preferences) {
				preferences.author = author;
			});
		}
			break;
		default:
			BSettingsWindow::MessageReceived(message);
			break;
	}
}


void
WritanSettingsWindow::Revert()
{
	WritanPreferences original = fOriginal;
	_Apply([=](WritanPreferences& preferences) {
		preferences.letter = original.letter;
		preferences.units = original.units;
		preferences.fontFamily = original.fontFamily;
		preferences.fontSize = original.fontSize;
		preferences.autosave = original.autosave;
		preferences.author = original.author;
		preferences.replaceText = original.replaceText;
		preferences.smartQuotes = original.smartQuotes;
		preferences.autoCorrectEntries = original.autoCorrectEntries;
		preferences.autoCorrectRemoved = original.autoCorrectRemoved;
	});
}


void
WritanSettingsWindow::Defaults()
{
	_Apply([](WritanPreferences& preferences) {
		WritanPreferences defaults;
		preferences.letter = defaults.letter;
		preferences.units = defaults.units;
		preferences.fontFamily = defaults.fontFamily;
		preferences.fontSize = defaults.fontSize;
		preferences.autosave = defaults.autosave;
		preferences.author = defaults.author;
		preferences.replaceText = defaults.replaceText;
		preferences.smartQuotes = defaults.smartQuotes;
		preferences.autoCorrectEntries = defaults.autoCorrectEntries;
		preferences.autoCorrectRemoved = defaults.autoCorrectRemoved;
	});
}


BBitmap*
WritanSettingsWindow::PageIcon(const char* id, float side)
{
	// Haiku's own icons, kept in Writan's resources: File_Text for General,
	// Document_Save for Files. No preferences wrench.
	const char* name = strcmp(id, "files") == 0 ? "Document_Save"
		: "File_Text";
	BResources* resources = BApplication::AppResources();
	if (resources == NULL)
		return NULL;
	size_t size = 0;
	const void* data = resources->LoadResource('VICN', name, &size);
	if (data == NULL)
		return NULL;
	return r5_vector_icon_bitmap((const uint8*)data, size, side);
}


}	// namespace Writan
