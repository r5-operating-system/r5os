/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef QUILL_SIDE_PANEL_H
#define QUILL_SIDE_PANEL_H


#include <document/DocumentDefs.h>

#include "Chrome.h"


class BCardLayout;
class BCheckBox;
class BMenu;
class BMenuField;
class BTextControl;

namespace BAppearanceKit {
	class BColorDots;
	class BSegmentedControl;
}


namespace Quill {


// The families of the installed fonts as items of `what` with a "family"
// string, the chosen one marked.
void fill_font_menu(BMenu* menu, uint32 what, const char* chosen);
// The sizes of the size menu, points.
extern const float kFontSizes[];
extern const int32 kFontSizeCount;
// The text and highlight colours the panel and the Format menu offer.
extern const rgb_color kTextColors[];
extern const char* kTextColorNames[];
extern const int32 kTextColorCount;
extern const rgb_color kHighlightColors[];	// [0] is none (alpha 0)
extern const char* kHighlightColorNames[];
extern const int32 kHighlightColorCount;


// The panel beside the page, 280 wide: Styles (later), Text, Page, and
// Table or Image (later), in one segmented control. Sends the window the
// same messages as the menus.
class SidePanel : public ChromeView {
public:
	enum {
		kStylesTab = 0,
		kTextTab = 1,
		kPageTab = 2,
		kObjectTab = 3
	};

								SidePanel();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

			void				ShowTab(int32 tab);
			void				Update(
									const BDocumentKit::character_attributes&
										character,
									const BDocumentKit::paragraph_attributes&
										paragraph,
									const BDocumentKit::page_setup& page,
									int32 units);

private:
			BView*				_TextCard();
			BView*				_PageCard();
			void				_SetLength(BTextControl* control,
									float points);
			void				_SendParagraph(BTextControl* control,
									uint32 field);
			void				_SendPage();

			BAppearanceKit::BSegmentedControl* fTabs;
			BCardLayout*		fCards;

			BMenuField*			fFont;
			BTextControl*		fSize;
			BCheckBox*			fBold;
			BCheckBox*			fItalic;
			BCheckBox*			fUnderline;
			BCheckBox*			fStrikeout;
			BAppearanceKit::BColorDots* fColor;
			BAppearanceKit::BColorDots* fHighlight;
			BAppearanceKit::BSegmentedControl* fAlignment;
			BMenuField*			fSpacing;
			BTextControl*		fSpaceBefore;
			BTextControl*		fSpaceAfter;
			BTextControl*		fLeftIndent;
			BTextControl*		fRightIndent;
			BTextControl*		fFirstIndent;

			BMenuField*			fPaper;
			BAppearanceKit::BSegmentedControl* fOrientation;
			BTextControl*		fTopMargin;
			BTextControl*		fBottomMargin;
			BTextControl*		fLeftMargin;
			BTextControl*		fRightMargin;

			BDocumentKit::page_setup fPage;
			int32				fUnits;
};


}	// namespace Quill


#endif	// QUILL_SIDE_PANEL_H
