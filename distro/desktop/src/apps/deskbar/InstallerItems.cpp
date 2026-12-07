/*
 * Copyright 2010, Stephan Aßmus <superstippi@gmx.de>
 * Copyright 2010-2021, Adrien Destugues, pulkomandy@pulkomandy.tk.
 * Copyright 2011, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2020-2021, Panagiotis "Ivory" Vasilopoulos <git@n0toose.net>
 *
 * All rights reserved. Distributed under the terms of the MIT License.
 *
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Deskbar's installer mode (docs/design/INSTALLER.md, step 2). The language
 * list, the keymap that goes with a language and the change of the keymap
 * are adapted from src/apps/firstbootprompt/BootPromptWindow.cpp (the
 * welcome screen), whose copyright lines are above; the rest is R5's.
 */


#include "InstallerItems.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <Application.h>
#include <Catalog.h>
#include <Collator.h>
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Font.h>
#include <FormattingConventions.h>
#include <Language.h>
#include <LocaleRoster.h>
#include <Menu.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <MutableLocaleRoster.h>
#include <Node.h>
#include <ObjectList.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Roster.h>

#include <R5InstallerDeskbar.h>

#include "BarApp.h"
#include "Keymap.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "InstallerItems"


using BPrivate::MutableLocaleRoster;


namespace R5Deskbar {


static bool sInstallerBusy = false;
static bool sInstallerLanguage = true;

static const char* kTerminalSignature = "application/x-vnd.Haiku-Terminal";
static const char* kDriveSetupSignature = "application/x-vnd.Haiku-DriveSetup";
static const char* kDefaultKeymap = "US-International";

// From BootPromptWindow.cpp: a language whose own keymap is not the usual
// one, and the keymap to use instead.
static const char* kLanguageKeymapMappings[] = {
	// While there is a "Dutch" keymap, it apparently has not been widely
	// adopted, and the US-International keymap is common
	"Dutch", "US-International",

	// Cyrillic keymaps are not usable alone, as latin alphabet is required to
	// use Terminal. So we stay in US international until the user has a chance
	// to set up KeymapSwitcher.
	"Belarusian", "US-International",
	"Russian", "US-International",
	"Ukrainian", "US-International",

	// Turkish has two layouts, we must pick one
	"Turkish", "Turkish (Type-Q)",
};
static const size_t kLanguageKeymapMappingsSize
	= sizeof(kLanguageKeymapMappings) / sizeof(kLanguageKeymapMappings[0]);


bool
InstallerBusy()
{
	return sInstallerBusy;
}


void
SetInstallerBusy(bool busy)
{
	sInstallerBusy = busy;
}


bool
InstallerLanguageAllowed()
{
	return sInstallerLanguage;
}


void
AddInstallerMenuItems(BMenu* menu)
{
	// Answers 15 and 17, P20: three items, gray while the disk is written.
	const char* labels[] = {
		B_TRANSLATE("Try R5 without installing"),
		B_TRANSLATE("Terminal"),
		B_TRANSLATE("DriveSetup")
	};
	const uint32 what[] = { kMsgInstallerTryR5, kMsgInstallerTerminal,
		kMsgInstallerDriveSetup };
	for (int32 i = 0; i < 3; i++) {
		BMenuItem* item = new BMenuItem(labels[i], new BMessage(what[i]));
		item->SetTarget(be_app);
		item->SetEnabled(!sInstallerBusy);
		menu->AddItem(item);
	}
}


// #pragma mark - Labels


static status_t
current_keymap_ref(entry_ref& ref)
{
	// The keymap in use, as the welcome screen and Keymap save it.
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append("Key_map") != B_OK) {
		return B_ERROR;
	}
	return get_ref_for_path(path.Path(), &ref);
}


static BString
current_keymap_name()
{
	BString name;
	entry_ref ref;
	if (current_keymap_ref(ref) == B_OK) {
		BNode node(&ref);
		node.ReadAttrString("keymap:name", &name);
	}
	if (name.IsEmpty())
		name = kDefaultKeymap;
	return name;
}


static BString
first_language()
{
	BMessage preferred;
	BLocaleRoster::Default()->GetPreferredLanguages(&preferred);
	const char* code;
	if (preferred.FindString("language", &code) != B_OK)
		code = "en";
	return BString(code);
}


BString
InstallerLanguageLabel()
{
	// "en_US" and "pt-BR" show their language: EN, PT.
	BString code = first_language();
	int32 end = code.FindFirst('_');
	int32 dash = code.FindFirst('-');
	if (end < 0 || (dash >= 0 && dash < end))
		end = dash;
	if (end >= 0)
		code.Truncate(end);
	code.ToUpper();
	return code;
}


BString
InstallerKeymapLabel()
{
	// "US-International" shows US, "Swiss German" Swiss: the first word.
	BString name = current_keymap_name();
	int32 end = name.FindFirst('-');
	int32 space = name.FindFirst(' ');
	if (end < 0 || (space >= 0 && space < end))
		end = space;
	int32 bracket = name.FindFirst('(');
	if (end < 0 || (bracket >= 0 && bracket < end))
		end = bracket;
	if (end > 0)
		name.Truncate(end);
	return name;
}


// #pragma mark - Menus


static int
compare_items(const BMenuItem* a, const BMenuItem* b)
{
	static BCollator collator;
	return collator.Compare(a->Label(), b->Label());
}


static BPopUpMenu*
new_pop_up(const char* name)
{
	BPopUpMenu* menu = new BPopUpMenu(name, false, false);
	menu->SetAsyncAutoDestruct(true);
	return menu;
}


BPopUpMenu*
NewInstallerLanguageMenu()
{
	// As the welcome screen: the languages the installer has a catalog for,
	// each in its own name when the font has its letters.
	BPopUpMenu* menu = new_pop_up("language");
	BString current = first_language();

	BMessage catalogs;
	BLocaleRoster::Default()->GetAvailableCatalogs(&catalogs,
		R5_INSTALLER_SIGNATURE);
	bool english = false;
	BObjectList<BMenuItem> items(20);
	const char* code;
	for (int32 i = 0; catalogs.FindString("language", i, &code) == B_OK;
			i++) {
		if (strcmp(code, "en") == 0)
			english = true;
		BLanguage* language;
		if (BLocaleRoster::Default()->GetLanguage(code, &language) != B_OK)
			continue;
		BString name;
		language->GetNativeName(name);
		bool hasGlyphs[name.CountChars()];
		be_plain_font->GetHasGlyphs(name.String(), name.CountChars(),
			hasGlyphs);
		for (int32 j = 0; j < name.CountChars(); j++) {
			if (!hasGlyphs[j]) {
				language->GetName(name);
				break;
			}
		}
		delete language;

		BMessage* message = new BMessage(kMsgInstallerLanguage);
		message->AddString("language", code);
		BMenuItem* item = new BMenuItem(name.String(), message);
		item->SetMarked(current == code);
		items.AddItem(item);
	}
	// English is built in and may have no catalog of its own.
	if (!english) {
		BMessage* message = new BMessage(kMsgInstallerLanguage);
		message->AddString("language", "en");
		BMenuItem* item = new BMenuItem("English", message);
		item->SetMarked(current == "en");
		items.AddItem(item);
	}
	items.SortItems(compare_items);
	for (int32 i = 0; i < items.CountItems(); i++)
		menu->AddItem(items.ItemAt(i));
	menu->SetTargetForItems(be_app);
	return menu;
}


BPopUpMenu*
NewInstallerKeymapMenu()
{
	// As the welcome screen: every keymap in the system's Keymaps folder,
	// with its translated name.
	BPopUpMenu* menu = new_pop_up("keymap");
	BString current = current_keymap_name();

	BPath path;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &path) != B_OK
		|| path.Append("Keymaps") != B_OK) {
		return menu;
	}
	BDirectory directory(path.Path());
	BObjectList<BMenuItem> items(60);
	entry_ref ref;
	while (directory.GetNextRef(&ref) == B_OK) {
		BMessage* message = new BMessage(kMsgInstallerKeymap);
		message->AddRef("ref", &ref);
		BMenuItem* item = new BMenuItem(
			B_TRANSLATE_NOCOLLECT_ALL(ref.name, "KeymapNames", NULL),
			message);
		item->SetMarked(current == ref.name);
		items.AddItem(item);
	}
	items.SortItems(compare_items);
	for (int32 i = 0; i < items.CountItems(); i++)
		menu->AddItem(items.ItemAt(i));
	menu->SetTargetForItems(be_app);
	return menu;
}


BPopUpMenu*
NewInstallerPowerMenu()
{
	// The two choices of Sign in (LoginView), at once: the menu choice is
	// the question.
	BPopUpMenu* menu = new_pop_up("power");
	BMessage* restart = new BMessage(kRebootSystem);
	restart->AddBool("confirm", false);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Restart"), restart));
	BMessage* shutDown = new BMessage(kShutdownSystem);
	shutDown->AddBool("confirm", false);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Shut down"), shutDown));
	menu->SetTargetForItems(be_app);
	return menu;
}


// #pragma mark - Choices


static void
use_keymap(const entry_ref& ref)
{
	// BootPromptWindow::_ActivateKeymap()
	Keymap keymap;
	if (keymap.Load(ref) != B_OK) {
		fprintf(stderr, "Deskbar: could not load the keymap %s\n", ref.name);
		return;
	}
	entry_ref currentRef;
	if (current_keymap_ref(currentRef) != B_OK
		|| keymap.Save(currentRef) != B_OK) {
		fprintf(stderr, "Deskbar: could not save the keymap %s\n", ref.name);
		return;
	}
	keymap.Use();
}


static void
use_keymap_for_language(const char* code)
{
	// BootPromptWindow::_KeymapItemForLanguage(): the keymap with the
	// language's English name, or US-International.
	BLanguage language(code);
	BLanguage english("en");
	BString name;
	if (language.GetName(name, &english) != B_OK)
		name = kDefaultKeymap;
	for (size_t i = 0; i < kLanguageKeymapMappingsSize; i += 2) {
		if (name == kLanguageKeymapMappings[i]) {
			name = kLanguageKeymapMappings[i + 1];
			break;
		}
	}

	BPath path;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &path) != B_OK
		|| path.Append("Keymaps") != B_OK) {
		return;
	}
	BPath keymapPath(path);
	entry_ref ref;
	if (keymapPath.Append(name.String()) != B_OK
		|| get_ref_for_path(keymapPath.Path(), &ref) != B_OK
		|| !BEntry(&ref).Exists()) {
		keymapPath = path;
		if (keymapPath.Append(kDefaultKeymap) != B_OK
			|| get_ref_for_path(keymapPath.Path(), &ref) != B_OK) {
			return;
		}
	}
	use_keymap(ref);
}


static void
use_language(const char* code)
{
	// BootPromptWindow: the preferred language and its formatting
	// conventions, then the keymap that goes with it. The installer hears
	// B_LOCALE_CHANGED and builds its screens again in the new language.
	BMessage preferred;
	preferred.AddString("language", code);
	MutableLocaleRoster::Default()->SetPreferredLanguages(&preferred);
	BFormattingConventions conventions(code);
	MutableLocaleRoster::Default()->SetDefaultFormattingConventions(
		conventions);
	use_keymap_for_language(code);

	// Broadcast() leaves out the team that sends it: Deskbar's own menu
	// and labels change through the same message.
	BMessage changed(B_LOCALE_CHANGED);
	changed.AddString("language", code);
	be_app->PostMessage(&changed);
}


static void
launch(const char* signature, const char* fallback)
{
	status_t status = be_roster->Launch(signature);
	if (status == B_OK || status == B_ALREADY_RUNNING)
		return;
	BPath path;
	entry_ref ref;
	if (find_directory(B_SYSTEM_APPS_DIRECTORY, &path) == B_OK
		&& path.Append(fallback) == B_OK
		&& get_ref_for_path(path.Path(), &ref) == B_OK) {
		be_roster->Launch(&ref);
	}
}


void
HandleInstallerMessage(BMessage* message)
{
	switch (message->what) {
		case R5_INSTALLER_BUSY:
		{
			bool busy = message->GetBool("busy", false);
			bool language = message->GetBool("language", !busy);
			if (busy == sInstallerBusy && language == sInstallerLanguage)
				break;
			sInstallerBusy = busy;
			sInstallerLanguage = language;
			// the pill draws the language gray or not
			be_app->PostMessage(kRealignReplicants);
			break;
		}
		case kMsgInstallerTryR5:
			// The installer asks first and does nothing while it writes.
			if (!sInstallerBusy) {
				BMessenger(R5_INSTALLER_SIGNATURE).SendMessage(
					R5_INSTALLER_TRY_R5);
			}
			break;
		case kMsgInstallerTerminal:
			if (!sInstallerBusy)
				launch(kTerminalSignature, "Terminal");
			break;
		case kMsgInstallerDriveSetup:
			// The installer sees DriveSetup start and quit (answer 24).
			if (!sInstallerBusy)
				launch(kDriveSetupSignature, "DriveSetup");
			break;
		case kMsgInstallerLanguage:
		{
			const char* code;
			if (sInstallerLanguage
				&& message->FindString("language", &code) == B_OK) {
				use_language(code);
			}
			break;
		}
		case kMsgInstallerKeymap:
		{
			entry_ref ref;
			if (message->FindRef("ref", &ref) == B_OK) {
				use_keymap(ref);
				// the pill shows the new name
				be_app->PostMessage(kRealignReplicants);
			}
			break;
		}
	}
}


}	// namespace R5Deskbar
