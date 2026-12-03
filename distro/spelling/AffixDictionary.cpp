/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Reads the Hunspell dictionary format as hunspell(5) describes it. R5's own
 * code; no Hunspell code was read or used.
 */


#include "AffixDictionary.h"

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#include <sstream>


namespace BSpellingKit {
namespace Private {


namespace {


const int kMaxCompoundParts = 6;
const size_t kMaxCompoundLength = 64;
	// characters; longer words are not split
const int kSuggestMilliseconds = 400;


std::vector<std::string>
split_fields(const std::string& line)
{
	std::vector<std::string> fields;
	size_t i = 0;
	while (i < line.size()) {
		while (i < line.size() && (line[i] == ' ' || line[i] == '\t'))
			i++;
		if (i >= line.size())
			break;
		size_t start = i;
		while (i < line.size() && line[i] != ' ' && line[i] != '\t')
			i++;
		fields.push_back(line.substr(start, i - start));
	}
	return fields;
}


bool
is_number(const std::string& text)
{
	if (text.empty())
		return false;
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] < '0' || text[i] > '9')
			return false;
	}
	return true;
}


bool
starts_with(const std::string& text, const std::string& prefix)
{
	return text.size() >= prefix.size()
		&& text.compare(0, prefix.size(), prefix) == 0;
}


bool
ends_with(const std::string& text, const std::string& suffix)
{
	return text.size() >= suffix.size()
		&& text.compare(text.size() - suffix.size(), suffix.size(), suffix)
			== 0;
}


bool
is_continuation(char c)
{
	return ((unsigned char)c & 0xc0) == 0x80;
}


// The text up to an unescaped '/', and the rest after it.
void
split_slash(const std::string& text, std::string& before, std::string& after)
{
	before.clear();
	after.clear();
	for (size_t i = 0; i < text.size(); i++) {
		if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == '/') {
			before += '/';
			i++;
			continue;
		}
		if (text[i] == '/' && i > 0) {
			after = text.substr(i + 1);
			return;
		}
		before += text[i];
	}
}


}	// namespace


// #pragma mark - Condition


bool
Condition::Matches(const std::u32string& word, bool atEnd) const
{
	if (items.size() > word.size())
		return false;
	size_t start = atEnd ? word.size() - items.size() : 0;
	for (size_t i = 0; i < items.size(); i++) {
		const Item& item = items[i];
		if (item.any)
			continue;
		char32_t c = word[start + i];
		bool found = item.characters.find(c) != std::u32string::npos;
		if (found == item.negate)
			return false;
	}
	return true;
}


// #pragma mark - AffixDictionary


AffixDictionary::AffixDictionary()
	:
	fFlagType(FLAG_CHAR),
	fLongestSuffix(0),
	fLongestPrefix(0),
	fForbidden(0),
	fNeedAffix(0),
	fKeepCase(0),
	fNoSuggest(0),
	fOnlyInCompound(0),
	fCircumfix(0),
	fForceUpper(0),
	fCompound(0),
	fCompoundBegin(0),
	fCompoundMiddle(0),
	fCompoundEnd(0),
	fCompoundPermit(0),
	fCompoundForbid(0),
	fCompoundMin(3),
	fCheckDuplicate(false),
	fCheckCase(false),
	fFullStrip(false),
	fNoSplitSuggestions(false),
	fExtraWords(NULL)
{
}


// #pragma mark - UTF-8 and case


std::u32string
AffixDictionary::Decode(const std::string& text)
{
	std::u32string result;
	result.reserve(text.size());
	for (size_t i = 0; i < text.size();) {
		unsigned char c = text[i];
		char32_t value;
		int extra;
		if (c < 0x80) {
			value = c;
			extra = 0;
		} else if ((c & 0xe0) == 0xc0) {
			value = c & 0x1f;
			extra = 1;
		} else if ((c & 0xf0) == 0xe0) {
			value = c & 0x0f;
			extra = 2;
		} else if ((c & 0xf8) == 0xf0) {
			value = c & 0x07;
			extra = 3;
		} else {
			value = 0xfffd;
			extra = 0;
		}
		i++;
		for (int k = 0; k < extra && i < text.size(); k++, i++)
			value = (value << 6) | ((unsigned char)text[i] & 0x3f);
		result += value;
	}
	return result;
}


std::string
AffixDictionary::Encode(const std::u32string& text)
{
	std::string result;
	result.reserve(text.size());
	for (size_t i = 0; i < text.size(); i++) {
		char32_t c = text[i];
		if (c < 0x80)
			result += (char)c;
		else if (c < 0x800) {
			result += (char)(0xc0 | (c >> 6));
			result += (char)(0x80 | (c & 0x3f));
		} else if (c < 0x10000) {
			result += (char)(0xe0 | (c >> 12));
			result += (char)(0x80 | ((c >> 6) & 0x3f));
			result += (char)(0x80 | (c & 0x3f));
		} else {
			result += (char)(0xf0 | (c >> 18));
			result += (char)(0x80 | ((c >> 12) & 0x3f));
			result += (char)(0x80 | ((c >> 6) & 0x3f));
			result += (char)(0x80 | (c & 0x3f));
		}
	}
	return result;
}


//! Case for the Latin letters of the languages R5 ships (Basic Latin,
//! Latin-1 and Latin Extended-A) and Greek; other letters keep their case.
char32_t
AffixDictionary::ToLower(char32_t c)
{
	if (c >= 'A' && c <= 'Z')
		return c + 32;
	if (c < 0xc0)
		return c;
	if (c <= 0xde && c != 0xd7)
		return c + 32;
	if (c >= 0x100 && c <= 0x137 && c != 0x130)
		return (c & 1) == 0 ? c + 1 : c;
	if (c == 0x130)
		return 'i';
	if (c >= 0x139 && c <= 0x148)
		return (c & 1) == 1 ? c + 1 : c;
	if (c >= 0x14a && c <= 0x177)
		return (c & 1) == 0 ? c + 1 : c;
	if (c == 0x178)
		return 0xff;
	if (c >= 0x179 && c <= 0x17e)
		return (c & 1) == 1 ? c + 1 : c;
	if (c >= 0x391 && c <= 0x3ab && c != 0x3a2)
		return c + 32;
	return c;
}


char32_t
AffixDictionary::ToUpper(char32_t c)
{
	if (c >= 'a' && c <= 'z')
		return c - 32;
	if (c < 0xe0)
		return c;
	if (c <= 0xfe && c != 0xf7)
		return c - 32;
	if (c == 0xff)
		return 0x178;
	if (c >= 0x100 && c <= 0x137 && c != 0x131)
		return (c & 1) == 1 ? c - 1 : c;
	if (c >= 0x139 && c <= 0x148)
		return (c & 1) == 0 ? c - 1 : c;
	if (c >= 0x14a && c <= 0x177)
		return (c & 1) == 1 ? c - 1 : c;
	if (c >= 0x179 && c <= 0x17e)
		return (c & 1) == 0 ? c - 1 : c;
	if (c >= 0x3b1 && c <= 0x3cb && c != 0x3c2)
		return c - 32;
	return c;
}


// #pragma mark - loading


Flag
AffixDictionary::_ParseFlag(const std::string& text) const
{
	FlagList flags = _ParseFlags(text);
	return flags.empty() ? 0 : flags[0];
}


FlagList
AffixDictionary::_ParseFlags(const std::string& text) const
{
	FlagList flags;
	if (!fAliases.empty() && is_number(text)) {
		size_t index = strtoul(text.c_str(), NULL, 10);
		if (index >= 1 && index <= fAliases.size())
			return fAliases[index - 1];
	}
	switch (fFlagType) {
		case FLAG_NUMBER:
		{
			std::stringstream stream(text);
			std::string item;
			while (std::getline(stream, item, ',')) {
				if (!item.empty())
					flags.push_back(strtoul(item.c_str(), NULL, 10) + 1);
			}
			break;
		}
		case FLAG_LONG:
		{
			std::u32string characters = Decode(text);
			for (size_t i = 0; i + 1 < characters.size(); i += 2)
				flags.push_back((characters[i] << 16) | characters[i + 1]);
			break;
		}
		case FLAG_CHAR:
		case FLAG_UTF8:
		{
			std::u32string characters = Decode(text);
			for (size_t i = 0; i < characters.size(); i++)
				flags.push_back(characters[i]);
			break;
		}
	}
	std::sort(flags.begin(), flags.end());
	flags.erase(std::unique(flags.begin(), flags.end()), flags.end());
	return flags;
}


void
AffixDictionary::_ParseCondition(const std::string& text,
	Condition& condition) const
{
	condition.items.clear();
	if (text.empty() || text == ".")
		return;
	std::u32string characters = Decode(text);
	for (size_t i = 0; i < characters.size(); i++) {
		Condition::Item item;
		item.any = false;
		item.negate = false;
		if (characters[i] == '.') {
			item.any = true;
		} else if (characters[i] == '[') {
			i++;
			if (i < characters.size() && characters[i] == '^') {
				item.negate = true;
				i++;
			}
			while (i < characters.size() && characters[i] != ']')
				item.characters += characters[i++];
		} else
			item.characters += characters[i];
		condition.items.push_back(item);
	}
}


bool
AffixDictionary::_ParseAffixLine(const std::vector<std::string>& fields,
	bool prefix)
{
	// The header: PFX flag cross count.
	if (fields.size() == 4 && (fields[2] == "Y" || fields[2] == "N")
		&& is_number(fields[3]))
		return true;
	if (fields.size() < 4)
		return false;

	Affix affix;
	affix.prefix = prefix;
	affix.flag = _ParseFlag(fields[1]);
	affix.cross = false;
	affix.strip = fields[2] == "0" ? std::string() : fields[2];
	std::string add, continuation;
	if (fields[3][0] == '/')
		continuation = fields[3].substr(1);
	else
		split_slash(fields[3], add, continuation);
	affix.add = add == "0" ? std::string() : add;
	if (!continuation.empty())
		affix.continuation = _ParseFlags(continuation);
	if (fields.size() > 4 && fields[4][0] != '#')
		_ParseCondition(fields[4], affix.condition);

	size_t index = fAffixes.size();
	fAffixes.push_back(affix);
	if (prefix) {
		fPrefixes[affix.add].push_back(index);
		fLongestPrefix = std::max(fLongestPrefix, affix.add.size());
	} else {
		fSuffixes[affix.add].push_back(index);
		fLongestSuffix = std::max(fLongestSuffix, affix.add.size());
	}
	return true;
}


bool
AffixDictionary::Load(const char* affixPath, const char* wordsPath)
{
	std::ifstream affixFile(affixPath);
	if (!affixFile.is_open())
		return false;

	std::map<Flag, bool> crossOf;
	bool breakSeen = false;
	bool rulesCounted = false;
	bool aliasesCounted = false;
	std::string line;
	bool first = true;
	while (std::getline(affixFile, line)) {
		if (first) {
			first = false;
			if (starts_with(line, "\xef\xbb\xbf"))
				line.erase(0, 3);
		}
		if (!line.empty() && line[line.size() - 1] == '\r')
			line.erase(line.size() - 1);
		std::vector<std::string> fields = split_fields(line);
		if (fields.empty() || fields[0][0] == '#')
			continue;
		const std::string& key = fields[0];
		const std::string value = fields.size() > 1 ? fields[1]
			: std::string();

		if (key == "FLAG") {
			if (value == "long")
				fFlagType = FLAG_LONG;
			else if (value == "num")
				fFlagType = FLAG_NUMBER;
			else if (value == "UTF-8")
				fFlagType = FLAG_UTF8;
		} else if (key == "AF") {
			if (!aliasesCounted && is_number(value) && fAliases.empty()) {
				aliasesCounted = true;
				continue;
			}
			// Aliases are flag lists in the declared flag type.
			std::vector<FlagList> saved;
			saved.swap(fAliases);
			FlagList flags = _ParseFlags(value);
			saved.swap(fAliases);
			fAliases.push_back(flags);
		} else if (key == "TRY")
			fTry = Decode(value);
		else if (key == "KEY") {
			std::u32string rows = Decode(value);
			std::u32string row;
			for (size_t i = 0; i <= rows.size(); i++) {
				if (i == rows.size() || rows[i] == '|') {
					if (!row.empty())
						fKeyRows.push_back(row);
					row.clear();
				} else
					row += rows[i];
			}
		} else if (key == "WORDCHARS")
			fWordCharacters = Decode(value);
		else if (key == "NOSUGGEST")
			fNoSuggest = _ParseFlag(value);
		else if (key == "FORBIDDENWORD")
			fForbidden = _ParseFlag(value);
		else if (key == "NEEDAFFIX" || key == "PSEUDOROOT")
			fNeedAffix = _ParseFlag(value);
		else if (key == "KEEPCASE")
			fKeepCase = _ParseFlag(value);
		else if (key == "ONLYINCOMPOUND")
			fOnlyInCompound = _ParseFlag(value);
		else if (key == "CIRCUMFIX")
			fCircumfix = _ParseFlag(value);
		else if (key == "FORCEUCASE")
			fForceUpper = _ParseFlag(value);
		else if (key == "COMPOUNDFLAG")
			fCompound = _ParseFlag(value);
		else if (key == "COMPOUNDBEGIN")
			fCompoundBegin = _ParseFlag(value);
		else if (key == "COMPOUNDMIDDLE")
			fCompoundMiddle = _ParseFlag(value);
		else if (key == "COMPOUNDEND" || key == "COMPOUNDLAST")
			fCompoundEnd = _ParseFlag(value);
		else if (key == "COMPOUNDPERMITFLAG")
			fCompoundPermit = _ParseFlag(value);
		else if (key == "COMPOUNDFORBIDFLAG")
			fCompoundForbid = _ParseFlag(value);
		else if (key == "COMPOUNDMIN") {
			fCompoundMin = atoi(value.c_str());
			if (fCompoundMin < 1)
				fCompoundMin = 1;
		} else if (key == "CHECKCOMPOUNDDUP")
			fCheckDuplicate = true;
		else if (key == "CHECKCOMPOUNDCASE")
			fCheckCase = true;
		else if (key == "FULLSTRIP")
			fFullStrip = true;
		else if (key == "NOSPLITSUGS")
			fNoSplitSuggestions = true;
		else if (key == "COMPOUNDRULE") {
			if (!rulesCounted && is_number(value)) {
				rulesCounted = true;
				continue;
			}
			std::vector<std::pair<Flag, char> > rule;
			std::u32string text = Decode(value);
			for (size_t i = 0; i < text.size(); i++) {
				std::u32string flagText;
				if (text[i] == '(') {
					i++;
					while (i < text.size() && text[i] != ')')
						flagText += text[i++];
				} else
					flagText += text[i];
				char quantifier = 0;
				if (i + 1 < text.size()
					&& (text[i + 1] == '*' || text[i + 1] == '?')) {
					quantifier = (char)text[i + 1];
					i++;
				}
				Flag flag = _ParseFlag(Encode(flagText));
				rule.push_back(std::make_pair(flag, quantifier));
				fRuleFlags.insert(flag);
			}
			if (!rule.empty())
				fCompoundRules.push_back(rule);
		} else if (key == "CHECKCOMPOUNDPATTERN") {
			if (fields.size() < 3 || is_number(value))
				continue;
			// A third field replaces the boundary; not supported, so the
			// pattern is left out (the word is then accepted, not refused).
			if (fields.size() > 3 && fields[3][0] != '#')
				continue;
			CompoundPattern pattern;
			std::string text, flag;
			split_slash(fields[1], text, flag);
			if (fields[1][0] == '/') {
				text.clear();
				flag = fields[1].substr(1);
			}
			pattern.end = text;
			pattern.endFlag = flag.empty() ? 0 : _ParseFlag(flag);
			split_slash(fields[2], text, flag);
			if (fields[2][0] == '/') {
				text.clear();
				flag = fields[2].substr(1);
			}
			pattern.begin = text;
			pattern.beginFlag = flag.empty() ? 0 : _ParseFlag(flag);
			fCompoundPatterns.push_back(pattern);
		} else if (key == "REP" || key == "ICONV" || key == "OCONV") {
			if (fields.size() < 3)
				continue;
			std::string to = fields[2];
			if (key == "REP")
				std::replace(to.begin(), to.end(), '_', ' ');
			std::pair<std::string, std::string> pair(fields[1], to);
			if (key == "REP")
				fReplacements.push_back(pair);
			else if (key == "ICONV")
				fInput.push_back(pair);
			else
				fOutput.push_back(pair);
		} else if (key == "MAP") {
			if (is_number(value))
				continue;
			fMap.push_back(Decode(value));
		} else if (key == "BREAK") {
			if (!breakSeen) {
				breakSeen = true;
				if (is_number(value))
					continue;
			}
			fBreaks.push_back(value);
		} else if (key == "PFX" || key == "SFX") {
			if (fields.size() == 4 && (fields[2] == "Y" || fields[2] == "N")
				&& is_number(fields[3]))
				crossOf[_ParseFlag(fields[1])] = fields[2] == "Y";
			_ParseAffixLine(fields, key == "PFX");
		}
	}
	if (!breakSeen) {
		fBreaks.push_back("-");
		fBreaks.push_back("^-");
		fBreaks.push_back("-$");
	}
	for (size_t i = 0; i < fAffixes.size(); i++)
		fAffixes[i].cross = crossOf[fAffixes[i].flag];
	// Longer replacements are tried first.
	std::stable_sort(fInput.begin(), fInput.end(),
		[](const std::pair<std::string, std::string>& a,
			const std::pair<std::string, std::string>& b) {
			return a.first.size() > b.first.size();
		});

	std::ifstream wordsFile(wordsPath);
	if (!wordsFile.is_open())
		return false;
	first = true;
	fWords.reserve(200000);
	while (std::getline(wordsFile, line)) {
		if (!line.empty() && line[line.size() - 1] == '\r')
			line.erase(line.size() - 1);
		if (first) {
			first = false;
			if (starts_with(line, "\xef\xbb\xbf"))
				line.erase(0, 3);
			if (is_number(line))
				continue;
		}
		if (line.empty() || line[0] == '\t')
			continue;
		// The word ends at the first tab, or at a space that starts a
		// morphological field ("po:noun").
		size_t end = line.find('\t');
		size_t space = line.find(' ');
		while (space != std::string::npos && space < end) {
			if (line.find(':', space) != std::string::npos
				&& line.find(':', space) < line.find(' ', space + 1))
				break;
			space = line.find(' ', space + 1);
		}
		if (space < end)
			end = space;
		std::string entry = line.substr(0, end);
		while (!entry.empty() && entry[entry.size() - 1] == ' ')
			entry.erase(entry.size() - 1);
		std::string word, flagText;
		split_slash(entry, word, flagText);
		if (word.empty())
			continue;
		Entry item;
		if (!flagText.empty())
			item.flags = _ParseFlags(flagText);
		fWords[word].push_back(item);
	}
	return !fWords.empty();
}


// #pragma mark - checking


bool
AffixDictionary::_Has(const FlagList& flags, Flag flag)
{
	return flag != 0 && std::binary_search(flags.begin(), flags.end(), flag);
}


const AffixDictionary::Entries*
AffixDictionary::_Find(const std::string& word) const
{
	std::unordered_map<std::string, Entries>::const_iterator found
		= fWords.find(word);
	return found == fWords.end() ? NULL : &found->second;
}


std::string
AffixDictionary::_Convert(const std::string& word,
	const std::vector<std::pair<std::string, std::string> >& table) const
{
	if (table.empty())
		return word;
	std::string result;
	for (size_t i = 0; i < word.size();) {
		bool replaced = false;
		for (size_t t = 0; t < table.size(); t++) {
			const std::string& from = table[t].first;
			if (!from.empty() && word.compare(i, from.size(), from) == 0) {
				result += table[t].second;
				i += from.size();
				replaced = true;
				break;
			}
		}
		if (!replaced)
			result += word[i++];
	}
	return result;
}


bool
AffixDictionary::_EntryOK(const Entry& entry, bool alone, bool suggesting)
	const
{
	if (_Has(entry.flags, fForbidden))
		return false;
	if (_Has(entry.flags, fOnlyInCompound))
		return false;
	if (alone && _Has(entry.flags, fNeedAffix))
		return false;
	if (suggesting && _Has(entry.flags, fNoSuggest))
		return false;
	return true;
}


void
AffixDictionary::_AffixesAtEnd(const std::string& word,
	std::vector<const Affix*>& affixes) const
{
	affixes.clear();
	size_t longest = std::min(word.size(), fLongestSuffix);
	for (size_t length = 0; length <= longest; length++) {
		size_t start = word.size() - length;
		if (start < word.size() && is_continuation(word[start]))
			continue;
		std::unordered_map<std::string, std::vector<size_t> >::const_iterator
			found = fSuffixes.find(word.substr(start));
		if (found == fSuffixes.end())
			continue;
		for (size_t i = 0; i < found->second.size(); i++)
			affixes.push_back(&fAffixes[found->second[i]]);
	}
}


void
AffixDictionary::_AffixesAtStart(const std::string& word,
	std::vector<const Affix*>& affixes) const
{
	affixes.clear();
	size_t longest = std::min(word.size(), fLongestPrefix);
	for (size_t length = 0; length <= longest; length++) {
		if (length < word.size() && is_continuation(word[length]))
			continue;
		std::unordered_map<std::string, std::vector<size_t> >::const_iterator
			found = fPrefixes.find(word.substr(0, length));
		if (found == fPrefixes.end())
			continue;
		for (size_t i = 0; i < found->second.size(); i++)
			affixes.push_back(&fAffixes[found->second[i]]);
	}
}


bool
AffixDictionary::_CheckAffixed(const std::string& word, bool suggesting)
	const
{
	std::vector<const Affix*> suffixes, inner, prefixes;

	// A suffix, and a suffix on a suffix.
	_AffixesAtEnd(word, suffixes);
	for (size_t i = 0; i < suffixes.size(); i++) {
		const Affix& suffix = *suffixes[i];
		if (_Has(suffix.continuation, fOnlyInCompound))
			continue;
		// Without FULLSTRIP an affix does not remove the whole word.
		if (!fFullStrip && word.size() <= suffix.add.size())
			continue;
		std::string root = word.substr(0, word.size() - suffix.add.size())
			+ suffix.strip;
		if (root.empty())
			continue;
		if (!suffix.condition.Matches(Decode(root), true))
			continue;
		bool circumfix = _Has(suffix.continuation, fCircumfix);
		if (!_Has(suffix.continuation, fNeedAffix) && !circumfix) {
			const Entries* entries = _Find(root);
			for (size_t e = 0; entries != NULL && e < entries->size(); e++) {
				const Entry& entry = (*entries)[e];
				if (_Has(entry.flags, suffix.flag)
					&& _EntryOK(entry, false, suggesting))
					return true;
			}
		}
		if (circumfix)
			continue;
		_AffixesAtEnd(root, inner);
		for (size_t k = 0; k < inner.size(); k++) {
			const Affix& first = *inner[k];
			if (!_Has(first.continuation, suffix.flag))
				continue;
			std::string stem = root.substr(0, root.size() - first.add.size())
				+ first.strip;
			if (stem.empty() || !first.condition.Matches(Decode(stem), true))
				continue;
			const Entries* entries = _Find(stem);
			for (size_t e = 0; entries != NULL && e < entries->size(); e++) {
				const Entry& entry = (*entries)[e];
				if (_Has(entry.flags, first.flag)
					&& _EntryOK(entry, false, suggesting))
					return true;
			}
		}
	}

	// A prefix, alone or with a suffix.
	_AffixesAtStart(word, prefixes);
	for (size_t i = 0; i < prefixes.size(); i++) {
		const Affix& prefix = *prefixes[i];
		if (_Has(prefix.continuation, fOnlyInCompound))
			continue;
		if (!fFullStrip && word.size() <= prefix.add.size())
			continue;
		std::string rest = prefix.strip + word.substr(prefix.add.size());
		if (rest.empty())
			continue;
		if (!prefix.condition.Matches(Decode(rest), false))
			continue;
		bool prefixNeeds = _Has(prefix.continuation, fNeedAffix);
		bool prefixCircumfix = _Has(prefix.continuation, fCircumfix);
		if (!prefixNeeds && !prefixCircumfix) {
			const Entries* entries = _Find(rest);
			for (size_t e = 0; entries != NULL && e < entries->size(); e++) {
				const Entry& entry = (*entries)[e];
				if (_Has(entry.flags, prefix.flag)
					&& _EntryOK(entry, false, suggesting))
					return true;
			}
		}
		_AffixesAtEnd(rest, suffixes);
		for (size_t k = 0; k < suffixes.size(); k++) {
			const Affix& suffix = *suffixes[k];
			bool suffixAllows = _Has(suffix.continuation, prefix.flag);
			bool prefixAllows = _Has(prefix.continuation, suffix.flag);
			if (!(prefix.cross && suffix.cross) && !suffixAllows
				&& !prefixAllows)
				continue;
			if (prefixCircumfix != _Has(suffix.continuation, fCircumfix))
				continue;
			if (prefixNeeds && _Has(suffix.continuation, fNeedAffix))
				continue;
			if (_Has(suffix.continuation, fOnlyInCompound))
				continue;
			std::string root = rest.substr(0, rest.size() - suffix.add.size())
				+ suffix.strip;
			if (root.empty() || !suffix.condition.Matches(Decode(root), true))
				continue;
			const Entries* entries = _Find(root);
			for (size_t e = 0; entries != NULL && e < entries->size(); e++) {
				const Entry& entry = (*entries)[e];
				bool hasSuffix = _Has(entry.flags, suffix.flag);
				bool hasPrefix = _Has(entry.flags, prefix.flag);
				if (((hasSuffix && hasPrefix) || (hasSuffix && suffixAllows)
						|| (hasPrefix && prefixAllows))
					&& _EntryOK(entry, false, suggesting))
					return true;
			}
		}
	}
	return false;
}


int
AffixDictionary::_CheckExact(const std::string& word, bool suggesting) const
{
	const Entries* entries = _Find(word);
	if (entries != NULL) {
		for (size_t e = 0; e < entries->size(); e++) {
			if (_Has((*entries)[e].flags, fForbidden))
				return -1;
		}
		for (size_t e = 0; e < entries->size(); e++) {
			if (_EntryOK((*entries)[e], true, suggesting))
				return 1;
		}
	}
	if (_CheckAffixed(word, suggesting))
		return 1;
	if (_CheckCompound(word))
		return 1;
	return 0;
}


int
AffixDictionary::_CheckCase(const std::string& word, bool suggesting) const
{
	int result = _CheckExact(word, suggesting);
	if (result != 0)
		return result;

	std::u32string characters = Decode(word);
	size_t upper = 0;
	for (size_t i = 0; i < characters.size(); i++) {
		if (IsUpper(characters[i]))
			upper++;
	}
	if (upper == 0)
		return 0;

	// A word that the dictionary keeps in its case is not found in
	// another one.
	auto other = [&](const std::u32string& variant) -> int {
		std::string text = Encode(variant);
		const Entries* entries = _Find(text);
		if (entries != NULL) {
			for (size_t e = 0; e < entries->size(); e++) {
				if (_Has((*entries)[e].flags, fKeepCase))
					return 0;
			}
		}
		return _CheckExact(text, suggesting);
	};

	std::u32string lower = characters;
	for (size_t i = 0; i < lower.size(); i++)
		lower[i] = ToLower(lower[i]);
	bool initial = upper == 1 && IsUpper(characters[0]);
	size_t letters = 0;
	for (size_t i = 0; i < characters.size(); i++) {
		if (ToLower(characters[i]) != ToUpper(characters[i]))
			letters++;
	}
	bool all = upper == letters;
	if (initial) {
		std::u32string variant = characters;
		variant[0] = ToLower(variant[0]);
		return other(variant);
	}
	if (all) {
		result = other(lower);
		if (result != 0)
			return result;
		std::u32string capital = lower;
		capital[0] = ToUpper(capital[0]);
		return other(capital);
	}
	return 0;
}


bool
AffixDictionary::_CheckBreak(const std::string& word, int depth) const
{
	if (depth > 6 || word.empty())
		return false;
	auto good = [&](const std::string& part) {
		return !part.empty() && (_CheckCase(part, false) > 0
			|| _CheckBreak(part, depth + 1));
	};
	for (size_t i = 0; i < fBreaks.size(); i++) {
		std::string pattern = fBreaks[i];
		if (pattern.size() > 1 && pattern[0] == '^') {
			std::string text = pattern.substr(1);
			if (starts_with(word, text) && word.size() > text.size()
				&& good(word.substr(text.size())))
				return true;
			continue;
		}
		if (pattern.size() > 1 && pattern[pattern.size() - 1] == '$') {
			std::string text = pattern.substr(0, pattern.size() - 1);
			if (ends_with(word, text) && word.size() > text.size()
				&& good(word.substr(0, word.size() - text.size())))
				return true;
			continue;
		}
		for (size_t at = word.find(pattern, 1); at != std::string::npos
				&& at + pattern.size() < word.size();
				at = word.find(pattern, at + 1)) {
			if (good(word.substr(0, at))
				&& good(word.substr(at + pattern.size())))
				return true;
		}
	}
	return false;
}


bool
AffixDictionary::Check(const std::string& original) const
{
	if (original.empty())
		return true;
	std::string word = _Convert(original, fInput);
	if (fExtraWords != NULL && !fExtraWords->empty()) {
		if (fExtraWords->count(word) != 0 || fExtraWords->count(original))
			return true;
		std::u32string lower = Decode(word);
		for (size_t i = 0; i < lower.size(); i++)
			lower[i] = ToLower(lower[i]);
		if (fExtraWords->count(Encode(lower)) != 0)
			return true;
	}
	int result = _CheckCase(word, false);
	if (result != 0)
		return result > 0;
	return _CheckBreak(word, 0);
}


// #pragma mark - compounds


bool
AffixDictionary::_PartOK(const std::string& part, int position, bool last,
	FlagList* flagsOut) const
{
	Flag positionFlag = position == PART_BEGIN ? fCompoundBegin
		: position == PART_MIDDLE ? fCompoundMiddle : fCompoundEnd;
	auto allowed = [&](const FlagList& flags) {
		return _Has(flags, fCompound) || _Has(flags, positionFlag);
	};
	auto entryOK = [&](const Entry& entry) {
		return !_Has(entry.flags, fForbidden)
			&& !_Has(entry.flags, fCompoundForbid);
	};
	auto merge = [&](const FlagList& a, const FlagList& b) {
		FlagList flags = a;
		flags.insert(flags.end(), b.begin(), b.end());
		std::sort(flags.begin(), flags.end());
		*flagsOut = flags;
	};

	const Entries* entries = _Find(part);
	for (size_t e = 0; entries != NULL && e < entries->size(); e++) {
		const Entry& entry = (*entries)[e];
		if (entryOK(entry) && !_Has(entry.flags, fNeedAffix)
			&& allowed(entry.flags)) {
			*flagsOut = entry.flags;
			return true;
		}
	}

	std::vector<const Affix*> affixes;
	_AffixesAtEnd(part, affixes);
	for (size_t i = 0; i < affixes.size(); i++) {
		const Affix& suffix = *affixes[i];
		if (!last && !_Has(suffix.continuation, fCompoundPermit))
			continue;
		if (suffix.add.empty() && suffix.strip.empty()
			&& suffix.continuation.empty())
			continue;
		std::string root = part.substr(0, part.size() - suffix.add.size())
			+ suffix.strip;
		if (root.empty() || !suffix.condition.Matches(Decode(root), true))
			continue;
		entries = _Find(root);
		for (size_t e = 0; entries != NULL && e < entries->size(); e++) {
			const Entry& entry = (*entries)[e];
			if (entryOK(entry) && _Has(entry.flags, suffix.flag)
				&& (allowed(entry.flags) || allowed(suffix.continuation))) {
				merge(entry.flags, suffix.continuation);
				return true;
			}
		}
	}

	_AffixesAtStart(part, affixes);
	for (size_t i = 0; i < affixes.size(); i++) {
		const Affix& prefix = *affixes[i];
		if (position != PART_BEGIN
			&& !_Has(prefix.continuation, fCompoundPermit))
			continue;
		std::string rest = prefix.strip + part.substr(prefix.add.size());
		if (rest.empty() || !prefix.condition.Matches(Decode(rest), false))
			continue;
		entries = _Find(rest);
		for (size_t e = 0; entries != NULL && e < entries->size(); e++) {
			const Entry& entry = (*entries)[e];
			if (entryOK(entry) && _Has(entry.flags, prefix.flag)
				&& (allowed(entry.flags) || allowed(prefix.continuation))) {
				merge(entry.flags, prefix.continuation);
				return true;
			}
		}
	}
	return false;
}


bool
AffixDictionary::_PatternForbids(const std::u32string& first,
	const FlagList& firstFlags, const std::u32string& second,
	const FlagList& secondFlags) const
{
	if (fCheckCase && !first.empty() && !second.empty()
		&& (IsUpper(first[first.size() - 1]) || IsUpper(second[0])))
		return true;
	std::string a = Encode(first);
	std::string b = Encode(second);
	if (fCheckDuplicate && a == b)
		return true;
	for (size_t i = 0; i < fCompoundPatterns.size(); i++) {
		const CompoundPattern& pattern = fCompoundPatterns[i];
		if (!ends_with(a, pattern.end) || !starts_with(b, pattern.begin))
			continue;
		if (pattern.endFlag != 0 && !_Has(firstFlags, pattern.endFlag))
			continue;
		if (pattern.beginFlag != 0 && !_Has(secondFlags, pattern.beginFlag))
			continue;
		return true;
	}
	return false;
}


bool
AffixDictionary::_CompoundFrom(const std::u32string& word, size_t start,
	int part, const FlagList* previousFlags,
	const std::u32string& previousWord) const
{
	size_t minimum = fCompoundMin;
	if (word.size() < start + 2 * minimum)
		return false;
	for (size_t end = start + minimum; end + minimum <= word.size(); end++) {
		std::u32string piece = word.substr(start, end - start);
		FlagList flags;
		if (!_PartOK(Encode(piece), part == 0 ? PART_BEGIN : PART_MIDDLE,
				false, &flags))
			continue;
		if (previousFlags != NULL
			&& _PatternForbids(previousWord, *previousFlags, piece, flags))
			continue;
		std::u32string rest = word.substr(end);
		FlagList lastFlags;
		if (_PartOK(Encode(rest), PART_END, true, &lastFlags)
			&& !_PatternForbids(piece, flags, rest, lastFlags))
			return true;
		if (part + 2 < kMaxCompoundParts
			&& _CompoundFrom(word, end, part + 1, &flags, piece))
			return true;
	}
	return false;
}


bool
AffixDictionary::_RuleFrom(const std::u32string& word, size_t start,
	const std::vector<std::pair<Flag, char> >& rule, size_t ruleIndex) const
{
	if (start == word.size()) {
		for (size_t i = ruleIndex; i < rule.size(); i++) {
			if (rule[i].second == 0)
				return false;
		}
		return true;
	}
	if (ruleIndex >= rule.size())
		return false;
	Flag flag = rule[ruleIndex].first;
	char quantifier = rule[ruleIndex].second;
	if (quantifier != 0 && _RuleFrom(word, start, rule, ruleIndex + 1))
		return true;
	for (size_t end = start + 1; end <= word.size(); end++) {
		const Entries* entries = _Find(Encode(word.substr(start,
			end - start)));
		bool match = false;
		for (size_t e = 0; entries != NULL && e < entries->size(); e++) {
			if (_Has((*entries)[e].flags, flag)
				&& !_Has((*entries)[e].flags, fForbidden))
				match = true;
		}
		if (!match)
			continue;
		size_t next = quantifier == '*' ? ruleIndex : ruleIndex + 1;
		if (_RuleFrom(word, end, rule, next))
			return true;
	}
	return false;
}


bool
AffixDictionary::_CheckCompoundRules(const std::u32string& word) const
{
	for (size_t i = 0; i < fCompoundRules.size(); i++) {
		if (_RuleFrom(word, 0, fCompoundRules[i], 0))
			return true;
	}
	return false;
}


bool
AffixDictionary::_CheckCompound(const std::string& word) const
{
	bool parts = fCompound != 0 || fCompoundBegin != 0;
	if (!parts && fCompoundRules.empty())
		return false;
	std::u32string characters = Decode(word);
	if (characters.size() > kMaxCompoundLength)
		return false;
	if (!fCompoundRules.empty() && _CheckCompoundRules(characters))
		return true;
	return parts && _CompoundFrom(characters, 0, 0, NULL, std::u32string());
}


// #pragma mark - suggestions


bool
AffixDictionary::_AddSuggestion(const std::string& candidate,
	std::vector<std::string>& suggestions, std::set<std::string>& seen,
	int32_t maxCount) const
{
	if ((int32_t)suggestions.size() >= maxCount)
		return true;
	if (candidate.empty() || !seen.insert(candidate).second)
		return false;
	bool good;
	size_t space = candidate.find(' ');
	if (space != std::string::npos) {
		good = _CheckCase(candidate.substr(0, space), true) > 0
			&& _CheckCase(candidate.substr(space + 1), true) > 0;
	} else
		good = _CheckCase(candidate, true) > 0;
	if (good)
		suggestions.push_back(candidate);
	return (int32_t)suggestions.size() >= maxCount;
}


void
AffixDictionary::_NgramSuggestions(const std::u32string& word,
	std::vector<std::string>& suggestions, std::set<std::string>& seen,
	int32_t maxCount) const
{
	std::u32string lower = word;
	for (size_t i = 0; i < lower.size(); i++)
		lower[i] = ToLower(lower[i]);
	std::set<std::u32string> pairs;
	for (size_t i = 0; i + 1 < lower.size(); i++)
		pairs.insert(lower.substr(i, 2));

	std::multimap<int, std::string> scored;
	for (std::unordered_map<std::string, Entries>::const_iterator it
			= fWords.begin(); it != fWords.end(); ++it) {
		const std::string& text = it->first;
		if (text.size() + 3 < lower.size() || text.size() > lower.size() + 6)
			continue;
		std::u32string candidate = Decode(text);
		if (candidate.empty() || ToLower(candidate[0]) != lower[0])
			continue;
		int length = (int)candidate.size() - (int)lower.size();
		if (length > 2 || length < -2)
			continue;
		for (size_t i = 0; i < candidate.size(); i++)
			candidate[i] = ToLower(candidate[i]);
		int score = 0;
		for (size_t i = 0; i + 1 < candidate.size(); i++) {
			if (pairs.count(candidate.substr(i, 2)) != 0)
				score += 2;
		}
		size_t common = 0;
		while (common < candidate.size() && common < lower.size()
			&& candidate[common] == lower[common])
			common++;
		score += (int)common - std::abs(length) * 2;
		if (score < (int)lower.size())
			continue;
		scored.insert(std::make_pair(-score, text));
		if (scored.size() > 40)
			scored.erase(--scored.end());
	}
	for (std::multimap<int, std::string>::const_iterator it = scored.begin();
			it != scored.end(); ++it) {
		if (_AddSuggestion(it->second, suggestions, seen, maxCount))
			return;
	}
}


void
AffixDictionary::Suggest(const std::string& original,
	std::vector<std::string>& results, int32_t maxCount) const
{
	results.clear();
	if (original.empty() || maxCount <= 0)
		return;
	std::chrono::steady_clock::time_point deadline
		= std::chrono::steady_clock::now()
			+ std::chrono::milliseconds(kSuggestMilliseconds);
	auto late = [&]() {
		return std::chrono::steady_clock::now() > deadline;
	};

	std::string word = _Convert(original, fInput);
	std::u32string characters = Decode(word);
	size_t upper = 0;
	for (size_t i = 0; i < characters.size(); i++) {
		if (IsUpper(characters[i]))
			upper++;
	}
	bool initial = upper == 1 && IsUpper(characters[0]);
	bool all = upper > 1 && upper == characters.size();
	std::u32string lower = characters;
	for (size_t i = 0; i < lower.size(); i++)
		lower[i] = ToLower(lower[i]);
	// Edits are made on the word in lower case when its case is plain.
	std::u32string base = (initial || all) ? lower : characters;

	std::vector<std::string> suggestions;
	std::set<std::string> seen;
	seen.insert(word);
	auto add = [&](const std::u32string& candidate) {
		return _AddSuggestion(Encode(candidate), suggestions, seen,
			maxCount);
	};

	// Case only: "london" for "London".
	if (!initial && !all) {
		std::u32string capital = characters;
		capital[0] = ToUpper(capital[0]);
		if (add(capital) || add(lower))
			goto done;
	}

	// The replacement table.
	for (size_t r = 0; r < fReplacements.size() && !late(); r++) {
		std::string from = fReplacements[r].first;
		const std::string& to = fReplacements[r].second;
		std::string text = Encode(base);
		bool atStart = !from.empty() && from[0] == '^';
		bool atEnd = !from.empty() && from[from.size() - 1] == '$';
		if (atStart)
			from.erase(0, 1);
		if (atEnd)
			from.erase(from.size() - 1);
		if (from.empty())
			continue;
		for (size_t at = text.find(from); at != std::string::npos;
				at = text.find(from, at + 1)) {
			if (atStart && at != 0)
				break;
			if (atEnd && at + from.size() != text.size())
				continue;
			std::string candidate = text.substr(0, at) + to
				+ text.substr(at + from.size());
			if (_AddSuggestion(candidate, suggestions, seen, maxCount))
				goto done;
		}
	}

	// Related characters (MAP).
	for (size_t i = 0; i < base.size() && !late(); i++) {
		for (size_t m = 0; m < fMap.size(); m++) {
			const std::u32string& group = fMap[m];
			if (group.find(base[i]) == std::u32string::npos)
				continue;
			for (size_t g = 0; g < group.size(); g++) {
				if (group[g] == base[i] || group[g] == '(' || group[g] == ')')
					continue;
				std::u32string candidate = base;
				candidate[i] = group[g];
				if (add(candidate))
					goto done;
			}
		}
	}

	// A neighbouring key.
	for (size_t i = 0; i < base.size() && !late(); i++) {
		for (size_t k = 0; k < fKeyRows.size(); k++) {
			const std::u32string& row = fKeyRows[k];
			size_t at = row.find(base[i]);
			if (at == std::u32string::npos)
				continue;
			char32_t keys[2] = { at > 0 ? row[at - 1] : 0,
				at + 1 < row.size() ? row[at + 1] : 0 };
			for (int n = 0; n < 2; n++) {
				if (keys[n] == 0)
					continue;
				std::u32string candidate = base;
				candidate[i] = keys[n];
				if (add(candidate))
					goto done;
			}
		}
	}

	// Two characters swapped, next to each other or one apart.
	for (size_t i = 0; i + 1 < base.size() && !late(); i++) {
		std::u32string candidate = base;
		std::swap(candidate[i], candidate[i + 1]);
		if (add(candidate))
			goto done;
	}
	for (size_t i = 0; i + 2 < base.size() && !late(); i++) {
		std::u32string candidate = base;
		std::swap(candidate[i], candidate[i + 2]);
		if (add(candidate))
			goto done;
	}

	// A character too many.
	for (size_t i = 0; i < base.size() && !late(); i++) {
		std::u32string candidate = base;
		candidate.erase(i, 1);
		if (add(candidate))
			goto done;
	}

	// A character missing or wrong, from the TRY list.
	for (size_t t = 0; t < fTry.size() && !late(); t++) {
		for (size_t i = 0; i <= base.size(); i++) {
			std::u32string candidate = base;
			candidate.insert(candidate.begin() + i, fTry[t]);
			if (add(candidate))
				goto done;
		}
		for (size_t i = 0; i < base.size(); i++) {
			if (base[i] == fTry[t])
				continue;
			std::u32string candidate = base;
			candidate[i] = fTry[t];
			if (add(candidate))
				goto done;
		}
	}

	// Two words, only when nothing closer was found.
	if (!fNoSplitSuggestions && suggestions.empty()) {
		for (size_t i = 1; i < base.size() && !late(); i++) {
			std::u32string candidate = base;
			candidate.insert(candidate.begin() + i, ' ');
			if (add(candidate))
				goto done;
		}
	}

	if (suggestions.empty())
		_NgramSuggestions(base, suggestions, seen, maxCount);

done:
	for (size_t i = 0; i < suggestions.size(); i++) {
		std::u32string text = Decode(suggestions[i]);
		if (all) {
			for (size_t c = 0; c < text.size(); c++)
				text[c] = ToUpper(text[c]);
		} else if (initial && !text.empty())
			text[0] = ToUpper(text[0]);
		std::string out = _Convert(Encode(text), fOutput);
		if (std::find(results.begin(), results.end(), out) == results.end())
			results.push_back(out);
	}
}


}	// namespace Private
}	// namespace BSpellingKit
