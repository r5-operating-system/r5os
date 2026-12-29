/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "PageView.h"

// ICU before the locale kit: FormattingConventions.h names ICU's
// namespace only when ICU has not.
#include <unicode/ubrk.h>
#include <unicode/uchar.h>
#include <unicode/utext.h>

#include <Alert.h>
#include <Button.h>
#include <Beep.h>
#include <Catalog.h>
#include <Application.h>
#include <Clipboard.h>
#include <Cursor.h>
#include <DataIO.h>
#include <DateTimeFormat.h>
#include <Input.h>
#include <MenuItem.h>
#include <MimeType.h>
#include <MessageRunner.h>
#include <PopUpMenu.h>
#include <R5Spelling.h>
#include <ScrollBar.h>
#include <TextView.h>
#include <Url.h>
#include <Window.h>

#include <document/Block.h>
#include <document/DocumentEdit.h>
#include <document/Equation.h>
#include <document/Flow.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <algorithm>
#include <map>


#include "AutoCorrect.h"
#include "CaseChange.h"
#include "EquationGallery.h"
#include "Preferences.h"
#include "WritanDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PageView"


namespace Writan {


using BDocumentKit::BParagraph;
using BDocumentKit::BSection;
using BDocumentKit::compare_positions;
namespace EquationTree = BDocumentKit::EquationTree;


// fClickMode while a floating picture is dragged (round 7).
static const int32 kMovingImage = 4;
// fClickMode after a click in the selection: a drag, or a click when
// the mouse does not move.
static const int32 kMaybeDrag = 5;
static const char* kRunArrayMime = "application/x-vnd.Be-text_run_array";
static const char* kLineBreak = "\xe2\x80\xa8";		// U+2028


// Round 6: a comment and its replies in the margin.
struct PageView::CommentCard {
	struct Entry {
		int32				id;
		BString				author;
		BString				when;
		std::vector<BString> lines;
		rgb_color			color;		// of its author
		float				top;		// from the card's top
		float				textTop;
		float				textBottom;
	};

	int32				id;
	rgb_color			color;
	bool				resolved;
	BRect				frame;			// on the canvas
	BRect				anchor;			// the caret rect of its start
	float				pageRight;
	std::vector<Entry>	entries;
	BRect				editor;			// on the canvas; invalid: none
	document_extent		range;			// in the text, when hasRange
	bool				hasRange;
};


static void
apply_mask(character_attributes& target, const character_attributes& source,
	uint32 mask)
{
	using namespace BDocumentKit;
	if ((mask & B_CHARACTER_FAMILY) != 0)
		strlcpy(target.family, source.family, sizeof(target.family));
	if ((mask & B_CHARACTER_BOLD) != 0) {
		target.face = (target.face & ~B_BOLD_FACE)
			| (source.face & B_BOLD_FACE);
	}
	if ((mask & B_CHARACTER_ITALIC) != 0) {
		target.face = (target.face & ~B_ITALIC_FACE)
			| (source.face & B_ITALIC_FACE);
	}
	if ((mask & B_CHARACTER_UNDERLINE) != 0) {
		target.face = (target.face & ~B_UNDERSCORE_FACE)
			| (source.face & B_UNDERSCORE_FACE);
	}
	if ((mask & B_CHARACTER_STRIKEOUT) != 0) {
		target.face = (target.face & ~B_STRIKEOUT_FACE)
			| (source.face & B_STRIKEOUT_FACE);
	}
	// Plain text has no face bits set.
	if ((target.face & ~B_REGULAR_FACE) != 0)
		target.face &= ~B_REGULAR_FACE;
	if ((mask & B_CHARACTER_SIZE) != 0)
		target.size = source.size;
	if ((mask & B_CHARACTER_COLOR) != 0)
		target.color = source.color;
	if ((mask & B_CHARACTER_HIGHLIGHT) != 0)
		target.highlight = source.highlight;
	if ((mask & B_CHARACTER_LANGUAGE) != 0)
		strlcpy(target.language, source.language, sizeof(target.language));
}


PageView::PageView(BDocument* document, BEditHistory* history)
	:
	BView("page view", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE
		| B_INPUT_METHOD_AWARE),
	fDocument(document),
	fHistory(history),
	fTypingValid(false),
	fGoalX(0),
	fGoalValid(false),
	fZoom(100),
	fPreferredZoom(100),
	fOffsetX(0),
	fCaretVisible(true),
	fActive(false),
	fBlinker(NULL),
	fClickMode(0),
	fImageSelected(false),
	fShowComments(writan_preferences().showComments),
	fCards(new std::vector<CommentCard>),
	fCurrentCard(0),
	fChosenComment(0),
	fEditor(NULL),
	fEditorComment(0),
	fEditorMode(0),
	fEditorEdit(NULL),
	fDropShown(false),
	fScrollRunner(NULL),
	fCursorKind(-1),
	fEquation(0),
	fEquationNormal(false),
	fEquationKind(kEquationChange),
	fGeneration(0)
{
	fAnchor = fCaret = fDocument->StartLocation();
	fImage = fCaret;
	fClickRange.start = fClickRange.end = fCaret;
	fDragRange = fClickRange;
	fDropPosition = fCaret;
	SetViewColor(B_TRANSPARENT_COLOR);
	fLayout.Layout(*fDocument);
	_LayoutComments();
}


PageView::~PageView()
{
	delete fBlinker;
	delete fScrollRunner;
	delete fCards;
}


void
PageView::AttachedToWindow()
{
	BView::AttachedToWindow();
	delete fBlinker;
	BMessage blink(MSG_CARET_BLINK);
	fBlinker = new BMessageRunner(BMessenger(this), &blink, 500000);
	_UpdateScrollBars();
}


void
PageView::DetachedFromWindow()
{
	delete fBlinker;
	fBlinker = NULL;
	_StopAutoScroll();
	BView::DetachedFromWindow();
}


float
PageView::Scale() const
{
	// 100 % is the page at its size on a 96 dpi screen.
	return fZoom / 100.0f * 96.0f / 72.0f;
}


float
PageView::FrameX(float canvasX) const
{
	return fOffsetX + canvasX * Scale() - Bounds().left;
}


BPoint
PageView::_ToCanvas(BPoint where) const
{
	float scale = Scale();
	return BPoint((where.x - fOffsetX) / scale, where.y / scale);
}


BRect
PageView::_ToView(BRect canvas) const
{
	float scale = Scale();
	return BRect(fOffsetX + canvas.left * scale, canvas.top * scale,
		fOffsetX + canvas.right * scale, canvas.bottom * scale);
}


// #pragma mark - drawing


static void
visible_rects(const std::vector<BRect>& rects, const BRect& area,
	std::vector<BRect>& visible)
{
	for (size_t i = 0; i < rects.size(); i++) {
		if (rects[i].Intersects(area))
			visible.push_back(rects[i]);
	}
}


void
PageView::Draw(BRect updateRect)
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	SetHighColor(tint_color(panel, B_DARKEN_1_TINT));
	FillRect(updateRect);

	float scale = Scale();
	BRect canvas((updateRect.left - fOffsetX) / scale,
		updateRect.top / scale, (updateRect.right - fOffsetX) / scale,
		updateRect.bottom / scale);

	rgb_color selection;
	if (fActive && IsFocus()) {
		// The accent, light enough to read black text through.
		rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
		selection = make_color(255 - (255 - accent.red) * 2 / 5,
			255 - (255 - accent.green) * 2 / 5,
			255 - (255 - accent.blue) * 2 / 5);
	} else {
		// Inactive: the same accent, much paler.
		rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
		selection = mix_color(accent, make_color(255, 255, 255), 200);
	}

	// Only the marks in the area to draw are tested against the pages.
	std::vector<BRect> hits;
	std::vector<BRect> currentHits;
	std::vector<BRect> selected;
	std::vector<BRect> misspelt;
	visible_rects(fHitRects, canvas, hits);
	visible_rects(fCurrentHitRects, canvas, currentHits);
	visible_rects(fSelectionRects, canvas, selected);
	visible_rects(fMisspellingRects, canvas.InsetByCopy(0, -4), misspelt);

	PushState();
	SetOrigin(fOffsetX, 0);
	SetScale(scale);
	for (int32 i = 0; i < fLayout.CountPages(); i++) {
		const PageBox& page = fLayout.PageAt(i);
		if (!page.frame.InsetByCopy(-4, -4).Intersects(canvas))
			continue;
		fLayout.DrawPaper(this, i);
		// Find: every hit in amber, the current one darker.
		SetHighColor(253, 230, 138);
		for (size_t r = 0; r < hits.size(); r++) {
			if (hits[r].Intersects(page.frame))
				FillRect(hits[r] & page.frame);
		}
		SetHighColor(245, 158, 11);
		for (size_t r = 0; r < currentHits.size(); r++) {
			if (currentHits[r].Intersects(page.frame))
				FillRect(currentHits[r] & page.frame);
		}
		SetHighColor(selection);
		for (size_t r = 0; r < selected.size(); r++) {
			if (selected[r].Intersects(page.frame))
				FillRect(selected[r] & page.frame);
		}
		fLayout.DrawText(this, i);
		// Spelling: a wavy line under the bottom of each misspelt word.
		for (size_t r = 0; r < misspelt.size(); r++) {
			const BRect& word = misspelt[r];
			if (word.Intersects(page.frame)) {
				r5_spell_draw_underline(this,
					BPoint(word.left, word.bottom - 3.5f), word.Width());
			}
		}
	}
	_DrawComments(canvas);
	if (fImageSelected) {
		// The chosen image: a frame in the accent and its corners.
		BRect frame = fLayout.BlockFrame(fImage);
		if (frame.IsValid()) {
			SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
			SetPenSize(1.5f / scale);
			StrokeRect(frame);
			SetPenSize(1);
			float size = 3.5f / scale;
			BPoint corners[] = { frame.LeftTop(), frame.RightTop(),
				frame.LeftBottom(), frame.RightBottom() };
			for (int32 i = 0; i < 4; i++) {
				FillRect(BRect(corners[i].x - size, corners[i].y - size,
					corners[i].x + size, corners[i].y + size));
			}
			// Where a dragged picture goes (round 7).
			if (fClickMode == kMovingImage && fMoveDelta != B_ORIGIN) {
				SetPenSize(1.0f / scale);
				StrokeRect(frame.OffsetByCopy(fMoveDelta), B_MIXED_COLORS);
				SetPenSize(1);
			}
		}
	}
	if (fEquation != 0) {
		// Round 8: the edited equation in a light frame, its caret.
		BRect frame = _EquationFrame();
		const MathLayout* math = fLayout.EquationLayoutAt(fEquationAt);
		BPoint origin;
		if (frame.IsValid() && math != NULL
			&& fLayout.EquationOrigin(fEquationAt, &origin)) {
			SetHighColor(tint_color(ui_color(B_DOCUMENT_BACKGROUND_COLOR),
				B_DARKEN_2_TINT));
			SetPenSize(1.0f / scale);
			StrokeRect(frame);
			SetPenSize(1);
			const MathSlot* slot = math->Slot(fMathCaret.path,
				fMathCaret.offset);
			if (slot != NULL && fCaretVisible && fActive && IsFocus()) {
				float x = origin.x + slot->x;
				float y = origin.y - slot->y;
				InvertRect(BRect(x, y - slot->ascent, x + 1.0f / scale,
					y + slot->descent));
			}
		}
	} else if (fCaretVisible && fActive && IsFocus() && !HasSelection()
		&& !fImageSelected && fAnchor.cell == fCaret.cell) {
		BRect caret = fLayout.CaretRect(fCaret);
		caret.right = caret.left + 1.0f / scale;
		// Inverted, as BTextView draws it: seen on any text colour and on
		// a selection or a highlight.
		InvertRect(caret);
	}
	if (!fInputText.IsEmpty() && IsFocus()) {
		// An input method's text before it is confirmed, at the caret, as
		// it looks when it is, with a line under it.
		DocumentLayout::InputLine line;
		if (_LayoutInput(&line)) {
			// The paper, as DocumentLayout::DrawPaper() draws it.
			SetHighColor(255, 255, 255);
			FillRect(fInputFrame);
			fLayout.DrawInput(this, line);
			rgb_color color = line.runAttributes[0].color;
			color.alpha = 255;
			SetHighColor(color);
			FillRect(BRect(line.frame.left, line.frame.bottom - 1,
				line.frame.right, line.frame.bottom));
		}
	}
	if (fDropShown) {
		// Where a drag would land.
		BRect caret = fLayout.CaretRect(fDropPosition);
		caret.right = caret.left + 2.0f / scale;
		SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
		FillRect(caret);
	}
	PopState();
}


void
PageView::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	int32 zoom = fZoom;
	_FitComments();
	_UpdateScrollBars();
	Invalidate();
	if (fZoom != zoom)
		_SelectionChanged();
}


void
PageView::_UpdateScrollBars()
{
	float scale = Scale();
	float width = _CanvasWidth() * scale;
	float height = fLayout.Height() * scale;
	BRect bounds = Bounds();
	fOffsetX = std::max(0.0f, floorf((bounds.Width() - width) / 2));

	BScrollBar* bar = ScrollBar(B_HORIZONTAL);
	if (bar != NULL) {
		float range = std::max(0.0f, width - bounds.Width());
		bar->SetRange(0, range);
		bar->SetProportion(width > 0
			? std::min(1.0f, bounds.Width() / width) : 1.0f);
		bar->SetSteps(24, std::max(24.0f, bounds.Width() * 0.9f));
	}
	bar = ScrollBar(B_VERTICAL);
	if (bar != NULL) {
		float range = std::max(0.0f, height - bounds.Height());
		bar->SetRange(0, range);
		bar->SetProportion(height > 0
			? std::min(1.0f, bounds.Height() / height) : 1.0f);
		bar->SetSteps(24, std::max(24.0f, bounds.Height() * 0.9f));
	}
	_PlaceEditor();
}


void
PageView::ScrollTo(BPoint where)
{
	BView::ScrollTo(where);
	// The ruler follows the page.
	if (Window() != NULL) {
		BMessage notice(MSG_SELECTION_CHANGED);
		notice.AddBool("scrolled", true);
		Window()->PostMessage(&notice);
	}
}


void
PageView::ScrollToCaret()
{
	BRect caret = _ToView(_CaretFrame());
	BRect bounds = Bounds();
	BPoint to = bounds.LeftTop();
	if (caret.top < bounds.top + 8)
		to.y = caret.top - 8;
	else if (caret.bottom > bounds.bottom - 8)
		to.y = caret.bottom + 8 - bounds.Height();
	if (caret.left < bounds.left + 8)
		to.x = caret.left - 8;
	else if (caret.right > bounds.right - 8)
		to.x = caret.right + 8 - bounds.Width();

	float scale = Scale();
	to.x = std::max(0.0f, std::min(to.x,
		_CanvasWidth() * scale - bounds.Width()));
	to.y = std::max(0.0f, std::min(to.y,
		fLayout.Height() * scale - bounds.Height()));
	if (to != bounds.LeftTop())
		ScrollTo(to);
}


void
PageView::SetZoom(int32 percent)
{
	percent = std::max<int32>(25, std::min<int32>(400, percent));
	// The status slider is set to the fitted zoom and reports that value
	// back. That is not a new choice.
	if (percent == fZoom)
		return;
	fPreferredZoom = percent;
	fZoom = percent;
	_FitComments();
	_UpdateScrollBars();
	ScrollToCaret();
	Invalidate();
	_SelectionChanged();
}


// #pragma mark - selection


document_extent
PageView::Selection() const
{
	document_extent range;
	if (fAnchor.cell != fCaret.cell) {
		// Cells: edits go to the caret's cell.
		range.start = range.end = fCaret;
		return range;
	}
	if (compare_positions(fAnchor, fCaret) <= 0) {
		range.start = fAnchor;
		range.end = fCaret;
	} else {
		range.start = fCaret;
		range.end = fAnchor;
	}
	return range;
}


bool
PageView::HasSelection() const
{
	return fAnchor.cell == fCaret.cell
		&& compare_positions(fAnchor, fCaret) != 0;
}


void
PageView::SelectImage(const document_location& block)
{
	_InvalidateSelection();
	_InvalidateCaret();
	_EndEquation();
	if (fImageSelected)
		Invalidate(_ToView(fLayout.BlockFrame(fImage)).InsetByCopy(-6, -6));
	fImage = block;
	fImageSelected = fLayout.BlockFrame(block).IsValid();
	// The caret waits in the paragraph after the image.
	document_location after = block;
	after.block++;
	after.offset = 0;
	after.cell = 0;
	after.cell_block = 0;
	if (fDocument->ParagraphAt(after) != NULL)
		fAnchor = fCaret = after;
	fTypingValid = false;
	fGoalValid = false;
	fHistory->BreakMerge();
	if (fImageSelected)
		Invalidate(_ToView(fLayout.BlockFrame(fImage)).InsetByCopy(-6, -6));
	_SelectionChanged();
}


bool
PageView::SelectedImage(document_location* block) const
{
	if (!fImageSelected)
		return false;
	if (block != NULL)
		*block = fImage;
	return true;
}


bool
PageView::CellSelection(document_location* table, int32* firstRow,
	int32* firstColumn, int32* lastRow, int32* lastColumn) const
{
	if (fAnchor.cell == 0 || fCaret.cell == 0 || fAnchor.cell == fCaret.cell)
		return false;
	document_location where = fCaret;
	where.cell = 0;
	where.cell_block = 0;
	where.offset = 0;
	BDocumentKit::BFlow* flow = fDocument->FlowAt(where);
	BDocumentKit::BBlock* block = flow != NULL
		? flow->BlockAt(where.block) : NULL;
	if (block == NULL || block->Kind() != BDocumentKit::B_TABLE_BLOCK)
		return false;
	int32 columns = static_cast<BDocumentKit::BTable*>(block)
		->CountColumns();
	int32 a = fAnchor.cell - 1;
	int32 b = fCaret.cell - 1;
	*table = where;
	*firstRow = std::min(a / columns, b / columns);
	*lastRow = std::max(a / columns, b / columns);
	*firstColumn = std::min(a % columns, b % columns);
	*lastColumn = std::max(a % columns, b % columns);
	return true;
}


void
PageView::Select(const document_extent& range)
{
	_InvalidateSelection();
	_InvalidateCaret();
	_EndEquation();
	if (fImageSelected) {
		Invalidate(_ToView(fLayout.BlockFrame(fImage)).InsetByCopy(-6, -6));
		fImageSelected = false;
	}
	// Review 4.14: text being composed belongs to the old caret.
	if (!fInputText.IsEmpty())
		_CancelInputMethod();
	fAnchor = range.start;
	fCaret = range.end;
	fTypingValid = false;
	fGoalValid = false;
	fHistory->BreakMerge();
	_SelectionChanged();
}


void
PageView::SelectAll()
{
	document_extent range;
	range.start = fDocument->StartLocation();
	range.end = fDocument->EndLocation();
	BDocumentKit::BFlow* flow = fDocument->FlowAt(fCaret);
	if (flow != NULL && flow->CountBlocks() > 0
		&& (fCaret.flow != BDocumentKit::B_BODY_FLOW || fCaret.cell != 0)) {
		// Review 1.5: in a header, footer, note or table cell, the text of
		// that flow only.
		range.start = range.end = fCaret;
		int32& first = fCaret.cell != 0 ? range.start.cell_block
			: range.start.block;
		int32& last = fCaret.cell != 0 ? range.end.cell_block
			: range.end.block;
		first = 0;
		range.start.offset = 0;
		last = flow->CountBlocks() - 1;
		BParagraph* paragraph = fDocument->ParagraphAt(range.end);
		range.end.offset = paragraph != NULL ? paragraph->Length() : 0;
	}
	Select(range);
}


void
PageView::_SetCaret(const document_location& caret, bool extend,
	bool keepGoal)
{
	// A selection stays in one flow: the body, or one header or footer,
	// and in one note.
	if (extend && (caret.flow != fAnchor.flow
			|| caret.note != fAnchor.note
			|| (caret.flow != BDocumentKit::B_BODY_FLOW
				&& caret.section != fAnchor.section)))
		return;
	// Several cells of one table, in one section. Not from the body into
	// a cell, and not into a different block that also uses cell numbers.
	if (extend && caret.cell != fAnchor.cell) {
		if (caret.cell == 0 || fAnchor.cell == 0
			|| caret.block != fAnchor.block
			|| caret.section != fAnchor.section
			|| caret.flow != fAnchor.flow)
			return;
	} else if (extend && caret.cell != 0 && caret.block != fAnchor.block)
		return;
	_InvalidateSelection();
	_InvalidateCaret();
	if (fEquation != 0) {
		// Round 8: the caret leaves the equation.
		Invalidate(_ToView(_EquationFrame()).InsetByCopy(-3, -3));
		fEquation = 0;
	}
	if (fImageSelected) {
		Invalidate(_ToView(fLayout.BlockFrame(fImage)).InsetByCopy(-6, -6));
		fImageSelected = false;
	}
	if (!extend)
		fAnchor = caret;
	fCaret = caret;
	if (!keepGoal)
		fGoalValid = false;
	fTypingValid = false;
	fHistory->BreakMerge();
	fCaretVisible = true;
	_SelectionChanged();
}


void
PageView::_SelectionChanged()
{
	document_location table;
	int32 firstRow;
	int32 firstColumn;
	int32 lastRow;
	int32 lastColumn;
	if (CellSelection(&table, &firstRow, &firstColumn, &lastRow,
			&lastColumn)) {
		fLayout.GetCells(table, firstRow, firstColumn, lastRow, lastColumn,
			fSelectionRects);
	} else
		fLayout.GetSelection(Selection(), fSelectionRects);
	_InvalidateSelection();
	// Review 5.9: only the cards that stop or start being the current one
	// are drawn again.
	int32 current = _CurrentCard();
	if (current != fCurrentCard) {
		_InvalidateCard(fCurrentCard);
		_InvalidateCard(current);
		fCurrentCard = current;
	}
	fCaretVisible = true;
	_InvalidateCaret();
	if (Window() != NULL)
		Window()->PostMessage(MSG_SELECTION_CHANGED);
}


void
PageView::_InvalidateSelection()
{
	for (size_t i = 0; i < fSelectionRects.size(); i++)
		Invalidate(_ToView(fSelectionRects[i]).InsetByCopy(-2, -2));
}


void
PageView::_InvalidateCaret()
{
	Invalidate(_ToView(fLayout.CaretRect(fCaret)).InsetByCopy(-3, -2));
	if (fEquation != 0)
		Invalidate(_ToView(_EquationFrame()).InsetByCopy(-3, -3));
}


/*!	Only the drop caret is drawn again while something is dragged over the
	page, as BTextView::_DragCaret() does: a whole page on every mouse move
	made the window fall seconds behind, and a drop seemed to come late.
*/
void
PageView::_InvalidateDropCaret()
{
	Invalidate(_ToView(fLayout.CaretRect(fDropPosition)).InsetByCopy(-3, -2));
}


character_attributes
PageView::_AttributesAt(const document_location& position) const
{
	BParagraph* paragraph = fDocument->ParagraphAt(position);
	character_attributes attributes = fDocument->DefaultAttributes();
	if (paragraph != NULL)
		attributes = paragraph->AttributesAt(position.offset);
	// Text typed at the end of a link is not part of it: only inside a
	// link does new text take the link.
	if (attributes.link != 0 && (paragraph == NULL
			|| position.offset >= paragraph->Length()
			|| paragraph->AttributesAt(position.offset + 1).link
				!= attributes.link))
		attributes.link = 0;
	const character_attributes& defaults = fDocument->DefaultAttributes();
	if (attributes.family[0] == '\0')
		strlcpy(attributes.family, defaults.family, sizeof(attributes.family));
	if (attributes.size <= 0)
		attributes.size = defaults.size;
	return attributes;
}


int32
PageView::LinkAt(const document_location& position,
	document_extent* range) const
{
	BParagraph* paragraph = fDocument->ParagraphAt(position);
	if (paragraph == NULL)
		return 0;
	// The character after the position, else the one before it.
	int32 offset = 0;
	int32 index = -1;
	for (int32 i = 0; i < paragraph->CountRuns(); i++) {
		int32 length = paragraph->RunAt(i)->Length();
		if (position.offset < offset + length
			|| (position.offset == offset + length
				&& i == paragraph->CountRuns() - 1)) {
			index = i;
			break;
		}
		offset += length;
	}
	if (index < 0)
		return 0;
	int32 link = paragraph->RunAt(index)->Attributes().link;
	if (link == 0 && position.offset == offset && index > 0) {
		index--;
		offset -= paragraph->RunAt(index)->Length();
		link = paragraph->RunAt(index)->Attributes().link;
	}
	if (link == 0 || range == NULL)
		return link;
	// The runs of the same link around it.
	int32 first = index;
	int32 start = offset;
	while (first > 0
		&& paragraph->RunAt(first - 1)->Attributes().link == link) {
		first--;
		start -= paragraph->RunAt(first)->Length();
	}
	int32 end = offset;
	for (int32 i = index; i < paragraph->CountRuns()
			&& paragraph->RunAt(i)->Attributes().link == link; i++)
		end += paragraph->RunAt(i)->Length();
	range->start = range->end = position;
	range->start.offset = start;
	range->end.offset = end;
	return link;
}


void
PageView::OpenLink(const char* url)
{
	if (url == NULL || url[0] == '\0')
		return;
	if (url[0] == '#') {
		document_location place;
		int32 bookmark = fDocument->FindBookmark(url + 1);
		if (bookmark == 0
			|| fDocument->GetBookmarkLocation(bookmark, &place) != B_OK)
			return;
		document_extent range = { place, place };
		Select(range);
		ScrollToCaret();
		return;
	}
	BUrl link(url, false);
	BString scheme(link.Protocol());
	scheme.ToLower();
	if (scheme == "http" || scheme == "https" || scheme == "mailto") {
		link.OpenWithPreferredApplication(false);
		return;
	}
	BString ask(B_TRANSLATE("Open this link?\n\n"));
	const int32 kShown = 240;
	int32 shown = 0;
	int32 i = 0;
	for (; url[i] != '\0' && shown < kShown; i++) {
		unsigned char c = (unsigned char)url[i];
		if (c < 0x20 || c == 0x7f) {
			char hex[8];
			snprintf(hex, sizeof(hex), "\\x%02x", c);
			ask << hex;
			shown += 4;
		} else {
			ask << (char)c;
			shown++;
		}
	}
	if (url[i] != '\0')
		ask << "...";
	BAlert* alert = new BAlert(B_TRANSLATE("Link"), ask.String(),
		B_TRANSLATE("Cancel"), B_TRANSLATE("Open"), NULL,
		B_WIDTH_AS_USUAL, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	alert->ButtonAt(1)->MakeDefault(false);
	alert->ButtonAt(0)->MakeDefault(true);
	if (alert->Go() == 1)
		link.OpenWithPreferredApplication(false);
}


bool
PageView::_FollowLink(BPoint canvas)
{
	document_location heading;
	if (fLayout.ContentsEntryAt(canvas, &heading)) {
		document_extent range = { heading, heading };
		Select(range);
		ScrollToCaret();
		return true;
	}
	int32 link = _LinkUnder(canvas);
	if (link == 0)
		return false;
	OpenLink(fDocument->LinkAt(link));
	return true;
}


int32
PageView::_LinkUnder(BPoint canvas) const
{
	document_location position = fLayout.PositionAt(canvas);
	// The characters on both sides of the position, on its line.
	BRect caret = fLayout.CaretRect(position);
	if (!caret.IsValid() || canvas.y < caret.top || canvas.y > caret.bottom)
		return 0;
	float left = caret.left;
	float right = caret.left;
	BRect sides[2] = {
		fLayout.CaretRect(fLayout.PreviousCharacter(position)),
		fLayout.CaretRect(fLayout.NextCharacter(position))
	};
	for (int32 i = 0; i < 2; i++) {
		if (!sides[i].IsValid() || sides[i].top != caret.top)
			continue;
		left = std::min(left, sides[i].left);
		right = std::max(right, sides[i].left);
	}
	if (canvas.x < left || canvas.x > right)
		return 0;
	return LinkAt(position, NULL);
}


character_attributes
PageView::CurrentAttributes() const
{
	if (!HasSelection()) {
		if (fTypingValid)
			return fTypingAttributes;
		return _AttributesAt(fCaret);
	}
	// The look of the first selected character.
	document_extent range = Selection();
	BParagraph* paragraph = fDocument->ParagraphAt(range.start);
	document_location first = range.start;
	if (paragraph != NULL && first.offset < paragraph->Length())
		first.offset++;
	return _AttributesAt(first);
}


const paragraph_attributes&
PageView::CurrentParagraph() const
{
	static paragraph_attributes sDefault;
	static bool sInitialized = false;
	if (!sInitialized) {
		BDocumentKit::default_paragraph_attributes(&sDefault);
		sInitialized = true;
	}
	BParagraph* paragraph = fDocument->ParagraphAt(fCaret);
	return paragraph != NULL ? paragraph->Attributes() : sDefault;
}


int32
PageView::CurrentTabStops(tab_stop* stops, int32 maxCount) const
{
	BParagraph* paragraph = fDocument->ParagraphAt(fCaret);
	if (paragraph == NULL)
		return 0;
	int32 count = std::min(maxCount, paragraph->CountTabStops());
	for (int32 i = 0; i < count; i++)
		stops[i] = paragraph->TabStopAt(i);
	return count;
}


int32
PageView::CurrentSection() const
{
	return fCaret.section;
}


int32
PageView::CurrentPage() const
{
	return fLayout.PageOf(fCaret);
}


// #pragma mark - edits


void
PageView::SetFileName(const char* name)
{
	fLayout.SetFileName(name);
	_Relayout();
}


void
PageView::_Relayout()
{
	fLayout.Layout(*fDocument);
	_LayoutComments();
	_MisspellingRects();
	_UpdateScrollBars();
	Invalidate();
}


void
PageView::_DocumentChanged()
{
	// The window checks the changed text again (MSG_DOCUMENT_CHANGED); the
	// old places no longer fit it.
	fMisspellings.clear();
	// Review 4.13: the found places moved with the text; the window finds
	// them again.
	fHitRects.clear();
	fCurrentHitRects.clear();
	_Relayout();
	_CheckEquation();
	if (fImageSelected && !fLayout.BlockFrame(fImage).IsValid())
		fImageSelected = false;
	fLayout.GetSelection(Selection(), fSelectionRects);
	ScrollToCaret();
	fCaretVisible = true;
	if (Window() != NULL) {
		Window()->PostMessage(MSG_DOCUMENT_CHANGED);
		Window()->PostMessage(MSG_SELECTION_CHANGED);
	}
}


void
PageView::DocumentReplaced()
{
	// Review 1.6: nothing of the old document may act on the new one: the
	// comment card closes without a change, the input method stops, a
	// drag and its scrolling end.
	_DropEditor();
	fChosenComment = 0;
	fGeneration++;
	_CancelInputMethod();
	delete fScrollRunner;
	fScrollRunner = NULL;
	fDropShown = false;
	fClickMode = 0;
	fHitRects.clear();
	fCurrentHitRects.clear();
	fAnchor = fCaret = fDocument->StartLocation();
	fImageSelected = false;
	fTypingValid = false;
	fGoalValid = false;
	fEquation = 0;
	fMisspellings.clear();
	_Relayout();
	fLayout.GetSelection(Selection(), fSelectionRects);
	ScrollTo(B_ORIGIN);
	if (Window() != NULL)
		Window()->PostMessage(MSG_SELECTION_CHANGED);
}


status_t
PageView::Do(BDocumentEdit* edit)
{
	if (edit == NULL) {
		// B31: a factory only returns NULL when memory ran out.
		_ShowEditError(B_NO_MEMORY);
		return B_NO_MEMORY;
	}
	if (fDocument->TrackChanges()) {
		// Round 6: a change of look is tracked too.
		BDocumentKit::document_edit_kind kind = edit->Kind();
		if (kind == BDocumentKit::B_EDIT_CHARACTERS
			|| kind == BDocumentKit::B_EDIT_PARAGRAPHS
			|| kind == BDocumentKit::B_EDIT_LISTS) {
			edit = BDocumentEdit::TrackFormat(fDocument, edit,
				writan_author().String(), time(NULL));
		}
	}
	// Review 4.14: an edit other than the composed text itself (that one
	// comes after the composition is confirmed) ends the composition.
	if (!fInputText.IsEmpty())
		_CancelInputMethod();
	// Review 1.27: the comment card's empty comment is no longer the
	// newest edit, and a drag started before moves no text.
	fEditorEdit = NULL;
	fGeneration++;
	status_t status = fHistory->Do(fDocument, edit);
	if (status != B_OK) {
		// B31: the edit says why. B_BAD_VALUE is a change that doesn't
		// apply here (a key at the end of the text), not worth an alert.
		if (status != B_BAD_VALUE)
			_ShowEditError(status);
		return status;
	}
	// The history may have merged the edit into the one before it: the
	// selection comes from the edit it keeps.
	fImageSelected = false;
	const BDocumentEdit* done = fHistory->UndoEdit();
	if (done != NULL) {
		fAnchor = done->ExtentAfter().start;
		fCaret = done->ExtentAfter().end;
	}
	fTypingValid = false;
	fGoalValid = false;
	_DocumentChanged();
	return B_OK;
}


void
PageView::Undo()
{
	document_extent selection;
	if (fHistory->Undo(fDocument, &selection) != B_OK)
		return;
	if (!fInputText.IsEmpty())
		_CancelInputMethod();
	fEditorEdit = NULL;
	fGeneration++;
	fImageSelected = false;
	fAnchor = selection.start;
	fCaret = selection.end;
	fTypingValid = false;
	_DocumentChanged();
}


void
PageView::Redo()
{
	document_extent selection;
	if (fHistory->Redo(fDocument, &selection) != B_OK)
		return;
	if (!fInputText.IsEmpty())
		_CancelInputMethod();
	fEditorEdit = NULL;
	fGeneration++;
	fImageSelected = false;
	fAnchor = selection.start;
	fCaret = selection.end;
	fTypingValid = false;
	_DocumentChanged();
}


void
PageView::InsertText(const char* text, bool typing)
{
	if (fEquation != 0) {
		// Round 8: a symbol, or an input method's text, in the equation.
		_TypeInEquation(text);
		return;
	}
	character_attributes attributes = _TypingAttributes();
	BDocumentKit::document_edit_kind kind = typing
		? BDocumentKit::B_EDIT_TYPING : BDocumentKit::B_EDIT_INSERT;
	if (fDocument->TrackChanges()) {
		Do(BDocumentEdit::TrackedInsertText(fDocument, Selection(), text,
			attributes, writan_author().String(), time(NULL), kind));
		return;
	}
	Do(BDocumentEdit::InsertText(fDocument, Selection(), text, attributes,
		kind));
}


void
PageView::InsertLineBreak()
{
	InsertText(kLineBreak, false);
}


void
PageView::DeleteBackward()
{
	if (_DeleteImage())
		return;
	document_extent range = Selection();
	if (!HasSelection()) {
		// At the start of a paragraph after an image: the image is chosen
		// first. After a table nothing happens.
		if (_BlockNextTo(fCaret, false))
			return;
		// At the start of a section: its section break goes.
		if (fCaret.flow == BDocumentKit::B_BODY_FLOW && fCaret.cell == 0
			&& fCaret.block == 0 && fCaret.offset == 0
			&& fCaret.section > 0) {
			Do(BDocumentEdit::RemoveSection(fDocument, fCaret.section));
			return;
		}
		range.start = fLayout.PreviousCharacter(fCaret);
		if (compare_positions(range.start, range.end) == 0
			|| range.start.cell != range.end.cell)
			return;
	}
	if (fDocument->TrackChanges()) {
		Do(BDocumentEdit::TrackedDeleteRange(fDocument, range,
			writan_author().String(), time(NULL), false));
		return;
	}
	Do(BDocumentEdit::DeleteRange(fDocument, range));
}


void
PageView::DeleteForward()
{
	if (_DeleteImage())
		return;
	document_extent range = Selection();
	if (!HasSelection()) {
		if (_BlockNextTo(fCaret, true))
			return;
		BSection* section = fDocument->SectionAt(fCaret.section);
		BParagraph* paragraph = fDocument->ParagraphAt(fCaret);
		if (fCaret.flow == BDocumentKit::B_BODY_FLOW && fCaret.cell == 0
			&& section != NULL && paragraph != NULL
			&& fCaret.block == section->CountBlocks() - 1
			&& fCaret.offset == paragraph->Length()
			&& fCaret.section + 1 < fDocument->CountSections()) {
			Do(BDocumentEdit::RemoveSection(fDocument, fCaret.section + 1));
			return;
		}
		range.end = fLayout.NextCharacter(fCaret);
		if (compare_positions(range.start, range.end) == 0
			|| range.start.cell != range.end.cell)
			return;
	}
	if (fDocument->TrackChanges()) {
		// The caret goes past what is deleted, as Delete does.
		Do(BDocumentEdit::TrackedDeleteRange(fDocument, range,
			writan_author().String(), time(NULL), !HasSelection()));
		return;
	}
	Do(BDocumentEdit::DeleteRange(fDocument, range));
}


bool
PageView::_DeleteImage()
{
	if (!fImageSelected)
		return false;
	document_extent before;
	before.start = before.end = fCaret;
	document_extent after;
	after.start = after.end = fImage;
	after.start.cell = after.end.cell = 0;
	after.start.offset = after.end.offset = 0;
	BDocumentKit::BFlow* flow = fDocument->FlowAt(fImage.section, fImage.flow);
	int32 landed = -1;
	if (flow != NULL) {
		for (int32 b = fImage.block + 1; b < flow->CountBlocks(); b++) {
			if (flow->BlockAt(b)->Kind() == BDocumentKit::B_PARAGRAPH_BLOCK) {
				landed = b - 1;
				break;
			}
		}
		if (landed < 0) {
			for (int32 b = fImage.block - 1; b >= 0; b--) {
				if (flow->BlockAt(b)->Kind()
						== BDocumentKit::B_PARAGRAPH_BLOCK) {
					landed = b;
					break;
				}
			}
		}
	}
	if (landed < 0)
		landed = 0;
	after.start.block = after.end.block = landed;
	Do(BDocumentEdit::ReplaceBlock(fDocument, fImage, NULL, before, after));
	return true;
}


bool
PageView::_BlockNextTo(const document_location& caret, bool forward)
{
	// A table or object next to the caret, at the edge of a paragraph of a
	// flow (not in a cell): an image, shape, chart or contents gets chosen,
	// a table stays.
	if (caret.cell != 0)
		return false;
	BParagraph* paragraph = fDocument->ParagraphAt(caret);
	if (paragraph == NULL
		|| caret.offset != (forward ? paragraph->Length() : 0))
		return false;
	BDocumentKit::BFlow* flow = fDocument->FlowAt(caret);
	BDocumentKit::BBlock* block = flow != NULL
		? flow->BlockAt(caret.block + (forward ? 1 : -1)) : NULL;
	if (block == NULL || block->Kind() == BDocumentKit::B_PARAGRAPH_BLOCK)
		return false;
	if (block->Kind() != BDocumentKit::B_TABLE_BLOCK) {
		document_location image = caret;
		image.block += forward ? 1 : -1;
		image.offset = 0;
		SelectImage(image);
	}
	return true;
}


void
PageView::SetCharacterAttributes(const character_attributes& attributes,
	uint32 mask)
{
	if (!HasSelection()) {
		// No selection: the look of what is typed next.
		character_attributes typing = CurrentAttributes();
		apply_mask(typing, attributes, mask);
		fTypingAttributes = typing;
		fTypingValid = true;
		if (Window() != NULL)
			Window()->PostMessage(MSG_SELECTION_CHANGED);
		return;
	}
	Do(BDocumentEdit::SetCharacterAttributes(fDocument, Selection(),
		attributes, mask));
}


void
PageView::SetParagraphAttributes(const paragraph_attributes& attributes,
	uint32 mask)
{
	Do(BDocumentEdit::SetParagraphAttributes(fDocument, Selection(),
		attributes, mask));
}


void
PageView::SetTabStops(const tab_stop* stops, int32 count)
{
	Do(BDocumentEdit::SetTabStops(fDocument, Selection(), stops, count));
}


void
PageView::SetPageSetup(const page_setup& setup)
{
	Do(BDocumentEdit::SetPageSetup(fDocument, CurrentSection(), setup));
}


// #pragma mark - clipboard


void
PageView::Copy()
{
	if (!HasSelection())
		return;
	BMessage selection;
	_AddSelectionData(&selection);
	if (!be_clipboard->Lock())
		return;
	be_clipboard->Clear();
	BMessage* clip = be_clipboard->Data();
	if (clip != NULL) {
		char* name;
		type_code type;
		for (int32 i = 0; selection.GetInfo(B_MIME_TYPE, i, &name, &type)
				== B_OK; i++) {
			const void* data;
			ssize_t size;
			if (selection.FindData(name, B_MIME_TYPE, &data, &size) == B_OK)
				clip->AddData(name, B_MIME_TYPE, data, size);
		}
		be_clipboard->Commit();
	}
	be_clipboard->Unlock();
}


void
PageView::_AddSelectionData(BMessage* data) const
{
	BDocument fragment(fDocument->SectionAt(fCaret.section)->PageSetup(),
		fDocument->DefaultAttributes());
	if (fDocument->CopyRange(Selection(), &fragment) != B_OK)
		return;

	document_extent all;
	all.start = fragment.StartLocation();
	all.end = fragment.EndLocation();
	BString text;
	fragment.GetText(all, &text);
	BString styledText;
	text_run_array* runs = NULL;
	fragment.GetStyledText(&styledText, &runs);
	BMallocIO flattened;
	status_t flattenStatus = fragment.Flatten(&flattened);

	data->AddData("text/plain", B_MIME_TYPE, text.String(), text.Length());
	if (runs != NULL) {
		int32 size = 0;
		void* flat = BTextView::FlattenRunArray(runs, &size);
		if (flat != NULL) {
			data->AddData(kRunArrayMime, B_MIME_TYPE, flat, size);
			free(flat);
		}
	}
	if (flattenStatus == B_OK) {
		data->AddData(R5_DOCUMENT_MIME_TYPE, B_MIME_TYPE,
			flattened.Buffer(), flattened.BufferLength());
	}
	BTextView::FreeRunArray(runs);
}


void
PageView::Cut()
{
	if (!HasSelection())
		return;
	Copy();
	if (fDocument->TrackChanges()) {
		Do(BDocumentEdit::TrackedDeleteRange(fDocument, Selection(),
			writan_author().String(), time(NULL)));
		return;
	}
	Do(BDocumentEdit::DeleteRange(fDocument, Selection()));
}


void
PageView::Paste()
{
	if (!be_clipboard->Lock())
		return;
	BMessage clip;
	if (be_clipboard->Data() != NULL)
		clip = *be_clipboard->Data();
	be_clipboard->Unlock();
	_InsertData(&clip);
}


void
PageView::_InsertData(const BMessage* clip)
{
	// Check of round 8, N7: in an equation the text goes into it.
	if (fEquation != 0) {
		_PasteInEquation(clip);
		return;
	}

	const void* data = NULL;
	ssize_t size = 0;
	BDocument fragment(fDocument->SectionAt(fCaret.section)->PageSetup(),
		CurrentAttributes());
	bool haveFragment = false;
	BString plain;

	if (clip != NULL) {
		// The richest kind first: a document, styled text, plain text.
		if (clip->FindData(R5_DOCUMENT_MIME_TYPE, B_MIME_TYPE, &data, &size)
				== B_OK) {
			BMemoryIO io(data, size);
			haveFragment = fragment.Unflatten(&io) == B_OK;
		}
		const void* textData = NULL;
		ssize_t textSize = 0;
		if (clip->FindData("text/plain", B_MIME_TYPE, &textData, &textSize)
				== B_OK)
			plain.SetTo((const char*)textData, textSize);
		if (!haveFragment && plain.Length() > 0
			&& clip->FindData(kRunArrayMime, B_MIME_TYPE, &data, &size)
				== B_OK) {
			text_run_array* runs = BDocumentKit::unflatten_run_array(data,
				size);
			if (runs != NULL) {
				haveFragment = fragment.SetToStyledText(plain.String(),
					plain.Length(), runs) == B_OK;
				BTextView::FreeRunArray(runs);
			}
		}
	}

	if (haveFragment && fDocument->TrackChanges()) {
		Do(BDocumentEdit::TrackedReplaceRange(fDocument, Selection(),
			&fragment, writan_author().String(), time(NULL)));
	} else if (haveFragment) {
		Do(BDocumentEdit::ReplaceRange(fDocument, Selection(), &fragment,
			BDocumentKit::B_EDIT_INSERT));
	} else if (plain.Length() > 0) {
		// Review 4.14: a lone CR (old Mac text) ends a paragraph too.
		plain.ReplaceAll("\r\n", "\n");
		plain.ReplaceAll("\r", "\n");
		InsertText(plain.String(), false);
	}
}


void
PageView::ChangeCase(int32 kind)
{
	document_extent range = Selection();
	if (!HasSelection()) {
		// As in Word: the word at the caret.
		range = fLayout.WordAt(fCaret);
		if (compare_positions(range.start, range.end) == 0)
			return;
	}
	BDocument fragment(fDocument->SectionAt(range.start.section)->PageSetup(),
		CurrentAttributes());
	if (fDocument->CopyRange(range, &fragment) != B_OK)
		return;
	writan_change_case(fragment, kind, fDocument->Language());

	status_t status;
	if (fDocument->TrackChanges()) {
		status = Do(BDocumentEdit::TrackedReplaceRange(fDocument, range,
			&fragment, writan_author().String(), time(NULL)));
	} else {
		status = Do(BDocumentEdit::ReplaceRange(fDocument, range, &fragment,
			BDocumentKit::B_EDIT_INSERT));
	}
	if (status != B_OK)
		return;
	// The changed text stays chosen, as in Word.
	document_extent changed;
	changed.start = range.start;
	changed.end = fCaret;
	Select(changed);
}


// #pragma mark - input


void
PageView::MakeFocus(bool focus)
{
	if (!focus)
		_CancelInputMethod();
	BView::MakeFocus(focus);
	fCaretVisible = true;
	_InvalidateCaret();
	_InvalidateSelection();
}


void
PageView::WindowActivated(bool active)
{
	BView::WindowActivated(active);
	fActive = active;
	fCaretVisible = true;
	_InvalidateCaret();
	_InvalidateSelection();
}


void
PageView::KeyDown(const char* bytes, int32 numBytes)
{
	int32 modifiers = 0;
	if (Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("modifiers", &modifiers);
	bool shift = (modifiers & B_SHIFT_KEY) != 0;
	bool word = (modifiers & (B_CONTROL_KEY | B_OPTION_KEY)) != 0;
	bool command = (modifiers & B_COMMAND_KEY) != 0;

	// Round 8: in an equation the keys move and type in it.
	if (fEquation != 0 && _EquationKey(bytes, numBytes, modifiers))
		return;

	switch (bytes[0]) {
		case B_BACKSPACE:
			DeleteBackward();
			return;
		case B_DELETE:
			DeleteForward();
			return;
		case B_ENTER:
		{
			if (shift) {
				InsertLineBreak();
				return;
			}
			// Enter in an empty list item ends the list.
			BParagraph* paragraph = fDocument->ParagraphAt(fCaret);
			if (!HasSelection() && paragraph != NULL
				&& paragraph->Length() == 0
				&& paragraph->Attributes().list != 0) {
				BMessage leave(MSG_LIST_FORMAT);
				leave.AddInt32("kind", -1);
				Window()->PostMessage(&leave);
				return;
			}
			_AutoCorrect(true);
			InsertText("\n", false);
			return;
		}
		case B_TAB:
		{
			bool inTable = false;
			if (fCaret.cell != 0) {
				BDocumentKit::BFlow* host = fDocument->FlowAt(fCaret.section,
					fCaret.flow);
				BDocumentKit::BBlock* block = host != NULL
					? host->BlockAt(fCaret.block) : NULL;
				inTable = block != NULL
					&& block->Kind() == BDocumentKit::B_TABLE_BLOCK;
			}
			if (inTable && !command) {
				// In a table: the next cell, Shift+Tab the one before; Tab
				// in the last cell adds a row.
				document_location next = fLayout.NextCell(fCaret, shift);
				if (compare_positions(next, fCaret) != 0) {
					_SetCaret(next, false);
					ScrollToCaret();
				} else if (!shift) {
					BMessage row(MSG_TABLE_ROW);
					row.AddInt32("where", 1);
					row.AddBool("tab", true);
					Window()->PostMessage(&row);
				}
				return;
			}
			// Tab at the start of a list item moves it a level in,
			// Shift+Tab a level out.
			BParagraph* paragraph = fDocument->ParagraphAt(fCaret);
			if (paragraph != NULL && paragraph->Attributes().list != 0
				&& (fCaret.offset == 0 || shift || HasSelection())) {
				BMessage level(MSG_LIST_LEVEL);
				level.AddInt32("delta", shift ? -1 : 1);
				Window()->PostMessage(&level);
				return;
			}
			if (!shift)
				InsertText("\t");
			return;
		}
		case B_ESCAPE:
			if (fImageSelected)
				_SetCaret(fCaret, false);
			return;

		case B_LEFT_ARROW:
		case B_RIGHT_ARROW:
		{
			bool forward = bytes[0] == B_RIGHT_ARROW;
			// In a right-to-left paragraph left goes forward.
			bool rightToLeft = fLayout.IsRightToLeft(fCaret);
			if (rightToLeft)
				forward = !forward;
			int32 equation = 0;
			document_location before = fLayout.PreviousCharacter(fCaret);
			// Round 8: into the equation at the side the caret comes from.
			// Check of round 8, N39: an equation runs left to right, also
			// in a right-to-left paragraph; there the caret going forward
			// (left) comes in at its right end, its last place.
			auto lastPlace = [&](int32 id) {
				BDocumentKit::BEquation found;
				return fDocument->GetEquation(id, &found) == B_OK
					? EquationTree::Units(
						BDocumentKit::EquationAccess::Tree(found).nodes)
					: 0;
			};
			if (!HasSelection() && !shift && !word && forward
				&& _EquationField(fCaret, &equation)) {
				EquationTree::Position start;
				start.offset = rightToLeft ? lastPlace(equation) : 0;
				_EnterEquation(fCaret, equation, start);
			} else if (!HasSelection() && !shift && !word && !forward
				&& compare_positions(before, fCaret) != 0
				&& _EquationField(before, &equation)) {
				EquationTree::Position end;
				end.offset = rightToLeft ? 0 : lastPlace(equation);
				_EnterEquation(before, equation, end);
			} else if (HasSelection() && !shift) {
				document_extent range = Selection();
				_SetCaret(forward ? range.end : range.start, false);
			} else if (forward) {
				_SetCaret(word ? fLayout.NextWord(fCaret)
					: fLayout.NextCharacter(fCaret), shift);
			} else {
				_SetCaret(word ? fLayout.PreviousWord(fCaret)
					: fLayout.PreviousCharacter(fCaret), shift);
			}
			ScrollToCaret();
			return;
		}

		case B_UP_ARROW:
		case B_DOWN_ARROW:
		{
			if (!fGoalValid) {
				fGoalX = fLayout.CaretRect(fCaret).left;
				fGoalValid = true;
			}
			document_location target;
			if (command) {
				target = bytes[0] == B_UP_ARROW
					? fDocument->StartLocation() : fDocument->EndLocation();
			} else {
				target = bytes[0] == B_UP_ARROW
					? fLayout.PositionAbove(fCaret, fGoalX)
					: fLayout.PositionBelow(fCaret, fGoalX);
			}
			_SetCaret(target, shift, !command);
			ScrollToCaret();
			return;
		}

		case B_HOME:
			_SetCaret(command ? fDocument->StartLocation()
				: fLayout.LineStart(fCaret), shift);
			ScrollToCaret();
			return;
		case B_END:
			_SetCaret(command ? fDocument->EndLocation()
				: fLayout.LineEnd(fCaret), shift);
			ScrollToCaret();
			return;

		case B_PAGE_UP:
		case B_PAGE_DOWN:
		{
			float page = Bounds().Height() / Scale();
			BRect caret = fLayout.CaretRect(fCaret);
			BPoint target(caret.left, (caret.top + caret.bottom) / 2
				+ (bytes[0] == B_PAGE_UP ? -page : page));
			_SetCaret(fLayout.PositionAt(target), shift);
			ScrollToCaret();
			return;
		}

		default:
			break;
	}

	if ((uint8)bytes[0] < 0x20 || command) {
		BView::KeyDown(bytes, numBytes);
		return;
	}
	BString text(bytes, numBytes);
	WritanPreferences preferences = writan_preferences();
	if (numBytes == 1 && (bytes[0] == '"' || bytes[0] == '\'')
		&& preferences.smartQuotes) {
		// Smart quotes in the language of the text (round 7).
		BParagraph* paragraph = fDocument->ParagraphAt(Selection().start);
		std::string before;
		if (paragraph != NULL) {
			before.assign(paragraph->Text(), std::min(paragraph->Length(),
				std::max<int32>(0, Selection().start.offset)));
		}
		text = writan_smart_quote(before, bytes[0],
			_LanguageAtCaret().String()).c_str();
	}
	InsertText(text.String());
	if (numBytes == 1 && strchr(" ,.;:!?", bytes[0]) != NULL)
		_AutoCorrect(false);
}


BString
PageView::_LanguageAtCaret() const
{
	BString language(CurrentAttributes().language);
	if (language.IsEmpty() && fDocument->Language() != NULL)
		language = fDocument->Language();
	return language;
}


/*!	"Replace text as you type": the correction is an edit of its own after
	the typed space or punctuation, so one Undo takes it back and leaves
	what was typed (WordCraft's AutoCorrect, AutoCorrect.cpp).
*/
void
PageView::_AutoCorrect(bool onEnter)
{
	if (HasSelection())
		return;
	BParagraph* paragraph = fDocument->ParagraphAt(fCaret);
	if (paragraph == NULL || fCaret.offset <= 0
		|| fCaret.offset > paragraph->Length())
		return;
	std::string before(paragraph->Text(), fCaret.offset);
	int32 from;
	int32 end;
	std::string to;
	if (!writan_autocorrect(writan_preferences(), before, onEnter,
			_LanguageAtCaret().String(), &from, &end, &to))
		return;

	int32 trigger = fCaret.offset - end;
	document_extent word;
	word.start = word.end = fCaret;
	word.start.offset = from;
	word.end.offset = end;
	character_attributes attributes = _AttributesAt(word.start);
	fHistory->BreakMerge();
	status_t status;
	if (fDocument->TrackChanges()) {
		status = Do(BDocumentEdit::TrackedInsertText(fDocument, word,
			to.c_str(), attributes, writan_author().String(), time(NULL),
			BDocumentKit::B_EDIT_INSERT));
	} else {
		status = Do(BDocumentEdit::InsertText(fDocument, word, to.c_str(),
			attributes, BDocumentKit::B_EDIT_INSERT));
	}
	if (status != B_OK)
		return;
	// The caret back after what was typed (the edit leaves it after the
	// replacement); the next typing is a new step.
	document_location caret = fCaret;
	caret.offset += trigger;
	document_extent after = { caret, caret };
	Select(after);
	fHistory->BreakMerge();
}


void
PageView::MouseDown(BPoint where)
{
	if (!IsFocus())
		MakeFocus(true);
	_CancelInputMethod();

	int32 clicks = 1;
	int32 modifiers = 0;
	if (Window()->CurrentMessage() != NULL) {
		Window()->CurrentMessage()->FindInt32("clicks", &clicks);
		Window()->CurrentMessage()->FindInt32("modifiers", &modifiers);
	}
	int32 buttons = 0;
	if (Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", &buttons);
	// A comment card: chosen; twice opens it for editing, the secondary
	// button shows what can be done with it.
	int32 card = _CardAt(_ToCanvas(where));
	if (card != 0) {
		fClickMode = 0;
		document_extent range;
		if (fDocument->GetCommentExtent(card, &range) == B_OK)
			Select(range);
		fChosenComment = card;
		Invalidate();
		if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0)
			_CommentMenu(card, ConvertToScreen(where));
		else if (clicks == 2)
			EditComment(card);
		return;
	}
	fChosenComment = 0;
	{
		// Round 8: a click in an equation puts the caret in it.
		document_location at;
		int32 equation = 0;
		EquationTree::Position position;
		if ((modifiers & B_SHIFT_KEY) == 0
			&& _EquationHit(_ToCanvas(where), &at, &equation, &position)) {
			_EnterEquation(at, equation, position);
			fClickMode = 0;
			if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
				BMessage menu(MSG_CONTEXT_MENU);
				menu.AddPoint("where", ConvertToScreen(where));
				Window()->PostMessage(&menu);
			}
			return;
		}
	}
	if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0) {
		// The context menu: at the click, unless it is in the selection.
		document_location position = fLayout.PositionAt(_ToCanvas(where));
		document_extent selection = Selection();
		if (!HasSelection() || compare_positions(position, selection.start) < 0
			|| compare_positions(position, selection.end) > 0) {
			_SetCaret(position, false);
		}
		fClickMode = 0;
		BMessage menu(MSG_CONTEXT_MENU);
		menu.AddPoint("where", ConvertToScreen(where));
		Window()->PostMessage(&menu);
		return;
	}
	if ((modifiers & B_COMMAND_KEY) != 0 && _FollowLink(_ToCanvas(where))) {
		fClickMode = 0;
		return;
	}
	document_location image;
	if ((modifiers & B_SHIFT_KEY) == 0
		&& fLayout.ImageAt(_ToCanvas(where), &image)) {
		SelectImage(image);
		fClickMode = 0;
		// A floating picture moves where it is dragged (round 7).
		BDocumentKit::BSection* section = fDocument->SectionAt(image.section);
		BDocumentKit::BBlock* block = section != NULL
			? section->BlockAt(image.block) : NULL;
		if (block != NULL && block->Kind() == BDocumentKit::B_IMAGE_BLOCK
			&& static_cast<BDocumentKit::BImageBlock*>(block)->Format().wrap
				!= BDocumentKit::B_IMAGE_WRAP_INLINE) {
			fClickMode = kMovingImage;
			fMoveStart = _ToCanvas(where);
			fMoveDelta = B_ORIGIN;
			SetMouseEventMask(B_POINTER_EVENTS,
				B_LOCK_WINDOW_FOCUS | B_NO_POINTER_HISTORY);
		}
		return;
	}
	document_location position = fLayout.PositionAt(_ToCanvas(where));

	if ((modifiers & B_SHIFT_KEY) != 0) {
		_SetCaret(position, true);
		fClickMode = 1;
	} else if (clicks == 2) {
		fClickRange = fLayout.WordAt(position);
		Select(fClickRange);
		fClickMode = 2;
	} else if (clicks >= 3) {
		fClickRange = fLayout.ParagraphAt(position);
		Select(fClickRange);
		fClickMode = 3;
	} else if (HasSelection()
		&& compare_positions(position, Selection().start) >= 0
		&& compare_positions(position, Selection().end) <= 0) {
		// In the selection: a drag, or a click when the mouse does not
		// move (MouseUp()).
		fDragStart = where;
		fClickMode = kMaybeDrag;
	} else {
		_SetCaret(position, false);
		fClickMode = 1;
	}
	SetMouseEventMask(B_POINTER_EVENTS,
		B_LOCK_WINDOW_FOCUS | B_NO_POINTER_HISTORY);
}


void
PageView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	if (fClickMode == 0) {
		// A drag over the page shows where it would land.
		bool showDrop = dragMessage != NULL && transit != B_EXITED_VIEW
			&& transit != B_OUTSIDE_VIEW;
		if (showDrop || fDropShown) {
			document_location position = showDrop
				? fLayout.PositionAt(_ToCanvas(where)) : fDropPosition;
			if (showDrop != fDropShown
				|| compare_positions(position, fDropPosition) != 0) {
				if (fDropShown)
					_InvalidateDropCaret();
				fDropShown = showDrop;
				fDropPosition = position;
				if (fDropShown)
					_InvalidateDropCaret();
			}
		}
		if (dragMessage == NULL)
			_UpdateCursor(where);
		BView::MouseMoved(where, transit, dragMessage);
		return;
	}
	if (fClickMode == kMovingImage) {
		BRect frame = fLayout.BlockFrame(fImage);
		if (!frame.IsValid())
			return;
		Invalidate(_ToView(frame.OffsetByCopy(fMoveDelta)).InsetByCopy(-2, -2));
		fMoveDelta = _ToCanvas(where) - fMoveStart;
		Invalidate(_ToView(frame.OffsetByCopy(fMoveDelta)).InsetByCopy(-2, -2));
		return;
	}
	if (fClickMode == kMaybeDrag) {
		BPoint moved = where - fDragStart;
		if (fabsf(moved.x) > 4 || fabsf(moved.y) > 4) {
			fClickMode = 0;
			_StartDrag(where);
		}
		return;
	}
	if (_ExtendSelection(where)) {
		// Outside the view: the selection goes on growing while the
		// mouse stays there, as in BTextView.
		if (fScrollRunner == NULL) {
			BMessage scroll(MSG_AUTO_SCROLL);
			fScrollRunner = new BMessageRunner(BMessenger(this), &scroll,
				50000);
		}
	} else
		_StopAutoScroll();
}


bool
PageView::_ExtendSelection(BPoint where)
{
	document_location position = fLayout.PositionAt(_ToCanvas(where));
	if (fClickMode == 1)
		_SetCaret(position, true);
	else {
		// Whole words or paragraphs.
		if (position.flow != fClickRange.start.flow
			|| position.note != fClickRange.start.note
			|| position.cell != fClickRange.start.cell
			|| (position.cell != 0
				&& position.block != fClickRange.start.block)
			|| (position.flow != BDocumentKit::B_BODY_FLOW
				&& position.section != fClickRange.start.section))
			return !Bounds().Contains(where);
		document_extent range = fClickMode == 2
			? fLayout.WordAt(position) : fLayout.ParagraphAt(position);
		_InvalidateSelection();
		if (compare_positions(range.start, fClickRange.start) < 0) {
			fAnchor = fClickRange.end;
			fCaret = range.start;
		} else {
			fAnchor = fClickRange.start;
			fCaret = range.end;
		}
		_SelectionChanged();
	}

	// Scroll while dragging outside.
	BRect bounds = Bounds();
	if (!bounds.Contains(where)) {
		BPoint to = bounds.LeftTop();
		if (where.y < bounds.top)
			to.y -= std::min(40.0f, bounds.top - where.y);
		else if (where.y > bounds.bottom)
			to.y += std::min(40.0f, where.y - bounds.bottom);
		float scale = Scale();
		to.y = std::max(0.0f, std::min(to.y,
			fLayout.Height() * scale - bounds.Height()));
		if (to != bounds.LeftTop())
			ScrollTo(to);
		return true;
	}
	return false;
}


void
PageView::_StopAutoScroll()
{
	delete fScrollRunner;
	fScrollRunner = NULL;
}


void
PageView::MouseUp(BPoint where)
{
	if (fClickMode == kMovingImage) {
		// The picture's new frame, on the canvas; a click is no move.
		BRect frame = fLayout.BlockFrame(fImage);
		if (frame.IsValid() && (fabsf(fMoveDelta.x) > 2
				|| fabsf(fMoveDelta.y) > 2)) {
			Invalidate(_ToView(frame.OffsetByCopy(fMoveDelta))
				.InsetByCopy(-2, -2));
			BMessage move(MSG_IMAGE_FORMAT);
			move.AddRect("frame", frame.OffsetByCopy(fMoveDelta));
			Window()->PostMessage(&move);
		}
		fMoveDelta = B_ORIGIN;
	} else if (fClickMode == kMaybeDrag) {
		// A click in the selection that did not drag: the caret goes there.
		_SetCaret(fLayout.PositionAt(_ToCanvas(where)), false);
	}
	fClickMode = 0;
	_StopAutoScroll();
	BView::MouseUp(where);
}


void
PageView::_UpdateCursor(BPoint where)
{
	BPoint canvas = _ToCanvas(where);
	int32 kind = 0;
	document_location image;
	bool onPage = false;
	for (int32 i = 0; i < fLayout.CountPages() && !onPage; i++)
		onPage = fLayout.PageAt(i).frame.Contains(canvas);
	if (onPage && _CardAt(canvas) == 0 && !fLayout.ImageAt(canvas, &image)) {
		kind = 1;
		// Command and click follows a link (_FollowLink()).
		document_location heading;
		if ((modifiers() & B_COMMAND_KEY) != 0
			&& (fLayout.ContentsEntryAt(canvas, &heading)
				|| _LinkUnder(canvas) != 0)) {
			kind = 2;
		}
	}
	if (kind == fCursorKind)
		return;
	fCursorKind = kind;
	BCursor cursor(kind == 1 ? B_CURSOR_ID_I_BEAM
		: kind == 2 ? B_CURSOR_ID_FOLLOW_LINK : B_CURSOR_ID_SYSTEM_DEFAULT);
	SetViewCursor(&cursor);
}


void
PageView::_StartDrag(BPoint where)
{
	BMessage drag(B_MIME_DATA);
	_AddSelectionData(&drag);
	drag.AddPointer("writan:source", this);
	drag.AddInt32("writan:generation", (int32)fGeneration);
	fDragRange = Selection();
	BRect frame;
	for (size_t i = 0; i < fSelectionRects.size(); i++)
		frame = frame.IsValid() ? frame | _ToView(fSelectionRects[i])
			: _ToView(fSelectionRects[i]);
	if (!frame.IsValid())
		frame.Set(where.x - 8, where.y - 8, where.x + 8, where.y + 8);
	DragMessage(&drag, frame & Bounds(), this);
}


void
PageView::_Dropped(BMessage* message)
{
	if (fDropShown)
		_InvalidateDropCaret();
	fDropShown = false;
	BPoint point = message->DropPoint();
	ConvertFromScreen(&point);
	document_location position = fLayout.PositionAt(_ToCanvas(point));

	// Files: a picture goes in at the drop, any other file is opened.
	entry_ref ref;
	bool hadFiles = false;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		hadFiles = true;
		BMimeType type;
		bool picture = BMimeType::GuessMimeType(&ref, &type) == B_OK
			&& strncmp(type.Type(), "image/", 6) == 0;
		if (picture && position.cell == 0) {
			_SetCaret(position, false);
			BMessage insert(MSG_IMAGE_FILE);
			insert.AddRef("refs", &ref);
			Window()->PostMessage(&insert);
		} else if (!picture) {
			BMessage open(B_REFS_RECEIVED);
			open.AddRef("refs", &ref);
			be_app->PostMessage(&open);
		}
	}
	if (hadFiles)
		return;

	// A drag out of this page moves the text; with Control or Option it
	// is copied.
	void* source = NULL;
	int32 generation = -1;
	if (!message->IsSourceRemote()
		&& message->FindPointer("writan:source", &source) == B_OK
		&& source == this
		&& message->FindInt32("writan:generation", &generation) == B_OK
		&& (uint32)generation == fGeneration
		&& (modifiers() & (B_CONTROL_KEY | B_OPTION_KEY)) == 0) {
		_MoveRange(fDragRange, position);
		return;
	}
	document_extent at = { position, position };
	Select(at);
	_InsertData(message);
}


static bool
same_container(const document_location& a, const document_location& b)
{
	return a.section == b.section && a.flow == b.flow && a.note == b.note
		&& a.cell == b.cell && (a.cell == 0 || a.block == b.block);
}


/*!	Where `position`, after `range`, is once the text of `range` is gone;
	false when that is not plain to see (another section).
*/
static bool
position_after_delete(const document_location& position,
	const document_extent& range, document_location* moved)
{
	if (!same_container(position, range.end)
		|| !same_container(range.start, range.end)) {
		return false;
	}
	*moved = position;
	bool inCell = position.cell != 0;
	int32 index = inCell ? position.cell_block : position.block;
	int32 endIndex = inCell ? range.end.cell_block : range.end.block;
	int32 startIndex = inCell ? range.start.cell_block : range.start.block;
	if (index == endIndex) {
		moved->offset = range.start.offset + position.offset
			- range.end.offset;
		index = startIndex;
	} else
		index -= endIndex - startIndex;
	if (inCell)
		moved->cell_block = index;
	else
		moved->block = index;
	return true;
}


/*!	The text of `range` moved to `to`, as one undo step. The moved text is
	selected after it.
*/
void
PageView::_MoveRange(const document_extent& range,
	const document_location& to)
{
	if (compare_positions(to, range.start) >= 0
		&& compare_positions(to, range.end) <= 0) {
		// Dropped onto itself.
		document_extent at = { to, to };
		Select(at);
		return;
	}
	BDocument fragment(fDocument->SectionAt(range.start.section)->PageSetup(),
		fDocument->DefaultAttributes());
	if (fDocument->CopyRange(range, &fragment) != B_OK)
		return;
	bool tracked = fDocument->TrackChanges();
	BString author = writan_author();
	time_t when = time(NULL);
	document_extent at = { to, to };
	bool before = compare_positions(to, range.start) < 0;

	// The edit that comes second leaves the positions of the first one
	// alone: before the text, it is deleted first; after it, inserted
	// first. The second is made for the document as the first leaves it.
	BDocumentEdit* first;
	if (before) {
		first = tracked ? BDocumentEdit::TrackedDeleteRange(fDocument, range,
				author.String(), when)
			: BDocumentEdit::DeleteRange(fDocument, range);
	} else {
		first = tracked ? BDocumentEdit::TrackedReplaceRange(fDocument, at,
				&fragment, author.String(), when)
			: BDocumentEdit::ReplaceRange(fDocument, at, &fragment,
				BDocumentKit::B_EDIT_INSERT);
	}
	status_t firstStatus = first != NULL ? first->Do(fDocument) : B_NO_MEMORY;
	if (firstStatus != B_OK) {
		if (firstStatus != B_BAD_VALUE)
			_ShowEditError(firstStatus);
		delete first;
		return;
	}
	BDocumentEdit* second;
	if (before) {
		second = tracked ? BDocumentEdit::TrackedReplaceRange(fDocument, at,
				&fragment, author.String(), when)
			: BDocumentEdit::ReplaceRange(fDocument, at, &fragment,
				BDocumentKit::B_EDIT_INSERT);
	} else {
		second = tracked ? BDocumentEdit::TrackedDeleteRange(fDocument,
				range, author.String(), when)
			: BDocumentEdit::DeleteRange(fDocument, range);
	}
	document_extent inserted = before && second != NULL
		? second->ExtentAfter() : first->ExtentAfter();
	if (first->Undo(fDocument) != B_OK) {
		// Out of memory half way: the document is as `first` left it and
		// no step of the history matches it any more.
		delete first;
		delete second;
		fHistory->Clear();
		fEditorEdit = NULL;
		fGeneration++;
		_DocumentChanged();
		return;
	}
	BDocumentEdit* joined = BDocumentEdit::Join(first, second);
	fHistory->BreakMerge();
	// Check of round 8, N43: Do() says why when memory ran out (a NULL
	// edit) or a part failed; the text stays where it was.
	if (Do(joined) != B_OK)
		return;
	// The moved text, selected.
	document_extent moved = { to, inserted.end };
	if (!before && !tracked
		&& (!position_after_delete(to, range, &moved.start)
			|| !position_after_delete(inserted.end, range, &moved.end))) {
		return;
	}
	Select(moved);
}


void
PageView::_InputMethod(BMessage* message)
{
	int32 opcode = 0;
	if (message->FindInt32("be:opcode", &opcode) != B_OK)
		return;
	switch (opcode) {
		case B_INPUT_METHOD_STARTED:
			message->FindMessenger("be:reply_to", &fInputMethod);
			fInputText = "";
			break;
		case B_INPUT_METHOD_STOPPED:
			fInputMethod = BMessenger();
			_InvalidateInputText();
			fInputText = "";
			break;
		case B_INPUT_METHOD_CHANGED:
		{
			// Review 5.9: only the place of the text is drawn again.
			const char* text = message->GetString("be:string", "");
			_InvalidateInputText();
			if (message->GetBool("be:confirmed", false)) {
				fInputText = "";
				if (text[0] != '\0')
					InsertText(text, true);
			} else {
				fInputText = text;
				DocumentLayout::InputLine line;
				if (!fInputText.IsEmpty() && _LayoutInput(&line)) {
					fInputFrame = line.frame | _CaretFrame();
					fInputFrame.left = line.frame.left;
					fInputFrame.right = line.frame.right;
				}
				_InvalidateInputText();
			}
			break;
		}
		case B_INPUT_METHOD_LOCATION_REQUEST:
		{
			if (!fInputMethod.IsValid())
				break;
			// Where each character of the text not yet confirmed is.
			float scale = Scale();
			BRect caret = _ToView(_CaretFrame());
			DocumentLayout::InputLine line;
			bool laidOut = !fInputText.IsEmpty() && _LayoutInput(&line);
			BMessage reply(B_INPUT_METHOD_EVENT);
			reply.AddInt32("be:opcode", B_INPUT_METHOD_LOCATION_REQUEST);
			int32 length = fInputText.Length();
			for (int32 offset = 0; offset < length || offset == 0;) {
				BPoint where = caret.LeftTop();
				if (laidOut) {
					where.x += (line.x + line.layout->CaretX(offset)
						- _CaretFrame().left) * scale;
				}
				ConvertToScreen(&where);
				reply.AddPoint("be:location_reply", where);
				reply.AddFloat("be:height_reply", caret.Height());
				if (offset >= length)
					break;
				offset++;
				while (offset < length
					&& (fInputText.ByteAt(offset) & 0xc0) == 0x80)
					offset++;
			}
			fInputMethod.SendMessage(&reply);
			break;
		}
	}
}


void
PageView::_CancelInputMethod()
{
	if (!fInputMethod.IsValid())
		return;
	if (!fInputText.IsEmpty()) {
		BMessage stop(B_INPUT_METHOD_EVENT);
		stop.AddInt32("be:opcode", B_INPUT_METHOD_STOPPED);
		fInputMethod.SendMessage(&stop);
	}
	fInputMethod = BMessenger();
	_InvalidateInputText();
	fInputText = "";
}


character_attributes
PageView::_TypingAttributes() const
{
	if (fTypingValid)
		return fTypingAttributes;
	return _AttributesAt(HasSelection() ? Selection().start : fCaret);
}


bool
PageView::_LayoutInput(DocumentLayout::InputLine* line) const
{
	character_attributes look = _TypingAttributes();
	// The text takes the look of a field before it, not its value.
	look.field = BDocumentKit::B_FIELD_NONE;
	look.change = 0;

	BPoint origin;
	bool rightToLeft = false;
	if (fEquation != 0) {
		const MathLayout* math = fLayout.EquationLayoutAt(fEquationAt);
		const MathSlot* slot = math != NULL
			? math->Slot(fMathCaret.path, fMathCaret.offset) : NULL;
		if (slot == NULL || !fLayout.EquationOrigin(fEquationAt, &origin))
			return false;
		origin += BPoint(slot->x, -slot->y);
	} else {
		if (!fLayout.CaretOrigin(fCaret, &origin))
			return false;
		rightToLeft = fLayout.IsRightToLeft(fCaret);
		if (fDocument->TrackChanges()) {
			// As DocumentLayout shows inserted text. An author without a
			// change or a comment has no number yet.
			look.color = DocumentLayout::AuthorColor(std::max((int32)0,
				fDocument->AuthorIndex(writan_author())));
			look.face |= B_UNDERSCORE_FACE;
		}
	}
	fLayout.LayoutInput(*fDocument, fInputText.String(), look, origin,
		rightToLeft, line);
	return !line->runAttributes.empty();
}


//! Review 5.9: the place where an input method's text is drawn.
void
PageView::_InvalidateInputText()
{
	if (!fInputText.IsEmpty() && fInputFrame.IsValid())
		Invalidate(_ToView(fInputFrame).InsetByCopy(-2, -2));
}


void
PageView::MessageReceived(BMessage* message)
{
	// A dropped message first, whatever it is, as in BTextView.
	if (message->WasDropped()) {
		_Dropped(message);
		return;
	}

	switch (message->what) {
		case MSG_CARET_BLINK:
			if (!HasSelection() && IsFocus() && fActive) {
				fCaretVisible = !fCaretVisible;
				_InvalidateCaret();
			}
			break;
		case B_COLORS_UPDATED:
			Invalidate();
			break;
		case B_INPUT_METHOD_EVENT:
			_InputMethod(message);
			break;
		case MSG_AUTO_SCROLL:
		{
			BPoint where;
			uint32 buttons = 0;
			GetMouse(&where, &buttons, false);
			if (buttons == 0 || fClickMode < 1 || fClickMode > 3) {
				_StopAutoScroll();
				break;
			}
			if (!_ExtendSelection(where))
				_StopAutoScroll();
			break;
		}
		case MSG_EDIT_COMMENT:
			EditComment(message->GetInt32("id", 0));
			break;
		case MSG_REPLY_COMMENT:
			ReplyToComment(message->GetInt32("id", 0));
			break;
		case MSG_RESOLVE_COMMENT:
			SetCommentResolved(message->GetInt32("id", 0),
				message->GetBool("resolved", true));
			break;
		case MSG_DELETE_COMMENT:
			DeleteComment(message->GetInt32("id", 0));
			break;
		case MSG_COMMENT_DONE:
			_FinishEditor(true);
			break;
		case MSG_COMMENT_CANCEL:
			_FinishEditor(false);
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}



void
PageView::SetHits(const std::vector<document_extent>& hits, int32 current)
{
	fHitRects.clear();
	fCurrentHitRects.clear();
	for (size_t i = 0; i < hits.size(); i++) {
		std::vector<BRect> rects;
		fLayout.GetSelection(hits[i], rects);
		std::vector<BRect>& into = (int32)i == current ? fCurrentHitRects
			: fHitRects;
		into.insert(into.end(), rects.begin(), rects.end());
	}
	Invalidate();
}


void
PageView::SetMisspellings(const std::vector<document_extent>& words)
{
	fMisspellings = words;
	_MisspellingRects();
	Invalidate();
}


void
PageView::_MisspellingRects()
{
	fMisspellingRects.clear();
	for (size_t i = 0; i < fMisspellings.size(); i++) {
		std::vector<BRect> rects;
		fLayout.GetSelection(fMisspellings[i], rects);
		fMisspellingRects.insert(fMisspellingRects.end(), rects.begin(),
			rects.end());
	}
}


// #pragma mark - review (round 6)


// The card's sizes follow the system font (12 points is 1).
static float
card_scale()
{
	return be_plain_font->Size() / 12.0f;
}


static float card_gap() { return 18 * card_scale(); }	// from the page
static float card_width() { return 210 * card_scale(); }
static float card_pad() { return 7 * card_scale(); }
static float card_name_size() { return 9 * card_scale(); }
static float card_text_size() { return 9.5f * card_scale(); }
static const float kCardEditorLines = 3;




//! The editor of a comment's text in its card: Enter is done, Shift and
//! Enter a new line, Escape cancels; leaving it is done.
class CommentEditor : public BTextView {
public:
	CommentEditor(BHandler* target)
		:
		BTextView("comment editor"),
		fTarget(target),
		fClosing(false)
	{
		SetWordWrap(true);
		SetStylable(false);
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (numBytes == 1 && bytes[0] == B_ESCAPE) {
			fClosing = true;
			BMessenger(fTarget).SendMessage(MSG_COMMENT_CANCEL);
			return;
		}
		if (numBytes == 1 && bytes[0] == B_ENTER
			&& (modifiers() & B_SHIFT_KEY) == 0) {
			fClosing = true;
			BMessenger(fTarget).SendMessage(MSG_COMMENT_DONE);
			return;
		}
		BTextView::KeyDown(bytes, numBytes);
	}

	virtual void MakeFocus(bool focus)
	{
		BTextView::MakeFocus(focus);
		if (!focus && !fClosing && Window() != NULL) {
			fClosing = true;
			BMessenger(fTarget).SendMessage(MSG_COMMENT_DONE);
		}
	}

	void SetClosing() { fClosing = true; }

private:
	BHandler*	fTarget;
	bool		fClosing;
};


/*!	A word wider than the card, broken between graphemes: every full line
	goes into `lines`, and the rest is returned.
*/
static BString
break_long_word(const BFont& font, const BString& word, float width,
	std::vector<BString>& lines)
{
	UErrorCode status = U_ZERO_ERROR;
	UText* text = utext_openUTF8(NULL, word.String(), word.Length(),
		&status);
	UBreakIterator* breaks = ubrk_open(UBRK_CHARACTER, NULL, NULL, 0,
		&status);
	if (U_SUCCESS(status))
		ubrk_setUText(breaks, text, &status);
	if (U_FAILURE(status)) {
		ubrk_close(breaks);
		utext_close(text);
		return word;
	}
	int32 start = 0;
	int32 fits = -1;
	for (int32 end = ubrk_following(breaks, 0); end != UBRK_DONE;
			end = ubrk_next(breaks)) {
		BString piece;
		word.CopyInto(piece, start, end - start);
		if (fits > start && font.StringWidth(piece) > width) {
			BString line;
			word.CopyInto(line, start, fits - start);
			lines.push_back(line);
			start = fits;
		}
		fits = end;
	}
	ubrk_close(breaks);
	utext_close(text);
	BString rest;
	word.CopyInto(rest, start, word.Length() - start);
	return rest;
}


static void
wrap_text(const BFont& font, const char* text, float width,
	std::vector<BString>& lines)
{
	lines.clear();
	BString all(text);
	int32 start = 0;
	while (start <= all.Length()) {
		int32 end = all.FindFirst('\n', start);
		if (end < 0)
			end = all.Length();
		BString paragraph;
		all.CopyInto(paragraph, start, end - start);
		// Words onto lines.
		BString line;
		int32 at = 0;
		while (at < paragraph.Length()) {
			int32 space = paragraph.FindFirst(' ', at);
			if (space < 0)
				space = paragraph.Length();
			BString word;
			paragraph.CopyInto(word, at, space - at);
			BString longer = line;
			if (!longer.IsEmpty())
				longer << ' ';
			longer << word;
			if (!line.IsEmpty() && font.StringWidth(longer) > width) {
				lines.push_back(line);
				line = word;
			} else
				line = longer;
			if (font.StringWidth(line) > width)
				line = break_long_word(font, line, width, lines);
			at = space + 1;
		}
		lines.push_back(line);
		start = end + 1;
	}
}


static BString
comment_time(time_t when)
{
	BString text;
	if (when > 0) {
		BDateTimeFormat format;
		format.Format(text, when, B_SHORT_DATE_FORMAT, B_SHORT_TIME_FORMAT);
	}
	return text;
}


void
PageView::_FitComments()
{
	// Without comments the page is centred, or scrolled, as before.
	if (!fShowComments || fCards->empty()) {
		if (fZoom != fPreferredZoom)
			fZoom = fPreferredZoom;
		return;
	}
	float canvas = _CanvasWidth();
	float view = Bounds().Width();
	if (!(canvas > 1.0f) || !(view > 8.0f))
		return;
	// The person's zoom, unless the page and the margin do not fit: then
	// the width of both of them fills the view (Fit width).
	float chosen = fPreferredZoom / 100.0f * 96.0f / 72.0f;
	int32 zoom = fPreferredZoom;
	if (canvas * chosen > view - 2.0f) {
		float fit = (view - 2.0f) / canvas * 100.0f * 72.0f / 96.0f;
		zoom = (int32)floorf(fit);
		zoom = std::max<int32>(25, std::min<int32>(400, zoom));
	}
	fZoom = zoom;
}


float
PageView::_CanvasWidth() const
{
	float width = fLayout.Width();
	if (fShowComments && !fCards->empty()) {
		float right = 0;
		for (size_t i = 0; i < fCards->size(); i++)
			right = std::max(right, (*fCards)[i].frame.right + 12);
		width = std::max(width, right);
	}
	return width;
}


void
PageView::_LayoutComments()
{
	fCards->clear();
	fCurrentCard = 0;
	// Review 3.12: a document without pages has no place for cards.
	if (!fShowComments || fLayout.CountPages() == 0)
		return;
	BFont name(be_bold_font);
	name.SetSize(card_name_size());
	BFont text(be_plain_font);
	text.SetSize(card_text_size());
	font_height nameHeight;
	name.GetHeight(&nameHeight);
	font_height textHeight;
	text.GetHeight(&textHeight);
	float nameLine = ceilf(nameHeight.ascent + nameHeight.descent
		+ nameHeight.leading) + 1;
	float textLine = ceilf(textHeight.ascent + textHeight.descent
		+ textHeight.leading);
	float textWidth = card_width() - 2 * card_pad() - 3;

	// The replies of each comment, found once: not a pass over all
	// comments for each one.
	std::map<int32, std::vector<int32> > replies;
	for (int32 r = 0; r < fDocument->CountComments(); r++) {
		int32 reply = fDocument->CommentIDAt(r);
		int32 replyParent = 0;
		if (fDocument->GetComment(reply, NULL, NULL, NULL, &replyParent,
				NULL) == B_OK && replyParent != 0)
			replies[replyParent].push_back(reply);
	}

	for (int32 i = 0; i < fDocument->CountComments(); i++) {
		int32 id = fDocument->CommentIDAt(i);
		BString author;
		BString body;
		time_t when = 0;
		int32 parent = 0;
		bool resolved = false;
		if (fDocument->GetComment(id, &author, &when, &body, &parent,
				&resolved) != B_OK || parent != 0)
			continue;
		CommentCard card;
		card.id = id;
		card.resolved = resolved;
		card.color = DocumentLayout::AuthorColor(
			fDocument->AuthorIndex(author));
		card.editor = BRect();
		document_extent range;
		card.hasRange = fDocument->GetCommentExtent(id, &range) == B_OK;
		card.range = range;
		if (card.hasRange) {
			card.anchor = fLayout.CaretRect(range.start);
			const PageBox& page = fLayout.PageAt(std::max<int32>(0,
				fLayout.PageOf(range.start)));
			card.pageRight = page.frame.right;
		} else {
			const PageBox& page = fLayout.PageAt(0);
			card.anchor = BRect(page.frame.right, page.frame.top,
				page.frame.right, page.frame.top);
			card.pageRight = page.frame.right;
		}

		// The comment, then its replies.
		std::vector<int32> ids(1, id);
		std::map<int32, std::vector<int32> >::const_iterator own
			= replies.find(id);
		if (own != replies.end())
			ids.insert(ids.end(), own->second.begin(), own->second.end());
		float y = card_pad();
		for (size_t e = 0; e < ids.size(); e++) {
			CommentCard::Entry entry;
			entry.id = ids[e];
			BString entryText;
			time_t entryWhen = 0;
			fDocument->GetComment(ids[e], &entry.author, &entryWhen,
				&entryText, NULL, NULL);
			entry.when = comment_time(entryWhen);
			entry.color = DocumentLayout::AuthorColor(
				fDocument->AuthorIndex(entry.author));
			entry.top = y;
			y += nameLine;
			entry.textTop = y;
			bool editing = fEditor != NULL && fEditorComment == ids[e]
				&& (fEditorMode == 1 || fEditorMode == 2);
			if (editing) {
				card.editor = BRect(card_pad() + 3, y,
					card_width() - card_pad(), y + kCardEditorLines * textLine);
				y = card.editor.bottom;
			} else {
				wrap_text(text, entryText.String(), textWidth, entry.lines);
				y += entry.lines.size() * textLine;
			}
			entry.textBottom = y;
			y += 6;
			card.entries.push_back(entry);
		}
		if (fEditor != NULL && fEditorComment == id && fEditorMode == 3) {
			card.editor = BRect(card_pad() + 3, y, card_width() - card_pad(),
				y + kCardEditorLines * textLine);
			y = card.editor.bottom + 6;
		}
		float height = y - 6 + card_pad();
		card.frame = BRect(card.pageRight + card_gap(), 0,
			card.pageRight + card_gap() + card_width(), height);
		fCards->push_back(card);
	}

	// From the top of the document down, each at the height of its text,
	// pushed down by the one above it.
	std::sort(fCards->begin(), fCards->end(),
		[](const CommentCard& a, const CommentCard& b) {
			return a.anchor.top < b.anchor.top;
		});
	float bottom = -1e9;
	for (size_t i = 0; i < fCards->size(); i++) {
		CommentCard& card = (*fCards)[i];
		float top = std::max(card.anchor.top - 2, bottom + 8);
		card.frame.OffsetTo(card.frame.left, top);
		if (card.editor.IsValid())
			card.editor.OffsetBy(card.frame.left, top);
		bottom = card.frame.bottom;
	}
	_FitComments();
	fCurrentCard = _CurrentCard();
}


/*!	As CurrentComment(), from the ranges the cards keep: drawing does not
	look through the document.
*/
int32
PageView::_CurrentCard() const
{
	int32 current = 0;
	int32 parent = 0;
	if (fChosenComment != 0 && fDocument->GetComment(fChosenComment, NULL,
			NULL, NULL, &parent, NULL) == B_OK)
		return fChosenComment;
	document_extent best;
	for (size_t i = 0; i < fCards->size(); i++) {
		const CommentCard& card = (*fCards)[i];
		const document_extent& range = card.range;
		if (!card.hasRange || range.start.flow != fCaret.flow
			|| range.start.section != fCaret.section
			|| range.start.cell != fCaret.cell
			|| range.start.note != fCaret.note
			|| compare_positions(range.start, fCaret) > 0
			|| compare_positions(fCaret, range.end) > 0)
			continue;
		if (current == 0 || compare_positions(range.start, best.start) > 0) {
			current = card.id;
			best = range;
		}
	}
	return current;
}


//! The card of comment `id` and its line to the text.
void
PageView::_InvalidateCard(int32 id)
{
	if (id == 0)
		return;
	for (size_t i = 0; i < fCards->size(); i++) {
		const CommentCard& card = (*fCards)[i];
		if (card.id == id)
			Invalidate(_ToView(card.frame | card.anchor).InsetByCopy(-4, -4));
	}
}


void
PageView::_DrawComments(BRect canvas)
{
	if (fCards->empty())
		return;
	int32 current = _CurrentCard();
	BFont name(be_bold_font);
	name.SetSize(card_name_size());
	BFont small(be_plain_font);
	small.SetSize(card_name_size() - 1);
	BFont text(be_plain_font);
	text.SetSize(card_text_size());
	font_height nameHeight;
	name.GetHeight(&nameHeight);
	font_height textHeight;
	text.GetHeight(&textHeight);
	float textLine = ceilf(textHeight.ascent + textHeight.descent
		+ textHeight.leading);
	float scale = Scale();
	// The cards sit beside the pages, on the panel: in the document
	// colours, so that they follow a dark look.
	rgb_color paper = ui_color(B_DOCUMENT_BACKGROUND_COLOR);
	rgb_color ink = ui_color(B_DOCUMENT_TEXT_COLOR);
	rgb_color faint = mix_color(ink, paper, 128);
	rgb_color resolvedPaper = tint_color(paper, paper.IsLight()
		? B_DARKEN_1_TINT : B_LIGHTEN_1_TINT);
	rgb_color border = tint_color(ui_color(B_PANEL_BACKGROUND_COLOR),
		B_DARKEN_2_TINT);
	SetDrawingMode(B_OP_OVER);
	for (size_t i = 0; i < fCards->size(); i++) {
		const CommentCard& card = (*fCards)[i];
		BRect area = card.frame | card.anchor;
		if (!area.InsetByCopy(-4, -4).Intersects(canvas))
			continue;
		bool chosen = card.id == current;
		// The thin line from the text to the card.
		rgb_color line = card.color;
		if (card.resolved || !chosen)
			line = mix_color(line, paper, 110);
		SetHighColor(line);
		SetPenSize((chosen ? 1.5f : 1.0f) / scale);
		BPoint from(card.anchor.left, card.anchor.bottom);
		BPoint corner(card.pageRight, card.anchor.bottom);
		StrokeLine(from, corner);
		StrokeLine(corner, BPoint(card.frame.left, card.frame.top + 9));

		// The card.
		SetHighColor(card.resolved ? resolvedPaper : paper);
		FillRect(card.frame);
		SetHighColor(chosen ? ui_color(B_CONTROL_HIGHLIGHT_COLOR) : border);
		SetPenSize((chosen ? 2.0f : 1.0f) / scale);
		StrokeRect(card.frame);
		SetPenSize(1);
		SetHighColor(card.color);
		FillRect(BRect(card.frame.left, card.frame.top,
			card.frame.left + 2.5f, card.frame.bottom));

		for (size_t e = 0; e < card.entries.size(); e++) {
			const CommentCard::Entry& entry = card.entries[e];
			float left = card.frame.left + card_pad() + 3;
			float baseline = card.frame.top + entry.top + nameHeight.ascent;
			SetFont(&name);
			// Each name in its author's colour; a reply's may differ.
			SetHighColor(card.resolved ? faint : entry.color);
			BString who = entry.author;
			name.TruncateString(&who, B_TRUNCATE_END, card_width() * 0.55f);
			DrawString(who.String(), BPoint(left, baseline));
			SetFont(&small);
			SetHighColor(faint);
			BString when = entry.when;
			// A resolved comment says so in place of its time.
			if (e == 0 && card.resolved)
				when = B_TRANSLATE("Resolved");
			small.TruncateString(&when, B_TRUNCATE_BEGINNING,
				card_width() * 0.42f);
			DrawString(when.String(), BPoint(card.frame.right - card_pad()
				- small.StringWidth(when.String()), baseline));
			SetFont(&text);
			SetHighColor(card.resolved ? faint : ink);
			for (size_t l = 0; l < entry.lines.size(); l++) {
				DrawString(entry.lines[l].String(), BPoint(left,
					card.frame.top + entry.textTop + l * textLine
						+ textHeight.ascent));
			}
		}
	}
	SetDrawingMode(B_OP_COPY);
}


int32
PageView::_CardAt(BPoint canvas) const
{
	for (size_t i = 0; i < fCards->size(); i++) {
		if ((*fCards)[i].frame.Contains(canvas))
			return (*fCards)[i].id;
	}
	return 0;
}


void
PageView::SetShowComments(bool show)
{
	if (show == fShowComments)
		return;
	if (!show && fEditor != NULL)
		_FinishEditor(true);
	fShowComments = show;
	_LayoutComments();
	_FitComments();
	_UpdateScrollBars();
	Invalidate();
}


int32
PageView::CurrentComment() const
{
	if (fChosenComment != 0) {
		int32 parent = 0;
		if (fDocument->GetComment(fChosenComment, NULL, NULL, NULL, &parent,
				NULL) == B_OK)
			return fChosenComment;
	}
	// The innermost comment the caret is in.
	int32 found = 0;
	document_extent best;
	for (int32 i = 0; i < fDocument->CountComments(); i++) {
		int32 id = fDocument->CommentIDAt(i);
		document_extent range;
		if (fDocument->GetCommentExtent(id, &range) != B_OK
			|| range.start.flow != fCaret.flow
			|| range.start.section != fCaret.section
			|| range.start.cell != fCaret.cell
			|| range.start.note != fCaret.note
			|| compare_positions(range.start, fCaret) > 0
			|| compare_positions(fCaret, range.end) > 0)
			continue;
		if (found == 0 || compare_positions(range.start, best.start) > 0) {
			found = id;
			best = range;
		}
	}
	return found;
}


void
PageView::NewComment()
{
	if (fEditor != NULL)
		_FinishEditor(true);
	document_extent range = Selection();
	if (!HasSelection()) {
		// The word at the caret, else the caret.
		document_extent word = fLayout.WordAt(fCaret);
		if (compare_positions(word.start, word.end) != 0)
			range = word;
	}
	int32 id = 0;
	BDocumentEdit* edit = BDocumentEdit::InsertComment(fDocument, range,
		writan_author().String(), time(NULL), "", &id);
	if (edit == NULL || Do(edit) != B_OK) {
		beep();
		return;
	}
	if (!fShowComments) {
		fShowComments = true;
		if (Window() != NULL)
			Window()->PostMessage(MSG_SELECTION_CHANGED);
	}
	fEditorRange = range;
	_StartEditor(id, 1);
	fEditorEdit = fHistory->UndoEdit();
}


void
PageView::EditComment(int32 id)
{
	if (fDocument->GetComment(id, NULL, NULL, NULL, NULL, NULL) != B_OK)
		return;
	_StartEditor(id, 2);
}


void
PageView::ReplyToComment(int32 id)
{
	if (fDocument->GetComment(id, NULL, NULL, NULL, NULL, NULL) != B_OK)
		return;
	_StartEditor(id, 3);
}


void
PageView::SetCommentResolved(int32 id, bool resolved)
{
	Do(BDocumentEdit::SetCommentResolved(fDocument, id, resolved,
		Selection()));
}


void
PageView::DeleteComment(int32 id)
{
	if (id == 0)
		id = CurrentComment();
	if (id == 0)
		return;
	if (fEditor != NULL && fEditorComment == id)
		_FinishEditor(false);
	if (Do(BDocumentEdit::RemoveComment(fDocument, id, Selection())) == B_OK
		&& fChosenComment == id)
		fChosenComment = 0;
}


bool
PageView::NextComment(bool forward)
{
	std::vector<std::pair<document_extent, int32> > comments;
	for (int32 i = 0; i < fDocument->CountComments(); i++) {
		int32 id = fDocument->CommentIDAt(i);
		document_extent range;
		if (fDocument->GetCommentExtent(id, &range) == B_OK)
			comments.push_back(std::make_pair(range, id));
	}
	std::sort(comments.begin(), comments.end(),
		[](const std::pair<document_extent, int32>& a,
			const std::pair<document_extent, int32>& b) {
			return compare_positions(a.first.start, b.first.start) < 0;
		});
	document_extent selection = Selection();
	int32 chosen = -1;
	for (size_t i = 0; i < comments.size(); i++) {
		int32 compare = compare_positions(comments[i].first.start,
			selection.start);
		if (forward && (compare > 0
				|| (compare == 0 && comments[i].second != CurrentComment()
					&& fChosenComment != 0))) {
			chosen = i;
			break;
		}
		if (!forward && compare < 0)
			chosen = i;
	}
	if (chosen < 0)
		return false;
	Select(comments[chosen].first);
	fChosenComment = comments[chosen].second;
	// Review 4.14: a comment off the screen is brought into view.
	ScrollToCaret();
	Invalidate();
	return true;
}


void
PageView::_CommentMenu(int32 id, BPoint screen)
{
	bool resolved = false;
	if (fDocument->GetComment(id, NULL, NULL, NULL, NULL, &resolved) != B_OK)
		return;
	BPopUpMenu* menu = new BPopUpMenu("comment", false, false);
	BMessage* edit = new BMessage(MSG_EDIT_COMMENT);
	edit->AddInt32("id", id);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Edit"), edit));
	BMessage* reply = new BMessage(MSG_REPLY_COMMENT);
	reply->AddInt32("id", id);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Reply"), reply));
	BMessage* resolve = new BMessage(MSG_RESOLVE_COMMENT);
	resolve->AddInt32("id", id);
	resolve->AddBool("resolved", !resolved);
	menu->AddItem(new BMenuItem(resolved ? B_TRANSLATE("Reopen")
		: B_TRANSLATE("Resolve"), resolve));
	menu->AddSeparatorItem();
	BMessage* remove = new BMessage(MSG_DELETE_COMMENT);
	remove->AddInt32("id", id);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Delete"), remove));
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	menu->Go(screen, true, false, true);
}


void
PageView::_StartEditor(int32 id, int32 mode)
{
	if (fEditor != NULL)
		_FinishEditor(true);
	fEditorComment = id;
	fEditorMode = mode;
	fChosenComment = id;
	CommentEditor* editor = new CommentEditor(this);
	fEditor = editor;
	AddChild(fEditor);
	if (mode == 2) {
		BString text;
		fDocument->GetComment(id, NULL, NULL, &text, NULL, NULL);
		fEditor->SetText(text.String());
		fEditor->SelectAll();
	}
	_LayoutComments();
	_UpdateScrollBars();
	_PlaceEditor();
	fEditor->MakeFocus(true);
	Invalidate();
}


void
PageView::_PlaceEditor()
{
	if (fEditor == NULL)
		return;
	for (size_t i = 0; i < fCards->size(); i++) {
		const CommentCard& card = (*fCards)[i];
		if (!card.editor.IsValid())
			continue;
		BRect frame = _ToView(card.editor);
		fEditor->MoveTo(frame.LeftTop());
		fEditor->ResizeTo(frame.Width(), frame.Height());
		BFont font(be_plain_font);
		font.SetSize(card_text_size() * Scale());
		fEditor->SetFontAndColor(&font);
		fEditor->SetTextRect(fEditor->Bounds().InsetByCopy(2, 2));
		return;
	}
}


/*!	Closes the comment card without a change to the document (review 1.6):
	the document it was made for is gone.
*/
void
PageView::_DropEditor()
{
	if (fEditor != NULL) {
		static_cast<CommentEditor*>(fEditor)->SetClosing();
		BTextView* editor = fEditor;
		fEditor = NULL;
		editor->RemoveSelf();
		delete editor;
		MakeFocus(true);
	}
	fEditorComment = 0;
	fEditorMode = 0;
	fEditorEdit = NULL;
	fEditorRange = document_extent();
}


void
PageView::_FinishEditor(bool keep)
{
	if (fEditor == NULL)
		return;
	BString text = fEditor->Text();
	text.Trim();
	static_cast<CommentEditor*>(fEditor)->SetClosing();
	BTextView* editor = fEditor;
	fEditor = NULL;
	int32 id = fEditorComment;
	int32 mode = fEditorMode;
	const BDocumentEdit* made = fEditorEdit;
	fEditorComment = 0;
	fEditorMode = 0;
	fEditorEdit = NULL;
	editor->RemoveSelf();
	delete editor;
	MakeFocus(true);

	switch (mode) {
		case 1:
			// The empty comment made the card; the comment with its text is
			// one step of undo. When something else was done since, undo
			// would take that back instead: the empty comment is removed.
			if (made != NULL && fHistory->UndoEdit() == made)
				Undo();
			else if (fDocument->GetComment(id, NULL, NULL, NULL, NULL, NULL)
					== B_OK) {
				Do(BDocumentEdit::RemoveComment(fDocument, id, Selection()));
			}
			if (keep && !text.IsEmpty()) {
				int32 added = 0;
				if (Do(BDocumentEdit::InsertComment(fDocument, fEditorRange,
						writan_author().String(), time(NULL), text.String(),
						&added)) == B_OK)
					fChosenComment = added;
			}
			break;
		case 2:
		{
			BString old;
			fDocument->GetComment(id, NULL, NULL, &old, NULL, NULL);
			if (keep && text != old) {
				Do(BDocumentEdit::SetCommentText(fDocument, id,
					text.String(), Selection()));
			}
			break;
		}
		case 3:
			if (keep && !text.IsEmpty()) {
				Do(BDocumentEdit::ReplyToComment(fDocument, id,
					writan_author().String(), time(NULL), text.String(),
					Selection()));
			}
			break;
	}
	_LayoutComments();
	_UpdateScrollBars();
	Invalidate();
}


void
PageView::SetTrackChanges(bool track)
{
	if (fDocument->TrackChanges() == track)
		return;
	Do(BDocumentEdit::SetTrackChanges(fDocument, track, Selection()));
}


void
PageView::ReviewChange(bool accept)
{
	BDocumentEdit* edit = accept
		? BDocumentEdit::AcceptChanges(fDocument, Selection())
		: BDocumentEdit::RejectChanges(fDocument, Selection());
	if (edit == NULL) {
		beep();
		return;
	}
	Do(edit);
}


void
PageView::ReviewAllChanges(bool accept)
{
	BDocumentEdit* edit = accept
		? BDocumentEdit::AcceptAllChanges(fDocument, Selection())
		: BDocumentEdit::RejectAllChanges(fDocument, Selection());
	if (edit != NULL)
		Do(edit);
}


void
PageView::_ChangeRanges(std::vector<document_extent>& ranges) const
{
	using namespace BDocumentKit;

	ranges.clear();
	for (int32 s = 0; s < fDocument->CountSections(); s++) {
		BFlow* flow = fDocument->SectionAt(s)->Flow(B_BODY_FLOW);
		for (int32 b = 0; flow != NULL && b < flow->CountBlocks(); b++) {
			BBlock* block = flow->BlockAt(b);
			if (block->Kind() != B_PARAGRAPH_BLOCK)
				continue;
			BParagraph* paragraph = static_cast<BParagraph*>(block);
			document_location at = {};
			at.section = s;
			at.flow = B_BODY_FLOW;
			at.block = b;
			int32 offset = 0;
			int32 last = 0;
			for (int32 r = 0; r < paragraph->CountRuns(); r++) {
				int32 change = paragraph->RunAt(r)->Attributes().change;
				int32 length = paragraph->RunAt(r)->Length();
				if (change != 0 && change == last && !ranges.empty()
					&& ranges.back().end.offset == offset
					&& ranges.back().end.block == b
					&& ranges.back().end.section == s)
					ranges.back().end.offset = offset + length;
				else if (change != 0) {
					document_extent range;
					range.start = range.end = at;
					range.start.offset = offset;
					range.end.offset = offset + length;
					ranges.push_back(range);
				}
				last = change;
				offset += length;
			}
			if (paragraph->Attributes().change != 0
				&& (ranges.empty() || ranges.back().end.section != s
					|| ranges.back().end.block != b
					|| ranges.back().end.offset != offset)) {
				document_extent range;
				range.start = range.end = at;
				range.start.offset = range.end.offset = offset;
				ranges.push_back(range);
			}
		}
	}
}


bool
PageView::NextChange(bool forward)
{
	std::vector<document_extent> ranges;
	_ChangeRanges(ranges);
	document_extent selection = Selection();
	int32 chosen = -1;
	for (size_t i = 0; i < ranges.size(); i++) {
		if (forward && compare_positions(ranges[i].start, selection.end)
				>= 0
			&& compare_positions(ranges[i].end, selection.end) > 0) {
			chosen = i;
			break;
		}
		if (!forward && compare_positions(ranges[i].start, selection.start)
				< 0)
			chosen = i;
	}
	if (chosen < 0 && forward) {
		// From the caret on, an empty change at the caret counts too.
		for (size_t i = 0; i < ranges.size(); i++) {
			if (compare_positions(ranges[i].start, selection.end) > 0) {
				chosen = i;
				break;
			}
		}
	}
	if (chosen < 0)
		return false;
	Select(ranges[chosen]);
	ScrollToCaret();
	return true;
}


// #pragma mark - equations (round 8)


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the WordCraft contributors
// SPDX-License-Identifier: MIT
// The typing, Enter and form rules follow WordCraft
// crates/engine/src/cmd/equation.rs (type_text, enter, convert_math) at
// 2d9790c3743bd565f8708f85b448b69c93a739bd (MIT).


/*!	The equation whose field starts at `at`, if any.
*/
bool
PageView::_EquationField(const document_location& at, int32* id) const
{
	BParagraph* paragraph = fDocument->ParagraphAt(at);
	if (paragraph == NULL || at.offset < 0)
		return false;
	int32 start = 0;
	for (int32 i = 0; i < paragraph->CountRuns(); i++) {
		const BDocumentKit::BTextRun* run = paragraph->RunAt(i);
		if (start == at.offset && run->Length() > 0) {
			const character_attributes& look = run->Attributes();
			if (look.field != BDocumentKit::B_FIELD_EQUATION
				|| (look.flags & BDocumentKit::B_CHAR_HIDDEN) != 0)
				return false;
			if (id != NULL)
				*id = look.field_target;
			return true;
		}
		start += run->Length();
		if (start > at.offset)
			break;
	}
	return false;
}


/*!	The equation under `canvas` and the caret position in it nearest to the
	point.
*/
bool
PageView::_EquationHit(BPoint canvas, document_location* at, int32* id,
	EquationTree::Position* position) const
{
	document_location candidate = fLayout.PositionAt(canvas);
	for (int32 pass = 0; pass < 2; pass++) {
		if (pass == 1) {
			// The click may land after the equation's middle.
			document_location before = fLayout.PreviousCharacter(candidate);
			if (compare_positions(before, candidate) == 0)
				break;
			candidate = before;
		}
		int32 equation = 0;
		if (!_EquationField(candidate, &equation))
			continue;
		const MathLayout* math = fLayout.EquationLayoutAt(candidate);
		BPoint origin;
		if (math == NULL || !fLayout.EquationOrigin(candidate, &origin))
			continue;
		if (canvas.x < origin.x - 1 || canvas.x > origin.x + math->width + 1
			|| canvas.y < origin.y - math->ascent - 2
			|| canvas.y > origin.y + math->descent + 2)
			continue;
		const MathSlot* slot = math->Hit(canvas.x - origin.x,
			origin.y - canvas.y);
		*at = candidate;
		*id = equation;
		position->path.clear();
		position->offset = 0;
		if (slot != NULL) {
			position->path = slot->path;
			position->offset = slot->offset;
		}
		return true;
	}
	return false;
}


BRect
PageView::_EquationFrame() const
{
	const MathLayout* math = fEquation != 0
		? fLayout.EquationLayoutAt(fEquationAt) : NULL;
	BPoint origin;
	if (math == NULL || !fLayout.EquationOrigin(fEquationAt, &origin))
		return BRect();
	return BRect(origin.x - 1.5f, origin.y - math->ascent - 1.5f,
		origin.x + math->width + 1.5f, origin.y + math->descent + 1.5f);
}


/*!	Check of round 8, N38: where the caret is on the canvas; in an edited
	equation the place of the caret inside it, so an input method writes
	and shows its choices there.
*/
BRect
PageView::_CaretFrame() const
{
	if (fEquation != 0) {
		const MathLayout* math = fLayout.EquationLayoutAt(fEquationAt);
		BPoint origin;
		const MathSlot* slot = math != NULL
			? math->Slot(fMathCaret.path, fMathCaret.offset) : NULL;
		if (slot != NULL && fLayout.EquationOrigin(fEquationAt, &origin)) {
			float x = origin.x + slot->x;
			float y = origin.y - slot->y;
			return BRect(x, y - slot->ascent, x + 1, y + slot->descent);
		}
	}
	return fLayout.CaretRect(fCaret);
}


void
PageView::_EnterEquation(const document_location& at, int32 id,
	const EquationTree::Position& position)
{
	_SetCaret(at, false);
	fEquation = id;
	fEquationAt = at;
	// Check of round 8, N6: a new place in the equation, a new step.
	fEquationKind = kEquationChange;
	fHistory->BreakMerge();
	BDocumentKit::BEquation equation;
	if (fDocument->GetEquation(id, &equation) == B_OK) {
		fMathCaret = EquationTree::Clamp(
			BDocumentKit::EquationAccess::Tree(equation).nodes, position);
	} else
		fMathCaret = position;
	Invalidate(_ToView(_EquationFrame()).InsetByCopy(-3, -3));
	if (Window() != NULL)
		Window()->PostMessage(MSG_SELECTION_CHANGED);
}


/*!	Check of round 8, N5: a selection made elsewhere (Select All, an image,
	a comment, a link, a found place) ends the edited equation, so typing
	no longer changes it.
*/
void
PageView::_EndEquation()
{
	if (fEquation == 0)
		return;
	Invalidate(_ToView(_EquationFrame()).InsetByCopy(-3, -3));
	fEquation = 0;
	fHistory->BreakMerge();
}


void
PageView::LeaveEquation(bool after)
{
	if (fEquation == 0)
		return;
	document_location at = fEquationAt;
	Invalidate(_ToView(_EquationFrame()).InsetByCopy(-3, -3));
	fEquation = 0;
	fHistory->BreakMerge();
	// Check of round 8, N25: the next character, not three bytes on, so a
	// field shorter than U+FFFC in a crafted file stays in the paragraph.
	if (after)
		at = fLayout.NextCharacter(at);
	_SetCaret(at, false);
}


/*!	After an edit, undo or redo: the equation is still edited when its field
	is where it was and the caret is on it.
*/
void
PageView::_CheckEquation()
{
	if (fEquation == 0)
		return;
	int32 id = 0;
	if (compare_positions(fCaret, fEquationAt) != 0
		|| compare_positions(fAnchor, fEquationAt) != 0
		|| !_EquationField(fEquationAt, &id) || id != fEquation) {
		fEquation = 0;
		return;
	}
	BDocumentKit::BEquation equation;
	if (fDocument->GetEquation(fEquation, &equation) == B_OK) {
		fMathCaret = EquationTree::Clamp(
			BDocumentKit::EquationAccess::Tree(equation).nodes, fMathCaret);
	}
}


/*!	Changes the edited equation in one step of undo; typing in one equation
	merges into one step (BDocumentEdit::SetEquation()).
*/
status_t
PageView::_ChangeEquation(const std::function<void(EquationTree::Equation&,
	EquationTree::Position&)>& change, const int32& kind)
{
	if (fEquation == 0)
		return B_BAD_VALUE;
	BDocumentKit::BEquation equation;
	status_t status = fDocument->GetEquation(fEquation, &equation);
	if (status != B_OK)
		return status;
	EquationTree::Position position = fMathCaret;
	try {
		EquationTree::Equation& tree
			= BDocumentKit::EquationAccess::Tree(equation);
		EquationTree::Equation before = tree;
		change(tree, position);
		if (tree.nodes == before.nodes && tree.linear == before.linear) {
			fMathCaret = position;
			_InvalidateCaret();
			return B_OK;
		}
		EquationTree::TreeChanged(tree);
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
	int32 id = fEquation;
	document_location at = fEquationAt;
	document_extent selection;
	selection.start = selection.end = at;
	// Check of round 8, N6: only typing after typing and deleting after
	// deleting merge into one step; anything else is a step of its own.
	if (kind == kEquationChange || kind != fEquationKind)
		fHistory->BreakMerge();
	status = Do(BDocumentEdit::SetEquation(fDocument, id, equation,
		selection));
	if (kind == kEquationChange)
		fHistory->BreakMerge();
	fEquationKind = kind;
	if (status != B_OK)
		return status;
	// Do() keeps the equation when its field and the caret stayed.
	fEquation = id;
	fEquationAt = at;
	fMathCaret = EquationTree::Clamp(
		BDocumentKit::EquationAccess::Tree(equation).nodes, position);
	fCaretVisible = true;
	Invalidate();
	return B_OK;
}


/*!	Typing in an equation, as WordCraft's equation.type: in built-up form
	Space, Tab and relations first apply Math AutoCorrect (\alpha becomes
	α) and build up the linear text before the caret; in linear form the
	text stays literal.
*/
void
PageView::_TypeInEquation(const char* text)
{
	std::u32string typed = EquationTree::FromUTF8(text);
	if (typed.empty())
		return;
	if (typed.size() > 1000)
		typed.resize(1000);
	bool normal = fEquationNormal;
	// Check of round 8, N6: typing merges into one step of undo; when
	// Math AutoCorrect or building up changes the equation, that is a
	// step of its own.
	int32 kind = kEquationTyping;
	_ChangeEquation([&](EquationTree::Equation& math,
			EquationTree::Position& position) {
		using namespace EquationTree;
		if (math.linear) {
			position = EquationTree::InsertText(math.nodes, position, typed, false);
			for (Node& node : math.nodes) {
				if (node.kind == kRun)
					node.run.literal = true;
			}
			return;
		}
		for (char32_t c : typed) {
			bool relation = MathClass(c) == kClassRel;
			if (!normal && (c == U' ' || c == U'\t' || relation)) {
				bool changed = false;
				Position out;
				if (AutoCorrect(math.nodes, position, out)) {
					position = out;
					changed = true;
					kind = kEquationChange;
				}
				// As in Word, \int and Space leave ∫ waiting for its
				// limits.
				bool waits = changed && c == U' '
					&& NaryBefore(math.nodes, position);
				bool builtBefore = NaryNodeBefore(math.nodes, position);
				if (!waits && BuildUp(math.nodes, position, out)) {
					position = builtBefore ? out
						: IntoEmptyOperand(math.nodes, out);
					changed = true;
					kind = kEquationChange;
				}
				if (c == U' ' && changed)
					continue;
			} else if (!normal && !u_isalnum(c)) {
				Position out;
				if (AutoCorrect(math.nodes, position, out)) {
					position = out;
					kind = kEquationChange;
				}
			}
			position = EquationTree::InsertText(math.nodes, position,
				std::u32string(1, c), normal);
		}
	}, kind);
}


bool
PageView::_EquationKey(const char* bytes, int32 numBytes, int32 modifiers)
{
	using namespace EquationTree;

	bool shift = (modifiers & B_SHIFT_KEY) != 0;
	bool command = (modifiers & B_COMMAND_KEY) != 0;
	BDocumentKit::BEquation equation;
	if (fDocument->GetEquation(fEquation, &equation) != B_OK) {
		fEquation = 0;
		return false;
	}
	const Arg& root = BDocumentKit::EquationAccess::Tree(equation).nodes;

	auto moveTo = [&](const Position& position) {
		// Check of round 8, N6: a caret move ends the step of undo.
		fEquationKind = kEquationChange;
		fHistory->BreakMerge();
		_InvalidateCaret();
		fMathCaret = position;
		fCaretVisible = true;
		_InvalidateCaret();
	};

	switch (bytes[0]) {
		case B_LEFT_ARROW:
		case B_RIGHT_ARROW:
		{
			if (shift || command)
				return true;
			Position out;
			bool right = bytes[0] == B_RIGHT_ARROW;
			if (right ? MoveRight(root, fMathCaret, out)
					: MoveLeft(root, fMathCaret, out))
				moveTo(out);
			else {
				// Check of round 8, N39: in a right-to-left paragraph the
				// text after the equation is on its left.
				LeaveEquation(right != fLayout.IsRightToLeft(fEquationAt));
			}
			return true;
		}
		case B_UP_ARROW:
		case B_DOWN_ARROW:
		{
			Position out;
			if (MoveVertical(root, fMathCaret, bytes[0] == B_UP_ARROW, out))
				moveTo(out);
			return true;
		}
		case B_HOME:
		case B_END:
			moveTo(HomeEnd(root, fMathCaret, bytes[0] == B_END));
			return true;
		case B_TAB:
		{
			Position out;
			if (NextPlaceholder(root, fMathCaret, shift, out))
				moveTo(out);
			return true;
		}
		case B_BACKSPACE:
			if (fMathCaret.path.empty() && fMathCaret.offset == 0) {
				LeaveEquation(false);
				return true;
			}
			_ChangeEquation([](Equation& math, Position& position) {
				position = DeleteBack(math.nodes, position);
			}, kEquationDeleting);
			return true;
		case B_DELETE:
			if (fMathCaret.path.empty() && fMathCaret.offset >= Units(root)) {
				LeaveEquation(true);
				return true;
			}
			_ChangeEquation([](Equation& math, Position& position) {
				position = EquationTree::DeleteForward(math.nodes, position);
			}, kEquationDeleting);
			return true;
		case B_ENTER:
		{
			// Enter builds up what is left; with nothing to build it ends
			// the equation, and Enter goes on as in the text.
			bool changed = false;
			if (!BDocumentKit::EquationAccess::Tree(equation).linear) {
				Arg nodes = root;
				Position position = fMathCaret;
				Position out;
				if (AutoCorrect(nodes, position, out)) {
					position = out;
					changed = true;
				}
				if (BuildUp(nodes, position, out))
					changed = true;
			}
			if (changed) {
				_ChangeEquation([](Equation& math, Position& position) {
					Position out;
					if (AutoCorrect(math.nodes, position, out))
						position = out;
					if (BuildUp(math.nodes, position, out))
						position = out;
				});
				return true;
			}
			LeaveEquation(true);
			return false;
		}
		case B_ESCAPE:
			LeaveEquation(true);
			return true;
		default:
			break;
	}
	if ((uint8)bytes[0] < 0x20 || command)
		return false;
	_TypeInEquation(BString(bytes, numBytes).String());
	return true;
}


/*!	Check of round 8, N7: pasting while an equation is edited puts the
	plain text in the equation, as one step of undo. Line breaks and tabs
	become spaces; text longer than an equation can build up is refused
	with a message, not cut.
*/
void
PageView::_PasteInEquation(const BMessage* clip)
{
	static const size_t kMaxPaste = 20000;

	const void* data = NULL;
	ssize_t size = 0;
	if (clip == NULL || clip->FindData("text/plain", B_MIME_TYPE, &data,
			&size) != B_OK || size <= 0) {
		beep();
		return;
	}
	std::u32string text;
	try {
		std::u32string pasted = EquationTree::FromUTF8(
			std::string((const char*)data, size));
		for (size_t i = 0; i < pasted.size(); i++) {
			char32_t c = pasted[i];
			if (c == U'\r' && i + 1 < pasted.size() && pasted[i + 1] == U'\n')
				continue;
			if (c == U'\r' || c == U'\n' || c == U'\t' || c == 0x2028
				|| c == 0x2029)
				c = U' ';
			else if (c < 0x20 || c == 0x7f)
				continue;
			text += c;
		}
	} catch (const std::bad_alloc&) {
		_ShowEditError(B_NO_MEMORY);
		return;
	}
	if (text.empty())
		return;
	if (text.size() > kMaxPaste) {
		BAlert* alert = new BAlert(B_TRANSLATE("Edit"),
			B_TRANSLATE("This text is too long to paste into an equation."),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		return;
	}
	bool normal = fEquationNormal;
	_ChangeEquation([&](EquationTree::Equation& math,
			EquationTree::Position& position) {
		using namespace EquationTree;
		position = EquationTree::InsertText(math.nodes, position, text,
			normal);
		if (math.linear) {
			for (Node& node : math.nodes) {
				if (node.kind == kRun)
					node.run.literal = true;
			}
		}
	});
}


void
PageView::InsertEquation(const char* linear)
{
	BDocumentKit::BEquation equation;
	if (linear != NULL && linear[0] != '\0')
		equation.SetTo(linear, BDocumentKit::B_EQUATION_LINEAR);
	_InsertEquation(equation);
}


void
PageView::_InsertEquation(const BDocumentKit::BEquation& equation)
{
	status_t status = equation.InitCheck();
	if (status != B_OK) {
		_ShowEditError(status);
		return;
	}
	if (fEquation != 0) {
		// Check of round 8, N42: an empty equation being edited (Insert >
		// Equation, then a ready-made one) is filled in place, in one step
		// of undo, rather than left behind empty.
		BDocumentKit::BEquation edited;
		if (fDocument->GetEquation(fEquation, &edited) == B_OK
			&& BDocumentKit::EquationAccess::Tree(edited).nodes.empty()) {
			const EquationTree::Equation& chosen
				= BDocumentKit::EquationAccess::Tree(equation);
			_ChangeEquation([&](EquationTree::Equation& math,
					EquationTree::Position& position) {
				math.nodes = chosen.nodes;
				math.linear = chosen.linear;
				position.path.clear();
				position.offset = 0;
				EquationTree::Position empty;
				if (EquationTree::NextPlaceholder(math.nodes, position, false,
						empty))
					position = empty;
				else
					position.offset = EquationTree::Units(math.nodes);
			});
			if (Window() != NULL)
				Window()->PostMessage(MSG_SELECTION_CHANGED);
			return;
		}
		LeaveEquation(true);
	}
	document_extent range = Selection();
	character_attributes attributes = CurrentAttributes();
	if (HasSelection())
		attributes = _AttributesAt(range.start);
	int32 id = 0;
	status = Do(BDocumentEdit::InsertEquation(fDocument, range, equation,
		attributes, &id));
	if (status != B_OK)
		return;
	// The field is the character before the caret.
	document_location at = fCaret;
	at.offset -= 3;
	int32 found = 0;
	if (!_EquationField(at, &found) || found != id)
		return;
	EquationTree::Position position;
	position.offset = 0;
	// The caret in the first empty argument, else at the end.
	const EquationTree::Arg& nodes
		= BDocumentKit::EquationAccess::Tree(equation).nodes;
	EquationTree::Position empty;
	if (!EquationTree::NextPlaceholder(nodes, position, false, empty))
		position.offset = EquationTree::Units(nodes);
	else
		position = empty;
	_EnterEquation(at, id, position);
}


void
PageView::InsertEquationStructure(const char* id)
{
	const EquationTemplate* item = FindEquationTemplate(id);
	if (item == NULL)
		return;
	if (fEquation == 0) {
		// A new equation holding the structure.
		BDocumentKit::BEquation equation;
		BDocumentKit::EquationAccess::Tree(equation).nodes
			= TemplateNodes(*item);
		_InsertEquation(equation);
		return;
	}
	EquationTree::Arg nodes = TemplateNodes(*item);
	_ChangeEquation([&](EquationTree::Equation& math,
			EquationTree::Position& position) {
		using namespace EquationTree;
		if (math.linear) {
			position = EquationTree::InsertText(math.nodes, position, ToLinear(nodes),
				false);
			for (Node& node : math.nodes) {
				if (node.kind == kRun)
					node.run.literal = true;
			}
		} else
			position = InsertNodes(math.nodes, position, nodes);
	});
}


void
PageView::InsertEquationSymbol(const char* text)
{
	if (text == NULL || text[0] == '\0')
		return;
	if (fEquation == 0) {
		InsertEquation(text);
		return;
	}
	std::u32string symbol = EquationTree::FromUTF8(text);
	bool normal = fEquationNormal;
	_ChangeEquation([&](EquationTree::Equation& math,
			EquationTree::Position& position) {
		using namespace EquationTree;
		position = EquationTree::InsertText(math.nodes, position, symbol, normal);
		if (math.linear) {
			for (Node& node : math.nodes) {
				if (node.kind == kRun)
					node.run.literal = true;
			}
		}
	});
}


/*!	Adds a message for each action: int32 "level", string "action" and
	string "label" (translated), innermost structure first.
*/
void
PageView::GetEquationActions(BMessage* actions) const
{
	if (actions == NULL || fEquation == 0)
		return;
	BDocumentKit::BEquation equation;
	if (fDocument->GetEquation(fEquation, &equation) != B_OK)
		return;
	const EquationTree::Equation& tree
		= BDocumentKit::EquationAccess::Tree(equation);
	if (tree.linear)
		return;
	std::vector<EquationTree::StructureAction> list
		= EquationTree::StructureActions(tree.nodes, fMathCaret);
	for (size_t i = 0; i < list.size(); i++) {
		BMessage action;
		action.AddInt32("level", (int32)list[i].level);
		action.AddString("action", list[i].action);
		action.AddString("label", EquationText(list[i].label));
		actions->AddMessage("actions", &action);
	}
}


void
PageView::ApplyEquationAction(int32 level, const char* action)
{
	if (action == NULL || level < 0)
		return;
	_ChangeEquation([&](EquationTree::Equation& math,
			EquationTree::Position& position) {
		EquationTree::Position out;
		if (EquationTree::ApplyStructure(math.nodes, position, (size_t)level,
				action, out))
			position = out;
	});
}


bool
PageView::EquationIsLinear() const
{
	BDocumentKit::BEquation equation;
	if (fEquation == 0 || fDocument->GetEquation(fEquation, &equation) != B_OK)
		return false;
	return BDocumentKit::EquationAccess::Tree(equation).linear;
}


/*!	Built-up and linear form, as WordCraft's convert_math: the linear form
	is one literal run of the linear text.
*/
void
PageView::SetEquationLinear(bool linear)
{
	_ChangeEquation([&](EquationTree::Equation& math,
			EquationTree::Position& position) {
		using namespace EquationTree;
		if (!linear && math.linear) {
			std::u32string text;
			for (const Node& node : math.nodes) {
				if (node.kind == kRun)
					text += node.run.text;
			}
			math.nodes = ParseLinear(text);
			math.linear = false;
		} else if (linear && !math.linear) {
			Run run(ToLinear(math.nodes));
			run.literal = true;
			math.nodes.clear();
			if (!run.text.empty())
				math.nodes.push_back(MakeRun(run));
			math.linear = true;
		}
		position.path.clear();
		position.offset = Units(math.nodes);
	});
	if (Window() != NULL)
		Window()->PostMessage(MSG_SELECTION_CHANGED);
}


void
PageView::SetEquationNormalText(bool normal)
{
	fEquationNormal = normal;
	if (Window() != NULL)
		Window()->PostMessage(MSG_SELECTION_CHANGED);
}
// SPDX-SnippetEnd



/*!	The reason an edit could not be made (B31): BDocumentEdit's factories
	give it by InitCheck(), Do() returns it.
*/
void
PageView::_ShowEditError(status_t status) const
{
	if (status == B_OK)
		return;
	BString text(B_TRANSLATE("Couldn't make this change: %error%"));
	text.ReplaceFirst("%error%", strerror(status));
	BAlert* alert = new BAlert(B_TRANSLATE("Edit"), text, B_TRANSLATE("OK"),
		NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->Go(NULL);
}

}	// namespace Writan
