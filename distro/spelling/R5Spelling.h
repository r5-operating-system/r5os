/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The Spelling Kit (libr5spell.so): spelling and hyphenation for every
 * program, from the dictionaries in the data directories ("spelling" and
 * "hyphenation"). docs/LIBR5.md, R5Book spelling-kit.html.
 */
#ifndef _R5_SPELLING_H
#define _R5_SPELLING_H


#include <Point.h>
#include <SupportDefs.h>


class BHandler;
class BMenu;
class BMessage;
class BStringList;
class BView;


// Every installed dictionary, as a BCP 47 code in "language" ("en-US",
// "nl-NL", ...), sorted.
status_t	r5_spell_get_languages(BMessage* languages);

// The personal dictionary (~/config/settings/spelling/personal, one word per
// line), shared by every program. A BSpellChecker sees a change at its next
// check.
status_t	r5_spell_add_word(const char* word);
status_t	r5_spell_remove_word(const char* word);

// The wavy line under a misspelt word, in B_FAILURE_COLOR, from `start` (the
// left end on the base line) over `width`. Leaves the view's state as it was.
void		r5_spell_draw_underline(BView* view, BPoint start, float width);


namespace BSpellingKit {


// What the items of BSpellChecker::AddMenuItems() send to their target,
// with the word in "word".
enum {
	B_SPELL_ADD_WORD		= 'SPad',
	B_SPELL_IGNORE_WORD		= 'SPig'
};


class BSpellChecker {
public:
								BSpellChecker(const char* language = NULL);
									// NULL: the system language
	virtual						~BSpellChecker();

			status_t			InitCheck() const;
			const char*			Language() const;
									// the dictionary's BCP 47 code

			bool				Check(const char* word,
									int32 length = -1) const;
			status_t			GetSuggestions(const char* word,
									BStringList* suggestions,
									int32 maxCount = 5) const;
			bool				NextMisspelling(const char* text,
									int32 length, int32 from, int32* start,
									int32* end) const;
									// byte offsets; false when none is left

			void				Ignore(const char* word);
									// until this object is deleted
			status_t			AddMenuItems(BMenu* menu, const char* word,
									const BMessage& replace,
									BHandler* target);
									// the suggestions (a copy of `replace`
									// with the word in "text"), then Add to
									// dictionary and Ignore

private:
								BSpellChecker(const BSpellChecker&);
			BSpellChecker&		operator=(const BSpellChecker&);

			struct Data;
			Data*				fData;
			uint32				_reserved[4];
};


class BHyphenator {
public:
								BHyphenator(const char* language = NULL);
									// NULL: the system language
	virtual						~BHyphenator();

			status_t			InitCheck() const;
			const char*			Language() const;

			int32				GetBreaks(const char* word, int32 length,
									int32* offsets, int32 maxCount) const;
									// the byte offsets before which the
									// word may be broken with a hyphen

private:
								BHyphenator(const BHyphenator&);
			BHyphenator&		operator=(const BHyphenator&);

			struct Data;
			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BSpellingKit


#endif	// _R5_SPELLING_H
