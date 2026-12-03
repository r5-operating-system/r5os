/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Liang's hyphenation algorithm (Franklin Liang, "Word Hy-phen-a-tion by
 * Com-put-er", 1983), as TeX uses it.
 */


#include "HyphenPatterns.h"

#include <stdlib.h>

#include <algorithm>
#include <fstream>

#include "AffixDictionary.h"


namespace BSpellingKit {
namespace Private {


namespace {


std::string
trim(const std::string& text)
{
	size_t start = text.find_first_not_of(" \t\r\n");
	if (start == std::string::npos)
		return std::string();
	size_t end = text.find_last_not_of(" \t\r\n");
	return text.substr(start, end - start + 1);
}


std::u32string
lower(const std::string& text)
{
	std::u32string characters = AffixDictionary::Decode(text);
	for (size_t i = 0; i < characters.size(); i++) {
		characters[i] = AffixDictionary::ToLower(characters[i]);
		// The typographic apostrophe is the same as the plain one.
		if (characters[i] == 0x2019)
			characters[i] = '\'';
	}
	return characters;
}


}	// namespace


HyphenPatterns::HyphenPatterns()
	:
	fLongest(0),
	fLeftMin(2),
	fRightMin(3)
{
}


bool
HyphenPatterns::Load(const char* patternsPath, const char* exceptionsPath,
	const char* headerPath)
{
	std::ifstream patterns(patternsPath);
	if (!patterns.is_open())
		return false;
	std::string line;
	while (std::getline(patterns, line)) {
		line = trim(line);
		if (line.empty() || line[0] == '%')
			continue;
		std::u32string characters = AffixDictionary::Decode(line);
		std::u32string letters;
		std::vector<unsigned char> values(1, 0);
		for (size_t i = 0; i < characters.size(); i++) {
			char32_t c = characters[i];
			if (c >= '0' && c <= '9')
				values.back() = (unsigned char)(c - '0');
			else {
				letters += c == 0x2019 ? U'\'' : c;
				values.push_back(0);
			}
		}
		fLongest = std::max(fLongest, letters.size());
		fPatterns[letters] = values;
	}

	std::ifstream exceptions(exceptionsPath);
	while (exceptions.is_open() && std::getline(exceptions, line)) {
		line = trim(line);
		if (line.empty() || line[0] == '%')
			continue;
		std::u32string characters = lower(line);
		std::u32string word;
		std::vector<int> points;
		for (size_t i = 0; i < characters.size(); i++) {
			if (characters[i] == '-')
				points.push_back((int)word.size());
			else
				word += characters[i];
		}
		fExceptions[word] = points;
	}

	std::ifstream header(headerPath);
	bool typesetting = false;
	while (header.is_open() && std::getline(header, line)) {
		std::string text = trim(line.substr(line.find_first_not_of('%')
			== std::string::npos ? line.size()
			: line.find_first_not_of('%')));
		if (text == "typesetting:")
			typesetting = true;
		else if (typesetting && text.compare(0, 5, "left:") == 0)
			fLeftMin = atoi(text.c_str() + 5);
		else if (typesetting && text.compare(0, 6, "right:") == 0) {
			fRightMin = atoi(text.c_str() + 6);
			typesetting = false;
		}
	}
	return !fPatterns.empty();
}


void
HyphenPatterns::Hyphenate(const std::string& text, std::vector<int>& points)
	const
{
	points.clear();
	std::u32string word = lower(text);
	int length = (int)word.size();
	if (length < fLeftMin + fRightMin)
		return;

	std::unordered_map<std::u32string, std::vector<int> >::const_iterator
		exception = fExceptions.find(word);
	if (exception != fExceptions.end()) {
		points = exception->second;
		return;
	}

	std::u32string dotted = U"." + word + U".";
	std::vector<unsigned char> values(dotted.size() + 1, 0);
	for (size_t start = 0; start < dotted.size(); start++) {
		size_t longest = std::min(fLongest, dotted.size() - start);
		for (size_t size = 1; size <= longest; size++) {
			std::unordered_map<std::u32string, std::vector<unsigned char> >
				::const_iterator found
					= fPatterns.find(dotted.substr(start, size));
			if (found == fPatterns.end())
				continue;
			const std::vector<unsigned char>& pattern = found->second;
			for (size_t k = 0; k < pattern.size(); k++) {
				if (pattern[k] > values[start + k])
					values[start + k] = pattern[k];
			}
		}
	}
	// values[i + 1] is the value before character i of the word.
	for (int i = fLeftMin; i <= length - fRightMin; i++) {
		if (values[i + 1] % 2 == 1)
			points.push_back(i);
	}
}


}	// namespace Private
}	// namespace BSpellingKit
