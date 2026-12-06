/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_DOCUMENT_EDIT_H
#define _R5_DOCUMENT_EDIT_H


#include <SupportDefs.h>

#include <time.h>

#include <document/DocumentDefs.h>


namespace BDocumentKit {


class BBlock;
class BDocument;
class BEquation;
class BStyle;


enum document_edit_kind {
	B_EDIT_TYPING			= 1,
	B_EDIT_INSERT			= 2,	// paste, drop, a line break
	B_EDIT_DELETE			= 3,
	B_EDIT_CHARACTERS		= 4,	// font, size, bold, colour, ...
	B_EDIT_PARAGRAPHS		= 5,	// alignment, spacing, indents, tabs
	B_EDIT_PAGE				= 6,	// page size, orientation, margins
	B_EDIT_STYLES			= 7,	// a style set, changed or removed
	B_EDIT_LISTS			= 8,	// paragraphs into or out of a list
	B_EDIT_BLOCKS			= 9,	// a table or an image added, changed
									// or removed
	// Format version 3:
	B_EDIT_SECTIONS			= 10,	// a section break added or removed
	B_EDIT_REFERENCES		= 11,	// a link, bookmark or note added
	// Format version 4:
	B_EDIT_REVIEW			= 12,	// tracked changes accepted or rejected,
									// comments added, changed or removed
	// Format version 7:
	B_EDIT_EQUATION			= 13	// typing in an equation
};


// One change of a document that can be undone. Made by the static calls
// from the document as it is now, then given to BEditHistory::Do(), which
// applies it. Each edit keeps the blocks before and after, and the
// selection before and after, so Undo() and Do() can run any number of
// times. NULL when the range is not in the document.
class BDocumentEdit {
public:
								~BDocumentEdit();

	// Replaces `range` with the paragraphs of `fragment` (NULL: deletes
	// it). The first and last paragraph of the fragment join the text
	// around the range.
	static	BDocumentEdit*		ReplaceRange(const BDocument* document,
									const document_range& range,
									const BDocument* fragment,
									document_edit_kind kind = B_EDIT_INSERT);
	// `text` may hold '\n', which starts a new paragraph.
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
	// Every paragraph the range touches.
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

	// Format version 2. A range is in one flow of one section.

	// The paragraphs in `range` get the paragraph style; what was set on
	// the paragraphs by hand goes, what was set on the text stays.
	static	BDocumentEdit*		SetParagraphStyle(const BDocument* document,
									const document_extent& range,
									int32 style);
	// The text in `range` gets the character style (0: none).
	static	BDocumentEdit*		SetCharacterStyle(const BDocument* document,
									const document_extent& range,
									int32 style);
	// Adds the style (ID 0) or changes the style with its ID, and gives
	// every paragraph its new look. `selection` is kept for undo.
	static	BDocumentEdit*		SetStyle(const BDocument* document,
									const BStyle& style,
									const document_extent& selection);
	static	BDocumentEdit*		RemoveStyle(const BDocument* document,
									int32 id,
									const document_extent& selection);
	// The paragraphs in `range` go into a new list with these levels at
	// level 0, or with `levels` NULL out of their list.
	static	BDocumentEdit*		StartList(const BDocument* document,
									const document_extent& range,
									const list_format* levels, int32 count);
	// The paragraphs in `range` go into an existing list at `level`.
	static	BDocumentEdit*		SetList(const BDocument* document,
									const document_extent& range,
									int32 list, int32 level);

			document_edit_kind	Kind() const;
			status_t			Do(BDocument* document) const;
			status_t			Undo(BDocument* document) const;
			// Takes `next` into this edit when both are typing in the same
			// word, so Undo removes a word at a time. Returns true when it
			// did; `next` is then not needed.
			bool				Merge(const BDocumentEdit* next);

			const document_range& SelectionBefore() const;
			const document_range& SelectionAfter() const;

	// The round 1 calls above for any flow (format version 2).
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
			const document_extent& ExtentBefore() const;
			const document_extent& ExtentAfter() const;

	// One edit that does `first` and then `second`, and undoes them in
	// the other order: one undo step. `second` is made for the document
	// as `first` leaves it. Takes both; NULL when either is NULL.
	static	BDocumentEdit*		Join(BDocumentEdit* first,
									BDocumentEdit* second);

	// A table or an image in place of `range`, which is not in a table
	// cell: the text before the range stays a paragraph (unless it is
	// empty), the text after it starts the paragraph after the block, where
	// the caret goes.
	static	BDocumentEdit*		InsertBlock(const BDocument* document,
									const document_extent& range,
									const BBlock* block);
	// The table or image at `position` (`block` of a flow, not in a cell)
	// becomes a copy of `block`, or goes with `block` NULL. Every change of
	// a table or an image is one such edit. `before` and `after` are the
	// selections for Undo and Do.
	static	BDocumentEdit*		ReplaceBlock(const BDocument* document,
									const document_location& position,
									const BBlock* block,
									const document_extent& before,
									const document_extent& after);

	// Format version 3.

	// A section break at `position` in the body (not in a table cell):
	// the text after it starts a new section with the same page setup,
	// on a new page; the caret goes there.
	static	BDocumentEdit*		InsertSection(const BDocument* document,
									const document_location& position);
	// The section break before section `section` (1 or more) goes: its
	// body joins the section before, which keeps its page setup.
	static	BDocumentEdit*		RemoveSection(const BDocument* document,
									int32 section);
	// A footnote or endnote: its number (a B_FIELD_NOTE run with
	// `attributes`) in place of `range`, and an empty note, where the
	// caret goes.
	static	BDocumentEdit*		InsertNote(const BDocument* document,
									const document_extent& range,
									note_kind kind,
									const character_attributes& attributes);
	// The text in `range` links to `url` (a URL, or "#name" for a
	// bookmark); NULL or "" removes the link.
	static	BDocumentEdit*		SetLink(const BDocument* document,
									const document_extent& range,
									const char* url);
	// A bookmark named `name` at the start of `range`; NULL when the
	// document has a bookmark of that name in its text.
	static	BDocumentEdit*		InsertBookmark(const BDocument* document,
									const document_extent& range,
									const char* name,
									const character_attributes& attributes);

	// Spelling Kit (R5 round 5): BDocument::SetHyphenation().
	static	BDocumentEdit*		SetHyphenation(const BDocument* document,
									bool hyphenate,
									const document_extent& selection);
	// BDocument::SetLanguage(), undoable.
	static	BDocumentEdit*		SetDocumentLanguage(
									const BDocument* document,
									const char* language,
									const document_extent& selection);
	// A table, image, shape or chart at `position.block` of the flow
	// (not in a cell, and not in a note). The index may be CountBlocks(),
	// which puts it at the end. The selection after is that block.
	static	BDocumentEdit*		InsertObject(const BDocument* document,
									const document_location& position,
									const BBlock* block);

	// Format version 4 (R5 round 6): tracked changes and comments.

	// BDocument::SetTrackChanges(), undoable.
	static	BDocumentEdit*		SetTrackChanges(const BDocument* document,
									bool track,
									const document_extent& selection);
	// Typing and pasting as a tracked change: the new text and the new
	// paragraph ends are an insertion by `author`. Text typed next to the
	// author's own insertion joins it. A selection is deleted first, as
	// TrackedDeleteRange() does, and the new text follows it.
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
	// Deleting as a tracked change: the text and the paragraph ends stay,
	// marked as deleted, until the change is accepted. The author's own
	// insertions are deleted at once. Tables and pictures in the range
	// stay as they are. The caret goes to the start of the range, or with
	// `forward` (the Delete key) to its end.
	static	BDocumentEdit*		TrackedDeleteRange(const BDocument* document,
									const document_extent& range,
									const char* author, time_t when,
									bool forward = false);
	// Takes an edit that changes the look of text or paragraphs
	// (SetCharacterAttributes(), SetParagraphAttributes(), the style and
	// list calls) and returns one that also records the look before as a
	// format change by `author`. An edit that changes more than the look
	// comes back as it is.
	static	BDocumentEdit*		TrackFormat(const BDocument* document,
									BDocumentEdit* edit, const char* author,
									time_t when);
	// Accepts or rejects every tracked change that the range touches (at a
	// caret: the change there), everywhere it is in that flow. Accepting
	// an insertion or a change of look keeps it; accepting a deletion
	// removes the text. Rejecting does the opposite. NULL when there is no
	// change.
	static	BDocumentEdit*		AcceptChanges(const BDocument* document,
									const document_extent& range);
	static	BDocumentEdit*		RejectChanges(const BDocument* document,
									const document_extent& range);
	// Every tracked change of the document: the body, headers, footers,
	// notes and table cells.
	static	BDocumentEdit*		AcceptAllChanges(const BDocument* document,
									const document_extent& selection);
	static	BDocumentEdit*		RejectAllChanges(const BDocument* document,
									const document_extent& selection);
	// A comment on the text of `range` (at a caret: a point). `*_id` gets
	// its ID.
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
	// The comment, its replies, and its runs in the text.
	static	BDocumentEdit*		RemoveComment(const BDocument* document,
									int32 id,
									const document_extent& selection);

	// Format version 7 (R5 round 8): equations.

	// An equation (a B_FIELD_EQUATION run with `attributes`) in place of
	// `range`. `*_id` gets its ID.
	static	BDocumentEdit*		InsertEquation(const BDocument* document,
									const document_extent& range,
									const BEquation& equation,
									const character_attributes& attributes,
									int32* _id = NULL);
	// The equation `id` changes to `equation`. Edits of the same equation
	// one after another are one undo step (B_EDIT_EQUATION).
	static	BDocumentEdit*		SetEquation(const BDocument* document,
									int32 id, const BEquation& equation,
									const document_extent& selection);

private:
			struct Data;

	// An edit of the links, bookmarks, notes, styles and lists alone: from
	// those of `document` to those of `changed`.
	static	BDocumentEdit*		_SharedEdit(const BDocument* document,
									const BDocument* changed,
									const document_extent& selection);
	// The body selection runs across section breaks: one undo step.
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
	// Blocks `first` to `first + countBefore` of the flow of `where` in
	// `document` give way to `first` to `first + countAfter` of the same
	// flow in `changed`, with the shared fields of both (round 6).
	static	BDocumentEdit*		_FlowEdit(const BDocument* document,
									const BDocument* changed,
									const document_location& where,
									int32 first, int32 countBefore,
									int32 countAfter,
									const document_extent& selectionBefore,
									const document_extent& selectionAfter,
									document_edit_kind kind);
	// Like _FlowEdit(), with the new blocks given (the edit takes them,
	// also when it fails) and `shared` a copy of the shared fields only
	// (BDocument::_CopyShared()).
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
									document_edit_kind kind);
			// ReplaceRange(); `keepReview` keeps the tracked changes and
			// comment runs of `fragment`, which a paste drops.
	static	BDocumentEdit*		_ReplaceRange(const BDocument* document,
									const document_extent& range,
									const BDocument* fragment,
									document_edit_kind kind,
									bool keepReview);
	static	BDocumentEdit*		_Review(const BDocument* document,
									const document_extent& range,
									bool accept, bool all);

								BDocumentEdit();
								BDocumentEdit(const BDocumentEdit&);
			BDocumentEdit&		operator=(const BDocumentEdit&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_DOCUMENT_EDIT_H
