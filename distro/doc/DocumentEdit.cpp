/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Every edit keeps the blocks it replaces and the blocks that replace them,
 * so Do() and Undo() are the same swap in both directions and run any
 * number of times.
 */


#include <document/DocumentEdit.h>

#include <String.h>

#include <document/Block.h>
#include <document/Document.h>
#include <document/Paragraph.h>
#include <document/Section.h>

#include <algorithm>
#include <new>
#include <string.h>
#include <vector>


namespace BDocumentKit {


struct BDocumentEdit::Data {
	document_edit_kind		kind;
	int32					section;
	int32					first;
	std::vector<BBlock*>	before;
	std::vector<BBlock*>	after;
	bool					page;
	page_setup				pageBefore;
	page_setup				pageAfter;
	document_range			selectionBefore;
	document_range			selectionAfter;
	BString					typed;

	Data()
		:
		kind(B_EDIT_INSERT),
		section(0),
		first(0),
		page(false)
	{
	}

	~Data()
	{
		for (size_t i = 0; i < before.size(); i++)
			delete before[i];
		for (size_t i = 0; i < after.size(); i++)
			delete after[i];
	}
};


static document_range
ordered(const document_range& range)
{
	if (compare_positions(range.start, range.end) <= 0)
		return range;
	document_range swapped = { range.end, range.start };
	return swapped;
}


static document_range
caret(int32 section, int32 block, int32 offset)
{
	document_range range;
	range.start.section = range.end.section = section;
	range.start.block = range.end.block = block;
	range.start.offset = range.end.offset = offset;
	return range;
}


//! The range is in one section and starts and ends in paragraphs.
static bool
valid_range(const BDocument* document, const document_range& range)
{
	if (document == NULL || range.start.section != range.end.section)
		return false;
	BParagraph* first = document->ParagraphAt(range.start.section,
		range.start.block);
	BParagraph* last = document->ParagraphAt(range.end.section,
		range.end.block);
	return first != NULL && last != NULL && range.start.offset >= 0
		&& range.start.offset <= first->Length() && range.end.offset >= 0
		&& range.end.offset <= last->Length();
}


static bool
is_space(const BString& text, bool last)
{
	if (text.IsEmpty())
		return false;
	unsigned char c = last ? text[text.Length() - 1] : text[0];
	return c == ' ' || c == '\t';
}


BDocumentEdit::BDocumentEdit()
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
}


BDocumentEdit::~BDocumentEdit()
{
	delete fData;
}


/*static*/ BDocumentEdit*
BDocumentEdit::ReplaceRange(const BDocument* document,
	const document_range& _range, const BDocument* fragment,
	document_edit_kind kind)
{
	document_range range = ordered(_range);
	if (!valid_range(document, range))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	int32 s = range.start.section;
	data->kind = kind;
	data->section = s;
	data->first = range.start.block;
	data->selectionBefore = _range;
	BSection* section = document->SectionAt(s);
	for (int32 b = range.start.block; b <= range.end.block; b++)
		data->before.push_back(section->BlockAt(b)->Clone());

	BParagraph* head = static_cast<BParagraph*>(
		document->ParagraphAt(s, range.start.block)->Clone());
	head->DeleteText(range.start.offset, head->Length() - range.start.offset);
	BParagraph* tail = static_cast<BParagraph*>(
		document->ParagraphAt(s, range.end.block)->Clone());
	tail->DeleteText(0, range.end.offset);

	// The paragraphs of the fragment, in order.
	std::vector<const BParagraph*> pieces;
	for (int32 fs = 0; fragment != NULL && fs < fragment->CountSections();
			fs++) {
		BSection* from = fragment->SectionAt(fs);
		for (int32 fb = 0; fb < from->CountBlocks(); fb++) {
			BParagraph* paragraph = fragment->ParagraphAt(fs, fb);
			if (paragraph != NULL)
				pieces.push_back(paragraph);
		}
	}

	int32 caretBlock = range.start.block;
	int32 caretOffset = head->Length();
	if (pieces.empty()) {
		head->Append(*tail);
		delete tail;
		data->after.push_back(head);
	} else {
		head->Append(*pieces[0]);
		if (pieces.size() == 1) {
			caretOffset = head->Length();
			head->Append(*tail);
			delete tail;
			data->after.push_back(head);
		} else {
			data->after.push_back(head);
			for (size_t i = 1; i + 1 < pieces.size(); i++)
				data->after.push_back(pieces[i]->Clone());
			BParagraph* last = static_cast<BParagraph*>(
				pieces.back()->Clone());
			caretOffset = last->Length();
			last->Append(*tail);
			delete tail;
			data->after.push_back(last);
			caretBlock = range.start.block + (int32)pieces.size() - 1;
		}
	}
	data->selectionAfter = caret(s, caretBlock, caretOffset);
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertText(const BDocument* document,
	const document_range& _range, const char* text,
	const character_attributes& attributes, document_edit_kind kind)
{
	document_range range = ordered(_range);
	if (text == NULL || !valid_range(document, range))
		return NULL;
	// The new paragraphs take the attributes of the one typed in.
	BParagraph* where = document->ParagraphAt(range.start.section,
		range.start.block);
	page_setup setup = document->SectionAt(range.start.section)->PageSetup();
	BDocument fragment(setup, attributes);
	if (fragment.InitCheck() != B_OK)
		return NULL;
	BSection* section = fragment.SectionAt(0);
	BParagraph* paragraph = fragment.ParagraphAt(0, 0);
	paragraph->SetAttributes(where->Attributes());
	const char* start = text;
	while (true) {
		const char* newline = strchr(start, '\n');
		int32 length = newline != NULL ? newline - start : strlen(start);
		paragraph->InsertText(paragraph->Length(), start, length, attributes);
		if (newline == NULL)
			break;
		paragraph = new(std::nothrow) BParagraph(attributes);
		if (paragraph == NULL)
			return NULL;
		paragraph->SetAttributes(where->Attributes());
		section->AddBlock(paragraph);
		start = newline + 1;
	}
	// Typing that replaces a selection is one step, not merged.
	if (kind == B_EDIT_TYPING && (strchr(text, '\n') != NULL
		|| compare_positions(range.start, range.end) != 0))
		kind = B_EDIT_INSERT;
	BDocumentEdit* edit = ReplaceRange(document, _range, &fragment, kind);
	if (edit != NULL)
		edit->fData->typed = text;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::DeleteRange(const BDocument* document,
	const document_range& range)
{
	if (compare_positions(range.start, range.end) == 0)
		return NULL;
	return ReplaceRange(document, range, NULL, B_EDIT_DELETE);
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetCharacterAttributes(const BDocument* document,
	const document_range& _range, const character_attributes& attributes,
	uint32 mask)
{
	document_range range = ordered(_range);
	if (!valid_range(document, range))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	data->kind = B_EDIT_CHARACTERS;
	data->section = range.start.section;
	data->first = range.start.block;
	data->selectionBefore = data->selectionAfter = _range;
	BSection* section = document->SectionAt(range.start.section);
	for (int32 b = range.start.block; b <= range.end.block; b++) {
		BBlock* block = section->BlockAt(b);
		data->before.push_back(block->Clone());
		BBlock* changed = block->Clone();
		if (changed->Kind() == B_PARAGRAPH_BLOCK) {
			BParagraph* paragraph = static_cast<BParagraph*>(changed);
			int32 from = b == range.start.block ? range.start.offset : 0;
			int32 to = b == range.end.block ? range.end.offset
				: paragraph->Length();
			paragraph->SetCharacterAttributes(from, to - from, attributes,
				mask);
		}
		data->after.push_back(changed);
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetParagraphAttributes(const BDocument* document,
	const document_range& _range, const paragraph_attributes& attributes,
	uint32 mask)
{
	document_range range = ordered(_range);
	if (!valid_range(document, range))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	data->kind = B_EDIT_PARAGRAPHS;
	data->section = range.start.section;
	data->first = range.start.block;
	data->selectionBefore = data->selectionAfter = _range;
	BSection* section = document->SectionAt(range.start.section);
	for (int32 b = range.start.block; b <= range.end.block; b++) {
		BBlock* block = section->BlockAt(b);
		data->before.push_back(block->Clone());
		BBlock* changed = block->Clone();
		if (changed->Kind() == B_PARAGRAPH_BLOCK) {
			static_cast<BParagraph*>(changed)->SetAttributes(attributes,
				mask);
		}
		data->after.push_back(changed);
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetTabStops(const BDocument* document,
	const document_range& _range, const tab_stop* stops, int32 count)
{
	document_range range = ordered(_range);
	if (!valid_range(document, range))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	data->kind = B_EDIT_PARAGRAPHS;
	data->section = range.start.section;
	data->first = range.start.block;
	data->selectionBefore = data->selectionAfter = _range;
	BSection* section = document->SectionAt(range.start.section);
	for (int32 b = range.start.block; b <= range.end.block; b++) {
		BBlock* block = section->BlockAt(b);
		data->before.push_back(block->Clone());
		BBlock* changed = block->Clone();
		if (changed->Kind() == B_PARAGRAPH_BLOCK)
			static_cast<BParagraph*>(changed)->SetTabStops(stops, count);
		data->after.push_back(changed);
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetPageSetup(const BDocument* document, int32 index,
	const page_setup& setup)
{
	if (document == NULL || document->SectionAt(index) == NULL)
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	data->kind = B_EDIT_PAGE;
	data->section = index;
	data->page = true;
	data->pageBefore = document->SectionAt(index)->PageSetup();
	data->pageAfter = setup;
	data->selectionBefore = data->selectionAfter = caret(index, 0, 0);
	return edit;
}


document_edit_kind
BDocumentEdit::Kind() const
{
	return fData->kind;
}


static status_t
swap_blocks(BDocument* document, int32 index, int32 first,
	const std::vector<BBlock*>& remove, const std::vector<BBlock*>& add)
{
	BSection* section = document->SectionAt(index);
	if (section == NULL
		|| first + (int32)remove.size() > section->CountBlocks())
		return B_BAD_VALUE;
	std::vector<BBlock*> copies;
	for (size_t i = 0; i < add.size(); i++) {
		BBlock* copy = add[i]->Clone();
		if (copy == NULL) {
			for (size_t j = 0; j < copies.size(); j++)
				delete copies[j];
			return B_NO_MEMORY;
		}
		copies.push_back(copy);
	}
	for (size_t i = 0; i < remove.size(); i++)
		delete section->RemoveBlock(first);
	for (size_t i = 0; i < copies.size(); i++)
		section->AddBlock(copies[i], first + (int32)i);
	return B_OK;
}


status_t
BDocumentEdit::Do(BDocument* document) const
{
	if (fData == NULL || document == NULL)
		return B_BAD_VALUE;
	if (fData->page) {
		BSection* section = document->SectionAt(fData->section);
		if (section == NULL)
			return B_BAD_VALUE;
		section->SetPageSetup(fData->pageAfter);
		return B_OK;
	}
	return swap_blocks(document, fData->section, fData->first, fData->before,
		fData->after);
}


status_t
BDocumentEdit::Undo(BDocument* document) const
{
	if (fData == NULL || document == NULL)
		return B_BAD_VALUE;
	if (fData->page) {
		BSection* section = document->SectionAt(fData->section);
		if (section == NULL)
			return B_BAD_VALUE;
		section->SetPageSetup(fData->pageBefore);
		return B_OK;
	}
	return swap_blocks(document, fData->section, fData->first, fData->after,
		fData->before);
}


bool
BDocumentEdit::Merge(const BDocumentEdit* next)
{
	if (fData == NULL || next == NULL || next->fData == NULL)
		return false;
	const Data* other = next->fData;
	if (fData->kind != B_EDIT_TYPING || other->kind != B_EDIT_TYPING
		|| fData->section != other->section || fData->first != other->first
		|| fData->after.size() != 1 || other->before.size() != 1
		|| other->after.size() != 1
		|| compare_positions(other->selectionBefore.start,
			fData->selectionAfter.start) != 0)
		return false;
	// A word and the space after it are one step; the next word starts a
	// new one.
	if (is_space(fData->typed, true) && !is_space(other->typed, false))
		return false;
	delete fData->after[0];
	fData->after[0] = other->after[0]->Clone();
	fData->selectionAfter = other->selectionAfter;
	fData->typed << other->typed;
	return true;
}


const document_range&
BDocumentEdit::SelectionBefore() const
{
	return fData->selectionBefore;
}


const document_range&
BDocumentEdit::SelectionAfter() const
{
	return fData->selectionAfter;
}


}	// namespace BDocumentKit
