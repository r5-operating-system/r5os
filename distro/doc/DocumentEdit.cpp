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


//! A block that is inserted and replaced whole: a table, an image, a table
//! of contents, a shape or a chart.
static bool
is_object_block(const BBlock* block)
{
	switch (block->Kind()) {
		case B_TABLE_BLOCK:
		case B_IMAGE_BLOCK:
		case B_CONTENTS_BLOCK:
		case B_SHAPE_BLOCK:
		case B_CHART_BLOCK:
			return true;
		default:
			return false;
	}
}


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
	int32					note;		// of B_NOTE_FLOW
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
	// Format version 3: whole sections, from `section` on.
	bool					sections;
	std::vector<BSection*>	sectionsBefore;
	std::vector<BSection*>	sectionsAfter;

	Data()
		:
		kind(B_EDIT_INSERT),
		section(0),
		flow(B_BODY_FLOW),
		table(-1),
		cell(0),
		note(0),
		first(0),
		page(false),
		shared(false),
		restyle(false),
		sections(false)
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
		for (size_t i = 0; i < sectionsBefore.size(); i++)
			delete sectionsBefore[i];
		for (size_t i = 0; i < sectionsAfter.size(); i++)
			delete sectionsAfter[i];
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
	data->note = where.flow == B_NOTE_FLOW ? where.note : 0;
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
	where.note = data->note;
	return document->FlowAt(where);
}


//! The range is in one flow of one section, or in one cell of a table, and
//! starts and ends in paragraphs.
static bool
valid_range(const BDocument* document, const document_extent& range)
{
	if (document == NULL || range.start.section != range.end.section
		|| range.start.flow != range.end.flow
		|| range.start.note != range.end.note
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


/*!	What a paste brings that the document does not have yet: links,
	bookmarks and notes go into a copy of the document, which the edit then
	takes as its new shared state.
*/
struct PasteMap {
	const BDocument*		document;
	const BDocument*		fragment;
	BDocument*				changed;
	std::vector<std::pair<int32, int32> > bookmarks;
	std::vector<std::pair<int32, int32> > notes;

	PasteMap(const BDocument* document, const BDocument* fragment)
		:
		document(document),
		fragment(fragment),
		changed(NULL)
	{
	}

	~PasteMap()
	{
		delete changed;
	}

	const BDocument* Current() const
	{
		return changed != NULL ? changed : document;
	}

	BDocument* Changed()
	{
		if (changed == NULL)
			changed = new(std::nothrow) BDocument(*document);
		return changed;
	}

	static int32 Find(const std::vector<std::pair<int32, int32> >& map,
		int32 id)
	{
		for (size_t i = 0; i < map.size(); i++) {
			if (map[i].first == id)
				return map[i].second;
		}
		return 0;
	}

	int32 Link(int32 id)
	{
		if (id == 0)
			return 0;
		const char* url = fragment->LinkAt(id);
		if (url == NULL)
			return Current()->LinkAt(id) != NULL ? id : 0;
		int32 own = Current()->FindLink(url);
		if (own == 0 && Changed() != NULL)
			own = changed->AddLink(url);
		return own;
	}

	//! A bookmark of the fragment as one of the document: the same one
	//! when the name is the same, else a new one; 0 when the document has
	//! another bookmark of that name.
	int32 Bookmark(int32 id, bool place)
	{
		int32 mapped = Find(bookmarks, id);
		if (mapped != 0)
			return mapped;
		const char* name = fragment->BookmarkName(id);
		if (name == NULL)
			return Current()->BookmarkName(id) != NULL ? id : 0;
		int32 own = Current()->FindBookmark(name);
		if (own == id || (own != 0 && !place))
			return own;
		if (own != 0)
			return 0;
		if (Changed() == NULL)
			return 0;
		own = changed->AddBookmark(name);
		bookmarks.push_back(std::make_pair(id, own));
		return own;
	}

	//! A note of the fragment: the same note when the document has it with
	//! the same text, else a new note with the fragment's text.
	int32 Note(int32 id)
	{
		int32 mapped = Find(notes, id);
		if (mapped != 0)
			return mapped;
		BFlow* theirs = fragment->NoteAt(id);
		BFlow* own = Current()->NoteAt(id);
		if (theirs == NULL)
			return own != NULL ? id : 0;
		if (own != NULL && same_text(theirs, own))
			return id;
		if (Changed() == NULL)
			return 0;
		int32 added = changed->AddNote(fragment->NoteKind(id));
		BFlow* flow = changed->NoteAt(added);
		if (flow == NULL)
			return 0;
		*flow = *theirs;
		notes.push_back(std::make_pair(id, added));
		return added;
	}

	static bool same_text(const BFlow* a, const BFlow* b)
	{
		if (a->CountBlocks() != b->CountBlocks())
			return false;
		for (int32 i = 0; i < a->CountBlocks(); i++) {
			BBlock* x = a->BlockAt(i);
			BBlock* y = b->BlockAt(i);
			if (x->Kind() != y->Kind())
				return false;
			if (x->Kind() == B_PARAGRAPH_BLOCK
				&& strcmp(static_cast<BParagraph*>(x)->Text(),
					static_cast<BParagraph*>(y)->Text()) != 0)
				return false;
		}
		return true;
	}
};


//! Links, bookmarks, cross-references and notes of a pasted paragraph as
//! those of the document; a field that cannot be kept goes.
static void
map_references(PasteMap& map, BParagraph* paragraph)
{
	for (int32 i = paragraph->CountRuns() - 1; i >= 0; i--) {
		int32 offset = 0;
		for (int32 j = 0; j < i; j++)
			offset += paragraph->RunAt(j)->Length();
		const BTextRun* run = paragraph->RunAt(i);
		character_attributes c = run->Attributes();
		int32 length = run->Length();
		if (length <= 0)
			continue;
		character_attributes mapped = c;
		mapped.link = map.Link(c.link);
		bool drop = false;
		switch (c.field) {
			case B_FIELD_BOOKMARK:
				mapped.field_target = map.Bookmark(c.field_target, true);
				drop = mapped.field_target == 0;
				break;
			case B_FIELD_REFERENCE:
				mapped.field_target = map.Bookmark(c.field_target, false);
				break;
			case B_FIELD_NOTE:
				mapped.field_target = map.Note(c.field_target);
				drop = mapped.field_target == 0;
				break;
		}
		if (drop)
			paragraph->DeleteText(offset, length);
		else if (mapped != c) {
			paragraph->SetCharacterAttributes(offset, length, mapped,
				B_CHARACTER_FIELD | B_CHARACTER_LINK);
		}
	}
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


//! A body caret in a paragraph, or on an object block (a table, a picture).
static bool
body_block_at(const BDocument* document, const document_location& where,
	BBlock** block)
{
	if (document == NULL || where.flow != B_BODY_FLOW || where.cell != 0
		|| where.section < 0 || where.section >= document->CountSections())
		return false;
	BSection* section = document->SectionAt(where.section);
	BFlow* flow = section != NULL ? section->Flow(B_BODY_FLOW) : NULL;
	BBlock* found = flow != NULL ? flow->BlockAt(where.block) : NULL;
	if (found == NULL)
		return false;
	if (found->Kind() == B_PARAGRAPH_BLOCK) {
		BParagraph* paragraph = static_cast<BParagraph*>(found);
		if (where.offset < 0 || where.offset > paragraph->Length())
			return false;
	} else if (!is_object_block(found) || where.offset != 0)
		return false;
	if (block != NULL)
		*block = found;
	return true;
}


//! The body selection runs from one section into a later one.
static bool
body_across_sections(const BDocument* document, const document_extent& range)
{
	if (document == NULL || range.start.flow != B_BODY_FLOW
		|| range.end.flow != B_BODY_FLOW || range.start.cell != 0
		|| range.end.cell != 0 || range.start.section >= range.end.section)
		return false;
	return body_block_at(document, range.start, NULL)
		&& body_block_at(document, range.end, NULL);
}


//! One edit per body section, joined into one undo step. `make` is called
//! with a range that stays inside one section.
template<typename Make>
BDocumentEdit*
BDocumentEdit::_JoinBodySections(const BDocument* document,
	const document_extent& span, const document_extent& original, Make make)
{
	BDocumentEdit* joined = NULL;
	for (int32 s = span.start.section; s <= span.end.section; s++) {
		BFlow* flow = document->FlowAt(s, B_BODY_FLOW);
		if (flow == NULL) {
			delete joined;
			return NULL;
		}
		int32 first = -1;
		int32 last = -1;
		for (int32 b = 0; b < flow->CountBlocks(); b++) {
			if (flow->BlockAt(b)->Kind() != B_PARAGRAPH_BLOCK)
				continue;
			if (first < 0)
				first = b;
			last = b;
		}
		if (first < 0)
			continue;
		document_extent part = {};
		part.start.section = part.end.section = s;
		part.start.flow = part.end.flow = B_BODY_FLOW;
		part.start.block = s == span.start.section ? span.start.block : first;
		part.start.offset = s == span.start.section ? span.start.offset : 0;
		part.end.block = s == span.end.section ? span.end.block : last;
		if (s == span.end.section)
			part.end.offset = span.end.offset;
		else {
			part.end.offset = static_cast<BParagraph*>(
				flow->BlockAt(last))->Length();
		}
		if (document->ParagraphAt(part.start) == NULL) {
			int32 b = part.start.block;
			while (b <= last
				&& flow->BlockAt(b)->Kind() != B_PARAGRAPH_BLOCK)
				b++;
			if (b > last)
				continue;
			part.start.block = b;
			part.start.offset = 0;
		}
		if (document->ParagraphAt(part.end) == NULL) {
			int32 b = part.end.block;
			while (b >= part.start.block
				&& flow->BlockAt(b)->Kind() != B_PARAGRAPH_BLOCK)
				b--;
			if (b < part.start.block)
				continue;
			part.end.block = b;
			part.end.offset = static_cast<BParagraph*>(
				flow->BlockAt(b))->Length();
		}
		if (!valid_range(document, part))
			continue;
		BDocumentEdit* one = make(part);
		if (one == NULL) {
			delete joined;
			return NULL;
		}
		joined = joined == NULL ? one : BDocumentEdit::Join(joined, one);
		if (joined == NULL)
			return NULL;
	}
	if (joined != NULL && joined->fData != NULL) {
		joined->fData->selectionBefore = original;
		joined->fData->selectionAfter = original;
	}
	return joined;
}


//! One undo step: the sections from the start through the end become the
//! first of them, with the text of the range replaced by `fragment`.
/*static*/ BDocumentEdit*
BDocumentEdit::_ReplaceAcrossSections(const BDocument* document,
	const document_extent& range, const BDocument* fragment,
	document_edit_kind kind)
{
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	data->kind = kind;
	data->sections = true;
	data->section = range.start.section;
	data->selectionBefore = range;

	BSection* joined = NULL;
	for (int32 s = range.start.section; s <= range.end.section; s++) {
		BSection* copy = new(std::nothrow) BSection(
			*document->SectionAt(s));
		if (copy == NULL) {
			delete joined;
			delete edit;
			return NULL;
		}
		data->sectionsBefore.push_back(copy);
		if (s == range.start.section)
			joined = new(std::nothrow) BSection(*copy);
	}
	if (joined == NULL) {
		delete edit;
		return NULL;
	}

	BFlow* body = joined->Flow(B_BODY_FLOW);
	BBlock* startBlock = body->BlockAt(range.start.block);
	bool startParagraph = startBlock != NULL
		&& startBlock->Kind() == B_PARAGRAPH_BLOCK;
	int32 dropFrom = startParagraph ? range.start.block + 1
		: range.start.block;
	for (int32 i = body->CountBlocks() - 1; i >= dropFrom; i--)
		delete body->RemoveBlock(i);
	BParagraph* head = NULL;
	if (startParagraph) {
		head = static_cast<BParagraph*>(body->BlockAt(range.start.block));
		if (head == NULL) {
			delete joined;
			delete edit;
			return NULL;
		}
		head->DeleteText(range.start.offset,
			head->Length() - range.start.offset);
	}

	BFlow* endBody = document->SectionAt(range.end.section)->Flow(B_BODY_FLOW);
	BBlock* endBlock = endBody->BlockAt(range.end.block);
	BParagraph* tail = NULL;
	if (endBlock != NULL && endBlock->Kind() == B_PARAGRAPH_BLOCK) {
		tail = static_cast<BParagraph*>(endBlock->Clone());
		if (tail == NULL) {
			delete joined;
			delete edit;
			return NULL;
		}
		tail->DeleteText(0, range.end.offset);
	}

	std::vector<BBlock*> pieces;
	PasteMap references(document, fragment);
	for (int32 fs = 0; fragment != NULL && fs < fragment->CountSections();
			fs++) {
		BSection* from = fragment->SectionAt(fs);
		for (int32 fb = 0; fb < from->CountBlocks(); fb++) {
			BBlock* block = from->BlockAt(fb);
			if (block->Kind() != B_PARAGRAPH_BLOCK && !is_object_block(block))
				continue;
			BBlock* copy = block->Clone();
			if (copy == NULL)
				continue;
			if (fragment != document && copy->Kind() == B_PARAGRAPH_BLOCK) {
				map_paragraph(document, fragment,
					static_cast<BParagraph*>(copy));
				map_references(references, static_cast<BParagraph*>(copy));
			}
			if (fragment != document && count_block_flows(copy) > 0) {
				for (int32 c = 0; c < count_block_flows(copy); c++) {
					BFlow* cell = block_flow_at(copy, c);
					if (cell == NULL)
						continue;
					for (int32 b = 0; b < cell->CountBlocks(); b++) {
						if (cell->BlockAt(b)->Kind() == B_PARAGRAPH_BLOCK) {
							map_paragraph(document, fragment,
								static_cast<BParagraph*>(
									cell->BlockAt(b)));
							map_references(references,
								static_cast<BParagraph*>(
									cell->BlockAt(b)));
						}
					}
				}
			}
			pieces.push_back(copy);
		}
	}

	BParagraph* open = head;
	for (size_t i = 0; i < pieces.size(); i++) {
		BBlock* piece = pieces[i];
		pieces[i] = NULL;
		if (piece->Kind() != B_PARAGRAPH_BLOCK) {
			body->AddBlock(piece);
			open = NULL;
			continue;
		}
		BParagraph* paragraph = static_cast<BParagraph*>(piece);
		if (head != NULL && open == head && i == 0) {
			head->Append(*paragraph);
			delete paragraph;
			continue;
		}
		body->AddBlock(paragraph);
		open = paragraph;
	}
	int32 caretOffset = 0;
	int32 caretBlock = range.start.block;
	if (open != NULL) {
		caretOffset = open->Length();
		for (int32 b = 0; b < body->CountBlocks(); b++) {
			if (body->BlockAt(b) == open)
				caretBlock = b;
		}
		if (tail != NULL) {
			open->Append(*tail);
			delete tail;
		}
	} else if (tail != NULL) {
		caretBlock = body->CountBlocks();
		if (body->AddBlock(tail) != B_OK) {
			delete tail;
			delete joined;
			delete edit;
			return NULL;
		}
	}
	for (int32 b = range.end.block + 1; b < endBody->CountBlocks(); b++) {
		BBlock* copy = endBody->BlockAt(b)->Clone();
		if (copy == NULL || body->AddBlock(copy) != B_OK) {
			delete copy;
			delete joined;
			delete edit;
			return NULL;
		}
	}
	if (body->CountBlocks() == 0) {
		BParagraph* empty = new(std::nothrow) BParagraph(
			document->DefaultAttributes());
		if (empty == NULL || body->AddBlock(empty) != B_OK) {
			delete empty;
			delete joined;
			delete edit;
			return NULL;
		}
		caretOffset = 0;
	}

	data->sectionsAfter.push_back(joined);
	data->selectionAfter = caret(range.start.section, B_BODY_FLOW,
		caretBlock, caretOffset);

	if (references.changed != NULL) {
		BDocumentEdit* shared = _SharedEdit(document, references.changed,
			range);
		if (shared == NULL) {
			delete edit;
			return NULL;
		}
		return Join(shared, edit);
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::ReplaceRange(const BDocument* document,
	const document_extent& _range, const BDocument* fragment,
	document_edit_kind kind)
{
	document_extent range = ordered(_range);
	if (!valid_range(document, range)) {
		if (body_across_sections(document, range))
			return _ReplaceAcrossSections(document, range, fragment, kind);
		BBlock* startBlock = NULL;
		BBlock* endBlock = NULL;
		if (range.start.section != range.end.section
			|| range.start.flow != B_BODY_FLOW
			|| !body_block_at(document, range.start, &startBlock)
			|| !body_block_at(document, range.end, &endBlock)
			|| (startBlock->Kind() == B_PARAGRAPH_BLOCK
				&& endBlock->Kind() == B_PARAGRAPH_BLOCK))
			return NULL;
	}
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

	BBlock* startBlock = flow->BlockAt(range.start.block);
	BBlock* endBlock = flow->BlockAt(range.end.block);
	BParagraph* head = NULL;
	if (startBlock != NULL && startBlock->Kind() == B_PARAGRAPH_BLOCK) {
		head = static_cast<BParagraph*>(startBlock->Clone());
		if (head == NULL) {
			delete edit;
			return NULL;
		}
		head->DeleteText(range.start.offset,
			head->Length() - range.start.offset);
	}
	BParagraph* tail = NULL;
	if (endBlock != NULL && endBlock->Kind() == B_PARAGRAPH_BLOCK) {
		tail = static_cast<BParagraph*>(endBlock->Clone());
		if (tail == NULL) {
			delete head;
			delete edit;
			return NULL;
		}
		tail->DeleteText(0, range.end.offset);
	}

	// The blocks of the fragment, in order, the paragraphs with the styles
	// and lists of this document. Tables and images go in whole, but not
	// into a table cell.
	std::vector<BBlock*> pieces;
	PasteMap references(document, fragment);
	for (int32 fs = 0; fragment != NULL && fs < fragment->CountSections();
			fs++) {
		BSection* from = fragment->SectionAt(fs);
		for (int32 fb = 0; fb < from->CountBlocks(); fb++) {
			BBlock* block = from->BlockAt(fb);
			if (block->Kind() != B_PARAGRAPH_BLOCK
				&& (range.start.cell != 0 || !is_object_block(block)))
				continue;
			BBlock* copy = block->Clone();
			if (copy == NULL)
				continue;
			if (fragment != document && copy->Kind() == B_PARAGRAPH_BLOCK) {
				map_paragraph(document, fragment,
					static_cast<BParagraph*>(copy));
				map_references(references, static_cast<BParagraph*>(copy));
			}
			if (fragment != document && count_block_flows(copy) > 0) {
				for (int32 c = 0; c < count_block_flows(copy); c++) {
					BFlow* cell = block_flow_at(copy, c);
					if (cell == NULL)
						continue;
					for (int32 b = 0; b < cell->CountBlocks(); b++) {
						if (cell->BlockAt(b)->Kind() == B_PARAGRAPH_BLOCK) {
							map_paragraph(document, fragment,
								static_cast<BParagraph*>(cell->BlockAt(b)));
							map_references(references,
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
		if (head != NULL && open == head && i == 0) {
			head->Append(*paragraph);
			delete paragraph;
			continue;
		}
		if (open != NULL)
			data->after.push_back(open);
		open = paragraph;
	}
	int32 caretOffset = 0;
	if (open == NULL && tail == NULL) {
		if (data->after.empty()) {
			open = new(std::nothrow) BParagraph(
				document->DefaultAttributes());
			if (open == NULL) {
				delete edit;
				return NULL;
			}
		}
	} else if (open == NULL)
		open = tail;
	else {
		caretOffset = open->Length();
		if (tail != NULL) {
			open->Append(*tail);
			delete tail;
		}
	}
	if (open != NULL)
		data->after.push_back(open);
	int32 caretBlock = firstBlock + (int32)data->after.size() - 1;
	if (caretBlock < 0)
		caretBlock = 0;
	data->selectionAfter = caret_in(range.start, caretBlock, caretOffset);
	if (references.changed != NULL) {
		// The paste brought links, bookmarks or notes.
		if (document->_ArchiveShared(&data->sharedBefore) != B_OK
			|| references.changed->_ArchiveShared(&data->sharedAfter)
				!= B_OK) {
			delete edit;
			return NULL;
		}
		data->shared = true;
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertText(const BDocument* document,
	const document_extent& _range, const char* text,
	const character_attributes& attributes, document_edit_kind kind)
{
	document_extent range = ordered(_range);
	if (text == NULL || (!valid_range(document, range)
			&& !body_across_sections(document, range)))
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
	int32 sectionIndex = range.start.flow == B_NOTE_FLOW
		? 0 : range.start.section;
	BSection* pageSection = document->SectionAt(sectionIndex);
	if (pageSection == NULL)
		return NULL;
	page_setup setup = pageSection->PageSetup();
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
	document_extent span = ordered(range);
	if (!valid_range(document, span)) {
		if (!body_across_sections(document, span))
			return NULL;
		return _JoinBodySections(document, span, range,
			[&](const document_extent& part) {
				return SetCharacterAttributes(document, part, attributes,
					mask);
			});
	}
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
	document_extent span = ordered(range);
	if (!valid_range(document, span)) {
		if (!body_across_sections(document, span))
			return NULL;
		return _JoinBodySections(document, span, range,
			[&](const document_extent& part) {
				return SetParagraphAttributes(document, part, attributes,
					mask);
			});
	}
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
	document_extent span = ordered(range);
	if (!valid_range(document, span)) {
		if (!body_across_sections(document, span))
			return NULL;
		return _JoinBodySections(document, span, range,
			[&](const document_extent& part) {
				return SetTabStops(document, part, stops, count);
			});
	}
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
	if (style != 0 && (document == NULL || document->FindStyle(style) == NULL
		|| document->FindStyle(style)->Kind() != B_PARAGRAPH_STYLE_KIND))
		return NULL;
	document_extent span = ordered(range);
	if (!valid_range(document, span)) {
		if (!body_across_sections(document, span))
			return NULL;
		return _JoinBodySections(document, span, range,
			[&](const document_extent& part) {
				return SetParagraphStyle(document, part, style);
			});
	}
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
	if (style != 0 && (document == NULL || document->FindStyle(style) == NULL
		|| document->FindStyle(style)->Kind() != B_CHARACTER_STYLE_KIND))
		return NULL;
	document_extent span = ordered(range);
	if (!valid_range(document, span)) {
		if (!body_across_sections(document, span))
			return NULL;
		return _JoinBodySections(document, span, range,
			[&](const document_extent& part) {
				return SetCharacterStyle(document, part, style);
			});
	}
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
	document_extent span = ordered(range);
	if (!valid_range(document, span)) {
		if (!body_across_sections(document, span))
			return NULL;
		if (levels == NULL) {
			return _JoinBodySections(document, span, range,
				[&](const document_extent& part) {
					return StartList(document, part, NULL, 0);
				});
		}
		BDocument changed(*document);
		int32 list = changed.AddList(levels, count);
		if (list == 0)
			return NULL;
		BDocumentEdit* shared = _SharedEdit(document, &changed, range);
		if (shared == NULL)
			return NULL;
		BDocumentEdit* text = _JoinBodySections(&changed, span, range,
			[&](const document_extent& part) {
				return SetList(&changed, part, list, 0);
			});
		if (text == NULL) {
			delete shared;
			return NULL;
		}
		BDocumentEdit* joined = Join(shared, text);
		if (joined != NULL && joined->fData != NULL) {
			joined->fData->selectionBefore = range;
			joined->fData->selectionAfter = range;
		}
		return joined;
	}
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
	if (level < 0 || level >= B_LIST_LEVELS
		|| (list != 0 && (document == NULL
			|| document->GetList(list, levels) != B_OK)))
		return NULL;
	document_extent span = ordered(range);
	if (!valid_range(document, span)) {
		if (!body_across_sections(document, span))
			return NULL;
		return _JoinBodySections(document, span, range,
			[&](const document_extent& part) {
				return SetList(document, part, list, level);
			});
	}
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
		|| !is_object_block(block) || !valid_range(document, range))
		return NULL;
	int32 sectionIndex = range.start.flow == B_NOTE_FLOW
		? 0 : range.start.section;
	BSection* pageSection = document->SectionAt(sectionIndex);
	if (pageSection == NULL)
		return NULL;
	page_setup setup = pageSection->PageSetup();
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
BDocumentEdit::InsertObject(const BDocument* document,
	const document_location& position, const BBlock* block)
{
	if (document == NULL || block == NULL || position.cell != 0
		|| position.flow == B_NOTE_FLOW || !is_object_block(block))
		return NULL;
	BFlow* flow = document->FlowAt(position.section, position.flow);
	if (flow == NULL || position.block < 0
		|| position.block > flow->CountBlocks())
		return NULL;
	BBlock* copy = block->Clone();
	if (copy == NULL)
		return NULL;
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete copy;
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	data->kind = B_EDIT_BLOCKS;
	set_place(data, position);
	data->first = position.block;
	data->selectionBefore.start = data->selectionBefore.end = position;
	data->selectionBefore.start.offset = data->selectionBefore.end.offset = 0;
	data->selectionAfter = data->selectionBefore;
	data->after.push_back(copy);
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
		|| (block != NULL && !is_object_block(block)))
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


//! Sections `remove` at `first` give way to copies of `add`.
static status_t
swap_sections(BDocument* document, int32 first,
	const std::vector<BSection*>& remove, const std::vector<BSection*>& add)
{
	if (first < 0 || first + (int32)remove.size() > document->CountSections())
		return B_BAD_VALUE;
	std::vector<BSection*> copies;
	for (size_t i = 0; i < add.size(); i++) {
		BSection* copy = new(std::nothrow) BSection(*add[i]);
		if (copy == NULL) {
			for (size_t j = 0; j < copies.size(); j++)
				delete copies[j];
			return B_NO_MEMORY;
		}
		copies.push_back(copy);
	}
	for (size_t i = 0; i < remove.size(); i++)
		delete document->RemoveSection(first);
	for (size_t i = 0; i < copies.size(); i++)
		document->AddSection(copies[i], first + (int32)i);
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
	if (fData->sections) {
		return swap_sections(document, fData->section, fData->sectionsBefore,
			fData->sectionsAfter);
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
	if (fData->sections) {
		return swap_sections(document, fData->section, fData->sectionsAfter,
			fData->sectionsBefore);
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
		|| fData->note != other->note || fData->shared || other->shared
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


/*static*/ BDocumentEdit*
BDocumentEdit::_SharedEdit(const BDocument* document,
	const BDocument* changed, const document_extent& selection)
{
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	if (document->_ArchiveShared(&data->sharedBefore) != B_OK
		|| changed->_ArchiveShared(&data->sharedAfter) != B_OK) {
		delete edit;
		return NULL;
	}
	data->kind = B_EDIT_REFERENCES;
	data->shared = true;
	data->selectionBefore = data->selectionAfter = selection;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertSection(const BDocument* document,
	const document_location& position)
{
	if (document == NULL || position.flow != B_BODY_FLOW
		|| position.cell != 0)
		return NULL;
	BParagraph* paragraph = document->ParagraphAt(position);
	if (paragraph == NULL || position.offset < 0
		|| position.offset > paragraph->Length())
		return NULL;
	BSection* section = document->SectionAt(position.section);
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	BSection* old = new(std::nothrow) BSection(*section);
	BSection* head = new(std::nothrow) BSection(*section);
	BSection* tail = new(std::nothrow) BSection(*section);
	if (old == NULL || head == NULL || tail == NULL) {
		delete old;
		delete head;
		delete tail;
		delete edit;
		return NULL;
	}
	data->sectionsBefore.push_back(old);
	data->sectionsAfter.push_back(head);
	data->sectionsAfter.push_back(tail);

	// The head ends with the text before the break, the tail starts with
	// the text after it.
	BFlow* headBody = head->Flow(B_BODY_FLOW);
	for (int32 i = headBody->CountBlocks() - 1; i > position.block; i--)
		delete headBody->RemoveBlock(i);
	BParagraph* end = static_cast<BParagraph*>(
		headBody->BlockAt(position.block));
	end->DeleteText(position.offset, end->Length() - position.offset);
	BFlow* tailBody = tail->Flow(B_BODY_FLOW);
	for (int32 i = 0; i < position.block; i++)
		delete tailBody->RemoveBlock(0);
	BParagraph* start = static_cast<BParagraph*>(tailBody->BlockAt(0));
	start->DeleteText(0, position.offset);
	paragraph_attributes a = start->Attributes();
	a.flags &= ~(B_PAGE_BREAK_BEFORE | B_COLUMN_BREAK_BEFORE);
	start->SetAttributes(a, B_PARAGRAPH_FLAGS);
	// Page numbers go on from the section before.
	page_setup setup = tail->PageSetup();
	setup.first_page_number = 0;
	tail->SetPageSetup(setup);

	data->kind = B_EDIT_SECTIONS;
	data->sections = true;
	data->section = position.section;
	data->selectionBefore.start = data->selectionBefore.end = position;
	data->selectionAfter = caret(position.section + 1, B_BODY_FLOW, 0, 0);
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::RemoveSection(const BDocument* document, int32 index)
{
	if (document == NULL || index < 1 || index >= document->CountSections())
		return NULL;
	BSection* previous = document->SectionAt(index - 1);
	BSection* section = document->SectionAt(index);
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	BSection* oldPrevious = new(std::nothrow) BSection(*previous);
	BSection* oldSection = new(std::nothrow) BSection(*section);
	BSection* joined = new(std::nothrow) BSection(*previous);
	if (oldPrevious == NULL || oldSection == NULL || joined == NULL) {
		delete oldPrevious;
		delete oldSection;
		delete joined;
		delete edit;
		return NULL;
	}
	data->sectionsBefore.push_back(oldPrevious);
	data->sectionsBefore.push_back(oldSection);
	data->sectionsAfter.push_back(joined);
	BFlow* body = joined->Flow(B_BODY_FLOW);
	int32 count = body->CountBlocks();
	BFlow* from = section->Flow(B_BODY_FLOW);
	for (int32 b = 0; b < from->CountBlocks(); b++) {
		BBlock* copy = from->BlockAt(b)->Clone();
		if (copy == NULL || body->AddBlock(copy) != B_OK) {
			delete copy;
			delete edit;
			return NULL;
		}
	}
	data->kind = B_EDIT_SECTIONS;
	data->sections = true;
	data->section = index - 1;
	data->selectionBefore = caret(index, B_BODY_FLOW, 0, 0);
	data->selectionAfter = caret(index - 1, B_BODY_FLOW, count, 0);
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertNote(const BDocument* document,
	const document_extent& range, note_kind kind,
	const character_attributes& attributes)
{
	if (!valid_range(document, ordered(range)) || range.start.flow
			== B_NOTE_FLOW)
		return NULL;
	BDocument changed(*document);
	int32 id = changed.AddNote(kind);
	if (id == 0)
		return NULL;
	character_attributes c = attributes;
	c.field = B_FIELD_NOTE;
	c.field_target = id;
	c.field_form = 0;
	c.link = 0;
	BDocumentEdit* edit = Join(_SharedEdit(document, &changed, range),
		InsertText(&changed, range, "\xEF\xBF\xBC", c, B_EDIT_INSERT));
	if (edit == NULL)
		return NULL;
	edit->fData->kind = B_EDIT_REFERENCES;
	document_extent inNote = {};
	inNote.start.flow = inNote.end.flow = B_NOTE_FLOW;
	inNote.start.note = inNote.end.note = id;
	edit->fData->selectionAfter = inNote;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetLink(const BDocument* document,
	const document_extent& range, const char* url)
{
	if (!valid_range(document, ordered(range)))
		return NULL;
	character_attributes c;
	default_character_attributes(&c);
	if (url == NULL || url[0] == '\0') {
		c.link = 0;
		return SetCharacterAttributes(document, range, c, B_CHARACTER_LINK);
	}
	c.link = document->FindLink(url);
	if (c.link != 0)
		return SetCharacterAttributes(document, range, c, B_CHARACTER_LINK);
	BDocument changed(*document);
	c.link = changed.AddLink(url);
	if (c.link == 0)
		return NULL;
	BDocumentEdit* edit = Join(_SharedEdit(document, &changed, range),
		SetCharacterAttributes(&changed, range, c, B_CHARACTER_LINK));
	if (edit != NULL)
		edit->fData->kind = B_EDIT_REFERENCES;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertBookmark(const BDocument* document,
	const document_extent& range, const char* name,
	const character_attributes& attributes)
{
	document_extent at = ordered(range);
	at.end = at.start;
	if (name == NULL || name[0] == '\0' || !valid_range(document, at))
		return NULL;
	character_attributes c = attributes;
	c.field = B_FIELD_BOOKMARK;
	c.field_form = 0;
	c.link = 0;
	document_location place;
	c.field_target = document->FindBookmark(name);
	BDocumentEdit* edit = NULL;
	if (c.field_target != 0) {
		// A name in use stays with its place; one whose place went is
		// used again.
		if (document->GetBookmarkLocation(c.field_target, &place) == B_OK)
			return NULL;
		edit = InsertText(document, at, "\xEF\xBF\xBC", c, B_EDIT_INSERT);
	} else {
		BDocument changed(*document);
		c.field_target = changed.AddBookmark(name);
		if (c.field_target == 0)
			return NULL;
		edit = Join(_SharedEdit(document, &changed, range),
			InsertText(&changed, at, "\xEF\xBF\xBC", c, B_EDIT_INSERT));
	}
	if (edit != NULL)
		edit->fData->kind = B_EDIT_REFERENCES;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetHyphenation(const BDocument* document, bool hyphenate,
	const document_extent& selection)
{
	if (document == NULL)
		return NULL;
	BDocument changed(*document);
	if (changed.InitCheck() != B_OK)
		return NULL;
	changed.SetHyphenation(hyphenate);
	return _SharedEdit(document, &changed, selection);
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetDocumentLanguage(const BDocument* document,
	const char* language, const document_extent& selection)
{
	if (document == NULL)
		return NULL;
	BDocument changed(*document);
	if (changed.InitCheck() != B_OK)
		return NULL;
	changed.SetLanguage(language);
	return _SharedEdit(document, &changed, selection);
}


}	// namespace BDocumentKit
