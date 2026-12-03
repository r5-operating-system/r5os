/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Hyphenation by Liang's algorithm from the TeX patterns of hyph-utf8 (one
 * pattern per line in hyph-<lang>.pat.txt, exceptions as "as-so-ciate" in
 * hyph-<lang>.hyp.txt). Plain C++ without Be headers.
 */
#ifndef R5_SPELLING_HYPHEN_PATTERNS_H
#define R5_SPELLING_HYPHEN_PATTERNS_H


#include <string>
#include <unordered_map>
#include <vector>


namespace BSpellingKit {
namespace Private {


class HyphenPatterns {
public:
								HyphenPatterns();

			// The patterns, the exceptions (may be missing) and the
			// licence header with "left:" and "right:" under
			// "hyphenmins:" (may be missing: 2 and 3).
			bool				Load(const char* patternsPath,
									const char* exceptionsPath,
									const char* headerPath);

			// The character offsets before which the word may be broken.
			void				Hyphenate(const std::string& word,
									std::vector<int>& points) const;

private:
			std::unordered_map<std::u32string, std::vector<unsigned char> >
								fPatterns;
			std::unordered_map<std::u32string, std::vector<int> >
								fExceptions;
			size_t				fLongest;
			int					fLeftMin;
			int					fRightMin;
};


}	// namespace Private
}	// namespace BSpellingKit


#endif	// R5_SPELLING_HYPHEN_PATTERNS_H
