/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_DOCUMENT_LAYOUT_H
#define WRITAN_DOCUMENT_LAYOUT_H


// A document laid out on pages: every paragraph's lines (TextLayout), the
// pages they fall on, and drawing a page. One coordinate space, the canvas,
// in points: the pages one under the other with a gap between them, each
// centred. The page view scales it to the screen; printing draws one page
// at its own origin.

#include <functional>
#include <map>
#include <memory>
#include <vector>

#include <Font.h>
#include <Message.h>
#include <Rect.h>

#include <document/Document.h>

#include "EquationLayout.h"
#include "FontFiles.h"
#include "TextLayout.h"


class BBitmap;
class BView;


namespace BDocumentKit {
	class BListNumbering;
	class BShapeBlock;
	class BTable;
}


namespace Writan {


using BDocumentKit::BDocument;
using BDocumentKit::character_attributes;
using BDocumentKit::document_location;
using BDocumentKit::document_extent;
using BDocumentKit::page_setup;


struct PageBox {
	int32			section;
	page_setup		setup;
	BRect			frame;			// on the canvas
	int32			firstLine;		// in the flat line list
	int32			lineCount;
	// The lines of the page's header and footer, after all body lines.
	int32			flowFirstLine;
	int32			flowLineCount;
	int32			number;			// the page number it shows
	// The footnotes at its foot, and where they start (from the page's
	// top).
	std::vector<int32> footnotes;
	float			noteTop = 0;
};


class DocumentLayout {
public:
								DocumentLayout();
								~DocumentLayout();

			// Reads the system and user font folders once.
	static	FontFiles&			Fonts();

			// Lays the whole document out again; a paragraph that did not
			// change keeps its lines.
			void				Layout(const BDocument& document);
			// The name the file-name field shows; the program knows it,
			// the document does not.
			void				SetFileName(const char* name)
									{ fFileName = name != NULL ? name : ""; }

			float				Width() const { return fWidth; }

			// Round 6: the colour of the changes and comments of an author
			// (BDocument::AuthorIndex()), on the white page.
	static	rgb_color			AuthorColor(int32 index);
			float				Height() const { return fHeight; }
			int32				CountPages() const
									{ return (int32)fPages.size(); }
			const PageBox&		PageAt(int32 index) const
									{ return fPages[index]; }
			// The page at canvas y, or the nearest one.
			int32				PageAt(float y) const;
			int32				PageOf(const document_location& position)
									const;

			// The caret's line on the canvas.
			BRect				CaretRect(const document_location& position)
									const;
			// The caret's place on the baseline of its line, on the canvas.
			// False when no line shows the position.
			bool				CaretOrigin(const document_location& position,
									BPoint* origin) const;
			document_location	PositionAt(BPoint point) const;
			// One line up or down, at canvas x; the same position at the
			// first or last line.
			document_location	PositionAbove(
									const document_location& position,
									float x) const;
			document_location	PositionBelow(
									const document_location& position,
									float x) const;
			document_location	LineStart(const document_location& position)
									const;
			document_location	LineEnd(const document_location& position)
									const;
			document_location	NextCharacter(
									const document_location& position) const;
			document_location	PreviousCharacter(
									const document_location& position) const;
			document_location	NextWord(const document_location& position)
									const;
			document_location	PreviousWord(
									const document_location& position) const;
			document_extent		WordAt(const document_location& position)
									const;
			bool				IsRightToLeft(
									const document_location& position) const;
			document_extent		ParagraphAt(
									const document_location& position) const;

			// The start of the next (or previous) cell of the table the
			// position is in; the same position in the last cell.
			document_location	NextCell(const document_location& position,
									bool backward) const;
			// The image under `point` on the canvas: its block.
			bool				ImageAt(BPoint point,
									document_location* position) const;
			// The frame of the table or image at `position` (`block` of the
			// body), on the canvas; an invalid rect when it is not laid out.
			BRect				BlockFrame(const document_location& position)
									const;
			// Of the image at `position` (round 7): the frame of its page and
			// its own on the canvas, the left of its column and the top of its
			// place in the text from the page's edges, and the page's setup.
			bool				ImagePlace(const document_location& position,
									BRect* page, BRect* frame, BPoint* anchor,
									BDocumentKit::page_setup* setup) const;
			// The cells from (`firstRow`, `firstColumn`) to (`lastRow`,
			// `lastColumn`) of the table at `position`, on the canvas.
			void				GetCells(const document_location& position,
									int32 firstRow, int32 firstColumn,
									int32 lastRow, int32 lastColumn,
									std::vector<BRect>& rects) const;

			// The selection as rectangles on the canvas.
			void				GetSelection(const document_extent& range,
									std::vector<BRect>& rects) const;

			// The white page and its edge; the canvas origin of the view is
			// the canvas origin of the layout.
			void				DrawPaper(BView* view, int32 page) const;
			// The document's watermark, for a page without DrawPaper(): on
			// paper, in a PDF and in the preview. White must be under it.
			// Before DrawText(), with the same `offset`.
			void				DrawWatermark(BView* view, int32 page,
									BPoint offset = B_ORIGIN) const;
			// The text of the page, at `offset` from the canvas.
			void				DrawText(BView* view, int32 page,
									BPoint offset = B_ORIGIN) const;

			// The heading of the table of contents entry under `point`.
			bool				ContentsEntryAt(BPoint point,
									document_location* heading) const;

			// Round 8: the layout of an equation as the page shows it (NULL
			// when no text shows it), and the left end of the baseline of
			// the equation at `position` on the canvas.
			// Check of round 8, N32: the layout of the equation field at
			// `position`, in its own size, colour and font.
			const MathLayout*	EquationLayoutAt(
									const document_location& position)
									const;
			bool				EquationOrigin(
									const document_location& position,
									BPoint* origin) const;
	// Text that is not in the document yet: what an input method composes.
	// It is laid out and drawn as text of the document.
	struct InputLine {
		std::shared_ptr<ParagraphLayout> layout;
		std::vector<character_attributes> runAttributes;
		float			x;			// the layout's left, on the canvas
		float			baseline;
		BRect			frame;
	};
			// `origin` is the caret on its baseline. In a paragraph from
			// right to left the text goes to the left of it.
			void				LayoutInput(const BDocument& document,
									const char* text,
									const character_attributes& look,
									BPoint origin, bool rightToLeft,
									InputLine* line) const;
			void				DrawInput(BView* view,
									const InputLine& line) const;

			// Draws an equation with the left end of its baseline at (x,
			// baseline), as the page shows it (the gallery's previews too).
	static	void				DrawEquation(BView* view,
									const MathLayout& layout, float x,
									float baseline);

			// The page numbers of the body's headings and of the bookmarks,
			// as R5_DOCUMENT_PAGES_* fields for a writing translator.
			void				AddPageNumbers(BMessage* extension) const;

private:
			struct Box;
			struct LineRef;

			struct Field;
			struct TableInfo;
			struct Decoration;
			struct NoteLayout;
			struct EquationEntry;

			// Lays the document out once; Layout() does it again when the
			// page numbers of headings or bookmarks changed.
			void				_Layout(const BDocument& document);
			// The page numbers of headings and bookmarks of this layout;
			// true when a table of contents or a cross-reference showed
			// others.
			bool				_UpdatePageNumbers(const BDocument& document);
			// The footnotes and endnotes in the order of their numbers.
			void				_NumberNotes(const BDocument& document);
			// The hyphenation points of the words (Spelling Kit).
	static	void				_Hyphenate(ParagraphInput& input);
			// The value a field shows.
			std::string			_FieldText(const BDocument& document,
									const document_location& where,
									const character_attributes& look,
									int32 pageNumber, int32 pageCount);
			// Review 4.5: the layout of the paragraph at `where`, to see
			// whether a paragraph kept with it fits; kept in `old` for
			// when it is laid out itself.
			std::shared_ptr<ParagraphLayout> _KeepLayout(
									const BDocument& document,
									const document_location& where,
									float width,
									std::map<uint64_t, Box>& old);
			// Check of round 8, 4.5: the room the first part of a block
			// that is not a paragraph takes (a table's first rows, a
			// picture, a shape, a chart or a text box), for a paragraph
			// kept with it. False when the block takes no room in the
			// text (a floating picture) or cannot be measured.
			bool				_KeepBlockHeight(const BDocument& document,
									int32 section, int32 block,
									float column, float room,
									std::map<uint64_t, Box>& old,
									float* height);
			// A note's paragraphs at `width`, laid out once per pass.
			const NoteLayout&	_NoteLayout(const BDocument& document,
									int32 note, float width,
									std::map<uint64_t, Box>& old);

			// The layout input of a paragraph and its hash. A field shows
			// its value: the page number or the page count.
			uint64_t			_Input(const BDocument& document,
									const document_location& where,
									float width, int32 pageNumber,
									int32 pageCount, ParagraphInput& input,
									std::vector<character_attributes>&
										runAttributes,
									std::string& label, float& labelX,
									std::vector<Field>& fields);
			// A text box (round 3b), as a table of one cell.
			void				_LayoutTextBox(const BDocument& document,
									const BDocumentKit::BShapeBlock* shape,
									Box& shapeBox, float column,
									float bottom,
									std::map<uint64_t, Box>& old, float& y,
									bool& pageEmpty,
									const std::function<void()>& newPage);
			void				_DrawImage(BView* view,
									const Decoration& decoration,
									BRect rect) const;
			static void			_DrawShape(BView* view,
									const Decoration& decoration,
									BRect rect);
			// The paragraphs of a table cell, the boxes not yet added;
			// returns the height of their lines.
			float				_LayoutParagraphs(const BDocument& document,
									const document_location& first,
									int32 count, float width,
									std::map<uint64_t, Box>& old,
									std::vector<Box>& boxes,
									std::vector<float>& tops);
			void				_LayoutTable(const BDocument& document,
									const BDocumentKit::BTable* table,
									Box& tableBox, float column,
									float bottom,
									std::map<uint64_t, Box>& old, float& y,
									bool& pageEmpty,
									const std::function<void()>& newPage);
			// The header and footer of every page.
			void				_LayoutFlows(const BDocument& document,
									std::map<uint64_t, Box>& old);
			// Shading and borders of a paragraph, from the lines of
			// `boxIndex`, which start at or after `firstLine`.
			void				_ParagraphChrome(
									const BDocumentKit::BParagraph* paragraph,
									int32 boxIndex, int32 firstLine);
			// Offsets in the document and in the laid-out text differ by
			// the fields in front.
			int32				_Offset(int32 box,
									const document_location& position) const;
			int32				_DocumentOffset(int32 box, int32 offset)
									const;
			int32				_Length(int32 box) const;
			bool				_SameFlow(int32 box, int32 other) const;
			int32				_BoxIndex(const document_location& position)
									const;
			int32				_LineIndex(int32 box, int32 line) const;
			// The line of the cell of `table` in `row` under canvas `x`: its
			// first or its last line; -1 when the row has none.
			int32				_CellLine(int32 table, int32 row, float x,
									bool last) const;
			document_location	_Position(int32 box, int32 offset) const;
			document_location	_AtLine(int32 lineIndex, float x) const;
			void				_DrawHighlight(BView* view,
									const LayoutLine& line,
									const std::vector<character_attributes>&
										runAttributes,
									float x, float baseline) const;
			// The glyphs of a run of `text`, underlined and struck through
			// as `look` says; the text of `lineBaseline` is raised for a
			// note number.
			void				_DrawRun(BView* view, const GlyphRun& run,
									const character_attributes& look,
									const std::string& text, float x,
									float lineBaseline) const;
			void				_DrawShaped(BView* view, const GlyphRun& run,
									float x, float baseline) const;
			bool				_TextFont(const GlyphRun& run,
									BFont* font) const;
			const MathLayout*	_Equation(const BDocument& document,
									int32 equation,
									const character_attributes& look);

			std::vector<Box>	fBoxes;
			std::vector<int32>	fSectionFirstBox;
			std::vector<std::vector<int32> > fBlockBox;
				// section, block -> its box
			std::vector<TableInfo> fTables;
			std::vector<Decoration> fDecorations;
			std::vector<std::vector<int32> > fPageDecorations;
				// Review 5.7: page -> its decorations, in order
			std::map<uint64_t, std::shared_ptr<BBitmap> > fBitmaps;
			std::map<int32, int32> fFlowFirstBox;
				// page * 4 + flow -> its first box
			std::map<int32, int32> fNoteFirstBox;
				// note -> its first box
			std::map<int32, NoteLayout> fNoteLayouts;
			std::map<int32, int32> fNoteNumbers;
			// Check of round 8, N32: an equation laid out once for each
			// look it is shown in; the ones no text shows are dropped after
			// each layout.
			struct EquationKey {
				int32			id;
				int32			size;		// hundredths of a point
				uint32_t		color;
				std::string		family;

				bool			operator<(const EquationKey& other) const;
			};
	static	EquationKey			_EquationKey(int32 id,
									const BDocumentKit::character_attributes&
										look);
			std::map<EquationKey, std::shared_ptr<EquationEntry> >
								fEquations;
			std::string			fFileName;
			std::string			fWatermark;
			BDocumentKit::watermark_format fWatermarkFormat;
				// note -> its number among those of its kind
			std::vector<int32>	fEndnotes;
			std::map<std::pair<int32, int32>, int32> fHeadingPages;
				// section, block -> page number, from the pass before
			std::map<int32, int32> fBookmarkPages;
				// bookmark -> page number, from the pass before
			bool				fNeedsPages;
			float				fColumnX;
				// the column's left, from the page's left
			mutable int32		fEditPage;
				// the page whose header or footer the caret is in
			int32				fBodyLines;
			std::vector<LineRef> fLines;
			std::vector<PageBox> fPages;
			float				fWidth;
			// Round 6: the open comments, highlighted in the text; the
			// change of the paragraph _Input() read last.
			std::vector<std::pair<int32, document_extent> > fComments;
			int32				fParagraphChange;
			float				fHeight;
			// The list labels of one Layout(), counted once per flow.
			BDocumentKit::BListNumbering* fNumbering;
};


}	// namespace Writan


#endif	// WRITAN_DOCUMENT_LAYOUT_H
