/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_DOCUMENT_EDIT_H
#define _R5_DOCUMENT_EDIT_H


#include <SupportDefs.h>

#include <document/DocumentDefs.h>


namespace BDocumentKit {


class BDocument;
class BStyle;


enum document_edit_kind {
	B_EDIT_TYPING			= 1,
	B_EDIT_INSERT			= 2,	// paste, drop, a line break
	B_EDIT_DELETE			= 3,
	B_EDIT_CHARACTERS		= 4,	// font, size, bold, colour, ...
	B_EDIT_PARAGRAPHS		= 5,	// alignment, spacing, indents, tabs
	B_EDIT_PAGE				= 6,	// page size, orientation, margins
	B_EDIT_STYLES			= 7,	// a style set, changed or removed
	B_EDIT_LISTS			= 8		// paragraphs into or out of a list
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
									const document_range& range,
									int32 style);
	// The text in `range` gets the character style (0: none).
	static	BDocumentEdit*		SetCharacterStyle(const BDocument* document,
									const document_range& range,
									int32 style);
	// Adds the style (ID 0) or changes the style with its ID, and gives
	// every paragraph its new look. `selection` is kept for undo.
	static	BDocumentEdit*		SetStyle(const BDocument* document,
									const BStyle& style,
									const document_range& selection);
	static	BDocumentEdit*		RemoveStyle(const BDocument* document,
									int32 id,
									const document_range& selection);
	// The paragraphs in `range` go into a new list with these levels at
	// level 0, or with `levels` NULL out of their list.
	static	BDocumentEdit*		StartList(const BDocument* document,
									const document_range& range,
									const list_format* levels, int32 count);
	// The paragraphs in `range` go into an existing list at `level`.
	static	BDocumentEdit*		SetList(const BDocument* document,
									const document_range& range,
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

private:
			struct Data;

								BDocumentEdit();
								BDocumentEdit(const BDocumentEdit&);
			BDocumentEdit&		operator=(const BDocumentEdit&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_DOCUMENT_EDIT_H
