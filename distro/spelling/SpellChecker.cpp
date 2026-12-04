/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Be side of the Spelling Kit: dictionaries found with BPathFinder and
 * shared by every BSpellChecker of a process, the personal dictionary, the
 * context menu items and the underline.
 */


#include "R5Spelling.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <Autolock.h>
#include <Catalog.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Font.h>
#include <Handler.h>
#include <Locker.h>
#include <LocaleRoster.h>
#include <Menu.h>
#include <MenuItem.h>
#include <Message.h>
#include <OS.h>
#include <Path.h>
#include <PathFinder.h>
#include <Shape.h>
#include <String.h>
#include <StringList.h>
#include <UnicodeChar.h>
#include <View.h>

#include "AffixDictionary.h"
#include "HyphenPatterns.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Spelling"


using BSpellingKit::Private::AffixDictionary;
using BSpellingKit::Private::HyphenPatterns;


namespace {


// Everything below is shared by the checkers of this process.
BLocker sLock("spelling");
std::map<std::string, AffixDictionary*> sDictionaries;
std::map<std::string, HyphenPatterns*> sPatterns;
std::set<std::string> sPersonal;
time_t sPersonalTime = -1;
bigtime_t sPersonalChecked = -1;


// "en-US", "en_us" -> "en_US"; "nl" -> "nl".
std::string
file_code(const char* language)
{
	std::string code;
	bool region = false;
	for (const char* c = language; *c != '\0'; c++) {
		if (*c == '-' || *c == '_') {
			code += '_';
			region = true;
		} else if (region)
			code += (char)toupper((unsigned char)*c);
		else
			code += (char)tolower((unsigned char)*c);
	}
	return code;
}


std::string
bcp47(const std::string& code)
{
	std::string result = code;
	std::replace(result.begin(), result.end(), '_', '-');
	return result;
}


std::string
system_language()
{
	BMessage preferred;
	const char* language = NULL;
	if (BLocaleRoster::Default()->GetPreferredLanguages(&preferred) == B_OK
		&& preferred.FindString("language", &language) == B_OK
		&& language != NULL && language[0] != '\0') {
		return language;
	}
	return "en-US";
}


// Every file `<name><suffix>` in the "spelling" or "hyphenation" data
// directories, by name: the first directory wins (user before system).
void
data_files(const char* directory, const char* suffix,
	std::map<std::string, std::string>& files)
{
	BStringList paths;
	if (BPathFinder::FindPaths(B_FIND_PATH_DATA_DIRECTORY, directory,
			B_FIND_PATH_EXISTING_ONLY, paths) != B_OK) {
		return;
	}
	size_t suffixLength = strlen(suffix);
	for (int32 i = 0; i < paths.CountStrings(); i++) {
		BDirectory folder(paths.StringAt(i).String());
		BEntry entry;
		while (folder.GetNextEntry(&entry) == B_OK) {
			char name[B_FILE_NAME_LENGTH];
			if (entry.GetName(name) != B_OK)
				continue;
			size_t length = strlen(name);
			if (length <= suffixLength
				|| strcmp(name + length - suffixLength, suffix) != 0) {
				continue;
			}
			std::string key(name, length - suffixLength);
			if (files.find(key) != files.end())
				continue;
			BPath path;
			if (entry.GetPath(&path) == B_OK)
				files[key] = path.Path();
		}
	}
}


// The dictionary file name ("en_US") for a BCP 47 code: the same code, else
// the same language in its own country ("nl" -> "nl_NL"), else American
// English for "en", else the first of that language.
std::string
dictionary_for(const char* language,
	const std::map<std::string, std::string>& files)
{
	std::string code = file_code(language);
	if (files.find(code) != files.end())
		return code;
	std::string primary = code.substr(0, code.find('_'));
	std::string own = primary + "_";
	for (size_t i = 0; i < primary.size(); i++)
		own += (char)toupper((unsigned char)primary[i]);
	if (files.find(own) != files.end())
		return own;
	if (primary == "en" && files.find("en_US") != files.end())
		return "en_US";
	for (std::map<std::string, std::string>::const_iterator it
			= files.begin(); it != files.end(); it++) {
		if (it->first.compare(0, primary.size() + 1, primary + "_") == 0
			|| it->first == primary) {
			return it->first;
		}
	}
	return std::string();
}


BPath
personal_path()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return BPath();
	path.Append("spelling/personal");
	return path;
}


// Reads the personal dictionary again when it changed. Holds sLock.
void
refresh_personal()
{
	bigtime_t now = system_time();
	if (sPersonalChecked >= 0 && now - sPersonalChecked < 1000000)
		return;
	sPersonalChecked = now;
	BPath path = personal_path();
	struct stat info;
	if (path.InitCheck() != B_OK || stat(path.Path(), &info) != 0) {
		sPersonal.clear();
		sPersonalTime = -1;
		return;
	}
	if (info.st_mtime == sPersonalTime)
		return;
	sPersonalTime = info.st_mtime;
	sPersonal.clear();
	FILE* file = fopen(path.Path(), "r");
	if (file == NULL)
		return;
	char line[512];
	while (fgets(line, sizeof(line), file) != NULL) {
		size_t length = strcspn(line, "\r\n");
		if (length > 0)
			sPersonal.insert(std::string(line, length));
	}
	fclose(file);
}


status_t
write_personal(const std::set<std::string>& words)
{
	BPath path = personal_path();
	if (path.InitCheck() != B_OK)
		return B_ERROR;
	BPath folder;
	path.GetParent(&folder);
	create_directory(folder.Path(), 0755);
	BString text;
	for (std::set<std::string>::const_iterator it = words.begin();
			it != words.end(); it++) {
		text << it->c_str() << "\n";
	}
	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	ssize_t written = file.Write(text.String(), text.Length());
	if (written != text.Length())
		return written < 0 ? (status_t)written : B_IO_ERROR;
	// Read it again on the next check, also within the same second.
	sPersonalChecked = -1;
	sPersonalTime = -1;
	return B_OK;
}


bool
is_word_character(uint32 c, const std::u32string& extra)
{
	if (BUnicodeChar::IsAlpha(c) || BUnicodeChar::IsDigit(c))
		return true;
	return extra.find((char32_t)c) != std::u32string::npos;
}


// A character that joins two parts of one word: "don't", "l'homme",
// "well-known".
bool
is_joiner(uint32 c, const std::u32string& extra)
{
	return c == '\'' || c == 0x2019 || c == '-' || c == 0x2010
		|| c == '.' || extra.find((char32_t)c) != std::u32string::npos;
}


// A suggestion in bold, as the first lines of a spelling menu.
class SuggestionItem : public BMenuItem {
public:
	SuggestionItem(const char* label, BMessage* message)
		:
		BMenuItem(label, message)
	{
	}

	virtual void DrawContent()
	{
		BMenu* menu = Menu();
		BFont font;
		menu->GetFont(&font);
		BFont bold(font);
		bold.SetFace(B_BOLD_FACE);
		menu->SetFont(&bold, B_FONT_FACE);
		BMenuItem::DrawContent();
		menu->SetFont(&font, B_FONT_FACE);
	}

	virtual void GetContentSize(float* width, float* height)
	{
		BMenuItem::GetContentSize(width, height);
		BFont font;
		Menu()->GetFont(&font);
		BFont bold(font);
		bold.SetFace(B_BOLD_FACE);
		*width += bold.StringWidth(Label()) - font.StringWidth(Label());
	}
};


}	// namespace


// #pragma mark - C calls


status_t
r5_spell_get_languages(BMessage* languages)
{
	if (languages == NULL)
		return B_BAD_VALUE;
	std::map<std::string, std::string> affixes;
	std::map<std::string, std::string> words;
	data_files("spelling", ".aff", affixes);
	data_files("spelling", ".dic", words);
	for (std::map<std::string, std::string>::const_iterator it
			= affixes.begin(); it != affixes.end(); it++) {
		if (words.find(it->first) != words.end())
			languages->AddString("language", bcp47(it->first).c_str());
	}
	return B_OK;
}


status_t
r5_spell_add_word(const char* word)
{
	if (word == NULL || word[0] == '\0' || strchr(word, '\n') != NULL)
		return B_BAD_VALUE;
	BAutolock locker(sLock);
	sPersonalChecked = -1;
	refresh_personal();
	std::set<std::string> words = sPersonal;
	if (!words.insert(word).second)
		return B_OK;
	status_t status = write_personal(words);
	if (status == B_OK)
		sPersonal = words;
	return status;
}


status_t
r5_spell_remove_word(const char* word)
{
	if (word == NULL)
		return B_BAD_VALUE;
	BAutolock locker(sLock);
	sPersonalChecked = -1;
	refresh_personal();
	std::set<std::string> words = sPersonal;
	if (words.erase(word) == 0)
		return B_ENTRY_NOT_FOUND;
	status_t status = write_personal(words);
	if (status == B_OK)
		sPersonal = words;
	return status;
}


void
r5_spell_draw_underline(BView* view, BPoint start, float width)
{
	if (view == NULL || width <= 0)
		return;
	view->PushState();
	view->SetHighColor(ui_color(B_FAILURE_COLOR));
	view->SetPenSize(1.0f);
	view->SetDrawingMode(B_OP_ALPHA);
	// Two pixels up and down, a step of two pixels: readable at every size
	// without covering the next line.
	const float step = 2.0f;
	const float top = start.y + 1.0f;
	const float bottom = start.y + 3.0f;
	// Line segments with both ends given: a BShape is drawn from the pen
	// location, which a pushed, scaled state does not place where the
	// caller expects.
	rgb_color color = view->HighColor();
	int32 count = (int32)(width / step) + 1;
	view->BeginLineArray(count);
	BPoint from(start.x, bottom);
	bool up = true;
	for (float x = start.x + step; x <= start.x + width + 0.01f; x += step) {
		BPoint to(x, up ? top : bottom);
		view->AddLine(from, to, color);
		from = to;
		up = !up;
	}
	view->EndLineArray();
	view->PopState();
}


// #pragma mark - BSpellChecker


namespace BSpellingKit {


struct BSpellChecker::Data {
	AffixDictionary*		dictionary;
	std::string				language;
	std::set<std::string>	ignored;
};


BSpellChecker::BSpellChecker(const char* language)
	:
	fData(new(std::nothrow) Data)
{
	if (fData == NULL)
		return;
	fData->dictionary = NULL;
	std::string wanted = language != NULL ? language : system_language();

	BAutolock locker(sLock);
	std::map<std::string, std::string> affixes;
	std::map<std::string, std::string> words;
	data_files("spelling", ".aff", affixes);
	data_files("spelling", ".dic", words);
	for (std::map<std::string, std::string>::iterator it = affixes.begin();
			it != affixes.end();) {
		if (words.find(it->first) == words.end())
			affixes.erase(it++);
		else
			it++;
	}
	std::string code = dictionary_for(wanted.c_str(), affixes);
	if (code.empty())
		return;
	fData->language = bcp47(code);

	std::map<std::string, AffixDictionary*>::iterator found
		= sDictionaries.find(code);
	if (found != sDictionaries.end()) {
		fData->dictionary = found->second;
		return;
	}
	AffixDictionary* dictionary = new(std::nothrow) AffixDictionary;
	if (dictionary == NULL)
		return;
	if (!dictionary->Load(affixes[code].c_str(), words[code].c_str())) {
		delete dictionary;
		return;
	}
	dictionary->SetExtraWords(&sPersonal);
	// Kept for the life of the process: the next checker of this language
	// starts at once.
	sDictionaries[code] = dictionary;
	fData->dictionary = dictionary;
}


BSpellChecker::~BSpellChecker()
{
	delete fData;
}


status_t
BSpellChecker::InitCheck() const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	return fData->dictionary != NULL ? B_OK : B_NAME_NOT_FOUND;
}


const char*
BSpellChecker::Language() const
{
	return fData != NULL ? fData->language.c_str() : "";
}


bool
BSpellChecker::Check(const char* word, int32 length) const
{
	if (word == NULL)
		return true;
	if (InitCheck() != B_OK)
		return true;
	std::string text = length < 0 ? std::string(word)
		: std::string(word, length);
	if (text.empty() || fData->ignored.count(text) != 0)
		return true;
	BAutolock locker(sLock);
	refresh_personal();
	return fData->dictionary->Check(text);
}


status_t
BSpellChecker::GetSuggestions(const char* word, BStringList* suggestions,
	int32 maxCount) const
{
	if (word == NULL || suggestions == NULL)
		return B_BAD_VALUE;
	status_t status = InitCheck();
	if (status != B_OK)
		return status;
	std::vector<std::string> found;
	{
		BAutolock locker(sLock);
		refresh_personal();
		fData->dictionary->Suggest(word, found, maxCount);
	}
	for (size_t i = 0; i < found.size(); i++)
		suggestions->Add(found[i].c_str());
	return B_OK;
}


bool
BSpellChecker::NextMisspelling(const char* text, int32 length, int32 from,
	int32* start, int32* end) const
{
	if (text == NULL || start == NULL || end == NULL || InitCheck() != B_OK)
		return false;
	if (length < 0)
		length = strlen(text);
	std::u32string extra = fData->dictionary->WordCharacters();

	int32 offset = std::max((int32)0, std::min(from, length));
	// Start at the beginning of a word, not inside one. At the end of a word
	// (the next character is not a word character) nothing is moved back,
	// or a caller that goes on from the end would find that word again.
	bool inside = false;
	if (offset > 0 && offset < length) {
		const char* here = text + offset;
		inside = is_word_character(BUnicodeChar::FromUTF8(&here), extra);
	}
	while (inside && offset > 0 && offset < length) {
		const char* previous = text + offset - 1;
		while (previous > text && (*previous & 0xc0) == 0x80)
			previous--;
		const char* scan = previous;
		uint32 c = BUnicodeChar::FromUTF8(&scan);
		if (!is_word_character(c, extra))
			break;
		offset = previous - text;
	}

	while (offset < length) {
		// Skip to the next word.
		const char* scan = text + offset;
		uint32 c = BUnicodeChar::FromUTF8(&scan);
		if (!is_word_character(c, extra)) {
			offset = scan - text;
			continue;
		}
		int32 wordStart = offset;
		int32 wordEnd = scan - text;
		bool digits = BUnicodeChar::IsDigit(c);
		bool allUpper = BUnicodeChar::IsUpper(c);
		int32 letters = 1;
		while (wordEnd < length) {
			const char* next = text + wordEnd;
			uint32 d = BUnicodeChar::FromUTF8(&next);
			if (is_word_character(d, extra)) {
				digits |= BUnicodeChar::IsDigit(d);
				allUpper &= !BUnicodeChar::IsLower(d);
				letters++;
				wordEnd = next - text;
				continue;
			}
			// A joiner counts only between two word characters.
			if (is_joiner(d, extra) && next - text < length) {
				const char* after = next;
				uint32 e = BUnicodeChar::FromUTF8(&after);
				if (is_word_character(e, extra)) {
					wordEnd = next - text;
					continue;
				}
			}
			break;
		}
		offset = wordEnd;

		// Not checked: one letter, words with digits, ALL CAPS, web and
		// mail addresses.
		if (letters < 2 || digits || allUpper)
			continue;
		if (wordStart > 0 && (text[wordStart - 1] == '@'
				|| text[wordStart - 1] == '/' || text[wordStart - 1] == '.'
				|| text[wordStart - 1] == ':')) {
			continue;
		}
		if (wordEnd < length && (text[wordEnd] == '@'
				|| (text[wordEnd] == ':' && wordEnd + 1 < length
					&& text[wordEnd + 1] == '/'))) {
			// Skip the rest of the address.
			while (offset < length && text[offset] != ' '
				&& text[offset] != '\n' && text[offset] != '\t') {
				offset++;
			}
			continue;
		}
		std::string word(text + wordStart, wordEnd - wordStart);
		if (word.compare(0, 4, "www.") == 0)
			continue;
		if (Check(word.c_str(), word.size()))
			continue;
		// "etc." and "e.g.": the full stop after the word.
		if (wordEnd < length && text[wordEnd] == '.'
			&& Check((word + ".").c_str()))
			continue;
		*start = wordStart;
		*end = wordEnd;
		return true;
	}
	return false;
}


void
BSpellChecker::Ignore(const char* word)
{
	if (fData != NULL && word != NULL)
		fData->ignored.insert(word);
}


status_t
BSpellChecker::AddMenuItems(BMenu* menu, const char* word,
	const BMessage& replace, BHandler* target)
{
	if (menu == NULL || word == NULL)
		return B_BAD_VALUE;
	BStringList suggestions;
	GetSuggestions(word, &suggestions, 5);
	for (int32 i = 0; i < suggestions.CountStrings(); i++) {
		BMessage* message = new BMessage(replace);
		message->AddString("text", suggestions.StringAt(i));
		message->AddString("word", word);
		BMenuItem* item = new SuggestionItem(
			suggestions.StringAt(i).String(), message);
		item->SetTarget(target);
		menu->AddItem(item);
	}
	if (suggestions.IsEmpty()) {
		BMenuItem* item = new BMenuItem(B_TRANSLATE("No suggestions"), NULL);
		item->SetEnabled(false);
		menu->AddItem(item);
	}
	menu->AddSeparatorItem();

	BMessage* add = new BMessage(B_SPELL_ADD_WORD);
	add->AddString("word", word);
	BMenuItem* item = new BMenuItem(B_TRANSLATE("Add to dictionary"), add);
	item->SetTarget(target);
	menu->AddItem(item);

	BMessage* ignore = new BMessage(B_SPELL_IGNORE_WORD);
	ignore->AddString("word", word);
	item = new BMenuItem(B_TRANSLATE("Ignore"), ignore);
	item->SetTarget(target);
	menu->AddItem(item);
	return B_OK;
}


// #pragma mark - BHyphenator


struct BHyphenator::Data {
	HyphenPatterns*		patterns;
	std::string			language;
};


BHyphenator::BHyphenator(const char* language)
	:
	fData(new(std::nothrow) Data)
{
	if (fData == NULL)
		return;
	fData->patterns = NULL;
	std::string wanted = language != NULL ? language : system_language();

	BAutolock locker(sLock);
	std::map<std::string, std::string> files;
	data_files("hyphenation", ".pat.txt", files);
	// The files are hyph-<code>, in lower case: "hyph-en-us".
	std::string code;
	for (size_t i = 0; i < wanted.size(); i++)
		code += wanted[i] == '_' ? '-' : (char)tolower((unsigned char)wanted[i]);
	std::string primary = code.substr(0, code.find('-'));
	std::string name;
	if (files.find("hyph-" + code) != files.end())
		name = "hyph-" + code;
	else if (files.find("hyph-" + primary) != files.end())
		name = "hyph-" + primary;
	else if (primary == "en" && files.find("hyph-en-us") != files.end())
		name = "hyph-en-us";
	else if (primary == "de" && files.find("hyph-de-1996") != files.end()) {
		// German in today's spelling (1996, reformed 2006); hyph-utf8
		// names it after the reform.
		name = "hyph-de-1996";
	}
	if (name.empty())
		return;
	fData->language = name.substr(5);

	std::map<std::string, HyphenPatterns*>::iterator found
		= sPatterns.find(name);
	if (found != sPatterns.end()) {
		fData->patterns = found->second;
		return;
	}
	std::string patterns = files[name];
	std::string folder = patterns.substr(0, patterns.rfind('/'));
	HyphenPatterns* loaded = new(std::nothrow) HyphenPatterns;
	if (loaded == NULL)
		return;
	if (!loaded->Load(patterns.c_str(),
			(folder + "/" + name + ".hyp.txt").c_str(),
			(folder + "/licenses/" + name + ".lic.txt").c_str())) {
		delete loaded;
		return;
	}
	sPatterns[name] = loaded;
	fData->patterns = loaded;
}


BHyphenator::~BHyphenator()
{
	delete fData;
}


status_t
BHyphenator::InitCheck() const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	return fData->patterns != NULL ? B_OK : B_NAME_NOT_FOUND;
}


const char*
BHyphenator::Language() const
{
	return fData != NULL ? fData->language.c_str() : "";
}


int32
BHyphenator::GetBreaks(const char* word, int32 length, int32* offsets,
	int32 maxCount) const
{
	if (word == NULL || offsets == NULL || maxCount <= 0
		|| InitCheck() != B_OK) {
		return 0;
	}
	std::string text = length < 0 ? std::string(word)
		: std::string(word, length);
	// Only plain words: a word with digits or a hyphen of its own is left
	// as it is.
	const char* scan = text.c_str();
	std::vector<int32> starts;
	while (*scan != '\0') {
		starts.push_back(scan - text.c_str());
		uint32 c = BUnicodeChar::FromUTF8(&scan);
		if (!BUnicodeChar::IsAlpha(c) && c != '\'' && c != 0x2019)
			return 0;
	}
	std::vector<int> points;
	fData->patterns->Hyphenate(text, points);
	int32 count = 0;
	for (size_t i = 0; i < points.size() && count < maxCount; i++) {
		if (points[i] > 0 && points[i] < (int)starts.size())
			offsets[count++] = starts[points[i]];
	}
	return count;
}


}	// namespace BSpellingKit
