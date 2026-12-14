/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5SetupChoices.h"

#include <ctype.h>
#include <string.h>


struct LayoutKeymap {
	const char*	klid;
	const char*	keymap;
};


// Windows keyboard layout IDs (the keys of HKLM\SYSTEM\CurrentControlSet\
// Control\Keyboard Layouts) and the R5 keymap of the same layout
// (haiku/src/data/keymaps). Not listed, so R5_FALLBACK_KEYMAP: Dutch
// (00000413, owner, 14 Dec 2026, as the installer), and the Cyrillic
// layouts (Russian, Ukrainian, Belarusian, Bulgarian, Serbian Cyrillic,
// Macedonian, Kazakh).
static const LayoutKeymap kLayouts[] = {
	{ "00000405", "Czech" },
	{ "00000406", "Danish" },
	{ "00000407", "German" },
	{ "00000408", "Greek" },
	{ "00000409", "US" },
	{ "0000040a", "Spanish" },
	{ "0000040b", "Swedish" },		// Finnish: the same layout
	{ "0000040c", "French" },
	{ "0000040d", "Hebrew" },
	{ "0000040e", "Hungarian" },
	{ "0000040f", "Icelandic" },
	{ "00000410", "Italian" },
	{ "00000411", "Japanese" },
	{ "00000414", "Norwegian" },
	{ "00000415", "Polish" },
	{ "00000416", "Brazilian (ABNT2)" },
	{ "00000418", "Romanian" },
	{ "0000041b", "Slovak" },
	{ "0000041c", "Albanian" },
	{ "0000041d", "Swedish" },
	{ "0000041e", "Thai (TIS-820.2538)" },
	{ "0000041f", "Turkish (Type-Q)" },
	{ "00000424", "Slovene" },
	{ "00000425", "Estonian" },
	{ "00000438", "Faeroese" },
	{ "0000080a", "Latin-American" },
	{ "0000080c", "Belgian (point)" },
	{ "00000807", "Swiss-German" },
	{ "00000809", "United-Kingdom" },
	{ "0000081a", "Serbian (Latin)" },
	{ "00000813", "Belgian (point)" },
	{ "00000816", "Portuguese" },
	{ "00001009", "Canadian-French" },
	{ "0000100c", "Swiss-French" },
	{ "00001809", "Irish" },
	{ "00000c0c", "Canadian-French" },
	{ "00010401", "Arabic (102)" },
	{ "00010409", "Dvorak" },
	{ "0001040a", "Spanish" },
	{ "0001040e", "Hungarian" },
	{ "00010415", "Polish (Typewriter)" },
	{ "00010416", "Brazilian (ABNT2)" },
	{ "00010418", "Romanian" },
	{ "0001041f", "Turkish (Type-F)" },
	{ "00010427", "Lithuanian" },
	{ "0001080c", "Belgian (comma)" },
	{ "00020409", "US-International" },
	{ "00020427", "Lithuanian (Standard)" },
};


const char*
r5_keymap_for_windows_layout(const char* klid)
{
	if (klid == NULL)
		return R5_FALLBACK_KEYMAP;
	char lower[9];
	size_t length = strlen(klid);
	if (length != 8)
		return R5_FALLBACK_KEYMAP;
	for (size_t i = 0; i < 8; i++) {
		if (!isxdigit((unsigned char)klid[i]))
			return R5_FALLBACK_KEYMAP;
		lower[i] = (char)tolower((unsigned char)klid[i]);
	}
	lower[8] = '\0';
	for (size_t i = 0; i < sizeof(kLayouts) / sizeof(kLayouts[0]); i++) {
		if (strcmp(kLayouts[i].klid, lower) == 0)
			return kLayouts[i].keymap;
	}
	return R5_FALLBACK_KEYMAP;
}


std::string
r5_setup_language_from_windows(const char* name)
{
	std::string language;
	if (name == NULL || name[0] == '\0' || strlen(name) > 32)
		return language;
	for (const char* c = name; *c != '\0'; c++) {
		if (*c == '-')
			language += '_';
		else if (isalnum((unsigned char)*c))
			language += *c;
		else
			return std::string();
	}
	return language;
}


bool
r5_setup_choice_usable(const std::string& value)
{
	if (value.empty() || value.size() > 64)
		return false;
	for (size_t i = 0; i < value.size(); i++) {
		unsigned char c = (unsigned char)value[i];
		if (c < 0x20 || c > 0x7e || c == '"' || c == '\\' || c == '#')
			return false;
	}
	return true;
}


static void
add_choice(std::string& text, const char* name, const std::string& value)
{
	if (!r5_setup_choice_usable(value))
		return;
	text += name;
	text += " \"";
	text += value;
	text += "\"\n";
}


std::string
r5_setup_choices_text(const std::string& timeZone, const std::string& keymap,
	const std::string& language, const std::string& login)
{
	std::string text = "# R5 Setup for Windows: Windows' time zone, keyboard "
		"and language.\n# FirstBootPrompt writes them on the first start "
		"and removes this file.\n";
	add_choice(text, "timezone", timeZone);
	add_choice(text, "keymap", keymap);
	add_choice(text, "language", language);
	add_choice(text, "login", login);
	return text;
}
