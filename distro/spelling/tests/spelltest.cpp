/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Checks the dictionary reader on a build host, without Haiku:
 *   g++ -O2 -std=c++17 -I.. spelltest.cpp ../AffixDictionary.cpp \
 *       ../HyphenPatterns.cpp -o spelltest
 *   ./spelltest ../data
 * Every line of tests.txt is "<lang> <+|-|?|=> <word> [<expected>]":
 * + must be accepted, - refused, ? prints the suggestions,
 * = prints the hyphen points ("<lang>" for hyphenation is hyph-<lang>).
 */


#include <stdio.h>

#include <chrono>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>

#include "AffixDictionary.h"
#include "HyphenPatterns.h"


using namespace BSpellingKit::Private;


int
main(int argc, char** argv)
{
	std::string data = argc > 1 ? argv[1] : "../data";
	std::string tests = argc > 2 ? argv[2] : "tests.txt";
	std::map<std::string, std::unique_ptr<AffixDictionary> > dictionaries;
	std::map<std::string, std::unique_ptr<HyphenPatterns> > patterns;
	std::ifstream file(tests);
	std::string line;
	int failures = 0, count = 0;
	while (std::getline(file, line)) {
		if (line.empty() || line[0] == '#')
			continue;
		std::istringstream fields(line);
		std::string language, kind, word, expected;
		fields >> language >> kind >> word;
		std::getline(fields, expected);
		if (!expected.empty() && expected[0] == ' ')
			expected.erase(0, 1);
		if (kind == "=") {
			std::unique_ptr<HyphenPatterns>& hyphen = patterns[language];
			if (!hyphen) {
				hyphen.reset(new HyphenPatterns);
				std::string base = data + "/hyphenation/hyph-" + language;
				if (!hyphen->Load((base + ".pat.txt").c_str(),
						(base + ".hyp.txt").c_str(),
						(data + "/hyphenation/licenses/hyph-" + language
							+ ".lic.txt").c_str())) {
					printf("cannot load hyph-%s\n", language.c_str());
					return 2;
				}
			}
			std::vector<int> points;
			hyphen->Hyphenate(word, points);
			std::string shown;
			size_t next = 0;
			std::u32string characters = AffixDictionary::Decode(word);
			for (size_t i = 0; i < characters.size(); i++) {
				if (next < points.size() && points[next] == (int)i) {
					shown += "-";
					next++;
				}
				shown += AffixDictionary::Encode(characters.substr(i, 1));
			}
			count++;
			bool ok = expected.empty() || shown == expected;
			if (!ok)
				failures++;
			printf("%s %s = %s%s\n", ok ? "ok  " : "FAIL", language.c_str(),
				shown.c_str(), ok ? "" : (" (want " + expected + ")").c_str());
			continue;
		}
		std::unique_ptr<AffixDictionary>& dictionary = dictionaries[language];
		if (!dictionary) {
			dictionary.reset(new AffixDictionary);
			auto start = std::chrono::steady_clock::now();
			std::string base = data + "/spelling/" + language;
			if (!dictionary->Load((base + ".aff").c_str(),
					(base + ".dic").c_str())) {
				printf("cannot load %s\n", language.c_str());
				return 2;
			}
			printf("loaded %s in %lld ms\n", language.c_str(),
				(long long)std::chrono::duration_cast<
					std::chrono::milliseconds>(
					std::chrono::steady_clock::now() - start).count());
		}
		if (kind == "?") {
			std::vector<std::string> suggestions;
			auto start = std::chrono::steady_clock::now();
			dictionary->Suggest(word, suggestions, 5);
			long long ms = std::chrono::duration_cast<
				std::chrono::milliseconds>(
				std::chrono::steady_clock::now() - start).count();
			std::string shown;
			for (size_t i = 0; i < suggestions.size(); i++)
				shown += (i ? ", " : "") + suggestions[i];
			bool ok = expected.empty() || shown.find(expected) == 0
				|| ("," + shown + ",").find(" " + expected + ",")
					!= std::string::npos
				|| shown.find(expected + ",") == 0;
			count++;
			if (!ok)
				failures++;
			printf("%s %s ? %s -> %s (%lld ms)\n", ok ? "ok  " : "FAIL",
				language.c_str(), word.c_str(), shown.c_str(), ms);
			continue;
		}
		bool want = kind == "+";
		bool got = dictionary->Check(word);
		count++;
		if (got != want) {
			failures++;
			printf("FAIL %s %s %s\n", language.c_str(), kind.c_str(),
				word.c_str());
		}
	}
	printf("%d of %d failed\n", failures, count);
	return failures == 0 ? 0 : 1;
}
