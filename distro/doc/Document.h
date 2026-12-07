/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_DOCUMENT_H
#define _R5_DOCUMENT_H


#include <String.h>

#include <time.h>

#include <document/DocumentDefs.h>


class BMallocIO;
class BMessage;
class BPositionIO;
struct text_run_array;


namespace BDocumentKit {


class BEquation;
class BFlow;
class BParagraph;
class BSection;
class BStyle;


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
			// Format version 5. A document's subject and keywords, as
			// Word's core properties and ODF's meta.xml keep them.
			const char*			Subject() const;
			void				SetSubject(const char* subject);
			const char*			Keywords() const;
			void				SetKeywords(const char* keywords);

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

			// The text of `range`, paragraphs separated by '\n'; a table
			// in it gives its cells, separated by '\t', a row per line.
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
			// paragraph attributes and highlight are not in that format; a
			// list item starts with its label, and a field is left out (a
			// note is "[1]", its text after the document; format version 3).
			// The caller frees *runs with BTextView::FreeRunArray(); runs may
			// be NULL for the text alone.
			status_t			GetStyledText(BString* text,
									text_run_array** runs) const;
			status_t			SetToStyledText(const char* text,
									int32 length,
									const text_run_array* runs);
			// Added 6 Dec 2026. The same, with the runs flattened as
			// BTextView::FlattenRunArray() writes them (the "STYL" part of
			// styled text and the "styles" attribute). These need no
			// app_server, so a program without a BApplication may call
			// them; a family is kept by its name. runs may be NULL.
			status_t			GetFlattenedStyledText(BString* text,
									BMallocIO* runs) const;
			status_t			SetToFlattenedStyledText(const char* text,
									int32 length, const void* runs,
									size_t size);

			// The part of the document in `range` as a document of its own
			// (one section with the page of the first), for the clipboard
			// and for ReplaceRange(). Tables and images are copied whole.
			// A range in a table cell copies from that cell.
			status_t			CopyRange(const document_range& range,
									BDocument* fragment) const;

			BDocument&			operator=(const BDocument& other);

	// Format version 2.

			// The paragraph at a position in any flow, also in a table
			// cell; NULL when the block is a table or an image.
			BParagraph*			ParagraphAt(
									const document_location& position) const;
			BFlow*				FlowAt(int32 section, int32 flow) const;

			// Styles, by ID. AddStyle() gives the style a new ID and
			// returns it (0 on error); SetStyle() replaces the style with
			// the same ID. Paragraphs and runs keep their looks resolved;
			// ApplyStyles() resolves one paragraph again from its styles
			// and the fields set by hand.
			int32				CountStyles() const;
			const BStyle*		StyleAt(int32 index) const;
			const BStyle*		FindStyle(int32 id) const;
			const BStyle*		FindStyle(const char* name,
									style_kind kind) const;
			int32				AddStyle(const BStyle& style);
			status_t			SetStyle(const BStyle& style);
			status_t			RemoveStyle(int32 id);
			// Title, Heading 1, Heading 2, Body text, Quote, Caption,
			// Strong and Emphasis, when the document has no styles.
			void				AddStandardStyles();
			void				ResolveStyle(int32 paragraphStyle,
									int32 characterStyle,
									paragraph_attributes* paragraph,
									character_attributes* character) const;
			void				ApplyStyles(BParagraph* paragraph) const;
			// Changes whenever a style or the default look changes, also
			// when another document is copied in: a window fills its
			// style lists again only then.
			uint32				StyleRevision() const;

			// Lists, by ID, each with B_LIST_LEVELS levels.
			int32				CountLists() const;
			int32				ListAt(int32 index) const;
			int32				AddList(const list_format* levels,
									int32 count);
			status_t			GetList(int32 id, list_format* levels) const;
			status_t			SetList(int32 id, const list_format* levels,
									int32 count);
			status_t			RemoveList(int32 id);
			// The label of a paragraph in a list: "•", "3." or "b.";
			// empty when it is in no list.
			status_t			GetListLabel(
									const document_location& paragraph,
									BString* label) const;

			// Start(), End(), GetText() and CopyRange() for any flow.
			document_location	StartLocation() const;
			document_location	EndLocation() const;
			void				GetText(const document_extent& range,
									BString* text) const;
			status_t			CopyRange(const document_extent& range,
									BDocument* fragment) const;

			// Format version 2, tables: the flow a location is in, the
			// cell of a table when `cell` is not 0, else the body, header
			// or footer of its section.
			BFlow*				FlowAt(const document_location& position)
									const;

	// Format version 3. Links, bookmarks and notes are kept with the styles
	// and lists; a change of them is a BDocumentEdit like a style change.

			// Links, by ID: a URL, or "#name" for a bookmark. AddLink()
			// returns the ID the URL already has, or a new one (0 on
			// error); FindLink() returns 0 when the URL has none.
			int32				AddLink(const char* url);
			const char*			LinkAt(int32 id) const;
			int32				FindLink(const char* url) const;

			// Bookmarks, by ID: a name. The place of a bookmark is its
			// B_FIELD_BOOKMARK run (BDocumentEdit::InsertBookmark()).
			int32				AddBookmark(const char* name);
			const char*			BookmarkName(int32 id) const;
			int32				FindBookmark(const char* name) const;
			status_t			GetBookmarkLocation(int32 id,
									document_location* location) const;
			status_t			RemoveBookmark(int32 id);
			int32				CountBookmarks() const;
			int32				BookmarkIDAt(int32 index) const;

			// Footnotes and endnotes, by ID: each a flow of its own
			// (B_NOTE_FLOW) with at least one paragraph. Its number is its
			// place among the B_FIELD_NOTE runs of its kind.
			int32				AddNote(note_kind kind);
			BFlow*				NoteAt(int32 id) const;
			note_kind			NoteKind(int32 id) const;
			status_t			RemoveNote(int32 id);
			int32				CountNotes() const;
			int32				NoteIDAt(int32 index) const;

	// Spelling Kit (R5 round 5): the layout may break words at the end of a
	// line with a hyphen (BSpellingKit::BHyphenator). Off by default, as in
	// Word and LibreOffice; a paragraph with B_DONT_HYPHENATE is left out.

			bool				Hyphenation() const;
			void				SetHyphenation(bool hyphenate);

	// Format version 4 (R5 round 6): tracked changes and comments. They are
	// kept with the styles and lists, so a change of them is a
	// BDocumentEdit like a style change.

			// Whether a program records what is typed, deleted and
			// formatted as tracked changes (BDocumentEdit::Tracked...()).
			bool				TrackChanges() const;
			void				SetTrackChanges(bool track);

			// Tracked changes, by ID: who made it and when, and what it did
			// (B_CHANGE_INSERT, B_CHANGE_DELETE, B_CHANGE_FORMAT). The text
			// and the paragraphs it touched carry the ID in `change`.
			int32				AddChange(uint32 what, const char* author,
									time_t when);
			status_t			GetChange(int32 id, uint32* what,
									BString* author, time_t* when) const;
			status_t			SetChangeKind(int32 id, uint32 what);
			// The look before a format change, of text or of a paragraph.
			status_t			SetChangeFormat(int32 id,
									const character_attributes& before);
			status_t			SetChangeFormat(int32 id,
									const paragraph_attributes& before);
			bool				GetChangeFormat(int32 id,
									character_attributes* before) const;
			bool				GetChangeFormat(int32 id,
									paragraph_attributes* before) const;
			status_t			RemoveChange(int32 id);
			int32				CountChanges() const;
			int32				ChangeIDAt(int32 index) const;
			// Every author of a change or a comment, in the order they
			// first appear: a program gives each one a colour by its place.
			int32				AuthorIndex(const char* author) const;

			// Comments, by ID: plain text, one paragraph per line, by an
			// author at a time. A comment on the text has a
			// B_FIELD_COMMENT_START and a B_FIELD_COMMENT_END run; a reply
			// has `parent`, the comment it answers, and no runs.
			int32				AddComment(const char* author, time_t when,
									const char* text, int32 parent = 0);
			status_t			GetComment(int32 id, BString* author,
									time_t* when, BString* text,
									int32* parent, bool* resolved) const;
			status_t			SetCommentText(int32 id, const char* text);
			status_t			SetCommentResolved(int32 id, bool resolved);
			status_t			RemoveComment(int32 id);
			int32				CountComments() const;
			int32				CommentIDAt(int32 index) const;
			// From its start run to its end run; B_NAME_NOT_FOUND for a
			// reply or a comment whose runs are gone.
			status_t			GetCommentExtent(int32 id,
									document_extent* extent) const;

	// Format version 5: what a translator read and this kit has no place
	// for, kept so that saving in the same format writes it back. A
	// program shows the text and leaves the rest alone.

			// A kept piece, by ID: the text it shows and what it is
			// (B_KEPT_BLOCK, B_KEPT_EQUATION, B_KEPT_FIELD, B_KEPT_CONTROL,
			// B_KEPT_FORM). On the text it is a B_FIELD_KEPT run, or a
			// B_FIELD_KEPT_START and a B_FIELD_KEPT_END run around text
			// the person can edit; field_target is the ID. Returns 0 when
			// the kept material is past kMaxKeptBytes.
			int32				AddKept(const char* text, uint32 flags);
			status_t			GetKept(int32 id, BString* text,
									uint32* flags) const;
			// Its markup in one format ("docx", "odt"), as the translator
			// of that format read it, and the package parts it refers to
			// (`links`: the translator's own notation). A writer of a
			// format the piece has no markup for writes the text.
			status_t			SetKeptMarkup(int32 id, const char* format,
									const char* markup,
									const char* links = NULL);
			bool				GetKeptMarkup(int32 id, const char* format,
									BString* markup,
									BString* links = NULL) const;
			// A copy of a kept piece of `other`, with a new ID here.
			int32				CopyKept(const BDocument& other, int32 id);
			status_t			RemoveKept(int32 id);
			int32				CountKept() const;
			int32				KeptIDAt(int32 index) const;

			// Files of a package the translator of `format` does not read,
			// kept as read: the path in the package, a media type, how the
			// package refers to it (`reference`, the translator's own
			// notation) and the bytes. Adding a path that is there replaces
			// it. B_NO_MEMORY past kMaxKeptBytes.
			status_t			AddKeptPart(const char* format,
									const char* path, const char* type,
									const char* reference, const void* data,
									size_t size);
			int32				CountKeptParts() const;
			status_t			GetKeptPart(int32 index, BString* format,
									BString* path, BString* type,
									BString* reference, const void** data,
									size_t* size) const;
			void				RemoveKeptParts();

			// A text watermark behind every page; an empty text is none.
			const char*			Watermark(
									watermark_format* format = NULL) const;
			void				SetWatermark(const char* text,
									const watermark_format* format = NULL);

	// Format version 7: equations. On the text an equation is a
	// B_FIELD_EQUATION run; field_target is its ID.

			// Returns the ID, or 0 past kMaxEquations or kMaxKeptBytes.
			int32				AddEquation(const BEquation& equation);
			status_t			GetEquation(int32 id,
									BEquation* equation) const;
			status_t			SetEquation(int32 id,
									const BEquation& equation);
			// A copy of an equation of `other`, with a new ID here.
			int32				CopyEquation(const BDocument& other,
									int32 id);
			status_t			RemoveEquation(int32 id);
			int32				CountEquations() const;
			int32				EquationIDAt(int32 index) const;

private:
	friend class BDocumentEdit;

			status_t			_ArchiveShared(BMessage* archive) const;
			status_t			_SetShared(const BMessage* archive);
			void				_ApplyAllStyles();
			void				_StylesChanged();
			void				_EnsureParagraphs();
			// The tracked changes, comments and their switch of `other`
			// (round 6).
			void				_CopyReview(const BDocument& other);
			// The fields _ArchiveShared() writes and the default text of
			// `other`, without its sections and kept parts: all that an edit
			// of a few blocks needs beside them.
			status_t			_CopyShared(const BDocument& other);

			struct Data;

			Data*				fData;
			uint32				_reserved[4];
};


// Added 4 Dec 2026. A text_run_array from `size` bytes of flattened runs
// (BTextView::FlattenRunArray(), the "text_run_array" of the clipboard and
// of styled text), or NULL when they are not that. The number of runs is
// checked against `size` first, which BTextView::UnflattenRunArray() does
// not. Free it with BTextView::FreeRunArray().
text_run_array*		unflatten_run_array(const void* data, size_t size);


}	// namespace BDocumentKit


#endif	// _R5_DOCUMENT_H
