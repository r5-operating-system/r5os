/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef QUILL_DOCUMENT_LAYOUT_H
#define QUILL_DOCUMENT_LAYOUT_H


// A document laid out on pages: every paragraph's lines (TextLayout), the
// pages they fall on, and drawing a page. One coordinate space, the canvas,
// in points: the pages one under the other with a gap between them, each
// centred. The page view scales it to the screen; printing draws one page
// at its own origin.

#include <map>
#include <memory>
#include <vector>

#include <Font.h>
#include <Rect.h>

#include <document/Document.h>

#include "FontFiles.h"
#include "TextLayout.h"


class BView;


namespace Quill {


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

			float				Width() const { return fWidth; }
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

			// The selection as rectangles on the canvas.
			void				GetSelection(const document_extent& range,
									std::vector<BRect>& rects) const;

			// The white page and its edge; the canvas origin of the view is
			// the canvas origin of the layout.
			void				DrawPaper(BView* view, int32 page) const;
			// The text of the page, at `offset` from the canvas.
			void				DrawText(BView* view, int32 page,
									BPoint offset = B_ORIGIN) const;

private:
			struct Box;
			struct LineRef;

			struct Field;

			// The layout input of a paragraph and its hash. A field shows
			// its value: the page number or the page count.
			uint64_t			_Input(const BDocument& document,
									int32 section, int32 flow, int32 block,
									float width, int32 pageNumber,
									int32 pageCount, ParagraphInput& input,
									std::vector<character_attributes>&
										runAttributes,
									std::string& label, float& labelX,
									std::vector<Field>& fields);
			// The header and footer of every page.
			void				_LayoutFlows(const BDocument& document,
									std::map<uint64_t, Box>& old);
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
			document_location	_Position(int32 box, int32 offset) const;
			document_location	_AtLine(int32 lineIndex, float x) const;
			void				_DrawShaped(BView* view, const GlyphRun& run,
									float x, float baseline) const;
			bool				_TextFont(const GlyphRun& run,
									BFont* font) const;

			std::vector<Box>	fBoxes;
			std::vector<int32>	fSectionFirstBox;
			std::map<int32, int32> fFlowFirstBox;
				// page * 4 + flow -> its first box
			mutable int32		fEditPage;
				// the page whose header or footer the caret is in
			int32				fBodyLines;
			std::vector<LineRef> fLines;
			std::vector<PageBox> fPages;
			float				fWidth;
			float				fHeight;
};


}	// namespace Quill


#endif	// QUILL_DOCUMENT_LAYOUT_H
