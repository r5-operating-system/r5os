/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Every edit keeps the blocks it replaces and the blocks that replace them,
 * so Do() and Undo() are the same swap in both directions and run any
 * number of times. An edit of styles or lists also keeps the document's
 * styles and lists from before and after.
 */


#include <document/DocumentEdit.h>

#include <Message.h>
#include <String.h>

#include <document/Block.h>
#include <document/Document.h>
#include <document/Flow.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/Style.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <algorithm>
#include <new>
#include <string.h>
#include <vector>


namespace BDocumentKit {


// A round 1 position is a place in the body.
static inline document_location
location_of(const document_position& position)
{
	document_location location = {};
	location.section = position.section;
	location.block = position.block;
	location.offset = position.offset;
	location.flow = B_BODY_FLOW;
	return location;
}


static inline document_extent
extent_of(const document_range& range)
{
	document_extent extent;
	extent.start = location_of(range.start);
	extent.end = location_of(range.end);
	return extent;
}


static inline document_position
position_of(const document_location& location)
{
	document_position position;
	position.section = location.section;
	position.block = location.block;
	position.offset = location.offset;
	return position;
}


static inline document_range
range_of(const document_extent& extent)
{
	document_range range;
	range.start = position_of(extent.start);
	range.end = position_of(extent.end);
	return range;
}


struct BDocumentEdit::Data {
	document_edit_kind		kind;
	int32					section;
	int32					flow;
	int32					table;		// the table block of a cell, or -1
	int32					cell;		// counted from 1; 0: not in a cell
	int32					first;
	std::vector<BBlock*>	before;
	std::vector<BBlock*>	after;
	bool					page;
	page_setup				pageBefore;
	page_setup				pageAfter;
	bool					shared;
	bool					restyle;
	BMessage				sharedBefore;
	BMessage				sharedAfter;
	document_extent			selectionBefore;
	document_extent			selectionAfter;
	document_range			rangeBefore;	// for the round 1 calls
	document_range			rangeAfter;
	BString					typed;
	std::vector<BDocumentEdit*> parts;	// a joined edit

	Data()
		:
		kind(B_EDIT_INSERT),
		section(0),
		flow(B_BODY_FLOW),
		table(-1),
		cell(0),
		first(0),
		page(false),
		shared(false),
		restyle(false)
	{
	}

	~Data()
	{
		for (size_t i = 0; i < before.size(); i++)
			delete before[i];
		for (size_t i = 0; i < after.size(); i++)
			delete after[i];
		for (size_t i = 0; i < parts.size(); i++)
			delete parts[i];
	}
};


static document_extent
ordered(const document_extent& range)
{
	if (compare_positions(range.start, range.end) <= 0)
		return range;
	document_extent swapped = { range.end, range.start };
	return swapped;
}


static document_extent
caret(int32 section, int32 flow, int32 block, int32 offset)
{
	document_extent range = {};
	range.start.section = range.end.section = section;
	range.start.flow = range.end.flow = flow;
	range.start.block = range.end.block = block;
	range.start.offset = range.end.offset = offset;
	return range;
}


//! A caret in the flow of `where` (a table cell too), at `block` of it.
static document_extent
caret_in(const document_location& where, int32 block, int32 offset)
{
	document_extent range = {};
	range.start = where;
	if (where.cell != 0)
		range.start.cell_block = block;
	else
		range.start.block = block;
	range.start.offset = offset;
	range.end = range.start;
	return range;
}


//! Where the edit's blocks are: the flow of `where`, a table cell too.
template<typename EditData>
static void
set_place(EditData* data, const document_location& where)
{
	data->section = where.section;
	data->flow = where.flow;
	data->table = where.cell != 0 ? where.block : -1;
	data->cell = where.cell;
	data->first = position_block(where);
}


template<typename EditData>
static BFlow*
place_flow(const BDocument* document, const EditData* data)
{
	document_location where = {};
	where.section = data->section;
	where.flow = data->flow;
	where.block = data->table;
	where.cell = data->table >= 0 ? data->cell : 0;
	return document->FlowAt(where);
}


//! The range is in one flow of one section, or in one cell of a table, and
//! starts and ends in paragraphs.
static bool
valid_range(const BDocument* document, const document_extent& range)
{
	if (document == NULL || range.start.section != range.end.section
		|| range.start.flow != range.end.flow
		|| range.start.cell != range.end.cell
		|| (range.start.cell != 0 && range.start.block != range.end.block))
		return false;
	BParagraph* first = document->ParagraphAt(range.start);
	BParagraph* last = document->ParagraphAt(range.end);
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


/*!	A style ID of `fragment` as an ID of `document`: the same ID when it
	names the same style, else the style of the same name, else 0.
*/
static int32
map_style(const BDocument* document, const BDocument* fragment, int32 id,
	style_kind kind)
{
	if (id == 0)
		return 0;
	const BStyle* own = document->FindStyle(id);
	const BStyle* theirs = fragment != NULL ? fragment->FindStyle(id) : NULL;
	if (theirs == NULL)
		return own != NULL ? id : 0;
	if (own != NULL && strcmp(own->Name(), theirs->Name()) == 0)
		return id;
	const BStyle* named = document->FindStyle(theirs->Name(), kind);
	return named != NULL ? named->ID() : 0;
}


//! Styles and lists of a pasted paragraph that `document` has.
static void
map_paragraph(const BDocument* document, const BDocument* fragment,
	BParagraph* paragraph)
{
	paragraph_attributes a = paragraph->Attributes();
	a.style = map_style(document, fragment, a.style, B_PARAGRAPH_STYLE_KIND);
	list_format levels[B_LIST_LEVELS];
	if (a.list != 0 && document->GetList(a.list, levels) != B_OK)
		a.list = 0;
	paragraph->SetAttributes(a, B_PARAGRAPH_STYLE | B_PARAGRAPH_LIST);
	int32 offset = 0;
	for (int32 i = 0; i < paragraph->CountRuns(); i++) {
		character_attributes c = paragraph->RunAt(i)->Attributes();
		int32 length = paragraph->RunAt(i)->Length();
		int32 style = map_style(document, fragment, c.style,
			B_CHARACTER_STYLE_KIND);
		if (style != c.style && length > 0) {
			c.style = style;
			paragraph->SetCharacterAttributes(offset, length, c,
				B_CHARACTER_STYLE);
		}
		offset += length;
	}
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
	const document_extent& _range, const BDocument* fragment,
	document_edit_kind kind)
{
	document_extent range = ordered(_range);
	if (!valid_range(document, range))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	data->kind = kind;
	set_place(data, range.start);
	data->selectionBefore = _range;
	BFlow* flow = document->FlowAt(range.start);
	int32 firstBlock = position_block(range.start);
	int32 lastBlock = position_block(range.end);
	for (int32 b = firstBlock; b <= lastBlock; b++)
		data->before.push_back(flow->BlockAt(b)->Clone());

	BParagraph* head = static_cast<BParagraph*>(
		document->ParagraphAt(range.start)->Clone());
	head->DeleteText(range.start.offset, head->Length() - range.start.offset);
	BParagraph* tail = static_cast<BParagraph*>(
		document->ParagraphAt(range.end)->Clone());
	tail->DeleteText(0, range.end.offset);

	// The blocks of the fragment, in order, the paragraphs with the styles
	// and lists of this document. Tables and images go in whole, but not
	// into a table cell.
	std::vector<BBlock*> pieces;
	for (int32 fs = 0; fragment != NULL && fs < fragment->CountSections();
			fs++) {
		BSection* from = fragment->SectionAt(fs);
		for (int32 fb = 0; fb < from->CountBlocks(); fb++) {
			BBlock* block = from->BlockAt(fb);
			if (block->Kind() != B_PARAGRAPH_BLOCK
				&& (range.start.cell != 0 || (block->Kind() != B_TABLE_BLOCK
					&& block->Kind() != B_IMAGE_BLOCK)))
				continue;
			BBlock* copy = block->Clone();
			if (copy == NULL)
				continue;
			if (fragment != document && copy->Kind() == B_PARAGRAPH_BLOCK) {
				map_paragraph(document, fragment,
					static_cast<BParagraph*>(copy));
			}
			if (fragment != document && copy->Kind() == B_TABLE_BLOCK) {
				BTable* table = static_cast<BTable*>(copy);
				for (int32 c = 0; c < table->CountCells(); c++) {
					BFlow* cell = table->CellAt(c);
					for (int32 b = 0; b < cell->CountBlocks(); b++) {
						if (cell->BlockAt(b)->Kind() == B_PARAGRAPH_BLOCK) {
							map_paragraph(document, fragment,
								static_cast<BParagraph*>(cell->BlockAt(b)));
						}
					}
				}
			}
			pieces.push_back(copy);
		}
	}

	// The first paragraph joins the text before the range, the last one
	// the text after it; a table or an image stands between paragraphs.
	BParagraph* open = head;
	for (size_t i = 0; i < pieces.size(); i++) {
		BBlock* piece = pieces[i];
		pieces[i] = NULL;
		if (piece->Kind() != B_PARAGRAPH_BLOCK) {
			if (open != NULL)
				data->after.push_back(open);
			data->after.push_back(piece);
			open = NULL;
			continue;
		}
		BParagraph* paragraph = static_cast<BParagraph*>(piece);
		if (open == head && i == 0) {
			head->Append(*paragraph);
			delete paragraph;
			continue;
		}
		if (open != NULL)
			data->after.push_back(open);
		open = paragraph;
	}
	int32 caretOffset = 0;
	if (open == NULL)
		open = tail;
	else {
		caretOffset = open->Length();
		open->Append(*tail);
		delete tail;
	}
	data->after.push_back(open);
	int32 caretBlock = firstBlock + (int32)data->after.size() - 1;
	data->selectionAfter = caret_in(range.start, caretBlock, caretOffset);
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertText(const BDocument* document,
	const document_extent& _range, const char* text,
	const character_attributes& attributes, document_edit_kind kind)
{
	document_extent range = ordered(_range);
	if (text == NULL || !valid_range(document, range))
		return NULL;
	// The new paragraphs take the attributes of the one typed in: its
	// style, its list and what was set by hand, but not a page break.
	// After a paragraph in a style with a next style, a new paragraph
	// takes that style, when it starts at the end of that paragraph; a
	// paragraph split in the middle keeps its style in both halves.
	BParagraph* where = document->ParagraphAt(range.start);
	BParagraph* endParagraph = document->ParagraphAt(range.end);
	bool atEnd = endParagraph != NULL
		&& range.end.offset >= endParagraph->Length();
	page_setup setup = document->SectionAt(range.start.section)->PageSetup();
	BDocument fragment(setup, attributes);
	if (fragment.InitCheck() != B_OK)
		return NULL;
	const uint32 kCopy = B_PARAGRAPH_ALL | B_PARAGRAPH_STYLE | B_PARAGRAPH_LIST
		| B_PARAGRAPH_FLAGS | B_PARAGRAPH_DIRECT;
	paragraph_attributes next = where->Attributes();
	next.flags &= ~B_PAGE_BREAK_BEFORE;
	const BStyle* style = document->FindStyle(next.style);
	bool restyle = false;
	if (atEnd && style != NULL && style->Next() != 0
		&& style->Next() != next.style
		&& document->FindStyle(style->Next()) != NULL) {
		next.style = style->Next();
		next.direct = 0;
		restyle = true;
	}
	BSection* section = fragment.SectionAt(0);
	BParagraph* paragraph = fragment.ParagraphAt(0, 0);
	paragraph->SetAttributes(where->Attributes(), kCopy);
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
		paragraph->SetAttributes(next, kCopy);
		section->AddBlock(paragraph);
		start = newline + 1;
	}
	// Typing that replaces a selection is one step, not merged.
	if (kind == B_EDIT_TYPING && (strchr(text, '\n') != NULL
		|| compare_positions(range.start, range.end) != 0))
		kind = B_EDIT_INSERT;
	BDocumentEdit* edit = ReplaceRange(document, _range, &fragment, kind);
	if (edit == NULL)
		return NULL;
	edit->fData->typed = text;
	if (restyle) {
		// The paragraphs after the first one take their style's look; the
		// last also keeps the text that followed the caret.
		for (size_t i = 1; i < edit->fData->after.size(); i++) {
			BBlock* block = edit->fData->after[i];
			if (block->Kind() == B_PARAGRAPH_BLOCK) {
				BParagraph* p = static_cast<BParagraph*>(block);
				p->SetAttributes(next, B_PARAGRAPH_STYLE | B_PARAGRAPH_DIRECT);
				document->ApplyStyles(p);
			}
		}
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::DeleteRange(const BDocument* document,
	const document_extent& range)
{
	if (compare_positions(range.start, range.end) == 0)
		return NULL;
	return ReplaceRange(document, range, NULL, B_EDIT_DELETE);
}


/*!	An edit that changes the paragraphs of `range` one by one with
	`change`, which gets the paragraph and the part of its text in the range.
*/
template<typename EditData, typename Change>
static void
fill_paragraphs(const BDocument* document, const document_extent& _range,
	document_edit_kind kind, EditData* data, Change change)
{
	document_extent range = ordered(_range);
	data->kind = kind;
	set_place(data, range.start);
	data->selectionBefore = data->selectionAfter = _range;
	BFlow* flow = document->FlowAt(range.start);
	int32 firstBlock = position_block(range.start);
	int32 lastBlock = position_block(range.end);
	for (int32 b = firstBlock; b <= lastBlock; b++) {
		BBlock* block = flow->BlockAt(b);
		data->before.push_back(block->Clone());
		BBlock* changed = block->Clone();
		if (changed->Kind() == B_PARAGRAPH_BLOCK) {
			BParagraph* paragraph = static_cast<BParagraph*>(changed);
			int32 from = b == firstBlock ? range.start.offset : 0;
			int32 to = b == lastBlock ? range.end.offset
				: paragraph->Length();
			change(paragraph, from, to);
		}
		data->after.push_back(changed);
	}
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetCharacterAttributes(const BDocument* document,
	const document_extent& range, const character_attributes& attributes,
	uint32 mask)
{
	if (!valid_range(document, ordered(range)))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	// Set by hand: a style no longer changes these fields.
	uint32 own = mask & B_CHARACTER_ALL;
	fill_paragraphs(document, range, B_EDIT_CHARACTERS, edit->fData,
		[&](BParagraph* paragraph, int32 from, int32 to) {
			if (to == from && paragraph->Length() > 0)
				return;
			// Every run gets the bits of what it now has by hand.
			std::vector<std::pair<int32, int32> > runs;
			int32 offset = 0;
			for (int32 i = 0; i < paragraph->CountRuns(); i++) {
				int32 length = paragraph->RunAt(i)->Length();
				int32 start = std::max(offset, from);
				int32 end = std::min(offset + length, to);
				if (end > start || paragraph->Length() == 0)
					runs.push_back(std::make_pair(start, end - start));
				offset += length;
			}
			for (int32 i = (int32)runs.size() - 1; i >= 0; i--) {
				character_attributes c = paragraph->AttributesAt(
					runs[i].first + (runs[i].second > 0 ? 1 : 0));
				c.direct |= own;
				paragraph->SetCharacterAttributes(runs[i].first,
					runs[i].second, c, B_CHARACTER_DIRECT);
			}
			paragraph->SetCharacterAttributes(from, to - from, attributes,
				mask);
		});
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetParagraphAttributes(const BDocument* document,
	const document_extent& range, const paragraph_attributes& attributes,
	uint32 mask)
{
	if (!valid_range(document, ordered(range)))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	uint32 own = mask & (B_PARAGRAPH_ALL | B_PARAGRAPH_FLAGS);
	fill_paragraphs(document, range, B_EDIT_PARAGRAPHS, edit->fData,
		[&](BParagraph* paragraph, int32, int32) {
			paragraph_attributes a = attributes;
			a.direct = paragraph->Attributes().direct | own;
			paragraph->SetAttributes(a, mask | B_PARAGRAPH_DIRECT);
		});
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetTabStops(const BDocument* document,
	const document_extent& range, const tab_stop* stops, int32 count)
{
	if (!valid_range(document, ordered(range)))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	fill_paragraphs(document, range, B_EDIT_PARAGRAPHS, edit->fData,
		[&](BParagraph* paragraph, int32, int32) {
			paragraph->SetTabStops(stops, count);
		});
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
	data->selectionBefore = data->selectionAfter
		= caret(index, B_BODY_FLOW, 0, 0);
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetParagraphStyle(const BDocument* document,
	const document_extent& range, int32 style)
{
	if (!valid_range(document, ordered(range))
		|| (style != 0 && (document->FindStyle(style) == NULL
			|| document->FindStyle(style)->Kind() != B_PARAGRAPH_STYLE_KIND)))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	fill_paragraphs(document, range, B_EDIT_PARAGRAPHS, edit->fData,
		[&](BParagraph* paragraph, int32, int32) {
			paragraph_attributes a = paragraph->Attributes();
			a.style = style;
			a.direct = 0;
			paragraph->SetAttributes(a, B_PARAGRAPH_STYLE
				| B_PARAGRAPH_DIRECT);
			document->ApplyStyles(paragraph);
		});
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetCharacterStyle(const BDocument* document,
	const document_extent& range, int32 style)
{
	if (!valid_range(document, ordered(range))
		|| (style != 0 && (document->FindStyle(style) == NULL
			|| document->FindStyle(style)->Kind() != B_CHARACTER_STYLE_KIND)))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	fill_paragraphs(document, range, B_EDIT_CHARACTERS, edit->fData,
		[&](BParagraph* paragraph, int32 from, int32 to) {
			if (to == from && paragraph->Length() > 0)
				return;
			character_attributes c = paragraph->AttributesAt(from);
			c.style = style;
			// A character style takes back what it sets.
			const BStyle* s = document->FindStyle(style);
			uint32 clear = s != NULL ? s->CharacterMask() : 0;
			paragraph->SetCharacterAttributes(from, to - from, c,
				B_CHARACTER_STYLE);
			int32 offset = 0;
			std::vector<std::pair<int32, int32> > runs;
			for (int32 i = 0; i < paragraph->CountRuns(); i++) {
				int32 length = paragraph->RunAt(i)->Length();
				int32 start = std::max(offset, from);
				int32 end = std::min(offset + length, to);
				if (end > start)
					runs.push_back(std::make_pair(start, end - start));
				offset += length;
			}
			for (int32 i = (int32)runs.size() - 1; i >= 0; i--) {
				character_attributes r = paragraph->AttributesAt(
					runs[i].first + 1);
				r.direct &= ~clear;
				paragraph->SetCharacterAttributes(runs[i].first,
					runs[i].second, r, B_CHARACTER_DIRECT);
			}
			document->ApplyStyles(paragraph);
		});
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetStyle(const BDocument* document, const BStyle& style,
	const document_extent& selection)
{
	if (document == NULL)
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	BDocument changed(*document);
	status_t status = B_OK;
	if (style.ID() == 0)
		status = changed.AddStyle(style) != 0 ? B_OK : B_NO_MEMORY;
	else
		status = changed.SetStyle(style);
	Data* data = edit->fData;
	if (status == B_OK)
		status = document->_ArchiveShared(&data->sharedBefore);
	if (status == B_OK)
		status = changed._ArchiveShared(&data->sharedAfter);
	if (status != B_OK) {
		delete edit;
		return NULL;
	}
	data->kind = B_EDIT_STYLES;
	data->shared = true;
	data->restyle = true;
	data->selectionBefore = data->selectionAfter = selection;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::RemoveStyle(const BDocument* document, int32 id,
	const document_extent& selection)
{
	if (document == NULL || document->FindStyle(id) == NULL)
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	BDocument changed(*document);
	changed.RemoveStyle(id);
	Data* data = edit->fData;
	if (document->_ArchiveShared(&data->sharedBefore) != B_OK
		|| changed._ArchiveShared(&data->sharedAfter) != B_OK) {
		delete edit;
		return NULL;
	}
	// The text keeps the look it has; it no longer follows the style.
	data->kind = B_EDIT_STYLES;
	data->shared = true;
	data->restyle = false;
	data->selectionBefore = data->selectionAfter = selection;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::StartList(const BDocument* document,
	const document_extent& range, const list_format* levels, int32 count)
{
	if (!valid_range(document, ordered(range)))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	int32 list = 0;
	if (levels != NULL) {
		BDocument changed(*document);
		list = changed.AddList(levels, count);
		if (list == 0 || document->_ArchiveShared(&edit->fData->sharedBefore)
				!= B_OK
			|| changed._ArchiveShared(&edit->fData->sharedAfter) != B_OK) {
			delete edit;
			return NULL;
		}
		edit->fData->shared = true;
	}
	fill_paragraphs(document, range, B_EDIT_LISTS, edit->fData,
		[&](BParagraph* paragraph, int32, int32) {
			paragraph_attributes a = paragraph->Attributes();
			a.list = list;
			a.list_level = 0;
			paragraph->SetAttributes(a, B_PARAGRAPH_LIST);
		});
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetList(const BDocument* document,
	const document_extent& range, int32 list, int32 level)
{
	list_format levels[B_LIST_LEVELS];
	if (!valid_range(document, ordered(range)) || level < 0
		|| level >= B_LIST_LEVELS
		|| (list != 0 && document->GetList(list, levels) != B_OK))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	fill_paragraphs(document, range, B_EDIT_LISTS, edit->fData,
		[&](BParagraph* paragraph, int32, int32) {
			paragraph_attributes a = paragraph->Attributes();
			a.list = list;
			a.list_level = level;
			paragraph->SetAttributes(a, B_PARAGRAPH_LIST);
		});
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertBlock(const BDocument* document,
	const document_extent& _range, const BBlock* block)
{
	document_extent range = ordered(_range);
	if (block == NULL || range.start.cell != 0
		|| (block->Kind() != B_TABLE_BLOCK && block->Kind() != B_IMAGE_BLOCK)
		|| !valid_range(document, range))
		return NULL;
	page_setup setup = document->SectionAt(range.start.section)->PageSetup();
	BDocument fragment(setup, document->DefaultAttributes());
	if (fragment.InitCheck() != B_OK)
		return NULL;
	BSection* section = fragment.SectionAt(0);
	BBlock* copy = block->Clone();
	if (copy == NULL)
		return NULL;
	delete section->RemoveBlock(0);
	if (section->AddBlock(copy) != B_OK) {
		delete copy;
		return NULL;
	}
	BDocumentEdit* edit = ReplaceRange(document, _range, &fragment,
		B_EDIT_BLOCKS);
	if (edit == NULL)
		return NULL;
	// An empty line where the block went is not kept in front of it.
	Data* data = edit->fData;
	if (data->after.size() >= 3
		&& data->after[0]->Kind() == B_PARAGRAPH_BLOCK
		&& static_cast<BParagraph*>(data->after[0])->Length() == 0) {
		delete data->after[0];
		data->after.erase(data->after.begin());
		data->selectionAfter.start.block--;
		data->selectionAfter.end.block--;
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::ReplaceBlock(const BDocument* document,
	const document_location& position, const BBlock* block,
	const document_extent& before, const document_extent& after)
{
	if (document == NULL || position.cell != 0)
		return NULL;
	BFlow* flow = document->FlowAt(position);
	BBlock* old = flow != NULL ? flow->BlockAt(position.block) : NULL;
	if (old == NULL || old->Kind() == B_PARAGRAPH_BLOCK
		|| (block != NULL && block->Kind() != B_TABLE_BLOCK
			&& block->Kind() != B_IMAGE_BLOCK))
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	data->kind = B_EDIT_BLOCKS;
	set_place(data, position);
	data->selectionBefore = before;
	data->selectionAfter = after;
	BBlock* oldCopy = old->Clone();
	BBlock* newCopy = block != NULL ? block->Clone() : NULL;
	if (oldCopy == NULL || (block != NULL && newCopy == NULL)) {
		delete oldCopy;
		delete newCopy;
		delete edit;
		return NULL;
	}
	data->before.push_back(oldCopy);
	if (newCopy != NULL)
		data->after.push_back(newCopy);
	return edit;
}


document_edit_kind
BDocumentEdit::Kind() const
{
	return fData->kind;
}


template<typename EditData>
static status_t
swap_blocks(BDocument* document, const EditData* data, int32 first,
	const std::vector<BBlock*>& remove, const std::vector<BBlock*>& add)
{
	if (remove.empty() && add.empty())
		return B_OK;
	BFlow* flow = place_flow(document, data);
	if (flow == NULL || first + (int32)remove.size() > flow->CountBlocks())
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
		delete flow->RemoveBlock(first);
	for (size_t i = 0; i < copies.size(); i++)
		flow->AddBlock(copies[i], first + (int32)i);
	return B_OK;
}


status_t
BDocumentEdit::Do(BDocument* document) const
{
	if (fData == NULL || document == NULL)
		return B_BAD_VALUE;
	if (!fData->parts.empty()) {
		for (size_t i = 0; i < fData->parts.size(); i++) {
			status_t status = fData->parts[i]->Do(document);
			if (status != B_OK) {
				while (i-- > 0)
					fData->parts[i]->Undo(document);
				return status;
			}
		}
		return B_OK;
	}
	if (fData->page) {
		BSection* section = document->SectionAt(fData->section);
		if (section == NULL)
			return B_BAD_VALUE;
		section->SetPageSetup(fData->pageAfter);
		return B_OK;
	}
	if (fData->shared)
		document->_SetShared(&fData->sharedAfter);
	status_t status = swap_blocks(document, fData, fData->first,
		fData->before, fData->after);
	if (status == B_OK && fData->restyle)
		document->_ApplyAllStyles();
	return status;
}


status_t
BDocumentEdit::Undo(BDocument* document) const
{
	if (fData == NULL || document == NULL)
		return B_BAD_VALUE;
	if (!fData->parts.empty()) {
		for (size_t i = fData->parts.size(); i-- > 0;) {
			status_t status = fData->parts[i]->Undo(document);
			if (status != B_OK)
				return status;
		}
		return B_OK;
	}
	if (fData->page) {
		BSection* section = document->SectionAt(fData->section);
		if (section == NULL)
			return B_BAD_VALUE;
		section->SetPageSetup(fData->pageBefore);
		return B_OK;
	}
	status_t status = swap_blocks(document, fData, fData->first,
		fData->after, fData->before);
	if (fData->shared)
		document->_SetShared(&fData->sharedBefore);
	if (status == B_OK && fData->restyle)
		document->_ApplyAllStyles();
	return status;
}


bool
BDocumentEdit::Merge(const BDocumentEdit* next)
{
	if (fData == NULL || next == NULL || next->fData == NULL
		|| !fData->parts.empty() || !next->fData->parts.empty())
		return false;
	const Data* other = next->fData;
	if (fData->kind != B_EDIT_TYPING || other->kind != B_EDIT_TYPING
		|| fData->section != other->section || fData->flow != other->flow
		|| fData->table != other->table || fData->cell != other->cell
		|| fData->first != other->first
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
	fData->rangeBefore = range_of(fData->selectionBefore);
	return fData->rangeBefore;
}


const document_range&
BDocumentEdit::SelectionAfter() const
{
	fData->rangeAfter = range_of(fData->selectionAfter);
	return fData->rangeAfter;
}


const document_extent&
BDocumentEdit::ExtentBefore() const
{
	return fData->selectionBefore;
}


const document_extent&
BDocumentEdit::ExtentAfter() const
{
	return fData->selectionAfter;
}


/*static*/ BDocumentEdit*
BDocumentEdit::ReplaceRange(const BDocument* document,
	const document_range& range, const BDocument* fragment,
	document_edit_kind kind)
{
	return ReplaceRange(document, extent_of(range), fragment, kind);
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertText(const BDocument* document,
	const document_range& range, const char* text,
	const character_attributes& attributes, document_edit_kind kind)
{
	return InsertText(document, extent_of(range), text, attributes, kind);
}


/*static*/ BDocumentEdit*
BDocumentEdit::DeleteRange(const BDocument* document,
	const document_range& range)
{
	return DeleteRange(document, extent_of(range));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetCharacterAttributes(const BDocument* document,
	const document_range& range, const character_attributes& attributes,
	uint32 mask)
{
	return SetCharacterAttributes(document, extent_of(range), attributes,
		mask);
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetParagraphAttributes(const BDocument* document,
	const document_range& range, const paragraph_attributes& attributes,
	uint32 mask)
{
	return SetParagraphAttributes(document, extent_of(range), attributes,
		mask);
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetTabStops(const BDocument* document,
	const document_range& range, const tab_stop* stops, int32 count)
{
	return SetTabStops(document, extent_of(range), stops, count);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Join(BDocumentEdit* first, BDocumentEdit* second)
{
	if (first == NULL || second == NULL || first->fData == NULL
		|| second->fData == NULL) {
		delete first;
		delete second;
		return NULL;
	}
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		delete first;
		delete second;
		return NULL;
	}
	edit->fData->kind = second->fData->kind;
	edit->fData->section = first->fData->section;
	edit->fData->selectionBefore = first->fData->selectionBefore;
	edit->fData->selectionAfter = second->fData->selectionAfter;
	edit->fData->parts.push_back(first);
	edit->fData->parts.push_back(second);
	return edit;
}


}	// namespace BDocumentKit
