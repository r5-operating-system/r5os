/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef QUILL_PAGE_VIEW_H
#define QUILL_PAGE_VIEW_H


#include <View.h>

#include <document/Document.h>
#include <document/EditHistory.h>

#include "DocumentLayout.h"


class BMessageRunner;


namespace Quill {


using BDocumentKit::BDocumentEdit;
using BDocumentKit::BEditHistory;
using BDocumentKit::paragraph_attributes;
using BDocumentKit::tab_stop;


// The pages of one document, and editing them: the caret, the selection,
// typing, the clipboard and undo. The window owns the document and its
// history. The view tells the window with MSG_SELECTION_CHANGED and
// MSG_DOCUMENT_CHANGED.
class PageView : public BView {
public:
								PageView(BDocument* document,
									BEditHistory* history);
	virtual						~PageView();

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MakeFocus(bool focus = true);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);
	virtual	void				ScrollTo(BPoint where);
	virtual	void				WindowActivated(bool active);

			BDocument*			Document() const { return fDocument; }
			const DocumentLayout& Layout() const { return fLayout; }
			// After the document was replaced or changed outside an edit.
			void				DocumentReplaced();

			document_extent		Selection() const;
			document_location	Caret() const { return fCaret; }
			void				Select(const document_extent& range);
			void				SelectAll();
			bool				HasSelection() const;

			// The look new text gets at the caret, and the look of the
			// selection where it starts.
			character_attributes CurrentAttributes() const;
			const paragraph_attributes& CurrentParagraph() const;
			int32				CurrentTabStops(tab_stop* stops,
									int32 maxCount) const;
			int32				CurrentSection() const;
			int32				CurrentPage() const;

			// Edits; each is one step of undo.
			status_t			Do(BDocumentEdit* edit);
			void				Undo();
			void				Redo();
			void				InsertText(const char* text,
									bool typing = true);
			void				InsertLineBreak();
			void				DeleteBackward();
			void				DeleteForward();
			void				SetCharacterAttributes(
									const character_attributes& attributes,
									uint32 mask);
			void				SetParagraphAttributes(
									const paragraph_attributes& attributes,
									uint32 mask);
			void				SetTabStops(const tab_stop* stops,
									int32 count);
			void				SetPageSetup(const page_setup& setup);

			void				Cut();
			void				Copy();
			void				Paste();

			int32				Zoom() const { return fZoom; }
			void				SetZoom(int32 percent);
			float				Scale() const;
			// A canvas x as an x in this view's frame (for the ruler).
			float				FrameX(float canvasX) const;
			void				ScrollToCaret();
			// The link under the caret (0: none) and the text it covers.
			int32				LinkAt(const document_location& position,
									document_extent* range) const;
			// A URL in its program; "#name" moves the caret to that
			// bookmark.
			void				OpenLink(const char* url);
			// An image chosen with a click: Delete removes it, the Image
			// tab changes it.
			void				SelectImage(const document_location& block);
			bool				SelectedImage(document_location* block)
									const;
			// Cells chosen by dragging from one cell to another of the same
			// table: the table's position and the corners.
			bool				CellSelection(document_location* table,
									int32* firstRow, int32* firstColumn,
									int32* lastRow, int32* lastColumn) const;
			// The hits of Find, marked on the pages; `current` darker.
			void				SetHits(
									const std::vector<document_extent>& hits,
									int32 current);
			// The misspelt words, underlined in red on screen only.
			void				SetMisspellings(
									const std::vector<document_extent>&
										words);

private:
			BPoint				_ToCanvas(BPoint where) const;
			BRect				_ToView(BRect canvas) const;
			void				_Relayout();
			void				_MisspellingRects();
			void				_UpdateScrollBars();
			void				_SetCaret(const document_location& caret,
									bool extend, bool keepGoal = false);
			void				_SelectionChanged();
			void				_DocumentChanged();
			void				_InvalidateCaret();
			void				_InvalidateSelection();
			bool				_DeleteImage();
			bool				_BlockNextTo(const document_location& caret,
									bool forward);
			character_attributes _AttributesAt(
									const document_location& position) const;
			// Command and click: a link or a table of contents entry.
			bool				_FollowLink(BPoint canvas);

			BDocument*			fDocument;
			BEditHistory*		fHistory;
			DocumentLayout		fLayout;
			document_location	fAnchor;
			document_location	fCaret;
			std::vector<BRect>	fSelectionRects;
			std::vector<BRect>	fHitRects;
			std::vector<BRect>	fCurrentHitRects;
			std::vector<document_extent> fMisspellings;
			std::vector<BRect>	fMisspellingRects;
			character_attributes fTypingAttributes;
			bool				fTypingValid;
			float				fGoalX;			// for up and down
			bool				fGoalValid;
			int32				fZoom;
			float				fOffsetX;
			bool				fCaretVisible;
			bool				fActive;
			BMessageRunner*		fBlinker;
			int32				fClickMode;		// 0 none, 1 2 3 clicks
			bool				fImageSelected;
			document_location	fImage;
			document_extent		fClickRange;
};


}	// namespace Quill


#endif	// QUILL_PAGE_VIEW_H
