/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef QUILL_CHROME_H
#define QUILL_CHROME_H


// The parts of the window around the page: the panels that show glass in
// the GPU mode (toolbar, side panel, status line), the ruler and the
// status line.

#include <GroupView.h>
#include <MenuBar.h>
#include <View.h>

#include <vector>

#include <document/DocumentDefs.h>


class BSlider;
class BStringView;


namespace Quill {


class PageView;


// True while the compositor shows frosted glass. Asked when a window is
// shown and when the effects change (B_WINDOW_EFFECTS_CHANGED).
bool quill_glass();
void quill_update_glass();

// Fills the panel behind chrome: nothing in glass (the blur shows), the
// theme's panel colour without it.
void quill_fill_chrome(BView* view, BRect frame);

// Text views on the chrome draw their text over the background
// (B_OP_OVER), as menu items do, instead of filling a box of the panel
// colour behind each line (BStringView's B_OP_COPY), which shows on glass.
void quill_chrome_labels(BView* root);


// The menu bar over the toolbar. On glass it draws only its titles, so the
// blur runs from the tab down to the page as in the mockup; without glass
// it is Haiku's menu bar.
class ChromeMenuBar : public BMenuBar {
public:
								ChromeMenuBar(const char* name);

	virtual	void				Draw(BRect updateRect);
};


// A panel of the window's chrome, laid out as a BGroupView. A hairline on
// the edge that faces the page.
class ChromeView : public BGroupView {
public:
	enum edge { kEdgeNone, kEdgeBottom, kEdgeTop, kEdgeLeft };

								ChromeView(const char* name,
									orientation direction, float spacing,
									edge line);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				FrameResized(float width, float height);
	virtual	void				MessageReceived(BMessage* message);

private:
			edge				fEdge;
};


// The ruler over the page: the margins, the first-line, left and right
// indents, and the tab stops, all draggable. Sends MSG_PARAGRAPH,
// MSG_PAGE and MSG_TAB_STOPS to the window.
class Ruler : public BView {
public:
								Ruler();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

			// Reads the page and paragraph at the caret.
			void				Update(const PageView* view, int32 units);

private:
	enum handle {
		kNone, kLeftMargin, kRightMargin, kFirstIndent, kLeftIndent,
		kRightIndent, kTab
	};

			float				_X(float pagePoint) const;
			float				_Point(float x) const;
			float				_HandlePoint(handle which) const;
			handle				_HandleAt(BPoint where, int32* tab) const;
			void				_Send();

			const PageView*		fPageView;
			BDocumentKit::page_setup fSetup;
			BDocumentKit::paragraph_attributes fParagraph;
			std::vector<float>	fTabs;
			float				fPageLeft;		// canvas x of the paper
			int32				fUnits;
			handle				fDragging;
			int32				fDragTab;
			bool				fTabRemoved;
};


// Page, words, language and the zoom slider.
class StatusLine : public ChromeView {
public:
								StatusLine();

	virtual	void				AttachedToWindow();
			void				Update(int32 page, int32 pages, int32 words,
									const char* language, int32 zoom);

private:
			BStringView*		fPage;
			BStringView*		fWords;
			BStringView*		fLanguage;
			BSlider*			fZoom;
			BStringView*		fZoomLabel;
};


}	// namespace Quill


#endif	// QUILL_CHROME_H
