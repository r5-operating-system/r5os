/*
 * Copyright 2010, Stephan Aßmus <superstippi@gmx.de>
 * Copyright 2010-2021, Adrien Destugues, pulkomandy@pulkomandy.tk.
 * Copyright 2011, Axel Dörfler, axeld@pinc-software.de.
 * Copyright 2020-2021, Panagiotis "Ivory" Vasilopoulos <git@n0toose.net>
 *
 * All rights reserved. Distributed under the terms of the MIT License.
 * SPDX-License-Identifier: MIT
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work. The code outside the markers was moved here from
 * BootPromptWindow.cpp.
 */


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "LanguageKeymap.h"

#include <stdio.h>
#include <string.h>

#include <Catalog.h>
#include <Collator.h>
#include <Directory.h>
#include <FindDirectory.h>
#include <Font.h>
#include <FormattingConventions.h>
#include <Language.h>
#include <LocaleRoster.h>
#include <Message.h>
#include <MutableLocaleRoster.h>
#include <Node.h>
#include <Path.h>

#include "Keymap.h"


namespace BPrivate {
// SPDX-SnippetEnd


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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static int
compare_choices(const LanguageChoice* a, const LanguageChoice* b)
{
	static BCollator collator;
	return collator.Compare(a->name.String(), b->name.String());
}


int32
GetCatalogLanguages(const char* signature, const BFont& font,
	LanguageChoiceList& list)
{
	int32 added = 0;
// SPDX-SnippetEnd
	BMessage installedCatalogs;
	BLocaleRoster::Default()->GetAvailableCatalogs(&installedCatalogs,
		signature);

	const char* languageID;
	for (int32 i = 0; installedCatalogs.FindString("language", i, &languageID)
			== B_OK; i++) {
		BLanguage* language;
		if (BLocaleRoster::Default()->GetLanguage(languageID, &language)
				== B_OK) {
			BString name;
			language->GetNativeName(name);

			// TODO: the following block fails to detect a couple of language
			// names as containing glyphs we can't render. Why's that?
			bool hasGlyphs[name.CountChars()];
			font.GetHasGlyphs(name.String(), name.CountChars(), hasGlyphs);
			for (int32 i = 0; i < name.CountChars(); ++i) {
				if (!hasGlyphs[i]) {
					// replace by name translated to current language
					language->GetName(name);
					break;
				}
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			LanguageChoice* choice = new LanguageChoice;
			choice->code = languageID;
			choice->name = name;
			list.AddItem(choice);
			added++;
// SPDX-SnippetEnd

			delete language;
		} else
			fprintf(stderr, "failed to get BLanguage for %s\n", languageID);
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	list.SortItems(compare_choices);
	return added;
}


int32
GetWelcomeLanguages(const BFont& font, LanguageChoiceList& list)
{
	// The catalog signature of FirstBootPrompt (its DoCatalogs line).
	return GetCatalogLanguages("x-vnd.Haiku-FirstBootPrompt", font, list);
}


BString
FirstPreferredLanguage()
{
// SPDX-SnippetEnd
	// Get current first preferred language of the user
	BMessage preferredLanguages;
	BLocaleRoster::Default()->GetPreferredLanguages(&preferredLanguages);
	const char* firstPreferredLanguage;
	if (preferredLanguages.FindString("language", &firstPreferredLanguage)
			!= B_OK) {
		// Fall back to built-in language of this application.
		firstPreferredLanguage = "en";
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return BString(firstPreferredLanguage);
}


void
SetPreferredLanguage(const char* code)
{
	BMessage settings;
	settings.AddString("language", code);
// SPDX-SnippetEnd
	MutableLocaleRoster::Default()->SetPreferredLanguages(&settings);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BFormattingConventions conventions(code);
// SPDX-SnippetEnd
	MutableLocaleRoster::Default()->SetDefaultFormattingConventions(
		conventions);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
}


BString
KeymapNameForLanguage(const char* code)
{
	BLanguage language(code);
// SPDX-SnippetEnd
	BLanguage english("en");
	BString name;
	if (language.GetName(name, &english) != B_OK)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		return BString("US-International");
// SPDX-SnippetEnd

	// Check special mappings first
	for (size_t i = 0; i < kLanguageKeymapMappingsSize; i += 2) {
		if (!strcmp(name, kLanguageKeymapMappings[i])) {
			name = kLanguageKeymapMappings[i + 1];
			break;
		}
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return name;
}


status_t
GetCurrentKeymapRef(entry_ref& ref)
{
// SPDX-SnippetEnd
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append("Key_map") != B_OK) {
		return B_ERROR;
	}

	return get_ref_for_path(path.Path(), &ref);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
}


status_t
UseKeymap(const entry_ref& ref)
{
// SPDX-SnippetEnd
	// Load and use the new keymap
	Keymap keymap;
	if (keymap.Load(ref) != B_OK) {
		fprintf(stderr, "Failed to load new keymap file (%s).\n", ref.name);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		return B_ERROR;
// SPDX-SnippetEnd
	}

	// Get entry_ref to the Key_map file in the user settings.
	entry_ref currentRef;
	if (GetCurrentKeymapRef(currentRef) != B_OK) {
		fprintf(stderr, "Failed to get ref to user keymap file.\n");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		return B_ERROR;
// SPDX-SnippetEnd
	}

	if (keymap.Save(currentRef) != B_OK) {
		fprintf(stderr, "Failed to save new keymap file (%s).\n", ref.name);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		return B_ERROR;
// SPDX-SnippetEnd
	}

	keymap.Use();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return B_OK;
}


static int
compare_keymaps(const KeymapChoice* a, const KeymapChoice* b)
{
	static BCollator collator;
	return collator.Compare(a->name.String(), b->name.String());
}


int32
GetKeymaps(KeymapChoiceList& list)
{
	// Moved from the installer's pill (Deskbar's InstallerItems.cpp), so
	// the pill and the installer's location step show one list (issue
	// #5222).
	BPath path;
	if (find_directory(B_SYSTEM_DATA_DIRECTORY, &path) != B_OK
		|| path.Append("Keymaps") != B_OK) {
		return 0;
	}
	BDirectory directory(path.Path());
	int32 added = 0;
	entry_ref ref;
	while (directory.GetNextRef(&ref) == B_OK) {
		KeymapChoice* choice = new KeymapChoice;
		choice->ref = ref;
		choice->name = B_TRANSLATE_NOCOLLECT_ALL(ref.name, "KeymapNames",
			NULL);
		list.AddItem(choice);
		added++;
	}
	list.SortItems(compare_keymaps);
	return added;
}


BString
CurrentKeymapName()
{
	BString name;
	entry_ref ref;
	if (GetCurrentKeymapRef(ref) == B_OK) {
		BNode node(&ref);
		node.ReadAttrString("keymap:name", &name);
	}
	if (name.IsEmpty())
		name = "US-International";
	return name;
}


}	// namespace BPrivate
// SPDX-SnippetEnd
