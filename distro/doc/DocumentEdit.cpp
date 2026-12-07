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
#include <document/Equation.h>
#include <document/Flow.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/Style.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <algorithm>
#include <memory>
#include <new>
#include <string.h>
#include <set>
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
	// Format version 7: the equation of a B_EDIT_EQUATION edit.
	int32					equation;
	// B31: why this edit could not be made (InitCheck()).
	status_t				status;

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
		sections(false),
		equation(0),
		status(B_OK)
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


/*!	The factories as they were before B31: NULL when an edit cannot be
	made. They call each other; the public calls wrap them and give an
	edit whose InitCheck() tells why instead of NULL.
*/
struct BDocumentEdit::Impl {
	static	BDocumentEdit*		ReplaceRange(const BDocument* document,
									const document_range& range,
									const BDocument* fragment,
									document_edit_kind kind = B_EDIT_INSERT);
	static	BDocumentEdit*		InsertText(const BDocument* document,
									const document_range& range,
									const char* text,
									const character_attributes& attributes,
									document_edit_kind kind = B_EDIT_TYPING);
	static	BDocumentEdit*		DeleteRange(const BDocument* document,
									const document_range& range);
	static	BDocumentEdit*		SetCharacterAttributes(
									const BDocument* document,
									const document_range& range,
									const character_attributes& attributes,
									uint32 mask);
	static	BDocumentEdit*		SetParagraphAttributes(
									const BDocument* document,
									const document_range& range,
									const paragraph_attributes& attributes,
									uint32 mask);
	static	BDocumentEdit*		SetTabStops(const BDocument* document,
									const document_range& range,
									const tab_stop* stops, int32 count);
	static	BDocumentEdit*		SetPageSetup(const BDocument* document,
									int32 section, const page_setup& setup);
	static	BDocumentEdit*		SetParagraphStyle(const BDocument* document,
									const document_extent& range,
									int32 style);
	static	BDocumentEdit*		SetCharacterStyle(const BDocument* document,
									const document_extent& range,
									int32 style);
	static	BDocumentEdit*		SetStyle(const BDocument* document,
									const BStyle& style,
									const document_extent& selection);
	static	BDocumentEdit*		RemoveStyle(const BDocument* document,
									int32 id,
									const document_extent& selection);
	static	BDocumentEdit*		StartList(const BDocument* document,
									const document_extent& range,
									const list_format* levels, int32 count);
	static	BDocumentEdit*		SetList(const BDocument* document,
									const document_extent& range,
									int32 list, int32 level);
	static	BDocumentEdit*		ReplaceRange(const BDocument* document,
									const document_extent& range,
									const BDocument* fragment,
									document_edit_kind kind = B_EDIT_INSERT);
	static	BDocumentEdit*		InsertText(const BDocument* document,
									const document_extent& range,
									const char* text,
									const character_attributes& attributes,
									document_edit_kind kind = B_EDIT_TYPING);
	static	BDocumentEdit*		DeleteRange(const BDocument* document,
									const document_extent& range);
	static	BDocumentEdit*		SetCharacterAttributes(
									const BDocument* document,
									const document_extent& range,
									const character_attributes& attributes,
									uint32 mask);
	static	BDocumentEdit*		SetParagraphAttributes(
									const BDocument* document,
									const document_extent& range,
									const paragraph_attributes& attributes,
									uint32 mask);
	static	BDocumentEdit*		SetTabStops(const BDocument* document,
									const document_extent& range,
									const tab_stop* stops, int32 count);
	static	BDocumentEdit*		Join(BDocumentEdit* first,
									BDocumentEdit* second);
	static	BDocumentEdit*		InsertBlock(const BDocument* document,
									const document_extent& range,
									const BBlock* block);
	static	BDocumentEdit*		ReplaceBlock(const BDocument* document,
									const document_location& position,
									const BBlock* block,
									const document_extent& before,
									const document_extent& after);
	static	BDocumentEdit*		InsertSection(const BDocument* document,
									const document_location& position);
	static	BDocumentEdit*		RemoveSection(const BDocument* document,
									int32 section);
	static	BDocumentEdit*		InsertNote(const BDocument* document,
									const document_extent& range,
									note_kind kind,
									const character_attributes& attributes);
	static	BDocumentEdit*		SetLink(const BDocument* document,
									const document_extent& range,
									const char* url);
	static	BDocumentEdit*		InsertBookmark(const BDocument* document,
									const document_extent& range,
									const char* name,
									const character_attributes& attributes);
	static	BDocumentEdit*		SetHyphenation(const BDocument* document,
									bool hyphenate,
									const document_extent& selection);
	static	BDocumentEdit*		SetDocumentLanguage(
									const BDocument* document,
									const char* language,
									const document_extent& selection);
	static	BDocumentEdit*		InsertObject(const BDocument* document,
									const document_location& position,
									const BBlock* block);
	static	BDocumentEdit*		SetTrackChanges(const BDocument* document,
									bool track,
									const document_extent& selection);
	static	BDocumentEdit*		TrackedInsertText(const BDocument* document,
									const document_extent& range,
									const char* text,
									const character_attributes& attributes,
									const char* author, time_t when,
									document_edit_kind kind = B_EDIT_TYPING);
	static	BDocumentEdit*		TrackedReplaceRange(
									const BDocument* document,
									const document_extent& range,
									const BDocument* fragment,
									const char* author, time_t when);
	static	BDocumentEdit*		TrackedDeleteRange(const BDocument* document,
									const document_extent& range,
									const char* author, time_t when,
									bool forward = false);
	static	BDocumentEdit*		TrackFormat(const BDocument* document,
									BDocumentEdit* edit, const char* author,
									time_t when);
	static	BDocumentEdit*		AcceptChanges(const BDocument* document,
									const document_extent& range);
	static	BDocumentEdit*		RejectChanges(const BDocument* document,
									const document_extent& range);
	static	BDocumentEdit*		AcceptAllChanges(const BDocument* document,
									const document_extent& selection);
	static	BDocumentEdit*		RejectAllChanges(const BDocument* document,
									const document_extent& selection);
	static	BDocumentEdit*		InsertComment(const BDocument* document,
									const document_extent& range,
									const char* author, time_t when,
									const char* text, int32* _id = NULL);
	static	BDocumentEdit*		ReplyToComment(const BDocument* document,
									int32 parent, const char* author,
									time_t when, const char* text,
									const document_extent& selection,
									int32* _id = NULL);
	static	BDocumentEdit*		SetCommentText(const BDocument* document,
									int32 id, const char* text,
									const document_extent& selection);
	static	BDocumentEdit*		SetCommentResolved(const BDocument* document,
									int32 id, bool resolved,
									const document_extent& selection);
	static	BDocumentEdit*		RemoveComment(const BDocument* document,
									int32 id,
									const document_extent& selection);
	static	BDocumentEdit*		InsertEquation(const BDocument* document,
									const document_extent& range,
									const BEquation& equation,
									const character_attributes& attributes,
									int32* _id = NULL);
	static	BDocumentEdit*		SetEquation(const BDocument* document,
									int32 id, const BEquation& equation,
									const document_extent& selection);
	static	BDocumentEdit*		_SharedEdit(const BDocument* document,
									const BDocument* changed,
									const document_extent& selection);
	static	BDocumentEdit*		_ReplaceAcrossSections(
									const BDocument* document,
									const document_extent& range,
									const BDocument* fragment,
									document_edit_kind kind);
	template<typename Make>
	static	BDocumentEdit*		_JoinBodySections(
									const BDocument* document,
									const document_extent& span,
									const document_extent& original,
									Make make);
	static	BDocumentEdit*		_FlowEdit(const BDocument* document,
									const BDocument* changed,
									const document_location& where,
									int32 first, int32 countBefore,
									int32 countAfter,
									const document_extent& selectionBefore,
									const document_extent& selectionAfter,
									document_edit_kind kind);
	static	BDocumentEdit*		_BlocksEdit(const BDocument* document,
									const BDocument* shared,
									const document_location& where,
									int32 first, int32 countBefore,
									BBlock* const* after, int32 countAfter,
									const document_extent& selectionBefore,
									const document_extent& selectionAfter,
									document_edit_kind kind);
	static	BDocumentEdit*		_InsertText(const BDocument* document,
									const document_extent& range,
									const char* text,
									const character_attributes& attributes,
									document_edit_kind kind,
									const BEquation* equation = NULL);
	static	BDocumentEdit*		_ReplaceRange(const BDocument* document,
									const document_extent& range,
									const BDocument* fragment,
									document_edit_kind kind,
									bool keepReview);
	static	BDocumentEdit*		_Review(const BDocument* document,
									const document_extent& range,
									bool accept, bool all);

	// An edit that only reports `status`; NULL without memory for it.
	static	BDocumentEdit*		Failed(status_t status);
	// `edit`, or an edit that reports why there is none.
	static	BDocumentEdit*		Result(BDocumentEdit* edit);
	static	void				Begin();
};


// Why the last factory of this thread returned NULL; B_BAD_VALUE when
// nothing set it.
static thread_local status_t sReason = B_OK;


static void
count_no_memory()
{
	sReason = B_NO_MEMORY;
}


/*!	Review 6.1: a public edit call returns NULL, with B_NO_MEMORY as the
	reason, when memory runs out; no exception leaves the library.
*/
template<typename Function>
static BDocumentEdit*
guarded(Function function)
{
	try {
		return function();
	} catch (const std::bad_alloc&) {
		count_no_memory();
		return NULL;
	}
}


}	// namespace BDocumentKit


// new(kCountedNoThrow) is new(std::nothrow) that remembers a failure as
// B_NO_MEMORY (B31). Allocation functions live in the global namespace.
namespace {
struct counted_nothrow_t {};
const counted_nothrow_t kCountedNoThrow = counted_nothrow_t();
}


void*
operator new(size_t size, const counted_nothrow_t&) noexcept
{
	void* memory = ::operator new(size, std::nothrow);
	if (memory == NULL)
		BDocumentKit::count_no_memory();
	return memory;
}


void
operator delete(void* memory, const counted_nothrow_t&) noexcept
{
	::operator delete(memory);
}


namespace BDocumentKit {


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
	std::vector<std::pair<int32, int32> > kept;
	std::vector<std::pair<int32, int32> > equations;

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
			changed = new(kCountedNoThrow) BDocument(*document);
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

	//! A kept piece of the fragment (format version 5): the same one when
	//! the document has it as it is, else a copy.
	int32 Kept(int32 id)
	{
		int32 mapped = Find(kept, id);
		if (mapped != 0)
			return mapped;
		BString theirs;
		uint32 theirFlags;
		if (fragment->GetKept(id, &theirs, &theirFlags) != B_OK)
			return Current()->GetKept(id, NULL, NULL) == B_OK ? id : 0;
		BString own;
		uint32 ownFlags;
		if (Current()->GetKept(id, &own, &ownFlags) == B_OK && own == theirs
			&& ownFlags == theirFlags && same_kept(fragment, Current(), id))
			return id;
		if (Changed() == NULL)
			return 0;
		int32 added = changed->CopyKept(*fragment, id);
		if (added != 0)
			kept.push_back(std::make_pair(id, added));
		return added;
	}

	//! An equation of the fragment (format version 7): always a copy, so
	//! that editing one leaves the other as it is.
	int32 Equation(int32 id)
	{
		int32 mapped = Find(equations, id);
		if (mapped != 0)
			return mapped;
		if (fragment->GetEquation(id, NULL) != B_OK || Changed() == NULL)
			return 0;
		int32 added = changed->CopyEquation(*fragment, id);
		if (added != 0)
			equations.push_back(std::make_pair(id, added));
		return added;
	}

	static bool same_kept(const BDocument* a, const BDocument* b, int32 id)
	{
		static const char* kFormats[] = { "docx", "odt" };
		for (int32 i = 0; i < 2; i++) {
			BString x;
			BString y;
			bool hasX = a->GetKeptMarkup(id, kFormats[i], &x);
			bool hasY = b->GetKeptMarkup(id, kFormats[i], &y);
			if (hasX != hasY || x != y)
				return false;
		}
		return true;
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
map_references(PasteMap& map, BParagraph* paragraph, bool keepReview)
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
		bool replace = false;
		BString shown;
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
			// Comments stay with the text they were made on.
			case B_FIELD_COMMENT_START:
			case B_FIELD_COMMENT_END:
				drop = !keepReview;
				break;
			// What a translator kept goes along; when it cannot, a kept
			// piece leaves its text, and a range only its text.
			case B_FIELD_KEPT:
			case B_FIELD_KEPT_START:
			case B_FIELD_KEPT_END:
				mapped.field_target = map.Kept(c.field_target);
				if (mapped.field_target == 0) {
					mapped.field = B_FIELD_NONE;
					mapped.field_form = 0;
					drop = c.field != B_FIELD_KEPT;
					// Review 4.18: a piece that could not come along
					// leaves the text it showed, not its U+FFFC.
					if (c.field == B_FIELD_KEPT) {
						replace = true;
						if (map.fragment->GetKept(c.field_target, &shown,
								NULL) != B_OK)
							shown = "";
					}
				}
				break;
			case B_FIELD_EQUATION:
				mapped.field_target = map.Equation(c.field_target);
				drop = mapped.field_target == 0;
				break;
		}
		if (drop)
			paragraph->DeleteText(offset, length);
		else if (replace) {
			paragraph->DeleteText(offset, length);
			if (!shown.IsEmpty()) {
				paragraph->InsertText(offset, shown.String(), shown.Length(),
					mapped);
			}
		} else if (mapped != c) {
			paragraph->SetCharacterAttributes(offset, length, mapped,
				B_CHARACTER_FIELD | B_CHARACTER_LINK);
		}
	}
}


//! Styles and lists of a pasted paragraph that `document` has.
static void
map_paragraph(const BDocument* document, const BDocument* fragment,
	BParagraph* paragraph, bool keepReview)
{
	paragraph_attributes a = paragraph->Attributes();
	a.style = map_style(document, fragment, a.style, B_PARAGRAPH_STYLE_KIND);
	list_format levels[B_LIST_LEVELS];
	if (a.list != 0 && document->GetList(a.list, levels) != B_OK)
		a.list = 0;
	// Tracked changes of a pasted fragment are not this document's
	// (round 6); text typed under tracking brings its own.
	if (!keepReview)
		a.change = 0;
	paragraph->SetAttributes(a, B_PARAGRAPH_STYLE | B_PARAGRAPH_LIST
		| B_PARAGRAPH_CHANGE);
	int32 offset = 0;
	for (int32 i = 0; i < paragraph->CountRuns(); i++) {
		character_attributes c = paragraph->RunAt(i)->Attributes();
		int32 length = paragraph->RunAt(i)->Length();
		int32 style = map_style(document, fragment, c.style,
			B_CHARACTER_STYLE_KIND);
		if ((style != c.style || (c.change != 0 && !keepReview))
			&& length > 0) {
			c.style = style;
			if (!keepReview)
				c.change = 0;
			paragraph->SetCharacterAttributes(offset, length, c,
				B_CHARACTER_STYLE | B_CHARACTER_CHANGE);
		}
		offset += length;
	}
}


BDocumentEdit::BDocumentEdit()
	:
	fData(new(kCountedNoThrow) Data)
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
BDocumentEdit::Impl::_JoinBodySections(const BDocument* document,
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
		joined = joined == NULL ? one : Join(joined, one);
		if (joined == NULL)
			return NULL;
	}
	if (joined != NULL && joined->fData != NULL) {
		joined->fData->selectionBefore = original;
		joined->fData->selectionAfter = original;
	}
	return joined;
}


/*!	Check of round 8, N14: a copy of a section, or NULL (B_NO_MEMORY as
	the reason) when memory runs out, also inside the copy: a section whose
	InitCheck() fails is never put in a document.
*/
static BSection*
copy_section(const BSection& section)
{
	BSection* copy = new(kCountedNoThrow) BSection(section);
	if (copy != NULL && copy->InitCheck() != B_OK) {
		delete copy;
		copy = NULL;
		BDocumentKit::count_no_memory();
	}
	return copy;
}


//! One undo step: the sections from the start through the end become the
//! first of them, with the text of the range replaced by `fragment`.
/*static*/ BDocumentEdit*
BDocumentEdit::Impl::_ReplaceAcrossSections(const BDocument* document,
	const document_extent& range, const BDocument* fragment,
	document_edit_kind kind)
{
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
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
		BSection* copy = copy_section(
			*document->SectionAt(s));
		if (copy == NULL) {
			delete joined;
			delete edit;
			return NULL;
		}
		data->sectionsBefore.push_back(copy);
		if (s == range.start.section)
			joined = copy_section(*copy);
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
				// A paste: its changes and comment runs are not this
				// document's (round 6).
				map_paragraph(document, fragment,
					static_cast<BParagraph*>(copy), false);
				map_references(references, static_cast<BParagraph*>(copy),
					false);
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
									cell->BlockAt(b)), false);
							map_references(references,
								static_cast<BParagraph*>(
									cell->BlockAt(b)), false);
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
		BParagraph* empty = new(kCountedNoThrow) BParagraph(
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
BDocumentEdit::Impl::ReplaceRange(const BDocument* document,
	const document_extent& range, const BDocument* fragment,
	document_edit_kind kind)
{
	return _ReplaceRange(document, range, fragment, kind, false);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::_ReplaceRange(const BDocument* document,
	const document_extent& _range, const BDocument* fragment,
	document_edit_kind kind, bool keepReview)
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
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
	for (int32 b = firstBlock; b <= lastBlock; b++) {
		BBlock* copy = flow->BlockAt(b)->Clone();
		if (copy == NULL) {
			delete edit;
			return NULL;
		}
		data->before.push_back(copy);
	}

	BBlock* startBlock = flow->BlockAt(firstBlock);
	BBlock* endBlock = flow->BlockAt(lastBlock);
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
					static_cast<BParagraph*>(copy), keepReview);
				map_references(references, static_cast<BParagraph*>(copy),
					keepReview);
			}
			if (fragment != document && count_block_flows(copy) > 0) {
				for (int32 c = 0; c < count_block_flows(copy); c++) {
					BFlow* cell = block_flow_at(copy, c);
					if (cell == NULL)
						continue;
					for (int32 b = 0; b < cell->CountBlocks(); b++) {
						if (cell->BlockAt(b)->Kind() == B_PARAGRAPH_BLOCK) {
							map_paragraph(document, fragment,
								static_cast<BParagraph*>(cell->BlockAt(b)),
								keepReview);
							map_references(references,
								static_cast<BParagraph*>(cell->BlockAt(b)),
								keepReview);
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
			open = new(kCountedNoThrow) BParagraph(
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
BDocumentEdit::Impl::InsertText(const BDocument* document,
	const document_extent& range, const char* text,
	const character_attributes& attributes, document_edit_kind kind)
{
	// Not a tracked change: the text takes none from the caret.
	character_attributes plain = attributes;
	plain.change = 0;
	return _InsertText(document, range, text, plain, kind);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::_InsertText(const BDocument* document,
	const document_extent& _range, const char* text,
	const character_attributes& attributes, document_edit_kind kind,
	const BEquation* equation)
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
	const uint32 kCopy = B_PARAGRAPH_LOOK | B_PARAGRAPH_STYLE | B_PARAGRAPH_LIST
		| B_PARAGRAPH_FLAGS | B_PARAGRAPH_DIRECT;
	BSection* section = fragment.SectionAt(0);
	BParagraph* paragraph = fragment.ParagraphAt(0, 0);
	if (section == NULL || paragraph == NULL)
		return NULL;
	// An equation goes in as part of the fragment, so that the paste below
	// copies it into the document like a pasted one; a field that names
	// an equation the fragment does not have is dropped there.
	character_attributes look = attributes;
	if (equation != NULL) {
		look.field_target = fragment.AddEquation(*equation);
		if (look.field_target == 0)
			return NULL;
	}
	// A range across sections may start or end on a table or a picture:
	// then there is no paragraph to take from, and the new text has the
	// fragment's own (default) paragraph.
	paragraph_attributes typedIn = where != NULL
		? where->Attributes() : paragraph->Attributes();
	paragraph_attributes next = typedIn;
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
	paragraph->SetAttributes(typedIn, kCopy);
	const char* start = text;
	while (true) {
		const char* newline = strchr(start, '\n');
		int32 length = newline != NULL ? newline - start : strlen(start);
		paragraph->InsertText(paragraph->Length(), start, length, look);
		if (newline == NULL)
			break;
		paragraph = new(kCountedNoThrow) BParagraph(attributes);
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
	BDocumentEdit* edit = _ReplaceRange(document, _range, &fragment, kind,
		true);
	if (edit == NULL)
		return NULL;
	edit->fData->typed = text;
	// The paragraph ends: a new one belongs to this text (its `change`: a
	// tracked insertion, or none); the last paragraph keeps the end of the
	// one typed in (round 6).
	int32 endChange = endParagraph != NULL
		? endParagraph->Attributes().change : 0;
	for (size_t i = 0; i < edit->fData->after.size(); i++) {
		BBlock* block = edit->fData->after[i];
		if (block->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		BParagraph* p = static_cast<BParagraph*>(block);
		paragraph_attributes a = p->Attributes();
		a.change = i + 1 < edit->fData->after.size()
			? attributes.change : endChange;
		p->SetAttributes(a, B_PARAGRAPH_CHANGE);
	}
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
BDocumentEdit::Impl::DeleteRange(const BDocument* document,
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
static bool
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
		BBlock* original = block->Clone();
		BBlock* changed = block->Clone();
		if (original == NULL || changed == NULL) {
			// Out of memory: the edit fails, it does not keep a hole.
			delete original;
			delete changed;
			return false;
		}
		data->before.push_back(original);
		if (changed->Kind() == B_PARAGRAPH_BLOCK) {
			BParagraph* paragraph = static_cast<BParagraph*>(changed);
			int32 from = b == firstBlock ? range.start.offset : 0;
			int32 to = b == lastBlock ? range.end.offset
				: paragraph->Length();
			change(paragraph, from, to);
		}
		data->after.push_back(changed);
	}
	return true;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetCharacterAttributes(const BDocument* document,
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	// Set by hand: a style no longer changes these fields.
	uint32 own = mask & B_CHARACTER_LOOK;
	bool filled = fill_paragraphs(document, range, B_EDIT_CHARACTERS, edit->fData,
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
	if (!filled) {
		delete edit;
		return NULL;
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetParagraphAttributes(const BDocument* document,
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	uint32 own = mask & B_PARAGRAPH_LOOK;
	bool filled = fill_paragraphs(document, range, B_EDIT_PARAGRAPHS, edit->fData,
		[&](BParagraph* paragraph, int32, int32) {
			paragraph_attributes a = attributes;
			a.direct = paragraph->Attributes().direct | own;
			paragraph->SetAttributes(a, mask | B_PARAGRAPH_DIRECT);
		});
	if (!filled) {
		delete edit;
		return NULL;
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetTabStops(const BDocument* document,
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	bool filled = fill_paragraphs(document, range, B_EDIT_PARAGRAPHS, edit->fData,
		[&](BParagraph* paragraph, int32, int32) {
			paragraph->SetTabStops(stops, count);
		});
	if (!filled) {
		delete edit;
		return NULL;
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetPageSetup(const BDocument* document, int32 index,
	const page_setup& setup)
{
	if (document == NULL || document->SectionAt(index) == NULL)
		return NULL;
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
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
BDocumentEdit::Impl::SetParagraphStyle(const BDocument* document,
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	bool filled = fill_paragraphs(document, range, B_EDIT_PARAGRAPHS, edit->fData,
		[&](BParagraph* paragraph, int32, int32) {
			paragraph_attributes a = paragraph->Attributes();
			a.style = style;
			a.direct = 0;
			paragraph->SetAttributes(a, B_PARAGRAPH_STYLE
				| B_PARAGRAPH_DIRECT);
			document->ApplyStyles(paragraph);
		});
	if (!filled) {
		delete edit;
		return NULL;
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetCharacterStyle(const BDocument* document,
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	bool filled = fill_paragraphs(document, range, B_EDIT_CHARACTERS, edit->fData,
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
	if (!filled) {
		delete edit;
		return NULL;
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetStyle(const BDocument* document, const BStyle& style,
	const document_extent& selection)
{
	if (document == NULL)
		return NULL;
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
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
BDocumentEdit::Impl::RemoveStyle(const BDocument* document, int32 id,
	const document_extent& selection)
{
	if (document == NULL || document->FindStyle(id) == NULL)
		return NULL;
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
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
BDocumentEdit::Impl::StartList(const BDocument* document,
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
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
	bool filled = fill_paragraphs(document, range, B_EDIT_LISTS, edit->fData,
		[&](BParagraph* paragraph, int32, int32) {
			paragraph_attributes a = paragraph->Attributes();
			a.list = list;
			a.list_level = 0;
			paragraph->SetAttributes(a, B_PARAGRAPH_LIST);
		});
	if (!filled) {
		delete edit;
		return NULL;
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetList(const BDocument* document,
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	bool filled = fill_paragraphs(document, range, B_EDIT_LISTS, edit->fData,
		[&](BParagraph* paragraph, int32, int32) {
			paragraph_attributes a = paragraph->Attributes();
			a.list = list;
			a.list_level = level;
			paragraph->SetAttributes(a, B_PARAGRAPH_LIST);
		});
	if (!filled) {
		delete edit;
		return NULL;
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::InsertBlock(const BDocument* document,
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
BDocumentEdit::Impl::InsertObject(const BDocument* document,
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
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
BDocumentEdit::Impl::ReplaceBlock(const BDocument* document,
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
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
		BSection* copy = copy_section(*add[i]);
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
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		// Check of round 8, N43: an edit that memory did not allow.
		if (fData == NULL)
			return B_NO_MEMORY;
		if (document == NULL)
			return B_BAD_VALUE;
		if (fData->status != B_OK)
			return fData->status;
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
		if (status != B_OK) {
			// The document stays as it was: the shared fields go back too.
			if (fData->shared)
				document->_SetShared(&fData->sharedBefore);
			return status;
		}
		if (fData->restyle)
			document->_ApplyAllStyles();
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


status_t
BDocumentEdit::Undo(BDocument* document) const
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		// Check of round 8, N43: an edit that memory did not allow.
		if (fData == NULL)
			return B_NO_MEMORY;
		if (document == NULL)
			return B_BAD_VALUE;
		if (fData->status != B_OK)
			return fData->status;
		if (!fData->parts.empty()) {
			for (size_t i = fData->parts.size(); i-- > 0;) {
				status_t status = fData->parts[i]->Undo(document);
				if (status != B_OK) {
					// The parts undone so far are done again: the document is
					// as it was before this Undo().
					for (size_t j = i + 1; j < fData->parts.size(); j++)
						fData->parts[j]->Do(document);
					return status;
				}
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
		if (status != B_OK)
			return status;
		if (fData->shared)
			document->_SetShared(&fData->sharedBefore);
		if (fData->restyle)
			document->_ApplyAllStyles();
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


bool
BDocumentEdit::Merge(const BDocumentEdit* next)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL || next == NULL || next->fData == NULL
			|| !fData->parts.empty() || !next->fData->parts.empty())
			return false;
		const Data* other = next->fData;
		// Typing in one equation: the first state before, the last after.
		if (fData->kind == B_EDIT_EQUATION || other->kind == B_EDIT_EQUATION) {
			if (fData->kind != other->kind || fData->equation != other->equation
				|| fData->equation == 0 || !fData->before.empty()
				|| !other->before.empty() || !fData->after.empty()
				|| !other->after.empty() || fData->page || other->page
				|| fData->sections || other->sections)
				return false;
			fData->sharedAfter = other->sharedAfter;
			fData->shared = fData->shared || other->shared;
			fData->selectionAfter = other->selectionAfter;
			return true;
		}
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
		BBlock* typed = other->after[0]->Clone();
		if (typed == NULL)
			return false;
		delete fData->after[0];
		fData->after[0] = typed;
		fData->selectionAfter = other->selectionAfter;
		fData->typed << other->typed;
		return true;
	} catch (const std::bad_alloc&) {
		return false;
	}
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
BDocumentEdit::Impl::ReplaceRange(const BDocument* document,
	const document_range& range, const BDocument* fragment,
	document_edit_kind kind)
{
	return ReplaceRange(document, extent_of(range), fragment, kind);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::InsertText(const BDocument* document,
	const document_range& range, const char* text,
	const character_attributes& attributes, document_edit_kind kind)
{
	return InsertText(document, extent_of(range), text, attributes, kind);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::DeleteRange(const BDocument* document,
	const document_range& range)
{
	return DeleteRange(document, extent_of(range));
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetCharacterAttributes(const BDocument* document,
	const document_range& range, const character_attributes& attributes,
	uint32 mask)
{
	return SetCharacterAttributes(document, extent_of(range), attributes,
		mask);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetParagraphAttributes(const BDocument* document,
	const document_range& range, const paragraph_attributes& attributes,
	uint32 mask)
{
	return SetParagraphAttributes(document, extent_of(range), attributes,
		mask);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetTabStops(const BDocument* document,
	const document_range& range, const tab_stop* stops, int32 count)
{
	return SetTabStops(document, extent_of(range), stops, count);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::Join(BDocumentEdit* first, BDocumentEdit* second)
{
	if (first == NULL || second == NULL || first->fData == NULL
		|| second->fData == NULL) {
		delete first;
		delete second;
		return NULL;
	}
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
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
BDocumentEdit::Impl::_SharedEdit(const BDocument* document,
	const BDocument* changed, const document_extent& selection)
{
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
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
BDocumentEdit::Impl::InsertSection(const BDocument* document,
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
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	BSection* old = copy_section(*section);
	BSection* head = copy_section(*section);
	BSection* tail = copy_section(*section);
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
BDocumentEdit::Impl::RemoveSection(const BDocument* document, int32 index)
{
	if (document == NULL || index < 1 || index >= document->CountSections())
		return NULL;
	BSection* previous = document->SectionAt(index - 1);
	BSection* section = document->SectionAt(index);
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	BSection* oldPrevious = copy_section(*previous);
	BSection* oldSection = copy_section(*section);
	BSection* joined = copy_section(*previous);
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
BDocumentEdit::Impl::InsertNote(const BDocument* document,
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
BDocumentEdit::Impl::SetLink(const BDocument* document,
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
BDocumentEdit::Impl::InsertBookmark(const BDocument* document,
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


static BDocument* shared_copy(const BDocument* document);


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetHyphenation(const BDocument* document, bool hyphenate,
	const document_extent& selection)
{
	if (document == NULL)
		return NULL;
	// Review 5.13: only the shared fields are copied; the edit changes
	// nothing else.
	std::unique_ptr<BDocument> owner(shared_copy(document));
	if (owner == NULL || owner->_CopyShared(*document) != B_OK)
		return NULL;
	BDocument& changed = *owner;
	if (changed.InitCheck() != B_OK)
		return NULL;
	changed.SetHyphenation(hyphenate);
	return _SharedEdit(document, &changed, selection);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetDocumentLanguage(const BDocument* document,
	const char* language, const document_extent& selection)
{
	if (document == NULL)
		return NULL;
	// Review 5.13: only the shared fields are copied; the edit changes
	// nothing else.
	std::unique_ptr<BDocument> owner(shared_copy(document));
	if (owner == NULL || owner->_CopyShared(*document) != B_OK)
		return NULL;
	BDocument& changed = *owner;
	if (changed.InitCheck() != B_OK)
		return NULL;
	changed.SetLanguage(language);
	return _SharedEdit(document, &changed, selection);
}


// #pragma mark - tracked changes and comments (format version 4)


//! The look of text, leaving out what is not formatting: the language,
//! links, fields and the change.
static bool
same_look(const character_attributes& a, const character_attributes& b)
{
	character_attributes x = a;
	strlcpy(x.language, b.language, sizeof(x.language));
	x.link = b.link;
	x.field = b.field;
	x.field_target = b.field_target;
	x.field_form = b.field_form;
	x.change = b.change;
	return x == b;
}


static bool
same_look(const paragraph_attributes& a, const paragraph_attributes& b)
{
	paragraph_attributes x = a;
	x.change = b.change;
	return x == b;
}


static bool
same_message(const BMessage& a, const BMessage& b)
{
	ssize_t size = a.FlattenedSize();
	if (size < 0 || size != b.FlattenedSize())
		return false;
	std::vector<char> x(size + 1), y(size + 1);
	if (a.Flatten(&x[0], size) != B_OK || b.Flatten(&y[0], size) != B_OK)
		return false;
	return memcmp(&x[0], &y[0], size) == 0;
}


//! The first block of the flow that `where` is in.
static document_location
flow_start(const document_location& where)
{
	document_location at = where;
	if (at.cell != 0)
		at.cell_block = 0;
	else
		at.block = 0;
	at.offset = 0;
	return at;
}


//! An insertion by `author` and nothing else: what the author may still
//! change without tracking.
static bool
own_insertion(const BDocument* document, int32 change, const char* author)
{
	uint32 what = 0;
	BString who;
	return change != 0
		&& document->GetChange(change, &what, &who, NULL) == B_OK
		&& what == B_CHANGE_INSERT && who == author;
}


//! The deletion for text or a paragraph end that had change `old`: the same
//! one when it is deleted already; a new one that keeps the look before of
//! a change of look; else `plain`, made when first needed. An insertion by
//! someone else becomes a deletion.
static int32
deletion_for(BDocument* work, int32 old, int32* plain, const char* author,
	time_t when)
{
	uint32 what = 0;
	if (old != 0 && work->GetChange(old, &what, NULL, NULL) == B_OK
		&& (what & B_CHANGE_DELETE) != 0)
		return old;
	if (old != 0 && (what & B_CHANGE_FORMAT) != 0) {
		int32 id = work->AddChange(B_CHANGE_DELETE | B_CHANGE_FORMAT, author,
			when);
		character_attributes c;
		paragraph_attributes p;
		if (work->GetChangeFormat(old, &c))
			work->SetChangeFormat(id, c);
		if (work->GetChangeFormat(old, &p))
			work->SetChangeFormat(id, p);
		return id;
	}
	if (*plain == 0)
		*plain = work->AddChange(B_CHANGE_DELETE, author, when);
	return *plain;
}


//! The attributes of the run that holds byte `offset` (not the one before
//! it at a boundary).
static const character_attributes&
run_attributes_at(const BParagraph* paragraph, int32 offset)
{
	int32 start = 0;
	for (int32 i = 0; i < paragraph->CountRuns(); i++) {
		int32 length = paragraph->RunAt(i)->Length();
		if (offset < start + length)
			return paragraph->RunAt(i)->Attributes();
		start += length;
	}
	return paragraph->RunAt(paragraph->CountRuns() - 1)->Attributes();
}


// Blocks [first, last] of the flow `flow` are left out of a scan.
struct SkippedBlocks {
	const BFlow*	flow;
	int32			first;
	int32			last;
};


static void collect_changes(const BFlow* flow, std::set<int32>& used,
	const SkippedBlocks* skip = NULL);


static void
collect_block_changes(const BBlock* block, std::set<int32>& used,
	const SkippedBlocks* skip = NULL)
{
	if (block->Kind() != B_PARAGRAPH_BLOCK) {
		for (int32 c = 0; c < count_block_flows(block); c++)
			collect_changes(block_flow_at(block, c), used, skip);
		return;
	}
	const BParagraph* paragraph = static_cast<const BParagraph*>(block);
	if (paragraph->Attributes().change != 0)
		used.insert(paragraph->Attributes().change);
	for (int32 r = 0; r < paragraph->CountRuns(); r++) {
		if (paragraph->RunAt(r)->Attributes().change != 0)
			used.insert(paragraph->RunAt(r)->Attributes().change);
	}
}


static void
collect_changes(const BFlow* flow, std::set<int32>& used,
	const SkippedBlocks* skip)
{
	for (int32 b = 0; flow != NULL && b < flow->CountBlocks(); b++) {
		if (skip != NULL && flow == skip->flow && b >= skip->first
			&& b <= skip->last)
			continue;
		collect_block_changes(flow->BlockAt(b), used, skip);
	}
}


// Every flow of a section: the body and all its headers and footers,
// first-page and even-page ones too. The notes are walked on their own.
static const int32 kReviewFlows[] = { B_BODY_FLOW, B_HEADER_FLOW,
	B_FOOTER_FLOW, B_HEADER_FIRST_FLOW, B_FOOTER_FIRST_FLOW,
	B_HEADER_EVEN_FLOW, B_FOOTER_EVEN_FLOW };
static const int32 kReviewFlowCount
	= sizeof(kReviewFlows) / sizeof(kReviewFlows[0]);


//! Removes the changes that no text or paragraph carries any more.
static void
prune_changes(BDocument* document)
{
	std::set<int32> used;
	for (int32 s = 0; s < document->CountSections(); s++) {
		for (int32 f = 0; f < kReviewFlowCount; f++) {
			collect_changes(document->SectionAt(s)->Flow(kReviewFlows[f]),
				used);
		}
	}
	for (int32 n = 0; n < document->CountNotes(); n++)
		collect_changes(document->NoteAt(document->NoteIDAt(n)), used);
	for (int32 i = document->CountChanges() - 1; i >= 0; i--) {
		int32 id = document->ChangeIDAt(i);
		if (used.find(id) == used.end())
			document->RemoveChange(id);
	}
}


/*!	Removes from `work` each change in `candidates` that no text of
	`document` carries outside the blocks `skip` leaves out: the changes
	the edited blocks no longer have, when nothing else has them either.
*/
static void
prune_candidates(BDocument* work, const BDocument* document,
	const SkippedBlocks& skip, const std::set<int32>& candidates)
{
	if (candidates.empty())
		return;
	std::set<int32> used;
	for (int32 s = 0; s < document->CountSections(); s++) {
		for (int32 f = 0; f < kReviewFlowCount; f++) {
			collect_changes(document->SectionAt(s)->Flow(kReviewFlows[f]),
				used, &skip);
		}
	}
	for (int32 n = 0; n < document->CountNotes(); n++) {
		collect_changes(document->NoteAt(document->NoteIDAt(n)), used,
			&skip);
	}
	for (std::set<int32>::const_iterator it = candidates.begin();
			it != candidates.end(); it++) {
		if (used.find(*it) == used.end())
			work->RemoveChange(*it);
	}
}


/*!	An empty document with the page and default text of `document`.
	BDocument::_CopyShared() then gives it the shared fields (styles,
	lists, notes, changes, comments), for an edit that changes a few blocks
	and those: copying the whole document for every key costs time in a
	long one.
*/
static BDocument*
shared_copy(const BDocument* document)
{
	BSection* section = document->SectionAt(0);
	if (section == NULL)
		return NULL;
	BDocument* copy = new(kCountedNoThrow) BDocument(section->PageSetup(),
		document->DefaultAttributes());
	if (copy == NULL || copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	return copy;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::_BlocksEdit(const BDocument* document, const BDocument* shared,
	const document_location& where, int32 first, int32 countBefore,
	BBlock* const* after, int32 countAfter,
	const document_extent& selectionBefore,
	const document_extent& selectionAfter, document_edit_kind kind)
{
	BFlow* from = document->FlowAt(where);
	BDocumentEdit* edit = NULL;
	if (from != NULL && first >= 0 && countBefore >= 0
		&& first + countBefore <= from->CountBlocks())
		edit = new(kCountedNoThrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		for (int32 i = 0; i < countAfter; i++)
			delete after[i];
		return NULL;
	}
	Data* data = edit->fData;
	data->kind = kind;
	set_place(data, where);
	data->first = first;
	data->after.assign(after, after + countAfter);
	for (int32 i = 0; i < countBefore; i++) {
		BBlock* copy = from->BlockAt(first + i)->Clone();
		if (copy == NULL) {
			delete edit;
			return NULL;
		}
		data->before.push_back(copy);
	}
	if (document->_ArchiveShared(&data->sharedBefore) != B_OK
		|| shared->_ArchiveShared(&data->sharedAfter) != B_OK) {
		delete edit;
		return NULL;
	}
	// Only when they differ, so that typing goes on merging into one undo
	// step.
	data->shared = !same_message(data->sharedBefore, data->sharedAfter);
	data->selectionBefore = selectionBefore;
	data->selectionAfter = selectionAfter;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::_FlowEdit(const BDocument* document, const BDocument* changed,
	const document_location& where, int32 first, int32 countBefore,
	int32 countAfter, const document_extent& selectionBefore,
	const document_extent& selectionAfter, document_edit_kind kind)
{
	BFlow* from = document->FlowAt(where);
	BFlow* to = changed->FlowAt(where);
	if (from == NULL || to == NULL || first < 0 || countBefore < 0
		|| countAfter < 0 || first + countBefore > from->CountBlocks()
		|| first + countAfter > to->CountBlocks())
		return NULL;
	BDocumentEdit* edit = new(kCountedNoThrow) BDocumentEdit;
	if (edit == NULL || edit->fData == NULL) {
		delete edit;
		return NULL;
	}
	Data* data = edit->fData;
	data->kind = kind;
	set_place(data, where);
	data->first = first;
	for (int32 i = 0; i < countBefore; i++) {
		BBlock* copy = from->BlockAt(first + i)->Clone();
		if (copy == NULL) {
			delete edit;
			return NULL;
		}
		data->before.push_back(copy);
	}
	for (int32 i = 0; i < countAfter; i++) {
		BBlock* copy = to->BlockAt(first + i)->Clone();
		if (copy == NULL) {
			delete edit;
			return NULL;
		}
		data->after.push_back(copy);
	}
	// The changes and comments of `changed`, and the other shared fields
	// (the notes too) as `document` has them: the blocks of a note change
	// with the swap.
	BDocument* mixed = shared_copy(document);
	if (mixed == NULL) {
		delete edit;
		return NULL;
	}
	status_t status = mixed->_CopyShared(*document);
	if (status == B_OK)
		mixed->_CopyReview(*changed);
	if (status == B_OK)
		status = document->_ArchiveShared(&data->sharedBefore);
	if (status == B_OK)
		status = mixed->_ArchiveShared(&data->sharedAfter);
	delete mixed;
	if (status != B_OK) {
		delete edit;
		return NULL;
	}
	// Only when they differ, so that typing goes on merging into one undo
	// step.
	data->shared = !same_message(data->sharedBefore, data->sharedAfter);
	data->selectionBefore = selectionBefore;
	data->selectionAfter = selectionAfter;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetTrackChanges(const BDocument* document, bool track,
	const document_extent& selection)
{
	if (document == NULL)
		return NULL;
	// Review 5.13: only the shared fields are copied; the edit changes
	// nothing else.
	std::unique_ptr<BDocument> owner(shared_copy(document));
	if (owner == NULL || owner->_CopyShared(*document) != B_OK)
		return NULL;
	BDocument& changed = *owner;
	if (changed.InitCheck() != B_OK)
		return NULL;
	changed.SetTrackChanges(track);
	BDocumentEdit* edit = _SharedEdit(document, &changed, selection);
	if (edit != NULL)
		edit->fData->kind = B_EDIT_REVIEW;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::TrackedInsertText(const BDocument* document,
	const document_extent& _range, const char* text,
	const character_attributes& attributes, const char* author, time_t when,
	document_edit_kind kind)
{
	document_extent range = ordered(_range);
	if (text == NULL || author == NULL || !valid_range(document, range))
		return NULL;
	if (compare_positions(range.start, range.end) != 0) {
		// The selection is deleted first; the text follows what stays of
		// it.
		BDocumentEdit* deletion = TrackedDeleteRange(document, range, author,
			when, true);
		if (deletion == NULL)
			return NULL;
		BDocument work(*document);
		if (deletion->Do(&work) != B_OK) {
			delete deletion;
			return NULL;
		}
		document_extent at = deletion->fData->selectionAfter;
		return Join(deletion, TrackedInsertText(&work, at, text, attributes,
			author, when, B_EDIT_INSERT));
	}
	// Next to the author's own insertion, the text joins it.
	BParagraph* paragraph = document->ParagraphAt(range.start);
	int32 id = 0;
	if (range.start.offset > 0)
		id = paragraph->AttributesAt(range.start.offset).change;
	if (!own_insertion(document, id, author)) {
		id = 0;
		if (range.start.offset < paragraph->Length()) {
			int32 after = run_attributes_at(paragraph,
				range.start.offset).change;
			if (own_insertion(document, after, author))
				id = after;
		}
	}
	character_attributes c = attributes;
	if (id != 0) {
		c.change = id;
		return _InsertText(document, range, text, c, kind);
	}
	// A new insertion: one more change. Only the shared fields are copied
	// for it, not the document; the text goes in as _ReplaceRange() does.
	BDocument* changed = shared_copy(document);
	if (changed == NULL)
		return NULL;
	if (changed->_CopyShared(*document) != B_OK) {
		delete changed;
		return NULL;
	}
	c.change = changed->AddChange(B_CHANGE_INSERT, author, when);
	BDocumentEdit* edit = _InsertText(document, range, text, c, kind);
	BDocumentEdit* joined = NULL;
	if (edit != NULL)
		joined = Join(_SharedEdit(document, changed, _range), edit);
	delete changed;
	if (joined != NULL)
		joined->fData->kind = kind;
	return joined;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::TrackedReplaceRange(const BDocument* document,
	const document_extent& _range, const BDocument* fragment,
	const char* author, time_t when)
{
	document_extent range = ordered(_range);
	if (fragment == NULL || author == NULL || !valid_range(document, range))
		return NULL;
	if (compare_positions(range.start, range.end) != 0) {
		BDocumentEdit* deletion = TrackedDeleteRange(document, range, author,
			when, true);
		if (deletion == NULL)
			return NULL;
		BDocument work(*document);
		if (deletion->Do(&work) != B_OK) {
			delete deletion;
			return NULL;
		}
		return Join(deletion, TrackedReplaceRange(&work,
			deletion->fData->selectionAfter, fragment, author, when));
	}
	BDocumentEdit* paste = ReplaceRange(document, range, fragment,
		B_EDIT_INSERT);
	if (paste == NULL)
		return NULL;
	Data* data = paste->fData;
	if (!data->parts.empty() || data->sections || data->after.empty()) {
		// Not text in one flow: kept as it is.
		return paste;
	}
	BDocument changed(*document);
	// Review 1.3: a paste that brings links, bookmarks, notes or kept
	// pieces sets the shared fields itself; the new change goes into those,
	// else the paste's shared state would drop it on Do().
	if (data->shared && changed._SetShared(&data->sharedAfter) != B_OK) {
		delete paste;
		return NULL;
	}
	int32 id = changed.AddChange(B_CHANGE_INSERT, author, when);
	if (id == 0) {
		delete paste;
		return NULL;
	}
	// From the caret before to the caret after the paste, everything is
	// new: the text and the paragraph ends in between.
	int32 lastIndex = position_block(data->selectionAfter.end) - data->first;
	int32 endOffset = data->selectionAfter.end.offset;
	for (int32 i = 0; i < (int32)data->after.size() && i <= lastIndex;
			i++) {
		BBlock* block = data->after[i];
		if (block->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		BParagraph* p = static_cast<BParagraph*>(block);
		int32 from = i == 0 ? range.start.offset : 0;
		int32 to = i == lastIndex ? endOffset : p->Length();
		if (to > from) {
			character_attributes c = p->AttributesAt(from);
			c.change = id;
			p->SetCharacterAttributes(from, to - from, c, B_CHARACTER_CHANGE);
		}
		if (i < lastIndex) {
			paragraph_attributes a = p->Attributes();
			a.change = id;
			p->SetAttributes(a, B_PARAGRAPH_CHANGE);
		}
	}
	if (data->shared) {
		data->sharedAfter.MakeEmpty();
		if (changed._ArchiveShared(&data->sharedAfter) != B_OK) {
			delete paste;
			return NULL;
		}
		data->kind = B_EDIT_INSERT;
		return paste;
	}
	BDocumentEdit* joined = Join(_SharedEdit(document, &changed, _range),
		paste);
	if (joined != NULL)
		joined->fData->kind = B_EDIT_INSERT;
	return joined;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::TrackedDeleteRange(const BDocument* document,
	const document_extent& _range, const char* author, time_t when,
	bool forward)
{
	document_extent range = ordered(_range);
	if (author == NULL || !valid_range(document, range)
		|| compare_positions(range.start, range.end) == 0)
		return NULL;
	BFlow* source = document->FlowAt(range.start);
	int32 first = position_block(range.start);
	int32 last = position_block(range.end);
	if (source == NULL || first < 0 || last < first
		|| last >= source->CountBlocks())
		return NULL;
	// Only the blocks of the range are copied and changed, and the shared
	// fields beside them: not the whole document for every key.
	BDocument* work = shared_copy(document);
	if (work == NULL)
		return NULL;
	if (work->_CopyShared(*document) != B_OK) {
		delete work;
		return NULL;
	}
	std::vector<BBlock*> blocks;
	for (int32 b = first; b <= last; b++) {
		BBlock* copy = source->BlockAt(b)->Clone();
		if (copy == NULL) {
			for (size_t i = 0; i < blocks.size(); i++)
				delete blocks[i];
			delete work;
			return NULL;
		}
		blocks.push_back(copy);
	}
	auto blockAt = [&](int32 b) -> BBlock* {
		return b >= first && b - first < (int32)blocks.size()
			? blocks[b - first] : NULL;
	};
	int32 plain = 0;
	int32 endBlock = last;
	int32 endOffset = range.end.offset;
	std::vector<int32> joins;
	for (int32 b = last; b >= first; b--) {
		BBlock* block = blockAt(b);
		if (block->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		BParagraph* paragraph = static_cast<BParagraph*>(block);
		int32 from = b == first ? range.start.offset : 0;
		int32 to = b == last ? range.end.offset : paragraph->Length();
		// The end of the paragraph, when the range goes past it.
		if (b < last) {
			paragraph_attributes a = paragraph->Attributes();
			if (own_insertion(work, a.change, author))
				joins.push_back(b);
			else {
				a.change = deletion_for(work, a.change, &plain, author,
					when);
				paragraph->SetAttributes(a, B_PARAGRAPH_CHANGE);
			}
		}
		// The text, run by run from the end.
		std::vector<std::pair<int32, int32> > pieces;
		int32 offset = 0;
		for (int32 r = 0; r < paragraph->CountRuns(); r++) {
			int32 length = paragraph->RunAt(r)->Length();
			int32 start = std::max(offset, from);
			int32 end = std::min(offset + length, to);
			if (end > start)
				pieces.push_back(std::make_pair(start, end));
			offset += length;
		}
		for (int32 i = (int32)pieces.size() - 1; i >= 0; i--) {
			int32 start = pieces[i].first;
			int32 end = pieces[i].second;
			character_attributes c = run_attributes_at(paragraph, start);
			if (own_insertion(work, c.change, author)) {
				paragraph->DeleteText(start, end - start);
				if (b == last)
					endOffset -= end - start;
				continue;
			}
			int32 id = deletion_for(work, c.change, &plain, author, when);
			if (id != c.change) {
				c.change = id;
				paragraph->SetCharacterAttributes(start, end - start, c,
					B_CHARACTER_CHANGE);
			}
		}
	}
	// The author's own paragraph ends go: each paragraph joins the next,
	// from the end.
	for (size_t i = 0; i < joins.size(); i++) {
		int32 b = joins[i];
		BBlock* next = blockAt(b + 1);
		if (next == NULL || next->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		BParagraph* paragraph = static_cast<BParagraph*>(blockAt(b));
		BParagraph* following = static_cast<BParagraph*>(next);
		int32 length = paragraph->Length();
		paragraph_attributes a = paragraph->Attributes();
		a.change = following->Attributes().change;
		paragraph->Append(*following);
		paragraph->SetAttributes(a, B_PARAGRAPH_CHANGE);
		delete next;
		blocks.erase(blocks.begin() + (b + 1 - first));
		if (b + 1 == endBlock) {
			endBlock = b;
			endOffset += length;
		} else if (b + 1 < endBlock)
			endBlock--;
	}
	// A change these blocks no longer carry goes, unless other text has it.
	std::set<int32> before;
	std::set<int32> kept;
	for (int32 b = first; b <= last; b++)
		collect_block_changes(source->BlockAt(b), before);
	for (size_t i = 0; i < blocks.size(); i++)
		collect_block_changes(blocks[i], kept);
	std::set<int32> candidates;
	for (std::set<int32>::const_iterator it = before.begin();
			it != before.end(); it++) {
		if (kept.find(*it) == kept.end())
			candidates.insert(*it);
	}
	SkippedBlocks skip = { source, first, last };
	prune_candidates(work, document, skip, candidates);
	document_extent after = caret_in(range.start, first, range.start.offset);
	if (forward)
		after = caret_in(range.start, endBlock, endOffset);
	BDocumentEdit* edit = _BlocksEdit(document, work, range.start, first,
		last - first + 1, blocks.data(), (int32)blocks.size(), _range, after,
		B_EDIT_DELETE);
	delete work;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::TrackFormat(const BDocument* document, BDocumentEdit* edit,
	const char* author, time_t when)
{
	if (edit == NULL || edit->fData == NULL || author == NULL
		|| document == NULL)
		return edit;
	Data* data = edit->fData;
	if (!data->parts.empty() || data->page || data->sections
		|| data->restyle || data->shared || data->before.empty()
		|| data->before.size() != data->after.size())
		return edit;
	BDocument work(*document);
	if (work.InitCheck() != B_OK || edit->Do(&work) != B_OK)
		return edit;
	document_location where = {};
	where.section = data->section;
	where.flow = data->flow;
	where.note = data->note;
	if (data->table >= 0) {
		where.block = data->table;
		where.cell = data->cell;
		where.cell_block = data->first;
	} else
		where.block = data->first;
	BFlow* flow = work.FlowAt(where);
	if (flow == NULL)
		return edit;
	// Runs that had the same look before share one change.
	std::vector<std::pair<character_attributes, int32> > made;
	bool tracked = false;
	for (size_t i = 0; i < data->before.size(); i++) {
		BBlock* oldBlock = data->before[i];
		BBlock* newBlock = flow->BlockAt(data->first + (int32)i);
		if (newBlock == NULL || oldBlock->Kind() != B_PARAGRAPH_BLOCK
			|| newBlock->Kind() != B_PARAGRAPH_BLOCK)
			continue;
		BParagraph* before = static_cast<BParagraph*>(oldBlock);
		BParagraph* after = static_cast<BParagraph*>(newBlock);
		if (before->Length() != after->Length())
			return edit;
		// The look of the paragraph.
		paragraph_attributes a = after->Attributes();
		if (!same_look(before->Attributes(), a)
			&& !own_insertion(&work, a.change, author)) {
			uint32 what = 0;
			if (a.change != 0
				&& work.GetChange(a.change, &what, NULL, NULL) == B_OK) {
				paragraph_attributes old;
				if ((what & B_CHANGE_FORMAT) == 0
					|| !work.GetChangeFormat(a.change, &old)) {
					work.SetChangeKind(a.change, what | B_CHANGE_FORMAT);
					work.SetChangeFormat(a.change, before->Attributes());
				}
			} else {
				a.change = work.AddChange(B_CHANGE_FORMAT, author, when);
				work.SetChangeFormat(a.change, before->Attributes());
				after->SetAttributes(a, B_PARAGRAPH_CHANGE);
			}
			tracked = true;
		}
		// The look of the text, piece by piece between the run boundaries
		// of before and after.
		std::set<int32> bounds;
		int32 offset = 0;
		for (int32 r = 0; r < before->CountRuns(); r++) {
			bounds.insert(offset);
			offset += before->RunAt(r)->Length();
		}
		offset = 0;
		for (int32 r = 0; r < after->CountRuns(); r++) {
			bounds.insert(offset);
			offset += after->RunAt(r)->Length();
		}
		bounds.insert(after->Length());
		std::vector<int32> points(bounds.begin(), bounds.end());
		for (size_t k = 0; k + 1 < points.size(); k++) {
			int32 start = points[k];
			int32 end = points[k + 1];
			if (end <= start)
				continue;
			character_attributes old = run_attributes_at(before, start);
			character_attributes now = run_attributes_at(after, start);
			if (same_look(old, now)
				|| own_insertion(&work, now.change, author))
				continue;
			old.change = 0;
			uint32 what = 0;
			int32 id = now.change;
			if (id != 0 && work.GetChange(id, &what, NULL, NULL) == B_OK) {
				character_attributes earlier;
				if ((what & B_CHANGE_FORMAT) == 0
					|| !work.GetChangeFormat(id, &earlier)) {
					work.SetChangeKind(id, what | B_CHANGE_FORMAT);
					work.SetChangeFormat(id, old);
				}
			} else {
				id = 0;
				for (size_t m = 0; m < made.size(); m++) {
					if (made[m].first == old) {
						id = made[m].second;
						break;
					}
				}
				if (id == 0) {
					id = work.AddChange(B_CHANGE_FORMAT, author, when);
					work.SetChangeFormat(id, old);
					made.push_back(std::make_pair(old, id));
				}
				now.change = id;
				after->SetCharacterAttributes(start, end - start, now,
					B_CHARACTER_CHANGE);
			}
			tracked = true;
		}
	}
	if (!tracked)
		return edit;
	BDocumentEdit* result = _FlowEdit(document, &work, where, data->first,
		(int32)data->before.size(), (int32)data->after.size(),
		data->selectionBefore, data->selectionAfter, data->kind);
	if (result == NULL)
		return edit;
	delete edit;
	return result;
}


//! Accepts or rejects the changes in `ids` (NULL: all) in `flow` and the
//! flows of its tables and text boxes. Returns true when something
//! changed.
static bool
review_flow(BDocument* work, BFlow* flow, const std::set<int32>* ids,
	bool accept)
{
	bool changed = false;
	for (int32 b = flow->CountBlocks() - 1; b >= 0; b--) {
		BBlock* block = flow->BlockAt(b);
		if (block->Kind() != B_PARAGRAPH_BLOCK) {
			for (int32 c = 0; c < count_block_flows(block); c++) {
				changed |= review_flow(work, block_flow_at(block, c), ids,
					accept);
			}
			continue;
		}
		BParagraph* paragraph = static_cast<BParagraph*>(block);
		// The text, from the last run back.
		for (int32 r = paragraph->CountRuns() - 1; r >= 0; r--) {
			if (r >= paragraph->CountRuns())
				continue;
			const BTextRun* run = paragraph->RunAt(r);
			character_attributes c = run->Attributes();
			int32 length = run->Length();
			if (c.change == 0 || length == 0
				|| (ids != NULL && ids->find(c.change) == ids->end()))
				continue;
			int32 start = 0;
			for (int32 i = 0; i < r; i++)
				start += paragraph->RunAt(i)->Length();
			uint32 what = 0;
			work->GetChange(c.change, &what, NULL, NULL);
			changed = true;
			if ((what & (accept ? B_CHANGE_DELETE : B_CHANGE_INSERT)) != 0) {
				paragraph->DeleteText(start, length);
				continue;
			}
			character_attributes look;
			uint32 mask = B_CHARACTER_CHANGE;
			if (!accept && (what & B_CHANGE_FORMAT) != 0
				&& work->GetChangeFormat(c.change, &look)) {
				// The look before, keeping what is not a look.
				strlcpy(look.language, c.language, sizeof(look.language));
				look.link = c.link;
				look.field = c.field;
				look.field_target = c.field_target;
				look.field_form = c.field_form;
				c = look;
				mask |= B_CHARACTER_LOOK | B_CHARACTER_STYLE
					| B_CHARACTER_DIRECT;
			}
			c.change = 0;
			paragraph->SetCharacterAttributes(start, length, c, mask);
		}
		// The end of the paragraph.
		paragraph_attributes a = paragraph->Attributes();
		if (a.change == 0
			|| (ids != NULL && ids->find(a.change) == ids->end()))
			continue;
		changed = true;
		uint32 what = 0;
		work->GetChange(a.change, &what, NULL, NULL);
		BBlock* next = flow->BlockAt(b + 1);
		if ((what & (accept ? B_CHANGE_DELETE : B_CHANGE_INSERT)) != 0
			&& next != NULL && next->Kind() == B_PARAGRAPH_BLOCK) {
			BParagraph* following = static_cast<BParagraph*>(next);
			a.change = following->Attributes().change;
			paragraph->Append(*following);
			paragraph->SetAttributes(a, B_PARAGRAPH_CHANGE);
			delete flow->RemoveBlock(b + 1);
			continue;
		}
		paragraph_attributes look;
		uint32 mask = B_PARAGRAPH_CHANGE;
		if (!accept && (what & B_CHANGE_FORMAT) != 0
			&& work->GetChangeFormat(a.change, &look)) {
			a = look;
			mask |= B_PARAGRAPH_LOOK | B_PARAGRAPH_STYLE | B_PARAGRAPH_LIST
				| B_PARAGRAPH_FLAGS | B_PARAGRAPH_DIRECT;
		}
		a.change = 0;
		paragraph->SetAttributes(a, mask);
	}
	return changed;
}


/*!	Review 5.13: false only when `flow` has no tracked change: its
	paragraphs and runs have none. A table or another block may hold
	some, so a flow with one counts as changed.
*/
static bool
may_have_changes(const BFlow* flow)
{
	for (int32 b = 0; b < flow->CountBlocks(); b++) {
		const BBlock* block = flow->BlockAt(b);
		if (block->Kind() != B_PARAGRAPH_BLOCK)
			return true;
		const BParagraph* paragraph
			= static_cast<const BParagraph*>(block);
		if (paragraph->Attributes().change != 0)
			return true;
		for (int32 r = 0; r < paragraph->CountRuns(); r++) {
			if (paragraph->RunAt(r)->Attributes().change != 0)
				return true;
		}
	}
	return false;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::_Review(const BDocument* document,
	const document_extent& _range, bool accept, bool all)
{
	if (document == NULL)
		return NULL;
	document_extent range = ordered(_range);
	if (!all) {
		if (!valid_range(document, range))
			return NULL;
		// The changes the range touches.
		std::set<int32> ids;
		BFlow* flow = document->FlowAt(range.start);
		int32 first = position_block(range.start);
		int32 last = position_block(range.end);
		bool caret = compare_positions(range.start, range.end) == 0;
		for (int32 b = first; b <= last; b++) {
			BBlock* block = flow->BlockAt(b);
			if (block->Kind() != B_PARAGRAPH_BLOCK)
				continue;
			BParagraph* paragraph = static_cast<BParagraph*>(block);
			int32 from = b == first ? range.start.offset : 0;
			int32 to = b == last ? range.end.offset : paragraph->Length();
			if (caret) {
				// The change at the caret: the text after it, else the
				// text before it, else the end of the paragraph.
				int32 id = 0;
				if (from < paragraph->Length())
					id = run_attributes_at(paragraph, from).change;
				if (id == 0 && from > 0)
					id = paragraph->AttributesAt(from).change;
				if (id == 0 && from == paragraph->Length())
					id = paragraph->Attributes().change;
				if (id != 0)
					ids.insert(id);
				break;
			}
			int32 offset = 0;
			for (int32 r = 0; r < paragraph->CountRuns(); r++) {
				int32 length = paragraph->RunAt(r)->Length();
				int32 change = paragraph->RunAt(r)->Attributes().change;
				if (change != 0 && std::min(offset + length, to)
						> std::max(offset, from))
					ids.insert(change);
				offset += length;
			}
			if (b < last && paragraph->Attributes().change != 0)
				ids.insert(paragraph->Attributes().change);
		}
		if (ids.empty())
			return NULL;
		BDocument work(*document);
		document_location where = flow_start(range.start);
		BFlow* changedFlow = work.FlowAt(where);
		int32 countBefore = flow->CountBlocks();
		if (changedFlow == NULL
			|| !review_flow(&work, changedFlow, &ids, accept))
			return NULL;
		prune_changes(&work);
		// The caret stays where the range started, inside the flow.
		int32 block = std::min(first, changedFlow->CountBlocks() - 1);
		int32 offset = range.start.offset;
		BBlock* at = changedFlow->BlockAt(block);
		if (at->Kind() == B_PARAGRAPH_BLOCK)
			offset = std::min(offset, static_cast<BParagraph*>(at)->Length());
		else
			offset = 0;
		document_extent after = caret_in(range.start, block, offset);
		return _FlowEdit(document, &work, where, 0, countBefore,
			changedFlow->CountBlocks(), _range, after, B_EDIT_REVIEW);
	}

	// Every flow of the document, one after the other.
	std::vector<document_location> flows;
	for (int32 s = 0; s < document->CountSections(); s++) {
		for (int32 f = 0; f < kReviewFlowCount; f++) {
			document_location where = {};
			where.section = s;
			where.flow = kReviewFlows[f];
			flows.push_back(where);
		}
	}
	for (int32 n = 0; n < document->CountNotes(); n++) {
		document_location where = {};
		where.flow = B_NOTE_FLOW;
		where.note = document->NoteIDAt(n);
		flows.push_back(where);
	}
	// Review 5.13: a flow without changes is not copied, and the copy
	// that was reviewed becomes the current one without another copy.
	std::unique_ptr<BDocument> current(
		new(kCountedNoThrow) BDocument(*document));
	if (current == NULL || current->InitCheck() != B_OK)
		return NULL;
	BDocumentEdit* edit = NULL;
	for (size_t i = 0; i < flows.size(); i++) {
		BFlow* before = current->FlowAt(flows[i]);
		if (before == NULL || !may_have_changes(before))
			continue;
		std::unique_ptr<BDocument> next(
			new(kCountedNoThrow) BDocument(*current));
		if (next == NULL || next->InitCheck() != B_OK) {
			delete edit;
			return NULL;
		}
		BFlow* flow = next->FlowAt(flows[i]);
		if (flow == NULL || !review_flow(next.get(), flow, NULL, accept))
			continue;
		BDocumentEdit* part = _FlowEdit(current.get(), next.get(), flows[i],
			0, before->CountBlocks(), flow->CountBlocks(), _range, _range,
			B_EDIT_REVIEW);
		if (part == NULL) {
			delete edit;
			return NULL;
		}
		edit = edit == NULL ? part : Join(edit, part);
		if (edit == NULL)
			return NULL;
		current.swap(next);
	}
	if (edit == NULL)
		return NULL;
	// No change is left: the list goes too.
	BDocument done(*current);
	prune_changes(&done);
	if (done.CountChanges() != current->CountChanges())
		edit = Join(edit, _SharedEdit(current.get(), &done, _range));
	if (edit == NULL)
		return NULL;
	// The selection may point past the end now: the caret goes to the
	// start of the body.
	edit->fData->selectionAfter = caret(0, B_BODY_FLOW, 0, 0);
	edit->fData->kind = B_EDIT_REVIEW;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::AcceptChanges(const BDocument* document,
	const document_extent& range)
{
	return _Review(document, range, true, false);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::RejectChanges(const BDocument* document,
	const document_extent& range)
{
	return _Review(document, range, false, false);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::AcceptAllChanges(const BDocument* document,
	const document_extent& selection)
{
	return _Review(document, selection, true, true);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::RejectAllChanges(const BDocument* document,
	const document_extent& selection)
{
	return _Review(document, selection, false, true);
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::InsertComment(const BDocument* document,
	const document_extent& _range, const char* author, time_t when,
	const char* text, int32* _id)
{
	document_extent range = ordered(_range);
	if (author == NULL || !valid_range(document, range))
		return NULL;
	BDocument changed(*document);
	int32 id = changed.AddComment(author, when, text);
	if (id == 0)
		return NULL;
	// The end first, so the start keeps its offset.
	character_attributes c = document->ParagraphAt(range.end)->AttributesAt(
		range.end.offset);
	c.field = B_FIELD_COMMENT_END;
	c.field_target = id;
	c.field_form = 0;
	c.link = 0;
	document_extent end = { range.end, range.end };
	BDocumentEdit* edit = Join(_SharedEdit(document, &changed, _range),
		InsertText(&changed, end, "\xEF\xBF\xBC", c, B_EDIT_INSERT));
	if (edit == NULL)
		return NULL;
	BDocument work(*document);
	if (edit->Do(&work) != B_OK) {
		delete edit;
		return NULL;
	}
	c = work.ParagraphAt(range.start)->AttributesAt(range.start.offset);
	c.field = B_FIELD_COMMENT_START;
	c.field_target = id;
	c.field_form = 0;
	c.link = 0;
	document_extent start = { range.start, range.start };
	edit = Join(edit, InsertText(&work, start, "\xEF\xBF\xBC", c,
		B_EDIT_INSERT));
	if (edit == NULL)
		return NULL;
	edit->fData->kind = B_EDIT_REVIEW;
	edit->fData->selectionAfter = _range;
	if (_id != NULL)
		*_id = id;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::ReplyToComment(const BDocument* document, int32 parent,
	const char* author, time_t when, const char* text,
	const document_extent& selection, int32* _id)
{
	if (document == NULL || author == NULL)
		return NULL;
	// Review 5.13: only the shared fields are copied; the edit changes
	// nothing else.
	std::unique_ptr<BDocument> owner(shared_copy(document));
	if (owner == NULL || owner->_CopyShared(*document) != B_OK)
		return NULL;
	BDocument& changed = *owner;
	int32 id = changed.AddComment(author, when, text, parent);
	if (id == 0)
		return NULL;
	BDocumentEdit* edit = _SharedEdit(document, &changed, selection);
	if (edit != NULL) {
		edit->fData->kind = B_EDIT_REVIEW;
		if (_id != NULL)
			*_id = id;
	}
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetCommentText(const BDocument* document, int32 id,
	const char* text, const document_extent& selection)
{
	if (document == NULL)
		return NULL;
	// Review 5.13: only the shared fields are copied; the edit changes
	// nothing else.
	std::unique_ptr<BDocument> owner(shared_copy(document));
	if (owner == NULL || owner->_CopyShared(*document) != B_OK)
		return NULL;
	BDocument& changed = *owner;
	if (changed.SetCommentText(id, text) != B_OK)
		return NULL;
	BDocumentEdit* edit = _SharedEdit(document, &changed, selection);
	if (edit != NULL)
		edit->fData->kind = B_EDIT_REVIEW;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetCommentResolved(const BDocument* document, int32 id,
	bool resolved, const document_extent& selection)
{
	if (document == NULL)
		return NULL;
	// Review 5.13: only the shared fields are copied; the edit changes
	// nothing else.
	std::unique_ptr<BDocument> owner(shared_copy(document));
	if (owner == NULL || owner->_CopyShared(*document) != B_OK)
		return NULL;
	BDocument& changed = *owner;
	if (changed.SetCommentResolved(id, resolved) != B_OK)
		return NULL;
	BDocumentEdit* edit = _SharedEdit(document, &changed, selection);
	if (edit != NULL)
		edit->fData->kind = B_EDIT_REVIEW;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::RemoveComment(const BDocument* document, int32 id,
	const document_extent& selection)
{
	if (document == NULL)
		return NULL;
	document_extent extent;
	bool placed = document->GetCommentExtent(id, &extent) == B_OK;
	// Review 5.13: only the shared fields are copied; the edit changes
	// nothing else.
	std::unique_ptr<BDocument> owner(shared_copy(document));
	if (owner == NULL || owner->_CopyShared(*document) != B_OK)
		return NULL;
	BDocument& changed = *owner;
	if (changed.RemoveComment(id) != B_OK)
		return NULL;
	// Its replies go with it, and (review 4.18) the replies to those.
	std::set<int32> gone;
	gone.insert(id);
	for (bool removed = true; removed;) {
		removed = false;
		for (int32 i = changed.CountComments() - 1; i >= 0; i--) {
			int32 reply = changed.CommentIDAt(i);
			int32 parent = 0;
			changed.GetComment(reply, NULL, NULL, NULL, &parent, NULL);
			if (parent != 0 && gone.find(parent) != gone.end()
				&& changed.RemoveComment(reply) == B_OK) {
				gone.insert(reply);
				removed = true;
			}
		}
	}
	BDocumentEdit* edit = _SharedEdit(document, &changed, selection);
	if (edit == NULL)
		return NULL;
	edit->fData->kind = B_EDIT_REVIEW;
	if (!placed)
		return edit;
	// Its marks: the end first, then the start.
	BDocument work(*document);
	edit->Do(&work);
	document_extent end = { extent.end, extent.end };
	end.start.offset -= 3;
	edit = Join(edit, DeleteRange(&work, end));
	if (edit == NULL)
		return NULL;
	work = *document;
	edit->Do(&work);
	document_extent start = { extent.start, extent.start };
	start.end.offset += 3;
	edit = Join(edit, DeleteRange(&work, start));
	if (edit != NULL) {
		edit->fData->kind = B_EDIT_REVIEW;
		edit->fData->selectionAfter = selection;
	}
	return edit;
}


// #pragma mark - equations (format version 7)


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::InsertEquation(const BDocument* document,
	const document_extent& range, const BEquation& equation,
	const character_attributes& attributes, int32* _id)
{
	if (!valid_range(document, ordered(range)))
		return NULL;
	// The text takes no tracked change from the caret, as in InsertText().
	character_attributes c = attributes;
	c.change = 0;
	c.field = B_FIELD_EQUATION;
	c.field_target = 0;
	c.field_form = 0;
	c.link = 0;
	BDocumentEdit* edit = _InsertText(document, range, "\xef\xbf\xbc", c,
		B_EDIT_INSERT, &equation);
	if (edit == NULL) {
		// Check of round 8, N43: past kMaxEquations or kMaxKeptBytes, or
		// out of memory: the caller is told so.
		count_no_memory();
		return NULL;
	}
	// The equation's ID in the document: the field just before the caret.
	int32 id = 0;
	const Data* data = edit->fData;
	int32 index = position_block(data->selectionAfter.end) - data->first;
	if (index >= 0 && index < (int32)data->after.size()
		&& data->after[index]->Kind() == B_PARAGRAPH_BLOCK) {
		const BParagraph* p = static_cast<const BParagraph*>(
			data->after[index]);
		const character_attributes& field
			= p->AttributesAt(data->selectionAfter.end.offset);
		if (field.field == B_FIELD_EQUATION)
			id = field.field_target;
	}
	if (id == 0) {
		// The copy into the document failed (kMaxEquations).
		delete edit;
		count_no_memory();
		return NULL;
	}
	edit->fData->kind = B_EDIT_INSERT;
	if (_id != NULL)
		*_id = id;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::SetEquation(const BDocument* document, int32 id,
	const BEquation& equation, const document_extent& selection)
{
	if (document == NULL || document->GetEquation(id, NULL) != B_OK)
		return NULL;
	BDocument* changed = shared_copy(document);
	if (changed == NULL)
		return NULL;
	status_t status = changed->_CopyShared(*document);
	if (status == B_OK)
		status = changed->SetEquation(id, equation);
	if (status == B_NO_MEMORY)
		count_no_memory();
	BDocumentEdit* edit = status == B_OK
		? _SharedEdit(document, changed, selection) : NULL;
	delete changed;
	if (edit == NULL)
		return NULL;
	edit->fData->kind = B_EDIT_EQUATION;
	edit->fData->equation = id;
	return edit;
}


// #pragma mark - B31: the public calls


/*static*/ BDocumentEdit*
BDocumentEdit::ReplaceRange(const BDocument* document,
	const document_range& range, const BDocument* fragment,
	document_edit_kind kind)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::ReplaceRange(document, range, fragment, kind);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertText(const BDocument* document,
	const document_range& range, const char* text,
	const character_attributes& attributes, document_edit_kind kind)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::InsertText(
			document, range, text, attributes, kind);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::DeleteRange(const BDocument* document,
	const document_range& range)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::DeleteRange(document, range);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetCharacterAttributes(const BDocument* document,
	const document_range& range, const character_attributes& attributes,
	uint32 mask)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetCharacterAttributes(
			document, range, attributes, mask);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetParagraphAttributes(const BDocument* document,
	const document_range& range, const paragraph_attributes& attributes,
	uint32 mask)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetParagraphAttributes(
			document, range, attributes, mask);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetTabStops(const BDocument* document,
	const document_range& range, const tab_stop* stops, int32 count)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetTabStops(document, range, stops, count);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetPageSetup(const BDocument* document, int32 section,
	const page_setup& setup)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetPageSetup(document, section, setup);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetParagraphStyle(const BDocument* document,
	const document_extent& range, int32 style)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetParagraphStyle(document, range, style);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetCharacterStyle(const BDocument* document,
	const document_extent& range, int32 style)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetCharacterStyle(document, range, style);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetStyle(const BDocument* document, const BStyle& style,
	const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetStyle(document, style, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::RemoveStyle(const BDocument* document, int32 id,
	const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::RemoveStyle(document, id, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::StartList(const BDocument* document,
	const document_extent& range, const list_format* levels, int32 count)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::StartList(document, range, levels, count);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetList(const BDocument* document, const document_extent& range,
	int32 list, int32 level)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetList(document, range, list, level);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::ReplaceRange(const BDocument* document,
	const document_extent& range, const BDocument* fragment,
	document_edit_kind kind)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::ReplaceRange(document, range, fragment, kind);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertText(const BDocument* document,
	const document_extent& range, const char* text,
	const character_attributes& attributes, document_edit_kind kind)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::InsertText(
			document, range, text, attributes, kind);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::DeleteRange(const BDocument* document,
	const document_extent& range)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::DeleteRange(document, range);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetCharacterAttributes(const BDocument* document,
	const document_extent& range, const character_attributes& attributes,
	uint32 mask)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetCharacterAttributes(
			document, range, attributes, mask);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetParagraphAttributes(const BDocument* document,
	const document_extent& range, const paragraph_attributes& attributes,
	uint32 mask)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetParagraphAttributes(
			document, range, attributes, mask);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetTabStops(const BDocument* document,
	const document_extent& range, const tab_stop* stops, int32 count)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetTabStops(document, range, stops, count);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::Join(BDocumentEdit* first, BDocumentEdit* second)
{
	Impl::Begin();
	if (first != NULL && first->InitCheck() != B_OK) {
		delete second;
		return first;
	}
	if (second != NULL && second->InitCheck() != B_OK) {
		delete first;
		return second;
	}
	return Impl::Result(guarded([&]() {
		return Impl::Join(first, second);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertBlock(const BDocument* document,
	const document_extent& range, const BBlock* block)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::InsertBlock(document, range, block);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::ReplaceBlock(const BDocument* document,
	const document_location& position, const BBlock* block,
	const document_extent& before, const document_extent& after)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::ReplaceBlock(
			document, position, block, before, after);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertSection(const BDocument* document,
	const document_location& position)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::InsertSection(document, position);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::RemoveSection(const BDocument* document, int32 section)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::RemoveSection(document, section);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertNote(const BDocument* document,
	const document_extent& range, note_kind kind,
	const character_attributes& attributes)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::InsertNote(document, range, kind, attributes);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetLink(const BDocument* document, const document_extent& range,
	const char* url)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetLink(document, range, url);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertBookmark(const BDocument* document,
	const document_extent& range, const char* name,
	const character_attributes& attributes)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::InsertBookmark(
			document, range, name, attributes);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetHyphenation(const BDocument* document, bool hyphenate,
	const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetHyphenation(document, hyphenate, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetDocumentLanguage(const BDocument* document,
	const char* language, const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetDocumentLanguage(
			document, language, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertObject(const BDocument* document,
	const document_location& position, const BBlock* block)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::InsertObject(document, position, block);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetTrackChanges(const BDocument* document, bool track,
	const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetTrackChanges(document, track, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::TrackedInsertText(const BDocument* document,
	const document_extent& range, const char* text,
	const character_attributes& attributes, const char* author, time_t when,
	document_edit_kind kind)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::TrackedInsertText(
			document, range, text, attributes, author, when, kind);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::TrackedReplaceRange(const BDocument* document,
	const document_extent& range, const BDocument* fragment, const char* author,
	time_t when)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::TrackedReplaceRange(
			document, range, fragment, author, when);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::TrackedDeleteRange(const BDocument* document,
	const document_extent& range, const char* author, time_t when, bool forward)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::TrackedDeleteRange(
			document, range, author, when, forward);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::TrackFormat(const BDocument* document, BDocumentEdit* edit,
	const char* author, time_t when)
{
	Impl::Begin();
	if (edit != NULL && edit->InitCheck() != B_OK) {
		return edit;
	}
	return Impl::Result(guarded([&]() {
		return Impl::TrackFormat(document, edit, author, when);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::AcceptChanges(const BDocument* document,
	const document_extent& range)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::AcceptChanges(document, range);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::RejectChanges(const BDocument* document,
	const document_extent& range)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::RejectChanges(document, range);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::AcceptAllChanges(const BDocument* document,
	const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::AcceptAllChanges(document, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::RejectAllChanges(const BDocument* document,
	const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::RejectAllChanges(document, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertComment(const BDocument* document,
	const document_extent& range, const char* author, time_t when,
	const char* text, int32* _id)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::InsertComment(
			document, range, author, when, text, _id);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::ReplyToComment(const BDocument* document, int32 parent,
	const char* author, time_t when, const char* text,
	const document_extent& selection, int32* _id)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::ReplyToComment(
			document, parent, author, when, text, selection, _id);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetCommentText(const BDocument* document, int32 id,
	const char* text, const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetCommentText(document, id, text, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetCommentResolved(const BDocument* document, int32 id,
	bool resolved, const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetCommentResolved(
			document, id, resolved, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::RemoveComment(const BDocument* document, int32 id,
	const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::RemoveComment(document, id, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::InsertEquation(const BDocument* document,
	const document_extent& range, const BEquation& equation,
	const character_attributes& attributes, int32* _id)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::InsertEquation(
			document, range, equation, attributes, _id);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::SetEquation(const BDocument* document, int32 id,
	const BEquation& equation, const document_extent& selection)
{
	Impl::Begin();
	return Impl::Result(guarded([&]() {
		return Impl::SetEquation(document, id, equation, selection);
	}));
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::Failed(status_t status)
{
	BDocumentEdit* edit = new(std::nothrow) BDocumentEdit;
	if (edit != NULL && edit->fData != NULL)
		edit->fData->status = status;
	return edit;
}


/*static*/ BDocumentEdit*
BDocumentEdit::Impl::Result(BDocumentEdit* edit)
{
	status_t reason = sReason;
	sReason = B_OK;
	if (edit != NULL)
		return edit;
	return Failed(reason != B_OK ? reason : B_BAD_VALUE);
}


/*static*/ void
BDocumentEdit::Impl::Begin()
{
	sReason = B_OK;
}


status_t
BDocumentEdit::InitCheck() const
{
	return fData == NULL ? B_NO_MEMORY : fData->status;
}

}	// namespace BDocumentKit
