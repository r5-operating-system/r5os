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
#ifndef _SOURCE_LIST_VIEW_H
#define _SOURCE_LIST_VIEW_H


#include <ListItem.h>
#include <OutlineListView.h>
#include <String.h>


class BBitmap;


namespace BAppearanceKit {


enum source_list_item_kind {
	B_SOURCE_LIST_ROW		= 0,
		// A small icon, a label and a count at the right; selectable
	B_SOURCE_LIST_GROUP		= 1,
		// A bold label after a triangle; a click folds or unfolds the rows
		// added under it. Not selectable
	B_SOURCE_LIST_HEADING	= 2
		// A small gray label that starts a section. Not selectable
};


// One row of a BSourceListView. Not a view: the list draws it. The icon is
// copied; render it at BSourceListView::IconSize().
class BSourceListItem : public BListItem {
public:
								BSourceListItem(const char* label,
									const char* id, const BBitmap* icon = NULL,
									source_list_item_kind kind
										= B_SOURCE_LIST_ROW);
								BSourceListItem(BMessage* archive);
	virtual						~BSourceListItem();

	static	BArchivable*		Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

	virtual	void				DrawItem(BView* owner, BRect frame,
									bool complete = false);
	virtual	void				Update(BView* owner, const BFont* font);

			source_list_item_kind Kind() const;
			const char*			Id() const;
			void				SetLabel(const char* label);
			const char*			Label() const;
			// Copied; NULL removes it.
			void				SetIcon(const BBitmap* icon);
			const BBitmap*		Icon() const;
			// The number at the right of a row (unread messages, for
			// example); -1 shows none.
			void				SetCount(int32 count);
			int32				Count() const;
			// Bold label and count: the row has something new.
			void				SetEmphasized(bool emphasized);
			bool				IsEmphasized() const;

private:
			void				_DrawRow(BView* owner, BRect frame, float u);
			void				_DrawGroup(BView* owner, BRect frame, float u);
			void				_DrawHeading(BView* owner, BRect frame,
									float u);
			void				_Changed();

	virtual	void				_ReservedSourceListItem1();
	virtual	void				_ReservedSourceListItem2();
	virtual	void				_ReservedSourceListItem3();
	virtual	void				_ReservedSourceListItem4();

								BSourceListItem(const BSourceListItem&);
			BSourceListItem&	operator=(const BSourceListItem&);

			BString				fLabel;
			BString				fId;
			BBitmap*			fIcon;
			int32				fCount;
			source_list_item_kind fKind;
			bool				fEmphasized;
			BView*				fOwner;
			uint32				_reserved[4];

			friend class BSourceListView;
};


// A navigation column: groups that fold (an account, a chat folder), rows
// with a small icon, a label and a count (a mail folder, a channel), and
// gray headings between sections (Queries). Every group starts unfolded.
// Only rows can be selected: the mouse and Up and Down skip groups and
// headings, Left folds and Right unfolds the group of the selected row.
// The selection message goes to the target as in BListView. Sizes follow
// the plain font; colours come from ui_color(), so it follows dark mode and
// the theme. Under a look that asks for the R5 style the selected row is a
// round pill (R5 Modern). After set_view_glass() the column is glass while
// the frosted window effect is on (<WindowEffects.h>), and its view colour
// without it; keep a real view colour (the panel), not
// B_TRANSPARENT_COLOR. Wrap it in a BScrollView for a scroll bar.
class BSourceListView : public BOutlineListView {
public:
								BSourceListView(const char* name);
								BSourceListView(BMessage* archive);
	virtual						~BSourceListView();

	static	BArchivable*		Instantiate(BMessage* archive);
	virtual	status_t			Archive(BMessage* archive,
									bool deep = true) const;

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);

			// The row (or group, or heading) with this id, or NULL.
			BSourceListItem*	ItemForId(const char* id) const;
			// Unfolds the row's group, selects the row and scrolls it into
			// view, without the selection message. False when the id is
			// missing or is not a row.
			bool				SelectId(const char* id);
			// The id of the selected row, or NULL.
			const char*			SelectedId() const;
			// The side, in pixels, to render a row's icon at.
			float				IconSize() const;

protected:
	virtual	void				DrawLatch(BRect itemRect, int32 level,
									bool collapsed, bool highlighted,
									bool misTracked);
	virtual	void				DrawItem(BListItem* item, BRect itemRect,
									bool complete = false);

private:
			BSourceListItem*	_ItemAt(int32 index) const;
			int32				_NextRow(int32 from, int32 step) const;
			bool				_IsGlass() const;
			void				_UpdateGlass();

	virtual	void				_ReservedSourceListView1();
	virtual	void				_ReservedSourceListView2();
	virtual	void				_ReservedSourceListView3();
	virtual	void				_ReservedSourceListView4();

								BSourceListView(const BSourceListView&);
			BSourceListView&	operator=(const BSourceListView&);

			// _reserved[0]: whether the rows draw on glass (_UpdateGlass()).
			uint32				_reserved[4];

			friend class BSourceListItem;
};


}	// namespace BAppearanceKit


#endif	// _SOURCE_LIST_VIEW_H
