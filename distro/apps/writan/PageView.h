/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_PAGE_VIEW_H
#define WRITAN_PAGE_VIEW_H


#include <Messenger.h>
#include <String.h>
#include <View.h>

#include <document/Document.h>
#include <document/EditHistory.h>
#include <document/Equation.h>

#include <functional>

#include "DocumentLayout.h"


class BMessageRunner;
class BTextView;


namespace Writan {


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
			// Format, Change case on the selection, or the word at the caret.
			void				ChangeCase(int32 kind);

			int32				Zoom() const { return fZoom; }
			// The zoom the person chose. Zoom() may be lower while comment
			// cards are fitted to the window.
			int32				PreferredZoom() const { return fPreferredZoom; }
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

			// Round 8: equations. A new equation at the selection, empty or
			// built from linear text (a ready-made equation), edited at
			// once. Inside an equation the caret moves among its arguments.
			void				InsertEquation(const char* linear = NULL);
			// The equation being edited, 0 for none.
			int32				EditedEquation() const { return fEquation; }
			// A structure of the gallery at the equation's caret; outside
			// an equation, a new equation holding it.
			void				InsertEquationStructure(const char* id);
			// A symbol at the equation's caret, or a new equation.
			void				InsertEquationSymbol(const char* text);
			// What the structures around the caret offer (the context
			// menu), and doing one.
			void				GetEquationActions(BMessage* actions) const;
			void				ApplyEquationAction(int32 level,
									const char* action);
			// Professional (built up) or Linear (its linear text).
			bool				EquationIsLinear() const;
			void				SetEquationLinear(bool linear);
			// Typing sets normal text, not math.
			bool				EquationNormalText() const
									{ return fEquationNormal; }
			void				SetEquationNormalText(bool normal);
			// Leaves the equation, the caret after it (or before it).
			void				LeaveEquation(bool after = true);
			// The hits of Find, marked on the pages; `current` darker.
			void				SetHits(
									const std::vector<document_extent>& hits,
									int32 current);
			// The misspelt words, underlined in red on screen only.
			void				SetMisspellings(
									const std::vector<document_extent>&
										words);

			// Round 6: tracked changes. With tracking on, typing, deleting,
			// pasting and formatting are tracked under writan_author().
			void				SetTrackChanges(bool track);
			// The changes in the selection, or the one at the caret.
			void				ReviewChange(bool accept);
			void				ReviewAllChanges(bool accept);
			// Selects the next (or previous) change; false at the end.
			bool				NextChange(bool forward);

			// Round 6: comments, as cards in a margin to the right of the
			// page.
			bool				ShowComments() const
									{ return fShowComments; }
			void				SetShowComments(bool show);
			// What a file-name field shows.
			void				SetFileName(const char* name);
			// A comment on the selection (the word at the caret), its card
			// open for typing.
			void				NewComment();
			// The comment at the caret or chosen in the margin; 0: none.
			int32				CurrentComment() const;
			void				EditComment(int32 id);
			void				ReplyToComment(int32 id);
			void				SetCommentResolved(int32 id, bool resolved);
			void				DeleteComment(int32 id);
			bool				NextComment(bool forward);

private:
			BPoint				_ToCanvas(BPoint where) const;
			BRect				_ToView(BRect canvas) const;
			int32				_CurrentCard() const;
			void				_InvalidateCard(int32 id);
			void				_InvalidateInputText();
			void				_Relayout();
			// Round 7: AutoCorrect on the word before the caret, after a space
			// or punctuation was typed (or before Enter), as an undo step of
			// its own.
			void				_AutoCorrect(bool onEnter);
			BString				_LanguageAtCaret() const;
			void				_MisspellingRects();
			void				_UpdateScrollBars();
			void				_SetCaret(const document_location& caret,
									bool extend, bool keepGoal = false);
			void				_SelectionChanged();
			void				_DocumentChanged();
			void				_InvalidateCaret();
			void				_InvalidateDropCaret();
			void				_InvalidateSelection();
			bool				_DeleteImage();
			bool				_BlockNextTo(const document_location& caret,
									bool forward);
			character_attributes _AttributesAt(
									const document_location& position) const;
			// Command and click: a link or a table of contents entry.
			bool				_FollowLink(BPoint canvas);
			// Review 4.12: the link under `canvas`, only on its text, not
			// in the margin beside or below it; 0 for none.
			int32				_LinkUnder(BPoint canvas) const;

			// The selection as text/plain, styled text and an R5 document,
			// for the clipboard and for a drag.
			void				_AddSelectionData(BMessage* data) const;
			// The richest kind in `data` in place of the selection.
			void				_InsertData(const BMessage* data);
			// Mouse selection to `where`, scrolling when it is outside;
			// true when it is.
			bool				_ExtendSelection(BPoint where);
			void				_StopAutoScroll();
			void				_UpdateCursor(BPoint where);
			void				_StartDrag(BPoint where);
			void				_Dropped(BMessage* message);
			void				_MoveRange(const document_extent& range,
									const document_location& to);
			void				_InputMethod(BMessage* message);
			// Text typed now takes this look.
			character_attributes _TypingAttributes() const;
			// fInputText at the caret; false when the caret is not on a
			// page.
			bool				_LayoutInput(DocumentLayout::InputLine* line)
									const;
			void				_CancelInputMethod();

			// Round 8: equations.
			bool				_EquationField(const document_location& at,
									int32* id) const;
			bool				_EquationHit(BPoint canvas,
									document_location* at, int32* id,
									BDocumentKit::EquationTree::Position*
										position) const;
			void				_EnterEquation(const document_location& at,
									int32 id,
									const BDocumentKit::EquationTree::Position&
										position);
			// Check of round 8, N6: what kind of change; typing after
			// typing, or deleting after deleting, is one step of undo.
			enum {
				kEquationChange = 0,
				kEquationTyping,
				kEquationDeleting
			};
			status_t			_ChangeEquation(const std::function<void(
									BDocumentKit::EquationTree::Equation&,
									BDocumentKit::EquationTree::Position&)>&
										change,
									const int32& kind = kEquationChange);
			void				_PasteInEquation(const BMessage* clip);
			bool				_EquationKey(const char* bytes,
									int32 numBytes, int32 modifiers);
			void				_TypeInEquation(const char* text);
			void				_CheckEquation();
			void				_EndEquation();
			BRect				_EquationFrame() const;
			BRect				_CaretFrame() const;
			void				_InsertEquation(
									const BDocumentKit::BEquation& equation);
			// B31: why an edit could not be made.
			void				_ShowEditError(status_t status) const;

			struct CommentCard;
			// The canvas: the pages and, with comments shown, the margin.
			float				_CanvasWidth() const;
			// Page and comment margin as one width. When they do not fit,
			// the zoom comes down so the cards stay on screen.
			void				_FitComments();
			void				_LayoutComments();
			void				_DrawComments(BRect canvas);
			int32				_CardAt(BPoint canvas) const;
			void				_CommentMenu(int32 id, BPoint screen);
			void				_StartEditor(int32 id, int32 mode);
			void				_PlaceEditor();
			void				_FinishEditor(bool keep);
			void				_DropEditor();
			// Changes the selection keeps (review), in the order of the
			// text.
			void				_ChangeRanges(
									std::vector<document_extent>& ranges)
									const;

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
			int32				fPreferredZoom;
			float				fOffsetX;
			bool				fCaretVisible;
			bool				fActive;
			BMessageRunner*		fBlinker;
			int32				fClickMode;		// 0 none, 1 2 3 clicks,
												// kMovingImage, kMaybeDrag
			BPoint				fMoveStart;		// on the canvas
			BPoint				fMoveDelta;
			bool				fImageSelected;
			document_location	fImage;
			document_extent		fClickRange;
			bool				fShowComments;
			std::vector<CommentCard>* fCards;
			int32				fCurrentCard;
				// Review 5.9: the card drawn as the current one
			int32				fChosenComment;
			BTextView*			fEditor;
			int32				fEditorComment;
			int32				fEditorMode;	// 1 new, 2 edit, 3 reply
			const BDocumentKit::BDocumentEdit* fEditorEdit;
				// of a new comment: the edit that made it empty
			document_extent		fEditorRange;	// of a new comment
			// Drag and drop.
			BPoint				fDragStart;
			document_extent		fDragRange;
			bool				fDropShown;
			document_location	fDropPosition;
			BMessageRunner*		fScrollRunner;
			int32				fCursorKind;
			// An input method's text not yet confirmed, and the method.
			BString				fInputText;
			BRect				fInputFrame;	// on the canvas
			BMessenger			fInputMethod;
			// Round 8: the equation being edited (0 none), the place of its
			// field, the caret inside it, and the Normal text choice.
			int32				fEquation;
			document_location	fEquationAt;
			BDocumentKit::EquationTree::Position fMathCaret;
			bool				fEquationNormal;
			// Check of round 8, N6: the kind of the last change of the
			// equation (kEquationChange after a caret move).
			int32				fEquationKind;
			// Review 1.27: counts the changes of the history; a drag
			// started before a change copies instead of moving.
			uint32				fGeneration;
};


}	// namespace Writan


#endif	// WRITAN_PAGE_VIEW_H
