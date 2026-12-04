/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CaseChange.h"

#include <document/Block.h>
#include <document/Flow.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/TextRun.h>

#include <unicode/brkiter.h>
#include <unicode/locid.h>
#include <unicode/uchar.h>
#include <unicode/unistr.h>

#include <memory>
#include <string>
#include <vector>


using namespace BDocumentKit;


namespace {


// The first letter of each sentence (or word) of `text`: the UTF-16
// offsets where a capital goes.
std::vector<bool>
first_letters(const icu::UnicodeString& text, const icu::Locale& locale,
	bool words)
{
	std::vector<bool> first(text.length() + 1, false);
	UErrorCode error = U_ZERO_ERROR;
	std::unique_ptr<icu::BreakIterator> breaks(words
		? icu::BreakIterator::createWordInstance(locale, error)
		: icu::BreakIterator::createSentenceInstance(locale, error));
	if (U_FAILURE(error) || breaks.get() == NULL)
		return first;
	breaks->setText(text);
	int32_t start = breaks->first();
	for (int32_t end = breaks->next(); end != icu::BreakIterator::DONE;
			start = end, end = breaks->next()) {
		if (words && breaks->getRuleStatus() == UBRK_WORD_NONE)
			continue;
		for (int32_t i = start; i < end; i = text.moveIndex32(i, 1)) {
			if (u_isalpha(text.char32At(i))) {
				first[i] = true;
				break;
			}
		}
	}
	return first;
}


void
change_paragraph(BParagraph* paragraph, int32 kind, const char* language)
{
	struct Run {
		std::string				text;
		character_attributes	attributes;
	};
	std::vector<Run> runs;
	for (int32 r = 0; r < paragraph->CountRuns(); r++) {
		const BTextRun* run = paragraph->RunAt(r);
		Run copy = { std::string(run->Text(), run->Length()),
			run->Attributes() };
		runs.push_back(copy);
	}
	if (runs.empty())
		return;

	icu::Locale paragraphLocale(runs[0].attributes.language[0] != '\0'
		? runs[0].attributes.language : language);
	icu::UnicodeString whole = icu::UnicodeString::fromUTF8(
		icu::StringPiece(paragraph->Text(), paragraph->Length()));
	std::vector<bool> first;
	if (kind == WRITAN_CASE_SENTENCE || kind == WRITAN_CASE_WORDS) {
		first = first_letters(whole, paragraphLocale,
			kind == WRITAN_CASE_WORDS);
	}

	int32_t at = 0;
		// UTF-16 offset in `whole`
	for (size_t r = 0; r < runs.size(); r++) {
		if (runs[r].attributes.field != B_FIELD_NONE) {
			at += icu::UnicodeString::fromUTF8(runs[r].text).length();
			continue;
		}
		icu::Locale locale(runs[r].attributes.language[0] != '\0'
			? runs[r].attributes.language : language);
		icu::UnicodeString text = icu::UnicodeString::fromUTF8(runs[r].text);
		icu::UnicodeString changed;
		for (int32_t i = 0; i < text.length(); i = text.moveIndex32(i, 1)) {
			UChar32 c = text.char32At(i);
			icu::UnicodeString one(c);
			bool upper;
			switch (kind) {
				case WRITAN_CASE_LOWER:
					upper = false;
					break;
				case WRITAN_CASE_UPPER:
					upper = true;
					break;
				case WRITAN_CASE_TOGGLE:
					upper = !u_isupper(c);
					break;
				default:
					upper = at + i < (int32_t)first.size() && first[at + i];
					break;
			}
			if (upper)
				one.toUpper(locale);
			else
				one.toLower(locale);
			changed += one;
		}
		at += text.length();
		runs[r].text.clear();
		changed.toUTF8String(runs[r].text);
	}

	paragraph->DeleteText(0, paragraph->Length());
	int32 offset = 0;
	for (size_t r = 0; r < runs.size(); r++) {
		paragraph->InsertText(offset, runs[r].text.c_str(),
			(int32)runs[r].text.size(), runs[r].attributes);
		offset += (int32)runs[r].text.size();
	}
}


void
change_flow(BFlow* flow, int32 kind, const char* language);


void
change_block(BBlock* block, int32 kind, const char* language)
{
	if (block->Kind() == B_PARAGRAPH_BLOCK) {
		change_paragraph(static_cast<BParagraph*>(block), kind, language);
		return;
	}
	for (int32 f = 0; f < count_block_flows(block); f++)
		change_flow(block_flow_at(block, f), kind, language);
}


void
change_flow(BFlow* flow, int32 kind, const char* language)
{
	if (flow == NULL)
		return;
	for (int32 b = 0; b < flow->CountBlocks(); b++)
		change_block(flow->BlockAt(b), kind, language);
}


}	// namespace


void
writan_change_case(BDocument& fragment, int32 kind, const char* language)
{
	if (language == NULL || language[0] == '\0')
		language = "en";
	for (int32 s = 0; s < fragment.CountSections(); s++) {
		BSection* section = fragment.SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++)
			change_block(section->BlockAt(b), kind, language);
	}
}
