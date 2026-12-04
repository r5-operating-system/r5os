/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "PageView.h"

#include <Alert.h>
#include <Button.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <DataIO.h>
#include <MessageRunner.h>
#include <R5Spelling.h>
#include <ScrollBar.h>
#include <TextView.h>
#include <Url.h>
#include <Window.h>

#include <document/Block.h>
#include <document/DocumentEdit.h>
#include <document/Flow.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "QuillDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PageView"


namespace Quill {


using BDocumentKit::BParagraph;
using BDocumentKit::BSection;
using BDocumentKit::compare_positions;


static const char* kRunArrayMime = "application/x-vnd.Be-text_run_array";
static const char* kLineBreak = "\xe2\x80\xa8";		// U+2028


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
	BView("page view", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE),
	fDocument(document),
	fHistory(history),
	fTypingValid(false),
	fGoalX(0),
	fGoalValid(false),
	fZoom(100),
	fOffsetX(0),
	fCaretVisible(true),
	fActive(false),
	fBlinker(NULL),
	fClickMode(0),
	fImageSelected(false)
{
	fAnchor = fCaret = fDocument->StartLocation();
	fImage = fCaret;
	fClickRange.start = fClickRange.end = fCaret;
	SetViewColor(B_TRANSPARENT_COLOR);
	fLayout.Layout(*fDocument);
}


PageView::~PageView()
{
	delete fBlinker;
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
	} else
		selection = make_color(222, 222, 222);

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
		for (size_t r = 0; r < fHitRects.size(); r++) {
			if (fHitRects[r].Intersects(page.frame))
				FillRect(fHitRects[r] & page.frame);
		}
		SetHighColor(245, 158, 11);
		for (size_t r = 0; r < fCurrentHitRects.size(); r++) {
			if (fCurrentHitRects[r].Intersects(page.frame))
				FillRect(fCurrentHitRects[r] & page.frame);
		}
		SetHighColor(selection);
		for (size_t r = 0; r < fSelectionRects.size(); r++) {
			if (fSelectionRects[r].Intersects(page.frame))
				FillRect(fSelectionRects[r] & page.frame);
		}
		fLayout.DrawText(this, i);
		// Spelling: a wavy line under the bottom of each misspelt word.
		for (size_t r = 0; r < fMisspellingRects.size(); r++) {
			const BRect& word = fMisspellingRects[r];
			if (word.Intersects(page.frame)) {
				r5_spell_draw_underline(this,
					BPoint(word.left, word.bottom - 3.5f), word.Width());
			}
		}
	}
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
		}
	}
	if (fCaretVisible && fActive && IsFocus() && !HasSelection()
		&& !fImageSelected && fAnchor.cell == fCaret.cell) {
		BRect caret = fLayout.CaretRect(fCaret);
		caret.right = caret.left + 1.0f / scale;
		SetHighColor(0, 0, 0);
		FillRect(caret);
	}
	PopState();
}


void
PageView::FrameResized(float width, float height)
{
	BView::FrameResized(width, height);
	_UpdateScrollBars();
	Invalidate();
}


void
PageView::_UpdateScrollBars()
{
	float scale = Scale();
	float width = fLayout.Width() * scale;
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
	BRect caret = _ToView(fLayout.CaretRect(fCaret));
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
		fLayout.Width() * scale - bounds.Width()));
	to.y = std::max(0.0f, std::min(to.y,
		fLayout.Height() * scale - bounds.Height()));
	if (to != bounds.LeftTop())
		ScrollTo(to);
}


void
PageView::SetZoom(int32 percent)
{
	percent = std::max<int32>(25, std::min<int32>(400, percent));
	if (percent == fZoom)
		return;
	fZoom = percent;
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
	if (fImageSelected) {
		Invalidate(_ToView(fLayout.BlockFrame(fImage)).InsetByCopy(-6, -6));
		fImageSelected = false;
	}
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
	BString ask(B_TRANSLATE("This link opens:\n\n"));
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
	ask << "\n\n" << B_TRANSLATE("Open it?");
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
	document_location position = fLayout.PositionAt(canvas);
	int32 link = LinkAt(position, NULL);
	if (link == 0)
		return false;
	OpenLink(fDocument->LinkAt(link));
	return true;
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
PageView::_Relayout()
{
	fLayout.Layout(*fDocument);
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
	_Relayout();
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
	fAnchor = fCaret = fDocument->StartLocation();
	fImageSelected = false;
	fTypingValid = false;
	fGoalValid = false;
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
	if (edit == NULL)
		return B_BAD_VALUE;
	status_t status = fHistory->Do(fDocument, edit);
	if (status != B_OK)
		return status;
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
	fImageSelected = false;
	fAnchor = selection.start;
	fCaret = selection.end;
	fTypingValid = false;
	_DocumentChanged();
}


void
PageView::InsertText(const char* text, bool typing)
{
	character_attributes attributes = CurrentAttributes();
	if (HasSelection())
		attributes = _AttributesAt(Selection().start);
	if (fTypingValid)
		attributes = fTypingAttributes;
	Do(BDocumentEdit::InsertText(fDocument, Selection(), text, attributes,
		typing ? BDocumentKit::B_EDIT_TYPING : BDocumentKit::B_EDIT_INSERT));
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

	if (!be_clipboard->Lock())
		return;
	be_clipboard->Clear();
	BMessage* clip = be_clipboard->Data();
	if (clip != NULL) {
		clip->AddData("text/plain", B_MIME_TYPE, text.String(),
			text.Length());
		if (runs != NULL) {
			int32 size = 0;
			void* data = BTextView::FlattenRunArray(runs, &size);
			if (data != NULL) {
				clip->AddData(kRunArrayMime, B_MIME_TYPE, data, size);
				free(data);
			}
		}
		if (flattenStatus == B_OK) {
			clip->AddData(R5_DOCUMENT_MIME_TYPE, B_MIME_TYPE,
				flattened.Buffer(), flattened.BufferLength());
		}
		be_clipboard->Commit();
	}
	be_clipboard->Unlock();
	BTextView::FreeRunArray(runs);
}


void
PageView::Cut()
{
	if (!HasSelection())
		return;
	Copy();
	Do(BDocumentEdit::DeleteRange(fDocument, Selection()));
}


void
PageView::Paste()
{
	if (!be_clipboard->Lock())
		return;
	BMessage* clip = be_clipboard->Data();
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
			int32 runSize = size;
			text_run_array* runs = BTextView::UnflattenRunArray(data,
				&runSize);
			if (runs != NULL) {
				haveFragment = fragment.SetToStyledText(plain.String(),
					plain.Length(), runs) == B_OK;
				BTextView::FreeRunArray(runs);
			}
		}
	}
	be_clipboard->Unlock();

	if (haveFragment) {
		Do(BDocumentEdit::ReplaceRange(fDocument, Selection(), &fragment,
			BDocumentKit::B_EDIT_INSERT));
	} else if (plain.Length() > 0) {
		plain.ReplaceAll("\r\n", "\n");
		InsertText(plain.String(), false);
	}
}


// #pragma mark - input


void
PageView::MakeFocus(bool focus)
{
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
			if (fLayout.IsRightToLeft(fCaret))
				forward = !forward;
			if (HasSelection() && !shift) {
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
	InsertText(text.String());
}


void
PageView::MouseDown(BPoint where)
{
	if (!IsFocus())
		MakeFocus(true);

	int32 clicks = 1;
	int32 modifiers = 0;
	if (Window()->CurrentMessage() != NULL) {
		Window()->CurrentMessage()->FindInt32("clicks", &clicks);
		Window()->CurrentMessage()->FindInt32("modifiers", &modifiers);
	}
	int32 buttons = 0;
	if (Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", &buttons);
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
		BView::MouseMoved(where, transit, dragMessage);
		return;
	}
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
			return;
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
	}
}


void
PageView::MouseUp(BPoint where)
{
	fClickMode = 0;
	BView::MouseUp(where);
}


void
PageView::MessageReceived(BMessage* message)
{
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


}	// namespace Quill
