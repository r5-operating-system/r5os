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
#ifndef _R5_OVERLAY_SCROLL_VIEW_H
#define _R5_OVERLAY_SCROLL_VIEW_H


#include <ScrollView.h>


class BMessage;
class BMessageFilter;


namespace BAppearanceKit {


class BOverlayScrollBar;


// A BScrollView whose bars are BOverlayScrollBars (23 Dec 2026, #5661): they
// float over the list and show only while it scrolls or while the pointer is
// at its edge. A list whose rows all fit never shows one, and no room is kept
// for it.

// The target is a BListView, or any view that goes in a BScrollView. A
// BColumnListView goes in as well, with B_NO_BORDER (it draws its own): the
// scroll bars it brings are replaced, those it shows by an overlay bar each,
// and "horizontal" and "vertical" are then not used.

// The target still finds a BScrollBar with ScrollBar(B_VERTICAL): it keeps
// the range and the steps, hidden, so the keys, the wheel, ScrollTo() and
// ScrollToSelection() work as in a BScrollView. ScrollBar() of this view is
// NULL. SetTarget() is not for this class: the target stays the same.
class BOverlayScrollView : public BScrollView {
public:
								BOverlayScrollView(const char* name,
									BView* target, uint32 flags = 0,
									bool horizontal = false,
									bool vertical = true,
									border_style border = B_FANCY_BORDER);
	virtual						~BOverlayScrollView();

			// NULL when there is none in that direction, and while the view
			// is not in a window.
			BOverlayScrollBar*	OverlayScrollBar(orientation direction) const;

	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				WindowActivated(bool active);
	virtual	void				FrameResized(float newWidth, float newHeight);
	virtual	void				Draw(BRect updateRect);
	virtual	void				DrawAfterChildren(BRect updateRect);
	virtual	void				DoLayout();

private:
	class	RangeBar;
	class	ListBar;
	class	MouseFilter;
	friend class RangeBar;
	friend class ListBar;
	friend class MouseFilter;

			void				_AddRange(orientation direction,
									BView* scroller, const BScrollBar* from);
			void				_FixRange();
			void				_Sync();
			BRect				_Area() const;
			void				_Scrolled(orientation direction);
			bool				_Holds(BView* view) const;
			bool				_CanScroll() const;
			bool				_MouseEvent(BMessage* message, BView* view);

	virtual	void				_ReservedOverlayScrollView1();
	virtual	void				_ReservedOverlayScrollView2();
	virtual	void				_ReservedOverlayScrollView3();
	virtual	void				_ReservedOverlayScrollView4();

								BOverlayScrollView(const BOverlayScrollView&);
			BOverlayScrollView&	operator=(const BOverlayScrollView&);

			RangeBar*			fRanges[2];
			ListBar*			fBars[2];
				// by orientation: B_HORIZONTAL, B_VERTICAL
			BMessageFilter*		fFilter;
			bool				fOwnBars;
			bool				fPressed;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_OVERLAY_SCROLL_VIEW_H
