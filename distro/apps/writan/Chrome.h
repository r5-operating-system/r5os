/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_CHROME_H
#define WRITAN_CHROME_H


// The parts of the window around the page: the panels that show glass in
// the GPU mode (toolbar, side panel, status line), the ruler and the
// status line.

#include <GroupView.h>
#include <MenuBar.h>
#include <View.h>

#include <vector>

#include <document/DocumentDefs.h>


class BCheckBox;
class BSlider;
class BTextControl;
class BStringView;


namespace Writan {


class PageView;


// True while the compositor shows frosted glass. Asked when a window is
// shown and when the effects change (B_WINDOW_EFFECTS_CHANGED).
bool writan_glass();
void writan_update_glass();

// Fills the panel behind chrome: nothing in glass (the blur shows), the
// theme's panel colour without it.
void writan_fill_chrome(BView* view, BRect frame);

// Makes every view under a chrome view glass too, as the Wi-Fi window
// does: app_server fills each with its colour at alpha 0 while the glass
// is on, so a button or label shows the blur around it and every Draw
// starts clear; without the glass each is filled with the panel colour.
// A transparent view gets the panel colour for that fill. Text views draw
// their text over the background (B_OP_OVER), as menu items do. The window
// must be locked.
void writan_chrome_glass(BView* root);


// The menu bar over the toolbar. On glass it draws only its titles and a
// hairline under them, so the blur runs from the tab down to the page as in
// the mockup; without glass it is Haiku's menu bar.
class ChromeMenuBar : public BMenuBar {
public:
								ChromeMenuBar(const char* name);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
};


// A thin upright line between groups of the toolbar (the mockup's
// separator: 1 wide, 20 high, the hairline colour).
class ToolbarSeparator : public BView {
public:
								ToolbarSeparator();

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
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


// Page, words, language, and the zoom: minus, the slider, plus and the
// percentage, all in the second text colour as in the mockup.
class StatusLine : public ChromeView {
public:
								StatusLine();

	virtual	void				AttachedToWindow();
	virtual	void				AllAttached();
			void				UpdateColors();
			void				Update(int32 page, int32 pages, int32 words,
									const char* language, int32 zoom);

private:
			BStringView*		fPage;
			BStringView*		fWords;
			BStringView*		fLanguage;
			BSlider*			fZoom;
			BStringView*		fZoomLabel;
			BView*				fZoomOut;
			BView*				fZoomIn;
};



/*!	The find and replace bar under the toolbar (Command-F): find, the hit
	count, previous and next, replace, Replace and Replace all, Match case,
	Whole words, and close. It sends MSG_FIND_* to the window.
*/
class FindBar : public ChromeView {
public:
								FindBar();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				Activate();
			const char*			FindText() const;
			const char*			ReplaceText() const;
			bool				MatchCase() const;
			bool				WholeWords() const;
			// "2 of 7", "No results", or nothing for an empty field.
			void				SetCount(int32 current, int32 count);

private:
			BTextControl*		fFind;
			BTextControl*		fReplace;
			BStringView*		fCount;
			BCheckBox*			fMatchCase;
			BCheckBox*			fWholeWords;
};

}	// namespace Writan


#endif	// WRITAN_CHROME_H
