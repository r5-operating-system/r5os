/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Writan's spelling: the misspelt words of a document, each in the language
 * of its text, with the Spelling Kit (libr5spell.so).
 */
#ifndef WRITAN_SPELLING_H
#define WRITAN_SPELLING_H


#include <String.h>

#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <document/Document.h>
#include <document/Paragraph.h>


class BHandler;
class BMenu;

namespace BSpellingKit {
	class BSpellChecker;
}


namespace Writan {


class Spelling {
public:
								Spelling();
								~Spelling();

			// Every misspelt word of the body and the tables, in document
			// order. A word that ends at `caret` is left out: it is still
			// being typed. True when such a word was left out.
			bool				Check(const BDocumentKit::BDocument& document,
									const BDocumentKit::document_location*
										caret,
									std::vector<BDocumentKit::document_extent>&
										words);
			// The misspelt word at `where`, its text and its language.
			bool				WordAt(const BDocumentKit::BDocument& document,
									const BDocumentKit::document_location&
										where,
									BDocumentKit::document_extent* word,
									BString* text, BString* language);

			// The checker of a language as Check() names it ("" the
			// system's); NULL without a dictionary.
			BSpellingKit::BSpellChecker* CheckerFor(const char* language);
			// Words were added or ignored: check everything again.
			void				Forget();

	// The language of text: its own, else the document's, else "" (the
	// system's). "zxx" is not checked.
	static	BString				LanguageOf(
									const BDocumentKit::BDocument& document,
									const char* own);
	static	BString				LanguageName(const char* code);
	// The installed dictionaries and "Don't check", each sending
	// MSG_SET_LANGUAGE; `current` is marked.
	static	void				AddLanguageItems(BMenu* menu,
									const char* current, BHandler* target);

private:
			typedef std::vector<std::pair<int32, int32> > Ranges;

	static	BString				_SystemLanguage();

			void				_Paragraph(
									const BDocumentKit::BDocument& document,
									const BDocumentKit::BParagraph* paragraph,
									const BDocumentKit::document_location& at,
									std::vector<BDocumentKit::document_extent>&
										words);
			const Ranges&		_Segment(const BString& language,
									const char* text, int32 length);

			std::map<std::string, BSpellingKit::BSpellChecker*> fCheckers;
			std::unordered_map<std::string, Ranges> fCache;
};


}	// namespace Writan


#endif	// WRITAN_SPELLING_H
