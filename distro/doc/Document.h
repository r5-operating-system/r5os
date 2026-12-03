/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_DOCUMENT_H
#define _R5_DOCUMENT_H


#include <String.h>

#include <document/DocumentDefs.h>


class BMessage;
class BPositionIO;
struct text_run_array;


namespace BDocumentKit {


class BParagraph;
class BSection;


// A document of the Document Kit: its facts (title, author, language,
// status), the look of new text, and its sections. A program changes it
// with BDocumentEdit, so undo has no limit (BEditHistory). The R5 base
// format (R5_DOCUMENT_FORMAT) is this object, flattened.
class BDocument {
public:
								// One section with one empty paragraph.
								BDocument(const page_setup& setup,
									const character_attributes& text);
								BDocument(const BDocument& other);
								~BDocument();

			status_t			InitCheck() const;

			const char*			Title() const;
			void				SetTitle(const char* title);
			const char*			Author() const;
			void				SetAuthor(const char* author);
			const char*			Language() const;
			void				SetLanguage(const char* language);
			const char*			Status() const;
			void				SetStatus(const char* status);

			// The look of text where a run leaves a field empty.
			const character_attributes& DefaultAttributes() const;
			void				SetDefaultAttributes(
									const character_attributes& attributes);

			int32				CountSections() const;
			BSection*			SectionAt(int32 index) const;
			// Takes the section; index -1 appends.
			status_t			AddSection(BSection* section,
									int32 index = -1);
			BSection*			RemoveSection(int32 index);
			// A paragraph, or NULL when the block is something else.
			BParagraph*			ParagraphAt(int32 section,
									int32 block) const;

			// The start and the end of the whole document.
			document_position	Start() const;
			document_position	End() const;

			// The text of `range`, paragraphs separated by '\n'.
			void				GetText(const document_range& range,
									BString* text) const;
			// Words by the Unicode word rules (UAX #29), as the status line
			// and the Document:Words attribute count them.
			int32				CountWords() const;

			// The base format: the 16-byte header and the flattened
			// archive (docs/LIBR5.md, "Document Kit").
			status_t			Flatten(BPositionIO* stream) const;
			status_t			Unflatten(BPositionIO* stream);
			status_t			Archive(BMessage* archive) const;
			status_t			SetTo(const BMessage* archive);

			// B_STYLED_TEXT_FORMAT: text and Haiku's run array. Page,
			// paragraph attributes and highlight are not in that format.
			// The caller frees *runs with BTextView::FreeRunArray(); runs may
			// be NULL for the text alone.
			status_t			GetStyledText(BString* text,
									text_run_array** runs) const;
			status_t			SetToStyledText(const char* text,
									int32 length,
									const text_run_array* runs);

			// The part of the document in `range` as a document of its own
			// (one section with the page of the first), for the clipboard
			// and for ReplaceRange(). Blocks other than paragraphs are
			// copied whole.
			status_t			CopyRange(const document_range& range,
									BDocument* fragment) const;

			BDocument&			operator=(const BDocument& other);

private:
			struct Data;

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_DOCUMENT_H
