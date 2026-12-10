/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_SIDE_PANEL_H
#define WRITAN_SIDE_PANEL_H


#include <String.h>

#include <document/Document.h>
#include <document/DocumentDefs.h>

#include "Chrome.h"


class BButton;
class BCardLayout;
class BCheckBox;
class BListView;
class BMenu;
class BMenuField;
class BSpinner;
class BTextControl;

namespace BDocumentKit {
	class BChartBlock;
	class BImageBlock;
	class BShapeBlock;
	class BTable;
}
namespace BAppearanceKit {
	class BColorDots;
	class BSegmentedControl;
}


namespace Writan {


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


// The panel beside the page, 280 wide: Styles, Text, Page, and Table,
// Image, Shape or Chart (the table the caret is in, the chosen object, the
// text box the caret is in), in one segmented control. Sends the window the same messages as the menus.
class SidePanel : public BAppearanceKit::BChromeView {
public:
	enum {
		kStylesTab = 0,
		kTextTab = 1,
		kPageTab = 2,
		kObjectTab = 3
	};
	// Round 8: the fourth tab for the equation being edited.
	enum {
		kEquationObject = 'eqtn'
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
			// The Styles tab, the List menu and the style in use.
			void				UpdateStyles(
									const BDocumentKit::BDocument& document,
									const BDocumentKit::paragraph_attributes&
										paragraph,
									const BDocumentKit::character_attributes&
										character);
			// The paragraph style chosen in the Styles tab, 0 for none.
			int32				SelectedStyle() const;
			// The page numbers in the footer, as MSG_PAGE_NUMBERS counts.
			void				SetPageNumbers(int32 kind);
			// The fourth tab: B_TABLE_BLOCK, B_IMAGE_BLOCK, B_SHAPE_BLOCK,
			// B_CHART_BLOCK, or 0 (off).
			void				SetObject(int32 kind);
			int32				Object() const { return fObject; }
			void				UpdateTable(
									const BDocumentKit::BTable& table,
									int32 row, int32 column);
			// `x` and `y`: where a floating picture is, from what its
			// Horizontal and Vertical are relative to.
			void				UpdateImage(
									const BDocumentKit::BImageBlock& image,
									float x, float y);
			void				UpdateShape(
									const BDocumentKit::BShapeBlock& shape);
			void				UpdateChart(
									const BDocumentKit::BChartBlock& chart);
			void				UpdateEquation(bool linear, bool normal);

private:
			BView*				_StylesCard();
			BView*				_TextCard();
			BView*				_PageCard();
			BView*				_TableCard();
			BView*				_ImageCard();
			BView*				_ShapeCard();
			BView*				_ChartCard();
			BView*				_EquationCard();
			int32				_ObjectCard() const;
			void				_SetLength(BTextControl* control,
									float points);
			void				_SendParagraph(BTextControl* control,
									uint32 field);
			void				_SendPage();

			BAppearanceKit::BSegmentedControl* fTabs;
			BCardLayout*		fCards;

			BMenuField*			fFont;
			BMenuField*			fSize;
			BMenuField*			fStyle;
			BAppearanceKit::BColorDots* fColor;
			BAppearanceKit::BSegmentedControl* fAlignment;
			BMenuField*			fSpacing;
			BMenuField*			fList;
			BListView*			fParagraphStyles;
			BListView*			fCharacterStyles;
			BString				fStyleSignature;
			BTextControl*		fSpaceBefore;
			BTextControl*		fSpaceAfter;
			BTextControl*		fLeftIndent;
			BTextControl*		fRightIndent;
			BCheckBox*			fHyphenate;

			BMenuField*			fPaper;
			BAppearanceKit::BSegmentedControl* fOrientation;
			BTextControl*		fTopMargin;
			BTextControl*		fBottomMargin;
			BTextControl*		fLeftMargin;
			BTextControl*		fRightMargin;
			BCheckBox*			fHeader;
			BCheckBox*			fFooter;
			BMenuField*			fNumbers;
			BSpinner*			fStartAt;
			BMenuField*			fColumnsField;
			BTextControl*		fColumnSpacing;

			BDocumentKit::page_setup fPage;
			int32				fUnits;
			int32				fObject;
			BAppearanceKit::BSegmentedControl* fEquationForm;
			BCheckBox*			fEquationNormal;
			BMenu*				fEquationMenus[16];
			int32				fEquationMenuCount;
			BButton*			fEquationSymbol;
			BSpinner*			fRows;
			BSpinner*			fColumns;
			int32				fTableRows;
			int32				fTableColumns;
			BCheckBox*			fHeaderRow;
			BCheckBox*			fBanded;
			BMenuField*			fBorders;
			BAppearanceKit::BColorDots* fShading;
			BMenuField*			fCellAlign;
			BTextControl*		fImageWidth;
			BTextControl*		fImageHeight;
			BCheckBox*			fKeep;
			BMenuField*			fWrap;
			BMenuField*			fWrapSide;
			BMenuField*			fHorizontal;
			BMenuField*			fVertical;
			BTextControl*		fImageX;
			BTextControl*		fImageY;
			BMenuField*			fPosition;
			BTextControl*		fCaption;
			BTextControl*		fAltText;
			float				fImageRatio;

			BTextControl*		fShapeWidth;
			BTextControl*		fShapeHeight;
			BMenuField*			fShapeKind;
			BMenuField*			fLine;
			BAppearanceKit::BColorDots* fLineColor;
			BAppearanceKit::BColorDots* fFill;
			BMenuField*			fShapeAlign;
			BCheckBox*			fFlip;
			BTextControl*		fShapeAlt;

			BMenuField*			fChartKind;
			BTextControl*		fChartTitle;
			BTextControl*		fChartWidth;
			BTextControl*		fChartHeight;
			BCheckBox*			fLegend;
			BCheckBox*			fValues;
			BMenuField*			fChartAlign;
			BTextControl*		fChartAlt;
};


}	// namespace Writan


#endif	// WRITAN_SIDE_PANEL_H
