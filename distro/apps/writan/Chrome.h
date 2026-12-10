/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_CHROME_H
#define WRITAN_CHROME_H


// The parts of the window around the page: the panels that show glass in
// the GPU mode (toolbar, side panel, status line), the ruler and the
// status line.

#include <ChromeView.h>
#include <View.h>

#include <vector>

#include <document/DocumentDefs.h>


class BCheckBox;
class BSlider;
class BTextControl;
class BStringView;


namespace Writan {


class PageView;


// The thin upright line between groups of the toolbar and the find bar:
// libr5ui's BToolSeparator at Writan's size, 8 wide (the line in the
// middle) with a line 20 high at font size 12.
BAppearanceKit::BToolSeparator* writan_tool_separator();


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
class StatusLine : public BAppearanceKit::BChromeView {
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
class FindBar : public BAppearanceKit::BChromeView {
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
