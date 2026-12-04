/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "QuillSettingsWindow.h"

#include <Application.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Resources.h>
#include <StringView.h>
#include <TextControl.h>

#include <R5Icons.h>

#include <stdio.h>
#include <string.h>

#include "QuillDefs.h"
#include "SidePanel.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "QuillSettingsWindow"


namespace Quill {


enum {
	kMsgPaper		= 'qsPp',
	kMsgUnits		= 'qsUn',
	kMsgFont		= 'qsFn',
	kMsgSize		= 'qsSz',
	kMsgAutosave	= 'qsAs',
	kMsgAuthor		= 'qsAu'
};


QuillSettingsWindow::QuillSettingsWindow()
	:
	BSettingsWindow(B_TRANSLATE("Quill settings"),
		B_TRANSLATE_SYSTEM_NAME("Quill")),
	fOriginal(quill_preferences())
{
	AddPage("general", B_TRANSLATE("General"),
		B_TRANSLATE("Page size, units, the font of new documents and your "
			"name"),
		_GeneralPage());
	AddPage("files", B_TRANSLATE("Files"),
		B_TRANSLATE("How Quill saves your documents"), _FilesPage());
	_Show(fOriginal);
}


static const float kFieldWidth = 220;


// A bold heading over a group of settings, like a box title.
static BStringView*
group_heading(const char* label)
{
	BStringView* heading = new BStringView(NULL, label);
	heading->SetFont(be_bold_font);
	return heading;
}


BView*
QuillSettingsWindow::_GeneralPage()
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
		char label[16];
		snprintf(label, sizeof(label), "%g", kFontSizes[i]);
		BMessage* message = new BMessage(kMsgSize);
		message->AddFloat("size", kFontSizes[i]);
		sizeMenu->AddItem(new BMenuItem(label, message));
	}
	fSize = new BMenuField("size", B_TRANSLATE("Size"), sizeMenu);

	// Round 6: the name on tracked changes and comments; empty is the name
	// of the account.
	fAuthor = new BTextControl("author", B_TRANSLATE("Name"), "",
		new BMessage(kMsgAuthor));
	fAuthor->SetModificationMessage(new BMessage(kMsgAuthor));
	fAuthor->TextView()->SetExplicitMaxSize(BSize(kFieldWidth,
		B_SIZE_UNSET));

	BMenuField* fields[] = { fPaper, fUnits, fFont, fSize };
	for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
		fields[i]->CreateMenuBarLayoutItem()->SetExplicitMaxSize(
			BSize(kFieldWidth, B_SIZE_UNSET));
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
QuillSettingsWindow::_FilesPage()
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


static void
mark(BMenuField* field, int32 index)
{
	BMenuItem* item = field->Menu()->ItemAt(index);
	if (item != NULL)
		item->SetMarked(true);
}


void
QuillSettingsWindow::_Show(const QuillPreferences& preferences)
{
	mark(fPaper, preferences.letter ? 1 : 0);
	mark(fUnits, preferences.units);
	BMenuItem* font = fFont->Menu()->FindItem(preferences.fontFamily);
	if (font != NULL)
		font->SetMarked(true);
	char size[16];
	snprintf(size, sizeof(size), "%g", preferences.fontSize);
	BMenuItem* sizeItem = fSize->Menu()->FindItem(size);
	if (sizeItem != NULL)
		sizeItem->SetMarked(true);
	fAutosave->SetValue(preferences.autosave);
	// No name of its own: the account's, shown in the field.
	BString author = preferences.author.IsEmpty() ? quill_account_name()
		: preferences.author;
	if (!fAuthor->TextView()->IsFocus() && author != fAuthor->Text())
		fAuthor->SetText(author);

	QuillPreferences defaults;
	SetRevertEnabled(preferences != fOriginal);
	SetDefaultsEnabled(preferences != defaults);
}


void
QuillSettingsWindow::_Apply(const QuillPreferences& preferences)
{
	quill_set_preferences(preferences);
	_Show(preferences);
	be_app->PostMessage(MSG_SETTINGS_CHANGED);
}


void
QuillSettingsWindow::MessageReceived(BMessage* message)
{
	QuillPreferences preferences = quill_preferences();
	switch (message->what) {
		case kMsgPaper:
			preferences.letter = message->GetBool("letter", false);
			_Apply(preferences);
			break;
		case kMsgUnits:
			preferences.units = message->GetInt32("units", 0);
			_Apply(preferences);
			break;
		case kMsgFont:
			preferences.fontFamily = message->GetString("family",
				preferences.fontFamily.String());
			_Apply(preferences);
			break;
		case kMsgSize:
			preferences.fontSize = message->GetFloat("size",
				preferences.fontSize);
			_Apply(preferences);
			break;
		case kMsgAutosave:
			preferences.autosave = fAutosave->Value() == B_CONTROL_ON;
			_Apply(preferences);
			break;
		case kMsgAuthor:
		{
			BString author = fAuthor->Text();
			author.Trim();
			if (author == quill_account_name())
				author = "";
			if (preferences.author == author)
				break;
			preferences.author = author;
			_Apply(preferences);
		}
			break;
		default:
			BSettingsWindow::MessageReceived(message);
			break;
	}
}


void
QuillSettingsWindow::Revert()
{
	QuillPreferences preferences = quill_preferences();
	preferences.letter = fOriginal.letter;
	preferences.units = fOriginal.units;
	preferences.fontFamily = fOriginal.fontFamily;
	preferences.fontSize = fOriginal.fontSize;
	preferences.autosave = fOriginal.autosave;
	preferences.author = fOriginal.author;
	_Apply(preferences);
}


void
QuillSettingsWindow::Defaults()
{
	QuillPreferences defaults;
	QuillPreferences preferences = quill_preferences();
	preferences.letter = defaults.letter;
	preferences.units = defaults.units;
	preferences.fontFamily = defaults.fontFamily;
	preferences.fontSize = defaults.fontSize;
	preferences.autosave = defaults.autosave;
	preferences.author = defaults.author;
	_Apply(preferences);
}


BBitmap*
QuillSettingsWindow::PageIcon(const char* id, float side)
{
	// Haiku's own icons, kept in Quill's resources: File_Text for General,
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


}	// namespace Quill
