/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A spelling dictionary in the documented Hunspell format (hunspell(5)):
 * an affix file (.aff) and a word list (.dic). R5's own code, written from
 * the format description; no Hunspell code is used.
 *
 * Plain C++ without Be headers, so that it can be tested on its own.
 */
#ifndef R5_SPELLING_AFFIX_DICTIONARY_H
#define R5_SPELLING_AFFIX_DICTIONARY_H


#include <stdint.h>

#include <set>
#include <string>
#include <unordered_map>
#include <vector>


namespace BSpellingKit {
namespace Private {


typedef uint32_t Flag;
typedef std::vector<Flag> FlagList;		// sorted


struct Condition {
	struct Item {
		bool			any;
		bool			negate;
		std::u32string	characters;
	};
	std::vector<Item>	items;

	bool				Matches(const std::u32string& word, bool atEnd)
							const;
};


struct Affix {
	bool				prefix;
	bool				cross;
	Flag				flag;
	std::string			strip;
	std::string			add;
	FlagList			continuation;
	Condition			condition;
};


struct CompoundPattern {
	std::string			end;
	Flag				endFlag;
	std::string			begin;
	Flag				beginFlag;
};


class AffixDictionary {
public:
								AffixDictionary();

			// Reads both files; false when either cannot be read.
			bool				Load(const char* affixPath,
									const char* wordsPath);

			// The word as it is spelt, case included. A word the
			// dictionary forbids is false.
			bool				Check(const std::string& word) const;
			// Up to `maxCount` corrections, best first.
			void				Suggest(const std::string& word,
									std::vector<std::string>& suggestions,
									int32_t maxCount) const;

			// Characters that belong to words besides letters
			// (WORDCHARS), as code points.
			const std::u32string& WordCharacters() const
									{ return fWordCharacters; }

			// Words added at run time (the personal dictionary).
			void				SetExtraWords(
									const std::set<std::string>* words)
									{ fExtraWords = words; }

	static	std::u32string		Decode(const std::string& text);
	static	std::string			Encode(const std::u32string& text);
	static	char32_t			ToLower(char32_t c);
	static	char32_t			ToUpper(char32_t c);
	static	bool				IsUpper(char32_t c)
									{ return ToLower(c) != c; }

private:
			struct Entry {
				FlagList		flags;
			};
			typedef std::vector<Entry> Entries;

			enum CaseKind {
				CASE_LOWER,
				CASE_INITIAL,
				CASE_ALL,
				CASE_MIXED
			};

			// Compound part positions.
			enum {
				PART_BEGIN,
				PART_MIDDLE,
				PART_END
			};

			bool				_ParseAffixLine(
									const std::vector<std::string>& fields,
									bool prefix);
			FlagList			_ParseFlags(const std::string& text) const;
			Flag				_ParseFlag(const std::string& text) const;
			void				_ParseCondition(const std::string& text,
									Condition& condition) const;

			std::string			_Convert(const std::string& word,
									const std::vector<std::pair<
										std::string, std::string> >& table)
									const;
			const Entries*		_Find(const std::string& word) const;
	static	bool				_Has(const FlagList& flags, Flag flag);

			// 1: accepted, 0: not found, -1: forbidden.
			int					_CheckCase(const std::string& word,
									bool suggesting) const;
			int					_CheckExact(const std::string& word,
									bool suggesting) const;
			bool				_CheckAffixed(const std::string& word,
									bool suggesting) const;
			bool				_EntryOK(const Entry& entry, bool alone,
									bool suggesting) const;
			bool				_CheckBreak(const std::string& word,
									int depth) const;

			// Compounds.
			bool				_CheckCompound(const std::string& word)
									const;
			bool				_CompoundFrom(const std::u32string& word,
									size_t start, int part,
									const FlagList* previousFlags,
									const std::u32string& previousWord)
									const;
			bool				_PartOK(const std::string& part,
									int position, bool last,
									FlagList* flagsOut) const;
			bool				_CheckCompoundRules(
									const std::u32string& word) const;
			bool				_RuleFrom(const std::u32string& word,
									size_t start, const std::vector<std::pair<
										Flag, char> >& rule, size_t ruleIndex)
									const;
			bool				_PatternForbids(const std::u32string& first,
									const FlagList& firstFlags,
									const std::u32string& second,
									const FlagList& secondFlags) const;

			void				_AffixesAtEnd(const std::string& word,
									std::vector<const Affix*>& affixes)
									const;
			void				_AffixesAtStart(const std::string& word,
									std::vector<const Affix*>& affixes)
									const;

			bool				_AddSuggestion(const std::string& candidate,
									std::vector<std::string>& suggestions,
									std::set<std::string>& seen,
									int32_t maxCount) const;
			void				_NgramSuggestions(const std::u32string& word,
									std::vector<std::string>& suggestions,
									std::set<std::string>& seen,
									int32_t maxCount) const;

			enum FlagType {
				FLAG_CHAR,
				FLAG_LONG,
				FLAG_NUMBER,
				FLAG_UTF8
			};

			FlagType			fFlagType;
			std::vector<FlagList> fAliases;
			std::unordered_map<std::string, Entries> fWords;
			std::vector<Affix>	fAffixes;
			std::unordered_map<std::string, std::vector<size_t> > fSuffixes;
			std::unordered_map<std::string, std::vector<size_t> > fPrefixes;
				// by the text they add
			size_t				fLongestSuffix;
			size_t				fLongestPrefix;

			Flag				fForbidden;
			Flag				fNeedAffix;
			Flag				fKeepCase;
			Flag				fNoSuggest;
			Flag				fOnlyInCompound;
			Flag				fCircumfix;
			Flag				fForceUpper;
			Flag				fCompound;
			Flag				fCompoundBegin;
			Flag				fCompoundMiddle;
			Flag				fCompoundEnd;
			Flag				fCompoundPermit;
			Flag				fCompoundForbid;
			int					fCompoundMin;
			bool				fCheckDuplicate;
			bool				fCheckCase;
			bool				fFullStrip;
			bool				fNoSplitSuggestions;
			std::vector<std::vector<std::pair<Flag, char> > > fCompoundRules;
			std::set<Flag>		fRuleFlags;
			std::vector<CompoundPattern> fCompoundPatterns;

			std::u32string		fWordCharacters;
			std::u32string		fTry;
			std::vector<std::u32string> fKeyRows;
			std::vector<std::u32string> fMap;
			std::vector<std::pair<std::string, std::string> > fReplacements;
			std::vector<std::pair<std::string, std::string> > fInput;
			std::vector<std::pair<std::string, std::string> > fOutput;
			std::vector<std::string> fBreaks;

			const std::set<std::string>* fExtraWords;
};


}	// namespace Private
}	// namespace BSpellingKit


#endif	// R5_SPELLING_AFFIX_DICTIONARY_H
