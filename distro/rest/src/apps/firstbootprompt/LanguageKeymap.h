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
 * cover the original work.
 */
#ifndef LANGUAGE_KEYMAP_H
#define LANGUAGE_KEYMAP_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The language and keymap choice of the welcome screen
// (BootPromptWindow.cpp), shared with the installer's pill in Deskbar
// (InstallerItems.cpp), which builds this file from here. Private to those
// two programs: they change the system's language and keymap before anyone
// has signed in, which no application should do, and it uses the Keymap
// preferences' Keymap class, which no library holds.

#include <Entry.h>
#include <ObjectList.h>
#include <String.h>


class BFont;


namespace BPrivate {


struct LanguageChoice {
	BString		code;
	BString		name;
};

typedef BObjectList<LanguageChoice, true> LanguageChoiceList;


// The languages the program with the signature has a catalog for, each in
// its own name when the font has its letters, else in the current
// language, sorted by name. Returns how many were added to the list.
int32	GetCatalogLanguages(const char* signature, const BFont& font,
			LanguageChoiceList& list);

// The languages of the welcome screen: those it has a catalog for. The
// installer's pill offers the same list.
int32	GetWelcomeLanguages(const BFont& font, LanguageChoiceList& list);

// The first preferred language, or "en" when there is none.
BString	FirstPreferredLanguage();

// Makes the language the preferred one, with its formatting conventions.
void	SetPreferredLanguage(const char* code);

// The name of the keymap (a file in the system's Keymaps folder) that goes
// with the language: its English name, or the mapping below for a language
// whose own keymap is not the usual one.
BString	KeymapNameForLanguage(const char* code);

// The keymap in use: Key_map in the user's settings.
status_t GetCurrentKeymapRef(entry_ref& ref);

// Loads the keymap, saves it as the keymap in use and makes the input
// server use it.
status_t UseKeymap(const entry_ref& ref);

struct KeymapChoice {
	entry_ref	ref;
	BString		name;
};

typedef BObjectList<KeymapChoice, true> KeymapChoiceList;

// The keymaps in the system's Keymaps folder, each with its translated
// name, sorted by that name. Returns how many were added to the list. The
// installer's pill and the installer's location step use this one list.
int32	GetKeymaps(KeymapChoiceList& list);

// The name of the keymap in use (its "keymap:name"), or US-International
// when Key_map has none.
BString	CurrentKeymapName();


}	// namespace BPrivate
// SPDX-SnippetEnd


#endif	// LANGUAGE_KEYMAP_H
