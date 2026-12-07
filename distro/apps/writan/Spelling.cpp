/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "Spelling.h"

#include <Autolock.h>
#include <Catalog.h>
#include <Language.h>
#include <Locker.h>
#include <Menu.h>
#include <MenuItem.h>
#include <Message.h>
#include <R5Spelling.h>

#include <document/Block.h>
#include <document/Flow.h>
#include <document/Section.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <string.h>
#include <strings.h>

#include "WritanDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Spelling"


using namespace BDocumentKit;
using BSpellingKit::BSpellChecker;


namespace Writan {


// A big document is checked again quickly after an edit: only the changed
// paragraphs are new. The cache is emptied when it grows past this.
static const size_t kMaxCachedSegments = 20000;


static bool
same_paragraph(const document_location& a, const document_location& b)
{
	return a.section == b.section && a.block == b.block && a.flow == b.flow
		&& a.cell == b.cell && a.cell_block == b.cell_block
		&& a.note == b.note;
}


// The paragraph at `where` in the body or a table cell; NULL elsewhere.
static const BParagraph*
paragraph_at(const BDocument& document, const document_location& where)
{
	if (where.flow != 0 || where.note != 0 || where.section < 0
		|| where.section >= document.CountSections()) {
		return NULL;
	}
	BSection* section = document.SectionAt(where.section);
	if (where.block < 0 || where.block >= section->CountBlocks())
		return NULL;
	BBlock* block = section->BlockAt(where.block);
	if (where.cell == 0) {
		return block->Kind() == B_PARAGRAPH_BLOCK
			? static_cast<BParagraph*>(block) : NULL;
	}
	if (block->Kind() != B_TABLE_BLOCK)
		return NULL;
	BFlow* flow = static_cast<BTable*>(block)->CellAt(where.cell - 1);
	if (flow == NULL || where.cell_block < 0
		|| where.cell_block >= flow->CountBlocks()) {
		return NULL;
	}
	BBlock* inner = flow->BlockAt(where.cell_block);
	return inner->Kind() == B_PARAGRAPH_BLOCK
		? static_cast<BParagraph*>(inner) : NULL;
}


Spelling::Spelling()
{
}


Spelling::~Spelling()
{
	for (std::map<std::string, BSpellChecker*>::iterator it
			= fCheckers.begin(); it != fCheckers.end(); it++) {
		delete it->second;
	}
}


BString
Spelling::LanguageOf(const BDocument& document, const char* own)
{
	if (own != NULL && own[0] != '\0')
		return own;
	const char* language = document.Language();
	return language != NULL ? language : "";
}


/*!	The language of the system's spelling checker. Asked once: this runs on
	every caret move, and a BSpellChecker loads its dictionary.
*/
BString
Spelling::_SystemLanguage()
{
	static BLocker sLock("writan system language");
	static BString sLanguage;
	static bool sKnown = false;
	BAutolock locker(sLock);
	if (!sKnown) {
		BSpellChecker checker;
		sLanguage = checker.Language();
		sKnown = true;
	}
	return sLanguage;
}


BString
Spelling::LanguageName(const char* code)
{
	BString system;
	if (code == NULL || code[0] == '\0') {
		system = _SystemLanguage();
		if (system.IsEmpty())
			return BString();
		code = system.String();
	}
	if (strcmp(code, "zxx") == 0)
		return B_TRANSLATE("Don't check");
	BLanguage language(code);
	BString name;
	if (language.GetName(name) != B_OK)
		name = code;
	return name;
}


void
Spelling::AddLanguageItems(BMenu* menu, const char* current,
	BHandler* target)
{
	BString wanted(current != NULL ? current : "");
	if (wanted.IsEmpty())
		wanted = _SystemLanguage();
	BMessage languages;
	r5_spell_get_languages(&languages);
	const char* code;
	BMenuItem* marked = NULL;
	BMenuItem* sameLanguage = NULL;
	for (int32 i = 0; languages.FindString("language", i, &code) == B_OK;
			i++) {
		BMessage* message = new BMessage(MSG_SET_LANGUAGE);
		message->AddString("language", code);
		BMenuItem* item = new BMenuItem(LanguageName(code), message);
		item->SetTarget(target);
		menu->AddItem(item);
		// "nl" is the Dutch dictionary "nl-NL".
		if (wanted.ICompare(code) == 0)
			marked = item;
		else if (sameLanguage == NULL && wanted.Length() >= 2
			&& strncasecmp(wanted.String(), code, 2) == 0
			&& (wanted.Length() == 2 || wanted[2] == '-'
				|| wanted[2] == '_')) {
			sameLanguage = item;
		}
	}
	menu->AddSeparatorItem();
	BMessage* none = new BMessage(MSG_SET_LANGUAGE);
	none->AddString("language", "zxx");
	BMenuItem* item = new BMenuItem(B_TRANSLATE("Don't check"), none);
	item->SetTarget(target);
	menu->AddItem(item);
	if (wanted == "zxx")
		marked = item;
	if (marked == NULL)
		marked = sameLanguage;
	if (marked != NULL)
		marked->SetMarked(true);
}


BSpellChecker*
Spelling::CheckerFor(const char* language)
{
	std::string key(language != NULL ? language : "");
	if (key == "zxx")
		return NULL;
	std::map<std::string, BSpellChecker*>::iterator found
		= fCheckers.find(key);
	if (found == fCheckers.end()) {
		BSpellChecker* checker = new BSpellChecker(
			key.empty() ? NULL : key.c_str());
		if (checker->InitCheck() != B_OK) {
			// No dictionary for that language: not checked.
			delete checker;
			checker = NULL;
		}
		found = fCheckers.insert(std::make_pair(key, checker)).first;
	}
	return found->second;
}


void
Spelling::Forget()
{
	fCache.clear();
}


const Spelling::Ranges&
Spelling::_Segment(const BString& language, const char* text, int32 length)
{
	std::string key(language.String());
	key += '\x1f';
	key.append(text, length);
	std::unordered_map<std::string, Ranges>::iterator found
		= fCache.find(key);
	if (found != fCache.end())
		return found->second;
	if (fCache.size() > kMaxCachedSegments)
		fCache.clear();

	Ranges ranges;
	BSpellChecker* checker = CheckerFor(language.String());
	int32 start;
	int32 end;
	for (int32 from = 0; checker != NULL
			&& checker->NextMisspelling(text, length, from, &start, &end);
			from = end) {
		ranges.push_back(std::make_pair(start, end));
	}
	return fCache[key] = ranges;
}


void
Spelling::_Paragraph(const BDocument& document, const BParagraph* paragraph,
	const document_location& at, std::vector<document_extent>& words)
{
	// The runs of one language, checked together.
	const char* text = paragraph->Text();
	int32 offset = 0;
	int32 segmentStart = 0;
	BString segmentLanguage;
	int32 runs = paragraph->CountRuns();
	for (int32 r = 0; r <= runs; r++) {
		BString language;
		if (r < runs) {
			language = LanguageOf(document,
				paragraph->RunAt(r)->Attributes().language);
		}
		if (r == 0) {
			segmentLanguage = language;
		} else if (r == runs || language != segmentLanguage) {
			if (offset > segmentStart && segmentLanguage != "zxx") {
				const Ranges& ranges = _Segment(segmentLanguage,
					text + segmentStart, offset - segmentStart);
				for (size_t i = 0; i < ranges.size(); i++) {
					document_extent word;
					word.start = word.end = at;
					word.start.offset = segmentStart + ranges[i].first;
					word.end.offset = segmentStart + ranges[i].second;
					// Not text deleted under tracked changes (round 6).
					int32 change = paragraph->AttributesAt(
						word.start.offset + 1).change;
					uint32 what = 0;
					if (change != 0 && document.GetChange(change, &what,
							NULL, NULL) == B_OK
						&& (what & BDocumentKit::B_CHANGE_DELETE) != 0)
						continue;
					words.push_back(word);
				}
			}
			segmentStart = offset;
			segmentLanguage = language;
		}
		if (r < runs)
			offset += paragraph->RunAt(r)->Length();
	}
}


bool
Spelling::Check(const BDocument& document, const document_location* caret,
	std::vector<document_extent>& words)
{
	words.clear();
	for (int32 s = 0; s < document.CountSections(); s++) {
		BSection* section = document.SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++) {
			document_location at = {};
			at.section = s;
			at.block = b;
			BBlock* block = section->BlockAt(b);
			if (block->Kind() == B_PARAGRAPH_BLOCK) {
				_Paragraph(document, static_cast<BParagraph*>(block), at,
					words);
				continue;
			}
			if (block->Kind() != B_TABLE_BLOCK)
				continue;
			BTable* table = static_cast<BTable*>(block);
			for (int32 cell = 0; cell < table->CountCells(); cell++) {
				BFlow* flow = table->CellAt(cell);
				for (int32 p = 0; flow != NULL && p < flow->CountBlocks();
						p++) {
					if (flow->BlockAt(p)->Kind() != B_PARAGRAPH_BLOCK)
						continue;
					at.cell = cell + 1;
					at.cell_block = p;
					_Paragraph(document,
						static_cast<BParagraph*>(flow->BlockAt(p)), at, words);
				}
			}
		}
	}
	if (caret == NULL)
		return false;
	for (size_t i = 0; i < words.size(); i++) {
		if (same_paragraph(words[i].end, *caret)
			&& words[i].end.offset == caret->offset) {
			words.erase(words.begin() + i);
			return true;
		}
	}
	return false;
}


bool
Spelling::WordAt(const BDocument& document, const document_location& where,
	document_extent* word, BString* text, BString* language)
{
	const BParagraph* paragraph = paragraph_at(document, where);
	if (paragraph == NULL)
		return false;
	std::vector<document_extent> words;
	_Paragraph(document, paragraph, where, words);
	for (size_t i = 0; i < words.size(); i++) {
		if (words[i].start.offset > where.offset
			|| words[i].end.offset < where.offset) {
			continue;
		}
		*word = words[i];
		text->SetTo(paragraph->Text() + words[i].start.offset,
			words[i].end.offset - words[i].start.offset);
		// Review 4.17: AttributesAt() gives the run before a boundary;
		// the word's own language is that of its first character.
		*language = LanguageOf(document,
			paragraph->AttributesAt(words[i].start.offset + 1).language);
		return true;
	}
	return false;
}


}	// namespace Writan
