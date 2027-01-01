/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef _SUMMARY_LIST_VIEW_H
#define _SUMMARY_LIST_VIEW_H


#include <Invoker.h>
#include <ListItem.h>
#include <ObjectList.h>
#include <OutlineListView.h>
#include <String.h>


class BBitmap;


namespace BAppearanceKit {


enum summary_list_layout {
	B_SUMMARY_TWO_LINES	= 0,
		// The title and the detail (a time) on the first line, the summary
		// (a subject, the last chat message) on the second
	B_SUMMARY_COMPACT	= 1,
		// One line: the title, the summary and the detail in three columns
	B_SUMMARY_ONE_LINE	= 2
		// Added 30 Dec 2026, for a short list of things to choose from (the
		// devices of "Play on"): the title, and at the right the detail (a
		// model), 30 high at 12 points. The summary, the marks and the badge
		// are not shown. A row that is not enabled is gray
};


// One row of a BSummaryListView: a mail message, a chat, a contact. Not a
// view: the list draws it. The icon and the marks are copied; render them
// at BSummaryListView::IconSize().
class BSummaryListItem : public BListItem {
public:
								BSummaryListItem(const char* title,
									const char* summary = NULL,
									const char* detail = NULL,
									const BBitmap* icon = NULL);
	virtual						~BSummaryListItem();

	virtual	void				DrawItem(BView* owner, BRect frame,
									bool complete = false);
	virtual	void				Update(BView* owner, const BFont* font);

			void				SetTitle(const char* title);
			const char*			Title() const;
			void				SetSummary(const char* summary);
			const char*			Summary() const;
			// At the right of the first line: a time, a date.
			void				SetDetail(const char* detail);
			const char*			Detail() const;
			// Copied; NULL removes it.
			void				SetIcon(const BBitmap* icon);
			const BBitmap*		Icon() const;
			// The icon at half strength: a message that was read.
			void				SetIconDimmed(bool dimmed);
			bool				IsIconDimmed() const;
			// Bold title and summary: unread, something new.
			void				SetEmphasized(bool emphasized);
			bool				IsEmphasized() const;
			// A round badge with this number at the right of the summary
			// (the unread messages of a chat); -1 shows none.
			void				SetCount(int32 count);
			int32				Count() const;
			// Small icons at the right of the summary, before the badge (a
			// paperclip, a flag, a pin). Copied; at most 4.
			void				SetMarks(const BBitmap* const* marks,
									int32 count);
			int32				CountMarks() const;
			// A pointer the program keeps with the row (its own record of
			// the message or chat). The item does not own it.
			void				SetData(void* data);
			void*				Data() const;
			// Text found by a search: each place it occurs in the title and
			// the summary gets a marker plate behind it, upper and lower
			// case alike. NULL or "" removes it. Added 10 Dec 2026.
			void				SetMatch(const char* text);
			const char*			Match() const;

private:
			void				_Changed();
			void				_DrawOneLine(BView* owner, BRect frame);
			BString*			_MatchText() const;
			void				_DrawMatches(BView* owner, const BFont& font,
									const BString& drawn, BPoint start,
									float top, float bottom,
									bool selected);

	virtual	void				_ReservedSummaryListItem1();
	virtual	void				_ReservedSummaryListItem2();
	virtual	void				_ReservedSummaryListItem3();
	virtual	void				_ReservedSummaryListItem4();

								BSummaryListItem(const BSummaryListItem&);
			BSummaryListItem&	operator=(const BSummaryListItem&);

			BString				fTitle;
			BString				fSummary;
			BString				fDetail;
			BBitmap*			fIcon;
			BBitmap*			fFaded;
			BBitmap*			fMarks[4];
			int32				fMarkCount;
			int32				fCount;
			void*				fData;
			BView*				fOwner;
			bool				fDimmed;
			bool				fEmphasized;
			// _reserved[0] and [1] hold the BString* of SetMatch().
			uint32				_reserved[4];

			friend class BSummaryListView;
};


// A list of mail messages, chats or contacts: two lines a row (or one, in
// the compact layout), a small icon at the left, a bold row for something
// new, and buttons that appear on the row under the mouse in place of the
// detail (mark as read, reply, delete). A row added under another with
// AddUnder() is part of its conversation: the first row gets a triangle at
// its left that folds and unfolds the rest. Selection and invocation are
// those of BListView. Sizes follow the plain font; colours come from
// ui_color(), so it follows dark mode and the theme. Wrap it in a
// BScrollView; put a BSummaryTitleView above it for column titles.
class BSummaryListView : public BOutlineListView {
public:
								BSummaryListView(const char* name,
									list_view_type type
										= B_SINGLE_SELECTION_LIST);
	virtual						~BSummaryListView();

			// Named so they do not hide BView::SetLayout() and Layout().
			void				SetRowLayout(summary_list_layout layout);
			summary_list_layout	RowLayout() const;

			// A button on the row under the mouse. A click sends a copy of
			// message to the target with "index" (int32), the row's index
			// in the list; it does not select the row. When alternateIcon
			// is set, an emphasized row shows that icon and alternateTip
			// instead (Mark as read on an unread row, Mark as unread on a
			// read one). The list owns the message; the icons are copied.
			// Returns the button's index.
			int32				AddHoverAction(BMessage* message,
									const BBitmap* icon, const char* toolTip,
									const BBitmap* alternateIcon = NULL,
									const char* alternateTip = NULL);
			void				SetHoverActionEnabled(int32 action,
									bool enabled);
			int32				CountHoverActions() const;

			// The side, in pixels, to render a row's icon and marks at.
			float				IconSize() const;
			// The width, in pixels, of each column of the compact layout
			// at the current font size: the title, the summary (what is
			// left of width), the detail. For a BSummaryTitleView.
			void				GetColumnWidths(float width, float* title,
									float* summary, float* detail) const;

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);

protected:
	virtual	void				DrawLatch(BRect itemRect, int32 level,
									bool collapsed, bool highlighted,
									bool misTracked);
	virtual	void				DrawItem(BListItem* item, BRect itemRect,
									bool complete = false);
	virtual	BRect				LatchRect(BRect itemRect, int32 level) const;

private:
			struct Action;

			BSummaryListItem*	_ItemAt(int32 index) const;
			BRect				_ActionFrame(BRect row, int32 action) const;
			int32				_ActionAt(BPoint where, int32* _row) const;
			void				_SetHover(int32 row, int32 action);
			void				_DrawActions(BSummaryListItem* item,
									BRect frame);

	virtual	void				_ReservedSummaryListView1();
	virtual	void				_ReservedSummaryListView2();
	virtual	void				_ReservedSummaryListView3();
	virtual	void				_ReservedSummaryListView4();

								BSummaryListView(const BSummaryListView&);
			BSummaryListView&	operator=(const BSummaryListView&);

			BObjectList<Action, true> fActions;
			summary_list_layout	fLayout;
			int32				fHoverRow;
			int32				fHoverAction;
			uint32				_reserved[4];

			friend class BSummaryListItem;
};


// Column titles above a list, as Tracker shows them: one title per column,
// a fixed width or the rest of the row, and a small arrow on the column the
// list is sorted by. A click on a title sorts by it; a second click turns
// the order round. The message goes to the target with "column" (int32)
// and "ascending" (bool).
class BSummaryTitleView : public BView, public BInvoker {
public:
								BSummaryTitleView(const char* name,
									BMessage* sortMessage = NULL);
	virtual						~BSummaryTitleView();

			// width 0 takes what is left of the row. Returns the index.
			int32				AddTitle(const char* label, float width = 0);
			void				SetTitleWidth(int32 column, float width);
			// The first title starts this far in (to sit above the text
			// of the rows, past their icon).
			void				SetLeftInset(float inset);
			void				SetSort(int32 column, bool ascending);
			int32				SortColumn() const;
			bool				IsSortAscending() const;
			// Added 21 Dec 2026 (Appsolutely round 3): the plain look of a
			// table's head on a card, as the store's lists: the card's
			// face, no lines between the titles, small bold gray titles, a
			// line under them, 30 high at 12 points. Without a sort
			// message a click does nothing. Kept in the reserved words.
			void				SetPlain(bool plain);
			bool				IsPlain() const;

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			struct Title;

			BRect				_TitleFrame(int32 column) const;

	virtual	void				_ReservedSummaryTitleView1();
	virtual	void				_ReservedSummaryTitleView2();

								BSummaryTitleView(const BSummaryTitleView&);
			BSummaryTitleView&	operator=(const BSummaryTitleView&);

			BObjectList<Title, true> fTitles;
			float				fLeftInset;
			int32				fSortColumn;
			bool				fAscending;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _SUMMARY_LIST_VIEW_H
