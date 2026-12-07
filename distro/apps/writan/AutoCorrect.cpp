/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "AutoCorrect.h"

#include <unicode/uchar.h>
#include <unicode/ulocdata.h>
#include <unicode/unistr.h>
#include <unicode/ustring.h>

#include <algorithm>
#include <string.h>
#include <strings.h>

#include "Preferences.h"


namespace {


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the WordCraft contributors
// SPDX-License-Identifier: MIT
// WordCraft engine/src/cmd/tools/autocorrect.rs: the built-in replacements
// (WordCraft's own list of common typos and symbols) and the smileys that
// are replaced also straight after a word ("ok:)").
struct Replacement {
	const char*	from;
	const char*	to;
};

const Replacement kBuiltIn[] = {
	{ "teh", "the" },
	{ "adn", "and" },
	{ "recieve", "receive" },
	{ "recieved", "received" },
	{ "seperate", "separate" },
	{ "definately", "definitely" },
	{ "occured", "occurred" },
	{ "untill", "until" },
	{ "wich", "which" },
	{ "becuase", "because" },
	{ "thier", "their" },
	{ "alot", "a lot" },
	{ "accomodate", "accommodate" },
	{ "acheive", "achieve" },
	{ "beleive", "believe" },
	{ "calender", "calendar" },
	{ "goverment", "government" },
	{ "tommorow", "tomorrow" },
	{ "wierd", "weird" },
	{ "i", "I" },
	{ "dont", "don't" },
	{ "cant", "can't" },
	{ "wont", "won't" },
	{ "didnt", "didn't" },
	{ "doesnt", "doesn't" },
	{ "isnt", "isn't" },
	{ "(c)", "\xc2\xa9" },
	{ "(r)", "\xc2\xae" },
	{ "(tm)", "\xe2\x84\xa2" },
	{ "...", "\xe2\x80\xa6" },
	{ "->", "\xe2\x86\x92" },
	{ "-->", "\xe2\x86\x92" },
	{ "<-", "\xe2\x86\x90" },
	{ "=>", "\xe2\x87\x92" },
	{ ":)", "\xe2\x98\xba" },
	{ ":-)", "\xe2\x98\xba" },
	{ ":(", "\xe2\x98\xb9" },
	{ ":-(", "\xe2\x98\xb9" },
	{ ":|", "\xf0\x9f\x98\x90" },
	{ "1/2", "\xc2\xbd" },
	{ "1/4", "\xc2\xbc" },
	{ "3/4", "\xc2\xbe" }
};

const char* kSmileys[] = { ":-)", ":-(", ":)", ":(", ":|" };


// A built-in entry that is an English word (letters and apostrophes only),
// not a symbol: those apply to English text only, as Word keeps a list per
// language (Polish "i" means "and").
bool
is_english_entry(const char* from)
{
	icu::UnicodeString text = icu::UnicodeString::fromUTF8(from);
	bool letter = false;
	for (int32_t i = 0; i < text.length(); i = text.moveIndex32(i, 1)) {
		UChar32 c = text.char32At(i);
		if (u_isalpha(c))
			letter = true;
		else if (c != '\'')
			return false;
	}
	return letter;
}


std::string
lower(const std::string& text)
{
	icu::UnicodeString unicode = icu::UnicodeString::fromUTF8(text);
	unicode.toLower();
	std::string result;
	unicode.toUTF8String(result);
	return result;
}


bool
all_lower(const char* text)
{
	icu::UnicodeString unicode = icu::UnicodeString::fromUTF8(text);
	for (int32_t i = 0; i < unicode.length(); i = unicode.moveIndex32(i, 1)) {
		if (!u_islower(unicode.char32At(i)))
			return false;
	}
	return true;
}


bool
starts_upper(const std::string& text)
{
	icu::UnicodeString unicode = icu::UnicodeString::fromUTF8(text);
	return unicode.length() > 0 && u_isupper(unicode.char32At(0));
}


std::string
capitalize(const std::string& text)
{
	icu::UnicodeString unicode = icu::UnicodeString::fromUTF8(text);
	if (unicode.length() == 0 || !u_islower(unicode.char32At(0)))
		return text;
	int32_t next = unicode.moveIndex32(0, 1);
	icu::UnicodeString first(unicode, 0, next);
	first.toUpper();
	first += icu::UnicodeString(unicode, next);
	std::string result;
	first.toUTF8String(result);
	return result;
}


bool
removed(const WritanPreferences& preferences, const char* from)
{
	for (size_t i = 0; i < preferences.autoCorrectRemoved.size(); i++) {
		if (preferences.autoCorrectRemoved[i] == from)
			return true;
	}
	return false;
}


// The replacement for `word`: the person's entry, else a built-in one not
// deleted. A built-in lowercase entry also matches the word with a capital
// ("Teh" gives "The").
bool
replacement(const WritanPreferences& preferences, const std::string& word,
	bool english, std::string* to)
{
	for (size_t i = 0; i < preferences.autoCorrectEntries.size(); i++) {
		if (word == preferences.autoCorrectEntries[i].first.String()) {
			*to = preferences.autoCorrectEntries[i].second.String();
			return true;
		}
	}
	for (size_t i = 0; i < sizeof(kBuiltIn) / sizeof(kBuiltIn[0]); i++) {
		const Replacement& entry = kBuiltIn[i];
		if ((!english && is_english_entry(entry.from))
			|| removed(preferences, entry.from))
			continue;
		bool own = false;
		for (size_t e = 0; e < preferences.autoCorrectEntries.size(); e++) {
			if (preferences.autoCorrectEntries[e].first == entry.from)
				own = true;
		}
		if (own)
			continue;
		if (word == entry.from) {
			*to = entry.to;
			return true;
		}
		if (all_lower(entry.from) && starts_upper(word)
			&& lower(word) == entry.from) {
			*to = capitalize(entry.to);
			return true;
		}
	}
	return false;
}


bool
ends_with(const std::string& text, const char* end)
{
	size_t length = strlen(end);
	return text.size() >= length
		&& text.compare(text.size() - length, length, end) == 0;
}


// The last code point of `text`, 0 when it is empty.
UChar32
last_character(const std::string& text)
{
	if (text.empty())
		return 0;
	icu::UnicodeString unicode = icu::UnicodeString::fromUTF8(text);
	return unicode.char32At(unicode.moveIndex32(unicode.length(), -1));
}
// SPDX-SnippetEnd


std::string
delimiter(const char* language, ULocaleDataDelimiterType type,
	const char* fallback)
{
	UErrorCode error = U_ZERO_ERROR;
	ULocaleData* data = ulocdata_open(language, &error);
	if (U_FAILURE(error) || data == NULL)
		return fallback;
	UChar buffer[8];
	int32_t length = ulocdata_getDelimiter(data, type, buffer, 8, &error);
	ulocdata_close(data);
	if (U_FAILURE(error) || length <= 0)
		return fallback;
	std::string result;
	icu::UnicodeString(buffer, length).toUTF8String(result);
	return result;
}


}	// namespace


std::vector<AutoCorrectEntry>
writan_autocorrect_list(const WritanPreferences& preferences)
{
	std::vector<AutoCorrectEntry> list;
	for (size_t i = 0; i < sizeof(kBuiltIn) / sizeof(kBuiltIn[0]); i++) {
		const Replacement& entry = kBuiltIn[i];
		bool own = false;
		for (size_t e = 0; e < preferences.autoCorrectEntries.size(); e++) {
			if (preferences.autoCorrectEntries[e].first == entry.from)
				own = true;
		}
		if (own || removed(preferences, entry.from))
			continue;
		AutoCorrectEntry item = { entry.from, entry.to, true };
		list.push_back(item);
	}
	for (size_t e = 0; e < preferences.autoCorrectEntries.size(); e++) {
		AutoCorrectEntry item = { preferences.autoCorrectEntries[e].first,
			preferences.autoCorrectEntries[e].second, false };
		list.push_back(item);
	}
	std::sort(list.begin(), list.end(),
		[](const AutoCorrectEntry& a, const AutoCorrectEntry& b) {
			int order = a.from.ICompare(b.from);
			return order != 0 ? order < 0 : a.from.Compare(b.from) < 0;
		});
	return list;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the WordCraft contributors
// SPDX-License-Identifier: MIT
// WordCraft engine/src/cmd/tools/typing.rs, autocorrect_word(): the word
// ends at a space or punctuation, starts after the last white space; a
// whole-word replacement, else "wait..." gives "wait…", else a smiley at
// the end of the word.
bool
writan_autocorrect(const WritanPreferences& preferences,
	const std::string& before, bool onEnter, const char* language,
	int32* from, int32* end, std::string* to)
{
	if (!preferences.replaceText || before.empty())
		return false;
	size_t trigger = 0;
	if (!onEnter) {
		char last = before[before.size() - 1];
		if (last != ' ' && strchr(",.;:!?", last) == NULL)
			return false;
		trigger = 1;
	}
	std::string body = before.substr(0, before.size() - trigger);
	*end = (int32)body.size();
	icu::UnicodeString unicode = icu::UnicodeString::fromUTF8(body);
	int32_t start16 = 0;
	for (int32_t i = unicode.length(); i > 0;) {
		int32_t previous = unicode.moveIndex32(i, -1);
		if (u_isUWhiteSpace(unicode.char32At(previous))) {
			start16 = i;
			break;
		}
		i = previous;
	}
	std::string prefix;
	icu::UnicodeString(unicode, 0, start16).toUTF8String(prefix);
	size_t start = prefix.size();
	std::string word = body.substr(start);
	if (word.empty() || word.find("\xef\xbf\xbc") != std::string::npos)
		return false;

	bool english = language == NULL || language[0] == '\0'
		|| strncasecmp(language, "en", 2) == 0;
	// R5: one letter before a period is the start of "i.e." or an initial,
	// not the word "i" (Word keeps such exceptions too).
	bool initial = !onEnter && before[before.size() - 1] == '.'
		&& icu::UnicodeString::fromUTF8(word).countChar32() == 1;
	if (!initial && replacement(preferences, word, english, to)) {
		*from = (int32)start;
		return true;
	}
	// Review 4.17: "..." and a smiley at the end of a word are replaced
	// as the person's list says: deleted, or with their own replacement.
	if (word.size() > 3 && ends_with(word, "...")
		&& replacement(preferences, "...", english, to)) {
		*from = (int32)(start + word.size() - 3);
		return true;
	}
	for (size_t i = 0; i < sizeof(kSmileys) / sizeof(kSmileys[0]); i++) {
		if (word.size() > strlen(kSmileys[i]) && ends_with(word, kSmileys[i])
			&& replacement(preferences, kSmileys[i], english, to)) {
			*from = (int32)(start + word.size() - strlen(kSmileys[i]));
			return true;
		}
	}
	return false;
}


// WordCraft engine/src/cmd/text/autoformat.rs, smart_quote(): opening after
// nothing, a space, an opening bracket, a dash, a guillemet or a low quote,
// or after the other opening quote; else closing. R5: the quotes are the
// language's (ICU), and a single quote after a letter or digit is the
// apostrophe, which is U+2019 in every language Word knows.
std::string
writan_smart_quote(const std::string& before, char c, const char* language)
{
	UChar32 previous = last_character(before);
	std::string openDouble = delimiter(language, ULOCDATA_QUOTATION_START,
		"\xe2\x80\x9c");
	std::string closeDouble = delimiter(language, ULOCDATA_QUOTATION_END,
		"\xe2\x80\x9d");
	std::string openSingle = delimiter(language,
		ULOCDATA_ALT_QUOTATION_START, "\xe2\x80\x98");
	std::string closeSingle = delimiter(language, ULOCDATA_ALT_QUOTATION_END,
		"\xe2\x80\x99");

	icu::UnicodeString openers = icu::UnicodeString::fromUTF8(
		"([{<\xe2\x80\x94\xe2\x80\x93\xc2\xab\xe2\x80\xb9\xe2\x80\x9e"
		"\xe2\x80\x9a");
	std::string previousText;
	if (previous != 0)
		icu::UnicodeString(previous).toUTF8String(previousText);
	bool opening = previous == 0 || u_isUWhiteSpace(previous)
		|| openers.indexOf(previous) >= 0
		|| (c == '"' && previousText == openSingle)
		|| (c == '\'' && previousText == openDouble);
	if (c == '"')
		return opening ? openDouble : closeDouble;
	if (c != '\'')
		return std::string(1, c);
	if (!opening && (u_isalnum(previous)))
		return "\xe2\x80\x99";
	return opening ? openSingle : closeSingle;
}
// SPDX-SnippetEnd
