/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tools, AutoCorrect options: "Replace text as you type" and smart
 * quotes. The rules are WordCraft's (engine/src/cmd/tools/autocorrect.rs,
 * typing.rs and text/autoformat.rs), the quotes of each language come from
 * ICU (CLDR).
 */
#ifndef WRITAN_AUTO_CORRECT_H
#define WRITAN_AUTO_CORRECT_H


#include <String.h>

#include <string>
#include <utility>
#include <vector>


struct WritanPreferences;


struct AutoCorrectEntry {
	BString			from;
	BString			to;
	bool			builtIn;
};


// The replacement list as Tools, AutoCorrect options shows it, sorted: the
// built-in entries the person did not delete, and theirs.
std::vector<AutoCorrectEntry> writan_autocorrect_list(
	const WritanPreferences& preferences);

// The replacement of the word that ends `before` (the paragraph's text up
// to the caret), when `before` ends in a space or one of ,.;:!? (or
// `onEnter`, when Enter ends it): `from` is the byte offset in `before`
// where the replaced text starts, `end` where it ends, `to` its
// replacement. The built-in English words apply only when `language` is
// English; symbols and the person's own entries in any language.
bool writan_autocorrect(const WritanPreferences& preferences,
	const std::string& before, bool onEnter, const char* language,
	int32* from, int32* end, std::string* to);

// The curly quote for a straight quote `c` (`"` or `'`) typed after
// `before` in `language`: opening after a space, an opening bracket, a dash
// or an opening quote, else closing; an apostrophe after a letter.
std::string writan_smart_quote(const std::string& before, char c,
	const char* language);


#endif	// WRITAN_AUTO_CORRECT_H
