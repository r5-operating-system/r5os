/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SidePanel.h"

#include <Button.h>
#include <CardLayout.h>
#include <CheckBox.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <ScrollView.h>
#include <StringView.h>
#include <TextControl.h>
#include <Spinner.h>
#include <TextView.h>
#include <Window.h>

#include <ColorDots.h>
#include <R5Icons.h>
#include <SegmentedControl.h>

#include <document/ChartBlock.h>
#include <document/DocumentLimits.h>
#include <document/Flow.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/ShapeBlock.h>
#include <document/Style.h>
#include <document/Table.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "DocumentLayout.h"
#include "EquationGallery.h"
#include "EquationLayout.h"
#include "Preferences.h"
#include "WritanDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SidePanel"


using BAppearanceKit::BColorDots;
using BAppearanceKit::BSegmentedControl;


namespace Writan {


const float kFontSizes[] = {
	8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 72
};
const int32 kFontSizeCount = sizeof(kFontSizes) / sizeof(kFontSizes[0]);

// The highest number a document may start its page numbers at.
static const int32 kMaxFirstPageNumber = 100000;

// The colours of the document, not of the chrome: they print as they show.
// The five of the mockup (PR #4802).
const rgb_color kTextColors[] = {
	{ 27, 27, 27, 255 }, { 194, 65, 12, 255 }, { 15, 61, 102, 255 },
	{ 21, 128, 61, 255 }, { 124, 58, 237, 255 }
};
const char* kTextColorNames[] = {
	B_TRANSLATE_MARK("Black"), B_TRANSLATE_MARK("Rust"),
	B_TRANSLATE_MARK("Navy"), B_TRANSLATE_MARK("Green"),
	B_TRANSLATE_MARK("Purple")
};
const int32 kTextColorCount = sizeof(kTextColors) / sizeof(kTextColors[0]);

const rgb_color kHighlightColors[] = {
	{ 255, 255, 255, 0 }, { 255, 240, 0, 255 }, { 140, 230, 120, 255 },
	{ 120, 220, 240, 255 }, { 255, 170, 210, 255 }, { 255, 190, 110, 255 }
};
const char* kHighlightColorNames[] = {
	B_TRANSLATE_MARK("None"), B_TRANSLATE_MARK("Yellow"),
	B_TRANSLATE_MARK("Green"), B_TRANSLATE_MARK("Blue"),
	B_TRANSLATE_MARK("Pink"), B_TRANSLATE_MARK("Orange")
};
const int32 kHighlightColorCount
	= sizeof(kHighlightColors) / sizeof(kHighlightColors[0]);


struct paper {
	const char*	name;
	float		width;
	float		height;
};

static const paper kPapers[] = {
	{ B_TRANSLATE_MARK("A4"), 595, 842 },
	{ B_TRANSLATE_MARK("Letter"), 612, 792 },
	{ B_TRANSLATE_MARK("A5"), 420, 595 },
	{ B_TRANSLATE_MARK("Legal"), 612, 1008 }
};
static const int32 kPaperCount = sizeof(kPapers) / sizeof(kPapers[0]);

static const float kSpacings[] = { 1.0f, 1.15f, 1.5f, 2.0f };
static const int32 kSpacingCount = sizeof(kSpacings) / sizeof(kSpacings[0]);


enum {
	kMsgTab			= 'sptb',
	kMsgFont		= 'spfm',
	kMsgSize		= 'spsz',
	kMsgStyle		= 'spsy',
	kMsgColor		= 'spcl',
	kMsgAlign		= 'spal',
	kMsgSpacing		= 'spls',
	kMsgLength		= 'splg',
	kMsgPaper		= 'sppp',
	kMsgOrientation	= 'spor',
	kMsgMargin		= 'spmg',
	kMsgParagraphStyle = 'sppy',
	kMsgCharacterStyle = 'spcy',
	kMsgHeaderFooter = 'sphf',
	kMsgHyphenate	= 'sphy',
	kMsgStartAt		= 'spst',
	kMsgColumns		= 'spcn',
	kMsgTableSize	= 'spts',
	kMsgTableCheck	= 'sptc',
	kMsgShading		= 'spsh',
	kMsgImageSize	= 'spis',
	kMsgKeep		= 'spkp',
	kMsgCaption		= 'spcp',
	kMsgImageOffset	= 'spio',
	kMsgShapeSize	= 'spss',
	kMsgLineColor	= 'splc',
	kMsgFill		= 'spfl',
	kMsgFlip		= 'spfp',
	kMsgShapeAlt	= 'spsa',
	kMsgChartSize	= 'spcz',
	kMsgChartCheck	= 'spck',
	kMsgChartText	= 'spct',
	kMsgEquationForm = 'speq',
	kMsgEquationNormal = 'spen'
};


// The line and fill colours of the Shape tab: dark grey and the chart
// colours; the fill starts with none (white) and light tints.
static const rgb_color kLineColors[] = {
	{ 0x33, 0x33, 0x33, 255 },
	{ 0x1f, 0x6f, 0xd1, 255 },
	{ 0xf0, 0x8c, 0x1a, 255 },
	{ 0x2a, 0x9d, 0x6a, 255 },
	{ 0xc8, 0x3e, 0x4d, 255 },
	{ 0x7b, 0x52, 0xc7, 255 }
};
static const int32 kLineColorCount
	= sizeof(kLineColors) / sizeof(kLineColors[0]);
static const rgb_color kFillColors[] = {
	{ 255, 255, 255, 255 },
	{ 0xdb, 0xe9, 0xfa, 255 },
	{ 0xfd, 0xe8, 0xcf, 255 },
	{ 0xd8, 0xf0, 0xe4, 255 },
	{ 0xec, 0xee, 0xf1, 255 },
	{ 0x1f, 0x6f, 0xd1, 255 }
};
static const int32 kFillColorCount
	= sizeof(kFillColors) / sizeof(kFillColors[0]);
// The line thicknesses, points; the first is no line.
static const float kLineWidths[] = { 0, 0.75f, 1.5f, 3 };
static const int32 kLineWidthCount
	= sizeof(kLineWidths) / sizeof(kLineWidths[0]);


// The shading of the Table tab (the mockup): none, then four colours.
static const rgb_color kShadings[] = {
	{ 255, 255, 255, 255 },
	{ 0x0f, 0x3d, 0x66, 255 },
	{ 0xc2, 0x41, 0x0c, 255 },
	{ 0x15, 0x80, 0x3d, 255 },
	{ 0x7c, 0x3a, 0xed, 255 }
};
static const int32 kShadingCount = sizeof(kShadings) / sizeof(kShadings[0]);


void
fill_font_menu(BMenu* menu, uint32 what, const char* chosen)
{
	int32 count = count_font_families();
	for (int32 i = 0; i < count; i++) {
		font_family family;
		uint32 flags;
		if (get_font_family(i, &family, &flags) != B_OK)
			continue;
		BMessage* message = new BMessage(what);
		message->AddString("family", family);
		BMenuItem* item = new BMenuItem(family, message);
		if (chosen != NULL && strcmp(chosen, family) == 0)
			item->SetMarked(true);
		menu->AddItem(item);
	}
}


// A form label: right-aligned before its field, without a colon, as in
// the mockup (PR #4802).
/*!	A style in the Styles tab, shown in its own look: the name in the
	style's font (no larger than one and a half times the panel font), and
	the font and size in gray at the right.
*/
class StyleItem : public BListItem {
public:
	StyleItem(const BDocumentKit::BDocument& document,
		const BDocumentKit::BStyle& style)
		:
		fID(style.ID()),
		fName(style.Name())
	{
		using namespace BDocumentKit;
		paragraph_attributes paragraph;
		character_attributes look;
		if (style.Kind() == B_PARAGRAPH_STYLE_KIND)
			document.ResolveStyle(style.ID(), 0, &paragraph, &look);
		else
			document.ResolveStyle(0, style.ID(), &paragraph, &look);
		uint16 face = look.face & (B_BOLD_FACE | B_ITALIC_FACE);
		if (fFont.SetFamilyAndFace(look.family,
				face != 0 ? face : B_REGULAR_FACE) != B_OK)
			fFont = *be_plain_font;
		fFont.SetSize(std::min(look.size * be_plain_font->Size() / 11,
			be_plain_font->Size() * 1.5f));
		fColor = look.color;
		fColor.alpha = 255;
		if (style.Kind() == B_PARAGRAPH_STYLE_KIND)
			fDetail.SetToFormat("%s %g", look.family, look.size);
		else if ((look.face & B_BOLD_FACE) != 0)
			fDetail = B_TRANSLATE("Bold");
		else if ((look.face & B_ITALIC_FACE) != 0)
			fDetail = B_TRANSLATE("Italic");
	}

	int32 ID() const { return fID; }

	virtual void Update(BView* owner, const BFont* font)
	{
		BListItem::Update(owner, font);
		font_height height;
		fFont.GetHeight(&height);
		SetHeight(ceilf(std::max(height.ascent + height.descent,
			font->Size() * 1.4f) + 8));
	}

	virtual void DrawItem(BView* owner, BRect frame, bool complete)
	{
		rgb_color base = owner->ViewColor();
		if (IsSelected()) {
			rgb_color tint = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
			tint.alpha = 70;
			owner->SetDrawingMode(B_OP_ALPHA);
			owner->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
			owner->SetHighColor(tint);
			owner->FillRoundRect(frame.InsetByCopy(1, 1), 5, 5);
		}
		owner->SetDrawingMode(B_OP_OVER);
		font_height height;
		fFont.GetHeight(&height);
		float baseline = floorf(frame.top + (frame.Height() + height.ascent
			- height.descent) / 2);
		owner->SetFont(&fFont);
		owner->SetHighColor(fColor);
		owner->DrawString(fName.String(), BPoint(frame.left + 8, baseline));
		BFont small(be_plain_font);
		small.SetSize(be_plain_font->Size() * 0.85f);
		owner->SetFont(&small);
		owner->SetHighColor(tint_color(ui_color(B_PANEL_TEXT_COLOR),
			base.IsLight() ? B_LIGHTEN_1_TINT : B_DARKEN_1_TINT));
		float width = small.StringWidth(fDetail.String());
		owner->DrawString(fDetail.String(),
			BPoint(frame.right - 8 - width, baseline));
	}

private:
	int32		fID;
	BString		fName;
	BString		fDetail;
	BFont		fFont;
	rgb_color	fColor;
};


static BStringView*
label(const char* name, const char* text)
{
	BStringView* view = new BStringView(name, text);
	view->SetAlignment(B_ALIGN_RIGHT);
	// The label column of the mockup: 62 wide at font size 12, wider when
	// a label needs it ("Line spacing", "Orientation"); a grid column takes
	// its widest label.
	float width = std::max(roundf(62 * be_plain_font->Size() / 12),
		ceilf(view->StringWidth(text)));
	view->SetExplicitMinSize(BSize(width, B_SIZE_UNSET));
	view->SetExplicitMaxSize(BSize(width, B_SIZE_UNSET));
	return view;
}


// A box of the panel: a bold heading, 8 below it the form (labels 8 from
// their fields, rows 7 apart).
static BView*
panel_box(BView* heading, BGridLayout* form)
{
	float scale = be_plain_font->Size() / 12;
	form->SetHorizontalSpacing(roundf(8 * scale));
	form->SetVerticalSpacing(roundf(7 * scale));
	BView* box = new BView("box", 0);
	box->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(box, B_VERTICAL, roundf(8 * scale))
		.Add(heading)
		.Add(form);
	return box;
}


// A group heading on the panel: bold, no box (the mockup has none).
static BStringView*
heading(const char* name, const char* text)
{
	BStringView* view = new BStringView(name, text);
	view->SetFont(be_bold_font);
	return view;
}


// The faces the Style menu offers: regular, italic, bold, bold italic.
static const uint16 kStyleFaces[] = {
	0, B_ITALIC_FACE, B_BOLD_FACE, B_BOLD_FACE | B_ITALIC_FACE
};
static const int32 kStyleCount = sizeof(kStyleFaces) / sizeof(kStyleFaces[0]);


static BTextControl*
length_control(const char* name, uint32 field)
{
	BMessage* message = new BMessage(kMsgLength);
	message->AddInt32("field", field);
	BTextControl* control = new BTextControl(name, NULL, "", message);
	control->SetAlignment(B_ALIGN_LEFT, B_ALIGN_LEFT);
	control->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return control;
}


SidePanel::SidePanel()
	:
	ChromeView("side panel", B_VERTICAL, 0, kEdgeLeft),
	fUnits(WRITAN_UNITS_CENTIMETERS),
	fObject(0),
	fEquationForm(NULL),
	fEquationNormal(NULL),
	fEquationMenuCount(0),
	fEquationSymbol(NULL),
	fTableRows(0),
	fTableColumns(0),
	fImageRatio(0)
{
	BDocumentKit::default_page_setup(&fPage, false);
	float width = roundf(280 * be_plain_font->Size() / 12);
	SetExplicitMinSize(BSize(width, B_SIZE_UNSET));
	SetExplicitMaxSize(BSize(width, B_SIZE_UNLIMITED));

	fTabs = new BSegmentedControl("tabs", new BMessage(kMsgTab));
	fTabs->AddSegment(B_TRANSLATE("Styles"));
	fTabs->AddSegment(B_TRANSLATE("Text"));
	fTabs->AddSegment(B_TRANSLATE("Page"));
	fTabs->AddSegment(B_TRANSLATE("Table"));
	fTabs->SetEqualWidths(true);
	fTabs->SetAccentChosen(true);
	// Table or Image: on while the caret is in a table or an image is
	// chosen.
	fTabs->SetSegmentEnabled(kObjectTab, false);
	fTabs->SetValue(kTextTab);

	BView* cards = new BView("cards", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	cards->SetViewColor(B_TRANSPARENT_COLOR);
	fCards->AddView(_StylesCard());
	fCards->AddView(_TextCard());
	fCards->AddView(_PageCard());
	fCards->AddView(_TableCard());
	fCards->AddView(_ImageCard());
	fCards->AddView(_ShapeCard());
	fCards->AddView(_ChartCard());
	fCards->AddView(_EquationCard());
	fCards->SetVisibleItem(kTextTab);

	float scale = be_plain_font->Size() / 12;
	BLayoutBuilder::Group<>(this, B_VERTICAL, roundf(16 * scale))
		.SetInsets(roundf(12 * scale), roundf(10 * scale), roundf(12 * scale),
			roundf(12 * scale))
		.Add(fTabs)
		.Add(cards)
		.AddGlue();
}


BView*
SidePanel::_TextCard()
{
	BPopUpMenu* fontMenu = new BPopUpMenu(B_TRANSLATE("Font"));
	fill_font_menu(fontMenu, kMsgFont, NULL);
	fFont = new BMenuField("font", NULL, fontMenu);

	BPopUpMenu* sizeMenu = new BPopUpMenu(
		writan_format_point_size(11, true));
	for (int32 i = 0; i < kFontSizeCount; i++) {
		BMessage* message = new BMessage(kMsgSize);
		message->AddFloat("size", kFontSizes[i]);
		sizeMenu->AddItem(new BMenuItem(
			writan_format_point_size(kFontSizes[i], true), message));
	}
	fSize = new BMenuField("size", NULL, sizeMenu);

	const char* styleNames[] = {
		B_TRANSLATE("Regular"), B_TRANSLATE("Italic"), B_TRANSLATE("Bold"),
		B_TRANSLATE("Bold italic")
	};
	BPopUpMenu* styleMenu = new BPopUpMenu(styleNames[0]);
	for (int32 i = 0; i < kStyleCount; i++) {
		BMessage* message = new BMessage(kMsgStyle);
		message->AddInt32("face", kStyleFaces[i]);
		styleMenu->AddItem(new BMenuItem(styleNames[i], message));
	}
	fStyle = new BMenuField("style", NULL, styleMenu);

	fColor = new BColorDots("color", new BMessage(kMsgColor));
	fColor->SetColors(kTextColors, kTextColorCount);

	// Letter spacing comes with the next version.
	BMenuField* letterSpacing = new BMenuField("letter spacing", NULL,
		new BPopUpMenu(B_TRANSLATE("Normal")));
	letterSpacing->SetEnabled(false);

	fAlignment = new BSegmentedControl("alignment", new BMessage(kMsgAlign));
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_LEFT);
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_CENTER);
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_RIGHT);
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_JUSTIFY);
	fAlignment->SetEqualWidths(true);
	fAlignment->SetAccentChosen(true);

	BPopUpMenu* spacingMenu = new BPopUpMenu("1");
	for (int32 i = 0; i < kSpacingCount; i++) {
		char text[16];
		snprintf(text, sizeof(text), "%g", kSpacings[i]);
		BMessage* message = new BMessage(kMsgSpacing);
		message->AddFloat("spacing", kSpacings[i]);
		spacingMenu->AddItem(new BMenuItem(text, message));
	}
	fSpacing = new BMenuField("spacing", NULL, spacingMenu);

	BPopUpMenu* listMenu = new BPopUpMenu(B_TRANSLATE("None"));
	struct ListChoice {
		const char*	label;
		int32		kind;
		int32		number;
	};
	const ListChoice kLists[] = {
		{ B_TRANSLATE("None"), -1, 0 },
		{ B_TRANSLATE("Bullets"), BDocumentKit::B_BULLET_LIST, 0 },
		{ "1. 2. 3.", BDocumentKit::B_NUMBERED_LIST,
			BDocumentKit::B_NUMBER_DECIMAL },
		{ "a. b. c.", BDocumentKit::B_NUMBERED_LIST,
			BDocumentKit::B_NUMBER_LOWER_ALPHA },
		{ "i. ii. iii.", BDocumentKit::B_NUMBERED_LIST,
			BDocumentKit::B_NUMBER_LOWER_ROMAN }
	};
	for (size_t i = 0; i < sizeof(kLists) / sizeof(kLists[0]); i++) {
		BMessage* message = new BMessage(MSG_LIST_FORMAT);
		message->AddInt32("kind", kLists[i].kind);
		message->AddInt32("number", kLists[i].number);
		listMenu->AddItem(new BMenuItem(kLists[i].label, message));
	}
	fList = new BMenuField("list", NULL, listMenu);
	BMenuField* list = fList;

	using namespace BDocumentKit;
	fSpaceBefore = length_control("space before", B_PARAGRAPH_SPACE_BEFORE);
	fSpaceAfter = length_control("space after", B_PARAGRAPH_SPACE_AFTER);
	fLeftIndent = length_control("left indent", B_PARAGRAPH_LEFT_INDENT);
	fRightIndent = length_control("right indent", B_PARAGRAPH_RIGHT_INDENT);
	fSpaceBefore->SetToolTip(B_TRANSLATE("Space before"));
	fSpaceAfter->SetToolTip(B_TRANSLATE("Space after"));
	fLeftIndent->SetToolTip(B_TRANSLATE("Left indent"));
	fRightIndent->SetToolTip(B_TRANSLATE("Right indent"));
	fHyphenate = new BCheckBox("hyphenate",
		B_TRANSLATE("Hyphenate this paragraph"), new BMessage(kMsgHyphenate));

	// The fields fill their column, as in the mockup; a menu field is
	// otherwise only as wide as its longest item.
	BView* menus[] = { fFont, fSize, fStyle, fColor, letterSpacing, fSpacing,
		list };
	for (size_t i = 0; i < sizeof(menus) / sizeof(menus[0]); i++)
		menus[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BGridLayout* character = BLayoutBuilder::Grid<>()
		.Add(label("font label", B_TRANSLATE("Font")), 0, 0)
		.Add(fFont, 1, 0, 2)
		.Add(label("size label", B_TRANSLATE("Size")), 0, 1)
		.Add(fSize, 1, 1)
		.Add(fStyle, 2, 1)
		.Add(label("color label", B_TRANSLATE("Color")), 0, 2)
		.Add(fColor, 1, 2, 2)
		.Add(label("spacing label", B_TRANSLATE("Spacing")), 0, 3)
		.Add(letterSpacing, 1, 3, 2);
	BGridLayout* paragraph = BLayoutBuilder::Grid<>()
		.Add(label("align label", B_TRANSLATE("Align")), 0, 0)
		.Add(fAlignment, 1, 0, 2)
		.Add(label("lines label", B_TRANSLATE("Line spacing")), 0, 1)
		.Add(fSpacing, 1, 1, 2)
		.Add(label("space label", B_TRANSLATE("Spacing")), 0, 2)
		.Add(fSpaceBefore, 1, 2)
		.Add(fSpaceAfter, 2, 2)
		.Add(label("indent label", B_TRANSLATE("Indent")), 0, 3)
		.Add(fLeftIndent, 1, 3)
		.Add(fRightIndent, 2, 3)
		.Add(label("list label", B_TRANSLATE("List")), 0, 4)
		.Add(list, 1, 4, 2)
		.Add(fHyphenate, 1, 5, 2);
	character->SetColumnWeight(1, 1);
	character->SetColumnWeight(2, 1);
	paragraph->SetColumnWeight(1, 1);
	paragraph->SetColumnWeight(2, 1);

	BView* card = new BView("text", 0);
	card->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(card, B_VERTICAL,
			roundf(12 * be_plain_font->Size() / 12))
		.Add(panel_box(heading("character", B_TRANSLATE("Character")),
			character))
		.Add(panel_box(heading("paragraph", B_TRANSLATE("Paragraph")),
			paragraph))
		.AddGlue();
	return card;
}


BView*
SidePanel::_PageCard()
{
	BPopUpMenu* paperMenu = new BPopUpMenu("paper");
	for (int32 i = 0; i < kPaperCount; i++) {
		BMessage* message = new BMessage(kMsgPaper);
		message->AddInt32("index", i);
		paperMenu->AddItem(new BMenuItem(B_TRANSLATE_NOCOLLECT(
			kPapers[i].name), message));
	}
	BMessage* custom = new BMessage(kMsgPaper);
	custom->AddInt32("index", -1);
	BMenuItem* customItem = new BMenuItem(B_TRANSLATE("Other"), custom);
	customItem->SetEnabled(false);
	paperMenu->AddItem(customItem);
	fPaper = new BMenuField("paper", NULL, paperMenu);

	fOrientation = new BSegmentedControl("orientation",
		new BMessage(kMsgOrientation));
	fOrientation->AddSegment(B_TRANSLATE("Portrait"));
	fOrientation->AddSegment(B_TRANSLATE("Landscape"));
	fOrientation->SetEqualWidths(true);
	fOrientation->SetAccentChosen(true);

	fTopMargin = length_control("top", 0);
	fBottomMargin = length_control("bottom", 1);
	fLeftMargin = length_control("left", 2);
	fRightMargin = length_control("right", 3);
	BTextControl* margins[] = {
		fTopMargin, fBottomMargin, fLeftMargin, fRightMargin
	};
	for (int32 i = 0; i < 4; i++)
		margins[i]->Message()->what = kMsgMargin;
	fTopMargin->SetToolTip(B_TRANSLATE("Top"));
	fBottomMargin->SetToolTip(B_TRANSLATE("Bottom"));
	fLeftMargin->SetToolTip(B_TRANSLATE("Left"));
	fRightMargin->SetToolTip(B_TRANSLATE("Right"));

	BCheckBox* header = new BCheckBox("header", B_TRANSLATE("Header"),
		new BMessage(kMsgHeaderFooter));
	BCheckBox* footer = new BCheckBox("footer", B_TRANSLATE("Footer"),
		new BMessage(kMsgHeaderFooter));
	// The numbers go in the footer; the window puts them there.
	BPopUpMenu* numbersMenu = new BPopUpMenu("numbers");
	const char* kNumbers[] = {
		B_TRANSLATE("None"), "1", B_TRANSLATE("Page 1"),
		B_TRANSLATE("Page 1 of 3")
	};
	for (int32 i = 0; i < 4; i++) {
		BMessage* message = new BMessage(MSG_PAGE_NUMBERS);
		message->AddInt32("kind", i);
		numbersMenu->AddItem(new BMenuItem(kNumbers[i], message));
	}
	numbersMenu->ItemAt(0)->SetMarked(true);
	BMenuField* numbers = new BMenuField("numbers", NULL, numbersMenu);
	BSpinner* startAt = new BSpinner("start at", NULL,
		new BMessage(kMsgStartAt));
	startAt->SetRange(1, kMaxFirstPageNumber);
	startAt->SetValue(1);
	fHeader = header;
	fFooter = footer;
	fNumbers = numbers;
	fStartAt = startAt;

	// The columns of the text: one to three.
	BPopUpMenu* columnsMenu = new BPopUpMenu("columns");
	for (int32 i = 1; i <= 3; i++) {
		BMessage* message = new BMessage(kMsgColumns);
		message->AddInt32("columns", i);
		BString text;
		text << i;
		columnsMenu->AddItem(new BMenuItem(text, message));
	}
	columnsMenu->ItemAt(0)->SetMarked(true);
	fColumnsField = new BMenuField("columns", NULL, columnsMenu);
	// Round 7: the space between the columns, as in Word's Columns dialog.
	fColumnSpacing = length_control("column spacing", 4);
	fColumnSpacing->Message()->what = kMsgMargin;
	fColumnSpacing->SetToolTip(B_TRANSLATE("Spacing"));

	fPaper->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fColumnsField->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	// An item over two columns limits both with its own maximum.
	BView* wide[] = { numbers, startAt, header, footer };
	for (size_t i = 0; i < sizeof(wide) / sizeof(wide[0]); i++)
		wide[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BGridLayout* page = BLayoutBuilder::Grid<>()
		.Add(label("paper label", B_TRANSLATE("Size")), 0, 0)
		.Add(fPaper, 1, 0, 2)
		.Add(label("turn label", B_TRANSLATE("Orientation")), 0, 1)
		.Add(fOrientation, 1, 1, 2)
		.Add(label("columns label", B_TRANSLATE("Columns")), 0, 2)
		.Add(fColumnsField, 1, 2, 2)
		.Add(label("spacing label", B_TRANSLATE("Spacing")), 0, 3)
		.Add(fColumnSpacing, 1, 3);
	BGridLayout* margin = BLayoutBuilder::Grid<>()
		.Add(label("top label", B_TRANSLATE("Top")), 0, 0)
		.Add(fTopMargin, 1, 0)
		.Add(fBottomMargin, 2, 0)
		.Add(label("left label", B_TRANSLATE("Left")), 0, 1)
		.Add(fLeftMargin, 1, 1)
		.Add(fRightMargin, 2, 1);
	BGridLayout* headerFooter = BLayoutBuilder::Grid<>()
		.Add(label("header label", ""), 0, 0)
		.Add(header, 1, 0, 2)
		.Add(footer, 1, 1, 2)
		.Add(label("numbers label", B_TRANSLATE("Numbers")), 0, 2)
		.Add(numbers, 1, 2, 2)
		.Add(label("start label", B_TRANSLATE("Start at")), 0, 3)
		.Add(startAt, 1, 3, 2);
	BGridLayout* grids[] = { page, margin, headerFooter };
	for (int32 i = 0; i < 3; i++) {
		grids[i]->SetColumnWeight(1, 1);
		grids[i]->SetColumnWeight(2, 1);
	}

	BView* card = new BView("page", 0);
	card->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(card, B_VERTICAL,
			roundf(12 * be_plain_font->Size() / 12))
		.Add(panel_box(heading("page heading", B_TRANSLATE("Page")), page))
		.Add(panel_box(heading("margin heading", B_TRANSLATE("Margins")),
			margin))
		.Add(panel_box(heading("header heading",
			B_TRANSLATE("Header and footer")), headerFooter))
		.AddGlue();
	return card;
}


void
SidePanel::AttachedToWindow()
{
	ChromeView::AttachedToWindow();
	// The controls report here; the panel speaks to the window.
	fTabs->SetTarget(this);
	fFont->Menu()->SetTargetForItems(this);
	fSize->Menu()->SetTargetForItems(this);
	fStyle->Menu()->SetTargetForItems(this);
	fColor->SetTarget(this);
	fAlignment->SetTarget(this);
	fSpacing->Menu()->SetTargetForItems(this);
	fHyphenate->SetTarget(this);
	BTextControl* lengths[] = {
		fSpaceBefore, fSpaceAfter, fLeftIndent, fRightIndent,
		fTopMargin, fBottomMargin, fLeftMargin, fRightMargin, fColumnSpacing
	};
	for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++)
		lengths[i]->SetTarget(this);
	fPaper->Menu()->SetTargetForItems(this);
	fColumnsField->Menu()->SetTargetForItems(this);
	fOrientation->SetTarget(this);
	fHeader->SetTarget(this);
	fFooter->SetTarget(this);
	fStartAt->SetTarget(this);
	fNumbers->Menu()->SetTargetForItems(Window());
	fRows->SetTarget(this);
	fColumns->SetTarget(this);
	BTextControl* objectFields[] = {
		fImageWidth, fImageHeight, fCaption, fAltText, fImageX, fImageY
	};
	for (size_t i = 0; i < sizeof(objectFields) / sizeof(objectFields[0]);
			i++)
		objectFields[i]->SetTarget(this);
	fHeaderRow->SetTarget(this);
	fBanded->SetTarget(this);
	fShading->SetTarget(this);
	fKeep->SetTarget(this);
	fBorders->Menu()->SetTargetForItems(Window());
	fCellAlign->Menu()->SetTargetForItems(Window());
	fWrap->Menu()->SetTargetForItems(Window());
	fWrapSide->Menu()->SetTargetForItems(Window());
	for (int32 i = 0; i < fEquationMenuCount; i++)
		fEquationMenus[i]->SetTargetForItems(Window());
	fEquationForm->SetTarget(this);
	fEquationNormal->SetTarget(this);
	fEquationSymbol->SetTarget(Window());
	fPosition->Menu()->SetTargetForItems(Window());
	fHorizontal->Menu()->SetTargetForItems(Window());
	fVertical->Menu()->SetTargetForItems(Window());
	BTextControl* shapeFields[] = {
		fShapeWidth, fShapeHeight, fShapeAlt, fChartTitle, fChartWidth,
		fChartHeight, fChartAlt
	};
	for (size_t i = 0; i < sizeof(shapeFields) / sizeof(shapeFields[0]);
			i++)
		shapeFields[i]->SetTarget(this);
	fLineColor->SetTarget(this);
	fFill->SetTarget(this);
	fFlip->SetTarget(this);
	fLegend->SetTarget(this);
	fValues->SetTarget(this);
	BMenuField* shapeMenus[] = {
		fShapeKind, fLine, fShapeAlign, fChartKind, fChartAlign
	};
	for (size_t i = 0; i < sizeof(shapeMenus) / sizeof(shapeMenus[0]); i++)
		shapeMenus[i]->Menu()->SetTargetForItems(Window());
	fParagraphStyles->SetTarget(this);
	fCharacterStyles->SetTarget(this);
	// The List menu and the style buttons go to the window.
}


BView*
SidePanel::_StylesCard()
{
	float scale = be_plain_font->Size() / 12;
	fParagraphStyles = new BListView("paragraph styles");
	fParagraphStyles->SetSelectionMessage(new BMessage(kMsgParagraphStyle));
	fCharacterStyles = new BListView("character styles");
	fCharacterStyles->SetSelectionMessage(new BMessage(kMsgCharacterStyle));
	BListView* lists[] = { fParagraphStyles, fCharacterStyles };
	for (int32 i = 0; i < 2; i++) {
		lists[i]->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		lists[i]->SetExplicitMinSize(BSize(B_SIZE_UNSET,
			roundf((i == 0 ? 190 : 64) * scale)));
	}

	BButton* newStyle = new BButton("new style",
		B_TRANSLATE("New style" B_UTF8_ELLIPSIS), new BMessage(MSG_NEW_STYLE));
	BButton* match = new BButton("match style",
		B_TRANSLATE("Match selection"), new BMessage(MSG_MATCH_STYLE));
	newStyle->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	match->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	match->SetToolTip(B_TRANSLATE("Update style to match selection"));

	BView* card = new BView("styles", 0);
	card->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(card, B_VERTICAL, roundf(12 * scale))
		.AddGroup(B_VERTICAL, roundf(4 * scale))
			.Add(heading("paragraph styles heading",
				B_TRANSLATE("Paragraph styles")))
			.Add(fParagraphStyles)
		.End()
		.AddGroup(B_VERTICAL, roundf(4 * scale))
			.Add(heading("character styles heading",
				B_TRANSLATE("Character styles")))
			.Add(fCharacterStyles)
		.End()
		.AddGrid(roundf(6 * scale), 0)
			.Add(newStyle, 0, 0)
			.Add(match, 1, 0)
		.End()
		.AddGlue();
	return card;
}


static void
fill_styles(BListView* list, const BDocumentKit::BDocument& document,
	BDocumentKit::style_kind kind)
{
	for (int32 i = list->CountItems() - 1; i >= 0; i--)
		delete list->RemoveItem(i);
	for (int32 i = 0; i < document.CountStyles(); i++) {
		const BDocumentKit::BStyle* style = document.StyleAt(i);
		if (style->Kind() == kind)
			list->AddItem(new StyleItem(document, *style));
	}
}


static void
select_style(BListView* list, int32 id)
{
	for (int32 i = 0; i < list->CountItems(); i++) {
		if (static_cast<StyleItem*>(list->ItemAt(i))->ID() == id) {
			if (list->CurrentSelection() != i)
				list->Select(i);
			return;
		}
	}
	list->DeselectAll();
}


void
SidePanel::UpdateStyles(const BDocumentKit::BDocument& document,
	const BDocumentKit::paragraph_attributes& paragraph,
	const BDocumentKit::character_attributes& character)
{
	using namespace BDocumentKit;
	// The lists are filled again only when a style changed.
	BMessage archive;
	BString signature;
	for (int32 i = 0; i < document.CountStyles(); i++) {
		BMessage style;
		document.StyleAt(i)->Archive(&style);
		ssize_t size = style.FlattenedSize();
		signature << document.StyleAt(i)->ID() << ':' << size << ':'
			<< document.StyleAt(i)->Name() << ';';
		char* data = new char[size];
		if (style.Flatten(data, size) == B_OK) {
			uint32 hash = 2166136261u;
			for (ssize_t j = 0; j < size; j++)
				hash = (hash ^ (uint8)data[j]) * 16777619u;
			signature << hash << ';';
		}
		delete[] data;
	}
	signature << document.DefaultAttributes().family
		<< document.DefaultAttributes().size;
	BMessage* selection = fParagraphStyles->SelectionMessage();
	BMessage* characterSelection = fCharacterStyles->SelectionMessage();
	if (signature != fStyleSignature) {
		fStyleSignature = signature;
		// No messages while the lists are filled and marked.
		fParagraphStyles->SetSelectionMessage(NULL);
		fCharacterStyles->SetSelectionMessage(NULL);
		fill_styles(fParagraphStyles, document, B_PARAGRAPH_STYLE_KIND);
		fill_styles(fCharacterStyles, document, B_CHARACTER_STYLE_KIND);
		selection = new BMessage(kMsgParagraphStyle);
		characterSelection = new BMessage(kMsgCharacterStyle);
	} else {
		selection = new BMessage(*selection);
		characterSelection = new BMessage(*characterSelection);
		fParagraphStyles->SetSelectionMessage(NULL);
		fCharacterStyles->SetSelectionMessage(NULL);
	}
	select_style(fParagraphStyles, paragraph.style);
	select_style(fCharacterStyles, character.style);
	fParagraphStyles->SetSelectionMessage(selection);
	fCharacterStyles->SetSelectionMessage(characterSelection);

	// The List menu: None, Bullets, or the numbers of the level.
	int32 index = 0;
	list_format levels[B_LIST_LEVELS];
	if (paragraph.list != 0
		&& document.GetList(paragraph.list, levels) == B_OK) {
		const list_format& level = levels[paragraph.list_level];
		if (level.kind == B_BULLET_LIST)
			index = 1;
		else if (level.number_style == B_NUMBER_LOWER_ALPHA
			|| level.number_style == B_NUMBER_UPPER_ALPHA)
			index = 3;
		else if (level.number_style == B_NUMBER_LOWER_ROMAN
			|| level.number_style == B_NUMBER_UPPER_ROMAN)
			index = 4;
		else
			index = 2;
	}
	BMenuItem* item = fList->Menu()->ItemAt(index);
	if (item != NULL)
		item->SetMarked(true);
}


int32
SidePanel::SelectedStyle() const
{
	StyleItem* item = static_cast<StyleItem*>(fParagraphStyles->ItemAt(
		fParagraphStyles->CurrentSelection()));
	return item != NULL ? item->ID() : 0;
}


void
SidePanel::ShowTab(int32 tab)
{
	if (tab != kTextTab && tab != kPageTab && tab != kStylesTab
		&& (tab != kObjectTab || fObject == 0))
		return;
	fTabs->SetValue(tab);
	fCards->SetVisibleItem(tab == kObjectTab ? _ObjectCard() : tab);
}


//! The card of the fourth tab for the object it shows.
int32
SidePanel::_ObjectCard() const
{
	switch (fObject) {
		case BDocumentKit::B_IMAGE_BLOCK:
			return kObjectTab + 1;
		case BDocumentKit::B_SHAPE_BLOCK:
			return kObjectTab + 2;
		case BDocumentKit::B_CHART_BLOCK:
			return kObjectTab + 3;
		case kEquationObject:
			return kObjectTab + 4;
	}
	return kObjectTab;
}


void
SidePanel::SetObject(int32 kind)
{
	if (kind == fObject)
		return;
	bool showing = fTabs->Value() == kObjectTab;
	fObject = kind;
	if (kind != 0) {
		const char* name = B_TRANSLATE("Table");
		if (kind == BDocumentKit::B_IMAGE_BLOCK)
			name = B_TRANSLATE("Image");
		else if (kind == BDocumentKit::B_SHAPE_BLOCK)
			name = B_TRANSLATE("Shape");
		else if (kind == BDocumentKit::B_CHART_BLOCK)
			name = B_TRANSLATE("Chart");
		else if (kind == kEquationObject)
			name = B_TRANSLATE("Equation");
		fTabs->SetSegmentLabel(kObjectTab, name);
	}
	fTabs->SetSegmentEnabled(kObjectTab, kind != 0);
	if (showing) {
		if (kind == 0)
			ShowTab(kTextTab);
		else
			ShowTab(kObjectTab);
	}
}


// Marks the item of `menu` whose message has `value` in `field`.
static void
mark_value(BMenu* menu, const char* field, int32 value)
{
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		if (item->Message() != NULL
			&& item->Message()->GetInt32(field, -1) == value) {
			item->SetMarked(true);
			return;
		}
	}
}


static void
set_field_text(BTextControl* control, const char* text)
{
	if (control->TextView()->IsFocus())
		return;
	if (strcmp(control->Text(), text) != 0)
		control->SetText(text);
}


void
SidePanel::UpdateTable(const BDocumentKit::BTable& table, int32 row,
	int32 column)
{
	using namespace BDocumentKit;
	// Setting a spinner sends its message; kMsgTableSize ignores the size
	// the table has already.
	fTableRows = table.CountRows();
	fTableColumns = table.CountColumns();
	if (!fRows->TextView()->IsFocus() && fRows->Value() != fTableRows)
		fRows->SetValue(fTableRows);
	if (!fColumns->TextView()->IsFocus()
		&& fColumns->Value() != fTableColumns)
		fColumns->SetValue(fTableColumns);
	const table_format& format = table.Format();
	fHeaderRow->SetValue(format.header_rows > 0);
	fBanded->SetValue((format.flags & B_TABLE_BANDED) != 0);
	BMenuItem* item = fBorders->Menu()->ItemAt(format.borders);
	if (item != NULL)
		item->SetMarked(true);

	const table_cell_format& cell = table.CellFormat(row, column);
	if ((cell.flags & B_CELL_SHADED) != 0)
		fShading->SelectColor(cell.shading);
	else
		fShading->SetValue(0);

	// The alignment of the cell's first paragraph and its vertical place.
	int32 align = B_PARAGRAPH_ALIGN_LEFT;
	BFlow* flow = table.CellAt(row, column);
	if (flow != NULL && flow->CountBlocks() > 0
		&& flow->BlockAt(0)->Kind() == B_PARAGRAPH_BLOCK) {
		align = static_cast<BParagraph*>(flow->BlockAt(0))->Attributes()
			.alignment;
		if (align == B_PARAGRAPH_ALIGN_JUSTIFY)
			align = B_PARAGRAPH_ALIGN_LEFT;
	}
	item = fCellAlign->Menu()->ItemAt(cell.vertical_alignment * 3 + align);
	if (item != NULL)
		item->SetMarked(true);
}


void
SidePanel::UpdateImage(const BDocumentKit::BImageBlock& image, float x,
	float y)
{
	using namespace BDocumentKit;
	const image_format& format = image.Format();
	fImageRatio = format.height > 0 ? format.width / format.height : 0;
	set_field_text(fImageWidth,
		writan_format_length(format.width, fUnits).String());
	set_field_text(fImageHeight,
		writan_format_length(format.height, fUnits).String());
	fKeep->SetValue((format.flags & B_IMAGE_KEEP_PROPORTIONS) != 0);
	// The old square left and square right are Square, with the text on
	// the other side.
	int32 wrap = format.wrap;
	int32 side = format.side;
	if (wrap == B_IMAGE_WRAP_SQUARE_LEFT) {
		wrap = B_IMAGE_WRAP_SQUARE;
		side = B_IMAGE_SIDE_RIGHT;
	} else if (wrap == B_IMAGE_WRAP_SQUARE_RIGHT) {
		wrap = B_IMAGE_WRAP_SQUARE;
		side = B_IMAGE_SIDE_LEFT;
	}
	mark_value(fWrap->Menu(), "wrap", wrap);
	mark_value(fWrapSide->Menu(), "side", side);
	fWrapSide->SetEnabled(wrap == B_IMAGE_WRAP_SQUARE
		|| wrap == B_IMAGE_WRAP_TIGHT);
	bool floating = wrap != B_IMAGE_WRAP_INLINE;
	bool fixed = format.vertical == B_IMAGE_RELATIVE_PAGE;
	BMenuItem* item = fPosition->Menu()->ItemAt(fixed ? 1 : 0);
	if (item != NULL)
		item->SetMarked(true);
	mark_value(fHorizontal->Menu(), "horizontal", format.horizontal);
	mark_value(fVertical->Menu(), "vertical", format.vertical);
	set_field_text(fImageX, writan_format_length(x, fUnits).String());
	set_field_text(fImageY, writan_format_length(y, fUnits).String());
	BView* place[] = { fPosition, fHorizontal, fVertical, fImageX, fImageY };
	for (size_t i = 0; i < sizeof(place) / sizeof(place[0]); i++) {
		if (BMenuField* field = dynamic_cast<BMenuField*>(place[i]))
			field->SetEnabled(floating);
		else if (BControl* control = dynamic_cast<BControl*>(place[i]))
			control->SetEnabled(floating);
	}
	set_field_text(fCaption, image.Caption());
	set_field_text(fAltText, image.AltText());
}


BView*
SidePanel::_TableCard()
{
	using namespace BDocumentKit;
	float scale = be_plain_font->Size() / 12;

	fRows = new BSpinner("rows", NULL, new BMessage(kMsgTableSize));
	fRows->SetRange(1, kMaxTableRows);
	fColumns = new BSpinner("columns", NULL, new BMessage(kMsgTableSize));
	fColumns->SetRange(1, kMaxTableColumns);
	fRows->SetToolTip(B_TRANSLATE("Rows"));
	fColumns->SetToolTip(B_TRANSLATE("Columns"));
	fHeaderRow = new BCheckBox("header row", B_TRANSLATE("Header row"),
		new BMessage(kMsgTableCheck));
	fBanded = new BCheckBox("banded", B_TRANSLATE("Banded rows"),
		new BMessage(kMsgTableCheck));

	BPopUpMenu* bordersMenu = new BPopUpMenu("borders");
	const char* kBorders[] = {
		B_TRANSLATE("None"), B_TRANSLATE("Between rows"), B_TRANSLATE("All")
	};
	for (int32 i = 0; i < 3; i++) {
		BMessage* message = new BMessage(MSG_TABLE_FORMAT);
		message->AddInt32("borders", i);
		bordersMenu->AddItem(new BMenuItem(kBorders[i], message));
	}
	fBorders = new BMenuField("borders", NULL, bordersMenu);

	fShading = new BColorDots("shading", new BMessage(kMsgShading));
	fShading->SetColors(kShadings, kShadingCount);

	BButton* rowAbove = new BButton("row above", B_TRANSLATE("Insert above"),
		new BMessage(MSG_TABLE_ROW));
	rowAbove->Message()->AddInt32("where", 0);
	BButton* rowBelow = new BButton("row below", B_TRANSLATE("Insert below"),
		new BMessage(MSG_TABLE_ROW));
	rowBelow->Message()->AddInt32("where", 1);
	BButton* columnLeft = new BButton("column left",
		B_TRANSLATE("Insert left"), new BMessage(MSG_TABLE_COLUMN));
	columnLeft->Message()->AddInt32("where", 0);
	BButton* columnRight = new BButton("column right",
		B_TRANSLATE("Insert right"), new BMessage(MSG_TABLE_COLUMN));
	columnRight->Message()->AddInt32("where", 1);
	BButton* merge = new BButton("merge", B_TRANSLATE("Merge cells"),
		new BMessage(MSG_TABLE_MERGE));
	BButton* split = new BButton("split", B_TRANSLATE("Split cell"),
		new BMessage(MSG_TABLE_SPLIT));
	BButton* buttons[] = {
		rowAbove, rowBelow, columnLeft, columnRight, merge, split
	};
	for (int32 i = 0; i < 6; i++)
		buttons[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	// Across, then down: left top ... right bottom.
	BPopUpMenu* alignMenu = new BPopUpMenu("align");
	const char* kAligns[] = {
		B_TRANSLATE("Left, top"), B_TRANSLATE("Center, top"),
		B_TRANSLATE("Right, top"), B_TRANSLATE("Left, middle"),
		B_TRANSLATE("Center, middle"), B_TRANSLATE("Right, middle"),
		B_TRANSLATE("Left, bottom"), B_TRANSLATE("Center, bottom"),
		B_TRANSLATE("Right, bottom")
	};
	for (int32 i = 0; i < 9; i++) {
		BMessage* message = new BMessage(MSG_CELL_ALIGN);
		message->AddInt32("align", i % 3);
		message->AddInt32("vertical", i / 3);
		alignMenu->AddItem(new BMenuItem(kAligns[i], message));
	}
	fCellAlign = new BMenuField("align", NULL, alignMenu);

	BView* wide[] = { fBorders, fHeaderRow, fBanded, fShading, fCellAlign };
	for (size_t i = 0; i < sizeof(wide) / sizeof(wide[0]); i++)
		wide[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BGridLayout* table = BLayoutBuilder::Grid<>()
		.Add(label("size label", B_TRANSLATE("Size")), 0, 0)
		.Add(fRows, 1, 0)
		.Add(fColumns, 2, 0)
		.Add(label("header label", ""), 0, 1)
		.Add(fHeaderRow, 1, 1, 2)
		.Add(fBanded, 1, 2, 2)
		.Add(label("borders label", B_TRANSLATE("Borders")), 0, 3)
		.Add(fBorders, 1, 3, 2)
		.Add(label("shading label", B_TRANSLATE("Shading")), 0, 4)
		.Add(fShading, 1, 4, 2);
	BGridLayout* cells = BLayoutBuilder::Grid<>()
		.Add(rowAbove, 0, 0)
		.Add(rowBelow, 1, 0)
		.Add(columnLeft, 0, 1)
		.Add(columnRight, 1, 1)
		.Add(merge, 0, 2)
		.Add(split, 1, 2);
	BGridLayout* align = BLayoutBuilder::Grid<>()
		.Add(label("align label", B_TRANSLATE("Align")), 0, 0)
		.Add(fCellAlign, 1, 0);
	table->SetColumnWeight(1, 1);
	table->SetColumnWeight(2, 1);
	cells->SetColumnWeight(0, 1);
	cells->SetColumnWeight(1, 1);
	align->SetColumnWeight(1, 1);

	BView* card = new BView("table", 0);
	card->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(card, B_VERTICAL, roundf(12 * scale))
		.Add(panel_box(heading("table heading", B_TRANSLATE("Table")), table))
		.Add(panel_box(heading("cells heading", B_TRANSLATE("Cells")), cells))
		.Add(align)
		.AddGlue();
	return card;
}


BView*
SidePanel::_ImageCard()
{
	using namespace BDocumentKit;
	float scale = be_plain_font->Size() / 12;

	fImageWidth = new BTextControl("width", NULL, "",
		new BMessage(kMsgImageSize));
	fImageHeight = new BTextControl("height", NULL, "",
		new BMessage(kMsgImageSize));
	fImageWidth->SetToolTip(B_TRANSLATE("Width"));
	fImageHeight->SetToolTip(B_TRANSLATE("Height"));
	fKeep = new BCheckBox("keep", B_TRANSLATE("Lock aspect ratio"),
		new BMessage(kMsgKeep));

	// Word's six (round 7).
	BPopUpMenu* wrapMenu = new BPopUpMenu("wrap");
	const char* kWraps[] = {
		B_TRANSLATE("In line with text"), B_TRANSLATE("Square"),
		B_TRANSLATE("Tight"), B_TRANSLATE("Top and bottom"),
		B_TRANSLATE("Behind text"), B_TRANSLATE("In front of text")
	};
	const int32 kWrapValues[] = {
		B_IMAGE_WRAP_INLINE, B_IMAGE_WRAP_SQUARE, B_IMAGE_WRAP_TIGHT,
		B_IMAGE_WRAP_TOP_BOTTOM, B_IMAGE_WRAP_BEHIND, B_IMAGE_WRAP_IN_FRONT
	};
	for (int32 i = 0; i < 6; i++) {
		BMessage* message = new BMessage(MSG_IMAGE_FORMAT);
		message->AddInt32("wrap", kWrapValues[i]);
		wrapMenu->AddItem(new BMenuItem(kWraps[i], message));
	}
	fWrap = new BMenuField("wrap", NULL, wrapMenu);

	BPopUpMenu* sideMenu = new BPopUpMenu("wrap text");
	const char* kSides[] = {
		B_TRANSLATE("Both sides"), B_TRANSLATE("Left only"),
		B_TRANSLATE("Right only"), B_TRANSLATE("Largest only")
	};
	for (int32 i = 0; i < 4; i++) {
		BMessage* message = new BMessage(MSG_IMAGE_FORMAT);
		message->AddInt32("side", i);
		sideMenu->AddItem(new BMenuItem(kSides[i], message));
	}
	fWrapSide = new BMenuField("wrap text", NULL, sideMenu);

	BPopUpMenu* positionMenu = new BPopUpMenu("position");
	BMessage* moves = new BMessage(MSG_IMAGE_FORMAT);
	moves->AddBool("fixed", false);
	positionMenu->AddItem(new BMenuItem(B_TRANSLATE("Move with text"),
		moves));
	BMessage* fixed = new BMessage(MSG_IMAGE_FORMAT);
	fixed->AddBool("fixed", true);
	positionMenu->AddItem(new BMenuItem(B_TRANSLATE("Fix position on page"),
		fixed));
	fPosition = new BMenuField("position", NULL, positionMenu);

	// Relative to: Word's names, Column across and Paragraph down.
	BPopUpMenu* horizontalMenu = new BPopUpMenu("horizontal");
	BPopUpMenu* verticalMenu = new BPopUpMenu("vertical");
	const char* kHorizontal[] = {
		B_TRANSLATE("Column"), B_TRANSLATE("Margin"), B_TRANSLATE("Page")
	};
	const char* kVertical[] = {
		B_TRANSLATE("Paragraph"), B_TRANSLATE("Margin"), B_TRANSLATE("Page")
	};
	for (int32 i = 0; i < 3; i++) {
		BMessage* message = new BMessage(MSG_IMAGE_FORMAT);
		message->AddInt32("horizontal", i);
		horizontalMenu->AddItem(new BMenuItem(kHorizontal[i], message));
		message = new BMessage(MSG_IMAGE_FORMAT);
		message->AddInt32("vertical", i);
		verticalMenu->AddItem(new BMenuItem(kVertical[i], message));
	}
	fHorizontal = new BMenuField("horizontal", NULL, horizontalMenu);
	fVertical = new BMenuField("vertical", NULL, verticalMenu);
	fImageX = new BTextControl("x", NULL, "", new BMessage(kMsgImageOffset));
	fImageY = new BTextControl("y", NULL, "", new BMessage(kMsgImageOffset));
	fImageX->SetToolTip(B_TRANSLATE("Distance from the left"));
	fImageY->SetToolTip(B_TRANSLATE("Distance from the top"));

	fCaption = new BTextControl("caption", NULL, "",
		new BMessage(kMsgCaption));
	fAltText = new BTextControl("alt text", NULL, "",
		new BMessage(kMsgCaption));

	BButton* replace = new BButton("replace",
		B_TRANSLATE("Replace" B_UTF8_ELLIPSIS),
		new BMessage(MSG_IMAGE_REPLACE));
	BButton* reset = new BButton("reset", B_TRANSLATE("Reset"),
		new BMessage(MSG_IMAGE_RESET_SIZE));
	replace->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	reset->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BView* wide[] = { fKeep, fWrap, fWrapSide, fPosition, fHorizontal,
		fVertical, fCaption, fAltText };
	for (size_t i = 0; i < sizeof(wide) / sizeof(wide[0]); i++)
		wide[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BGridLayout* image = BLayoutBuilder::Grid<>()
		.Add(label("size label", B_TRANSLATE("Size")), 0, 0)
		.Add(fImageWidth, 1, 0)
		.Add(fImageHeight, 2, 0)
		.Add(label("keep label", ""), 0, 1)
		.Add(fKeep, 1, 1, 2)
		.Add(label("wrap label", B_TRANSLATE("Wrap")), 0, 2)
		.Add(fWrap, 1, 2, 2)
		.Add(label("wrap text label", B_TRANSLATE("Wrap text")), 0, 3)
		.Add(fWrapSide, 1, 3, 2)
		.Add(label("position label", B_TRANSLATE("Position")), 0, 4)
		.Add(fPosition, 1, 4, 2)
		.Add(label("horizontal label", B_TRANSLATE("Horizontal")), 0, 5)
		.Add(fHorizontal, 1, 5)
		.Add(fImageX, 2, 5)
		.Add(label("vertical label", B_TRANSLATE("Vertical")), 0, 6)
		.Add(fVertical, 1, 6)
		.Add(fImageY, 2, 6);
	BGridLayout* caption = BLayoutBuilder::Grid<>()
		.Add(label("caption label", B_TRANSLATE("Text")), 0, 0)
		.Add(fCaption, 1, 0)
		.Add(label("alt label", B_TRANSLATE("Alt text")), 0, 1)
		.Add(fAltText, 1, 1);
	BGridLayout* buttons = BLayoutBuilder::Grid<>()
		.Add(replace, 0, 0)
		.Add(reset, 1, 0);
	image->SetColumnWeight(1, 1);
	image->SetColumnWeight(2, 1);
	caption->SetColumnWeight(1, 1);
	buttons->SetColumnWeight(0, 1);
	buttons->SetColumnWeight(1, 1);

	BView* card = new BView("image", 0);
	card->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(card, B_VERTICAL, roundf(12 * scale))
		.Add(panel_box(heading("image heading", B_TRANSLATE("Image")), image))
		.Add(panel_box(heading("caption heading", B_TRANSLATE("Caption")),
			caption))
		.Add(buttons)
		.AddGlue();
	return card;
}


//! A pop-up of `count` items that send `what` with int32 `field` = index.
static BMenuField*
choice_field(const char* name, const char* const* labels, int32 count,
	uint32 what, const char* field)
{
	BPopUpMenu* menu = new BPopUpMenu(name);
	for (int32 i = 0; i < count; i++) {
		BMessage* message = new BMessage(what);
		message->AddInt32(field, i);
		menu->AddItem(new BMenuItem(labels[i], message));
	}
	BMenuField* control = new BMenuField(name, NULL, menu);
	control->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	return control;
}


static void
mark_choice(BMenuField* field, int32 index)
{
	BMenuItem* item = field->Menu()->ItemAt(index);
	if (item != NULL && !item->IsMarked())
		item->SetMarked(true);
}


BView*
SidePanel::_ShapeCard()
{
	using namespace BDocumentKit;
	float scale = be_plain_font->Size() / 12;

	fShapeWidth = new BTextControl("width", NULL, "",
		new BMessage(kMsgShapeSize));
	fShapeHeight = new BTextControl("height", NULL, "",
		new BMessage(kMsgShapeSize));
	fShapeWidth->SetToolTip(B_TRANSLATE("Width"));
	fShapeHeight->SetToolTip(B_TRANSLATE("Height"));
	const char* kKinds[] = {
		B_TRANSLATE("Rectangle"), B_TRANSLATE("Ellipse"), B_TRANSLATE("Line"),
		B_TRANSLATE("Arrow"), B_TRANSLATE("Text box")
	};
	fShapeKind = choice_field("kind", kKinds, 5, MSG_SHAPE_FORMAT, "shape");
	// A text box stays one, so its text stays.
	fShapeKind->Menu()->ItemAt(B_SHAPE_TEXT_BOX)->SetEnabled(false);

	BPopUpMenu* lineMenu = new BPopUpMenu("line");
	const char* kLines[] = {
		B_TRANSLATE("No line"), B_TRANSLATE("Thin"), B_TRANSLATE("Medium"),
		B_TRANSLATE("Thick")
	};
	for (int32 i = 0; i < kLineWidthCount; i++) {
		BMessage* message = new BMessage(MSG_SHAPE_FORMAT);
		if (i == 0)
			message->AddColor("line", make_color(0, 0, 0, 0));
		else
			message->AddFloat("line width", kLineWidths[i]);
		lineMenu->AddItem(new BMenuItem(kLines[i], message));
	}
	fLine = new BMenuField("line", NULL, lineMenu);
	fLineColor = new BColorDots("line color", new BMessage(kMsgLineColor));
	fLineColor->SetColors(kLineColors, kLineColorCount);
	fFill = new BColorDots("fill", new BMessage(kMsgFill));
	fFill->SetColors(kFillColors, kFillColorCount);
	fFlip = new BCheckBox("flip", B_TRANSLATE("From bottom to top"),
		new BMessage(kMsgFlip));
	const char* kAligns[] = {
		B_TRANSLATE("Left"), B_TRANSLATE("Center"), B_TRANSLATE("Right")
	};
	fShapeAlign = choice_field("align", kAligns, 3, MSG_SHAPE_FORMAT,
		"align");
	fShapeAlt = new BTextControl("alt text", NULL, "",
		new BMessage(kMsgShapeAlt));

	BView* wide[] = { fLine, fFlip, fShapeAlt };
	for (size_t i = 0; i < sizeof(wide) / sizeof(wide[0]); i++)
		wide[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BGridLayout* shape = BLayoutBuilder::Grid<>()
		.Add(label("kind label", B_TRANSLATE("Type")), 0, 0)
		.Add(fShapeKind, 1, 0, 2)
		.Add(label("size label", B_TRANSLATE("Size")), 0, 1)
		.Add(fShapeWidth, 1, 1)
		.Add(fShapeHeight, 2, 1)
		.Add(label("align label", B_TRANSLATE("Align")), 0, 2)
		.Add(fShapeAlign, 1, 2, 2);
	BGridLayout* look = BLayoutBuilder::Grid<>()
		.Add(label("line label", B_TRANSLATE("Line")), 0, 0)
		.Add(fLine, 1, 0)
		.Add(label("line color label", ""), 0, 1)
		.Add(fLineColor, 1, 1)
		.Add(label("fill label", B_TRANSLATE("Fill")), 0, 2)
		.Add(fFill, 1, 2)
		.Add(label("flip label", ""), 0, 3)
		.Add(fFlip, 1, 3)
		.Add(label("alt label", B_TRANSLATE("Alt text")), 0, 4)
		.Add(fShapeAlt, 1, 4);
	shape->SetColumnWeight(1, 1);
	shape->SetColumnWeight(2, 1);
	look->SetColumnWeight(1, 1);

	BView* card = new BView("shape", 0);
	card->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(card, B_VERTICAL, roundf(12 * scale))
		.Add(panel_box(heading("shape heading", B_TRANSLATE("Shape")), shape))
		.Add(panel_box(heading("look heading", B_TRANSLATE("Look")), look))
		.AddGlue();
	return card;
}


BView*
SidePanel::_ChartCard()
{
	using namespace BDocumentKit;
	float scale = be_plain_font->Size() / 12;

	const char* kKinds[] = {
		B_TRANSLATE("Bars"), B_TRANSLATE("Lines"), B_TRANSLATE("Pie")
	};
	fChartKind = choice_field("kind", kKinds, 3, MSG_CHART_FORMAT, "kind");
	fChartTitle = new BTextControl("title", NULL, "",
		new BMessage(kMsgChartText));
	fChartWidth = new BTextControl("width", NULL, "",
		new BMessage(kMsgChartSize));
	fChartHeight = new BTextControl("height", NULL, "",
		new BMessage(kMsgChartSize));
	fChartWidth->SetToolTip(B_TRANSLATE("Width"));
	fChartHeight->SetToolTip(B_TRANSLATE("Height"));
	fLegend = new BCheckBox("legend", B_TRANSLATE("Legend"),
		new BMessage(kMsgChartCheck));
	fValues = new BCheckBox("values", B_TRANSLATE("Data labels"),
		new BMessage(kMsgChartCheck));
	const char* kAligns[] = {
		B_TRANSLATE("Left"), B_TRANSLATE("Center"), B_TRANSLATE("Right")
	};
	fChartAlign = choice_field("align", kAligns, 3, MSG_CHART_FORMAT,
		"align");
	fChartAlt = new BTextControl("alt text", NULL, "",
		new BMessage(kMsgChartText));
	BButton* data = new BButton("data", B_TRANSLATE("Edit data" B_UTF8_ELLIPSIS),
		new BMessage(MSG_CHART_DATA));
	data->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BView* wide[] = { fChartTitle, fLegend, fValues, fChartAlt };
	for (size_t i = 0; i < sizeof(wide) / sizeof(wide[0]); i++)
		wide[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BGridLayout* chart = BLayoutBuilder::Grid<>()
		.Add(label("kind label", B_TRANSLATE("Type")), 0, 0)
		.Add(fChartKind, 1, 0, 2)
		.Add(label("title label", B_TRANSLATE("Title")), 0, 1)
		.Add(fChartTitle, 1, 1, 2)
		.Add(label("size label", B_TRANSLATE("Size")), 0, 2)
		.Add(fChartWidth, 1, 2)
		.Add(fChartHeight, 2, 2)
		.Add(label("align label", B_TRANSLATE("Align")), 0, 3)
		.Add(fChartAlign, 1, 3, 2)
		.Add(label("show label", B_TRANSLATE("Show")), 0, 4)
		.Add(fLegend, 1, 4, 2)
		.Add(fValues, 1, 5, 2)
		.Add(label("alt label", B_TRANSLATE("Alt text")), 0, 6)
		.Add(fChartAlt, 1, 6, 2);
	chart->SetColumnWeight(1, 1);
	chart->SetColumnWeight(2, 1);

	BView* card = new BView("chart", 0);
	card->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(card, B_VERTICAL, roundf(12 * scale))
		.Add(panel_box(heading("chart heading", B_TRANSLATE("Chart")), chart))
		.Add(data)
		.AddGlue();
	return card;
}


void
SidePanel::UpdateShape(const BDocumentKit::BShapeBlock& shape)
{
	using namespace BDocumentKit;
	const shape_format& format = shape.Format();
	shape_kind kind = shape.ShapeKind();
	set_field_text(fShapeWidth,
		writan_format_length(format.width, fUnits).String());
	set_field_text(fShapeHeight,
		writan_format_length(format.height, fUnits).String());
	mark_choice(fShapeKind, kind);
	fShapeKind->SetEnabled(kind != B_SHAPE_TEXT_BOX);
	mark_choice(fShapeAlign, std::min(format.alignment,
		(int32)B_PARAGRAPH_ALIGN_RIGHT));

	int32 line = 0;
	if (format.line_color.alpha != 0) {
		// The nearest thickness.
		line = 1;
		for (int32 i = 2; i < kLineWidthCount; i++) {
			if (fabsf(kLineWidths[i] - format.line_width)
					< fabsf(kLineWidths[line] - format.line_width))
				line = i;
		}
	}
	mark_choice(fLine, line);
	rgb_color color = format.line_color;
	color.alpha = 255;
	fLineColor->SelectColor(color);
	fLineColor->SetEnabled(format.line_color.alpha != 0);

	bool closed = kind == B_SHAPE_RECTANGLE || kind == B_SHAPE_ELLIPSE
		|| kind == B_SHAPE_TEXT_BOX;
	fFill->SetEnabled(closed);
	if (format.fill_color.alpha == 0)
		fFill->SetValue(0);
	else
		fFill->SelectColor(format.fill_color);
	fFlip->SetEnabled(!closed);
	fFlip->SetValue((format.flags & B_SHAPE_FLIP_LINE) != 0);
	set_field_text(fShapeAlt, shape.AltText());
}


void
SidePanel::UpdateChart(const BDocumentKit::BChartBlock& chart)
{
	using namespace BDocumentKit;
	const chart_format& format = chart.Format();
	mark_choice(fChartKind, format.kind);
	set_field_text(fChartTitle, chart.Title());
	set_field_text(fChartWidth,
		writan_format_length(format.width, fUnits).String());
	set_field_text(fChartHeight,
		writan_format_length(format.height, fUnits).String());
	mark_choice(fChartAlign, std::min(format.alignment,
		(int32)B_PARAGRAPH_ALIGN_RIGHT));
	fLegend->SetValue((format.flags & B_CHART_LEGEND) != 0);
	fValues->SetValue((format.flags & B_CHART_VALUES) != 0);
	set_field_text(fChartAlt, chart.AltText());
}


void
SidePanel::_SetLength(BTextControl* control, float points)
{
	if (control->TextView()->IsFocus())
		return;
	BString text = writan_format_length(points, fUnits);
	if (text != control->Text())
		control->SetText(text);
}


void
SidePanel::Update(const BDocumentKit::character_attributes& character,
	const BDocumentKit::paragraph_attributes& paragraph,
	const BDocumentKit::page_setup& page, int32 units)
{
	fUnits = units;
	fPage = page;

	BMenuItem* item = fFont->Menu()->FindItem(character.family);
	if (item != NULL)
		item->SetMarked(true);
	else {
		BMenuItem* marked = fFont->Menu()->FindMarked();
		if (marked != NULL)
			marked->SetMarked(false);
		// A family R5 does not have keeps its name, as in the toolbar.
		fFont->MenuItem()->SetLabel(character.family);
	}
	BString size = writan_format_point_size(character.size, true);
	BMenuItem* sizeItem = fSize->Menu()->FindItem(size);
	if (sizeItem != NULL)
		sizeItem->SetMarked(true);
	else {
		BMenuItem* marked = fSize->Menu()->FindMarked();
		if (marked != NULL)
			marked->SetMarked(false);
		fSize->MenuItem()->SetLabel(size);
	}
	uint16 style = character.face & (B_BOLD_FACE | B_ITALIC_FACE);
	for (int32 i = 0; i < kStyleCount; i++) {
		if (kStyleFaces[i] == style)
			fStyle->Menu()->ItemAt(i)->SetMarked(true);
	}
	fColor->SelectColor(character.color);

	fAlignment->SetValue(paragraph.alignment);
	fHyphenate->SetValue((paragraph.flags & BDocumentKit::B_DONT_HYPHENATE) == 0
		? B_CONTROL_ON : B_CONTROL_OFF);
	BMenuItem* spacing = NULL;
	for (int32 i = 0; i < kSpacingCount; i++) {
		if (fabsf(kSpacings[i] - paragraph.line_spacing) < 0.01f)
			spacing = fSpacing->Menu()->ItemAt(i);
	}
	if (spacing != NULL)
		spacing->SetMarked(true);
	else {
		// Another spacing from a file: no item is marked, the label says it.
		BMenuItem* marked = fSpacing->Menu()->FindMarked();
		if (marked != NULL)
			marked->SetMarked(false);
		char text[16];
		snprintf(text, sizeof(text), "%g", paragraph.line_spacing);
		fSpacing->MenuItem()->SetLabel(text);
	}
	// Space in points, as in the mockup; the indents in the units.
	fUnits = WRITAN_UNITS_POINTS;
	_SetLength(fSpaceBefore, paragraph.space_before);
	_SetLength(fSpaceAfter, paragraph.space_after);
	fUnits = units;
	_SetLength(fLeftIndent, paragraph.left_indent);
	_SetLength(fRightIndent, paragraph.right_indent);

	float shortSide = std::min(page.width, page.height);
	float longSide = std::max(page.width, page.height);
	int32 paperIndex = kPaperCount;
	for (int32 i = 0; i < kPaperCount; i++) {
		if (fabsf(kPapers[i].width - shortSide) < 1
			&& fabsf(kPapers[i].height - longSide) < 1)
			paperIndex = i;
	}
	BMenuItem* paperItem = fPaper->Menu()->ItemAt(paperIndex);
	if (paperItem != NULL)
		paperItem->SetMarked(true);
	fOrientation->SetValue(page.width > page.height ? 1 : 0);
	_SetLength(fTopMargin, page.top_margin);
	_SetLength(fBottomMargin, page.bottom_margin);
	_SetLength(fLeftMargin, page.left_margin);
	_SetLength(fRightMargin, page.right_margin);
	fHeader->SetValue((page.flags & BDocumentKit::B_PAGE_HEADER) != 0);
	fFooter->SetValue((page.flags & BDocumentKit::B_PAGE_FOOTER) != 0);
	int32 first = page.first_page_number > 0 ? page.first_page_number : 1;
	if (first != fStartAt->Value() && !fStartAt->TextView()->IsFocus())
		fStartAt->SetValue(first);
	_SetLength(fColumnSpacing, page.column_spacing);
	fColumnSpacing->SetEnabled(page.columns > 1);
	int32 columns = std::max<int32>(1, std::min<int32>(4, page.columns));
	BMenuItem* columnsItem = fColumnsField->Menu()->ItemAt(columns - 1);
	if (columnsItem != NULL)
		columnsItem->SetMarked(true);
	else {
		BMenuItem* marked = fColumnsField->Menu()->FindMarked();
		if (marked != NULL)
			marked->SetMarked(false);
		BString text;
		text << columns;
		fColumnsField->MenuItem()->SetLabel(text);
	}
}


void
SidePanel::SetPageNumbers(int32 kind)
{
	BMenuItem* item = fNumbers->Menu()->ItemAt(kind);
	if (item != NULL && !item->IsMarked())
		item->SetMarked(true);
}


void
SidePanel::_SendParagraph(BTextControl* control, uint32 field)
{
	using namespace BDocumentKit;
	// Review 4.3: the space before and after is shown in points, as
	// Word does, and read the same way; it is never below zero.
	bool spacing = field == B_PARAGRAPH_SPACE_BEFORE
		|| field == B_PARAGRAPH_SPACE_AFTER;
	float points;
	if (!writan_parse_length(control->Text(),
			spacing ? (int32)WRITAN_UNITS_POINTS : fUnits, &points))
		return;
	if (spacing && points < 0)
		points = 0;
	BMessage message(MSG_PARAGRAPH);
	const char* name = NULL;
	switch (field) {
		case B_PARAGRAPH_SPACE_BEFORE:
			name = "space_before";
			break;
		case B_PARAGRAPH_SPACE_AFTER:
			name = "space_after";
			break;
		case B_PARAGRAPH_LEFT_INDENT:
			name = "left_indent";
			break;
		case B_PARAGRAPH_RIGHT_INDENT:
			name = "right_indent";
			break;
		case B_PARAGRAPH_FIRST_INDENT:
			name = "first_line_indent";
			break;
		default:
			return;
	}
	message.AddFloat(name, points);
	message.AddInt32("mask", field);
	Window()->PostMessage(&message);
}


void
SidePanel::_SendPage()
{
	BMessage message(MSG_PAGE);
	message.AddFloat("width", fPage.width);
	message.AddFloat("height", fPage.height);
	message.AddInt32("orientation", fPage.orientation);
	message.AddFloat("top_margin", fPage.top_margin);
	message.AddFloat("bottom_margin", fPage.bottom_margin);
	message.AddFloat("left_margin", fPage.left_margin);
	message.AddFloat("right_margin", fPage.right_margin);
	message.AddBool("header", fHeader->Value() != 0);
	message.AddBool("footer", fFooter->Value() != 0);
	message.AddInt32("first number", fPage.first_page_number);
	message.AddInt32("columns", std::max<int32>(1, fPage.columns));
	// Review 4.2: the space between the columns goes with them.
	message.AddFloat("column_spacing", fPage.column_spacing);
	Window()->PostMessage(&message);
}


void
SidePanel::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTab:
			fCards->SetVisibleItem(fTabs->Value() == kObjectTab
				? _ObjectCard() : fTabs->Value());
			break;
		case kMsgEquationForm:
		{
			BMessage form(MSG_EQUATION_FORM);
			form.AddBool("linear", fEquationForm->Value() == 1);
			Window()->PostMessage(&form);
			break;
		}
		case kMsgEquationNormal:
		{
			BMessage normal(MSG_EQUATION_NORMAL);
			normal.AddBool("normal",
				fEquationNormal->Value() == B_CONTROL_ON);
			Window()->PostMessage(&normal);
			break;
		}

		case kMsgShapeSize:
		case kMsgChartSize:
		{
			bool shape = message->what == kMsgShapeSize;
			float width;
			float height;
			if (!writan_parse_length((shape ? fShapeWidth : fChartWidth)
					->Text(), fUnits, &width)
				|| !writan_parse_length((shape ? fShapeHeight : fChartHeight)
					->Text(), fUnits, &height)
				|| width < 4 || height < 4)
				break;
			BMessage forward(shape ? MSG_SHAPE_FORMAT : MSG_CHART_FORMAT);
			forward.AddFloat("width", width);
			forward.AddFloat("height", height);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgLineColor:
		{
			int32 index = fLineColor->Value();
			if (index < 0 || index >= fLineColor->CountColors())
				break;
			BMessage forward(MSG_SHAPE_FORMAT);
			forward.AddColor("line", fLineColor->ColorAt(index));
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgFill:
		{
			int32 index = fFill->Value();
			if (index < 0 || index >= fFill->CountColors())
				break;
			rgb_color color = fFill->ColorAt(index);
			// White is no fill.
			if (index == 0)
				color.alpha = 0;
			BMessage forward(MSG_SHAPE_FORMAT);
			forward.AddColor("fill", color);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgFlip:
		{
			BMessage forward(MSG_SHAPE_FORMAT);
			forward.AddBool("flip", fFlip->Value() != 0);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgShapeAlt:
		{
			BMessage forward(MSG_SHAPE_FORMAT);
			forward.AddString("alt", fShapeAlt->Text());
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgChartCheck:
		{
			BMessage forward(MSG_CHART_FORMAT);
			forward.AddBool("legend", fLegend->Value() != 0);
			forward.AddBool("values", fValues->Value() != 0);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgChartText:
		{
			BMessage forward(MSG_CHART_FORMAT);
			forward.AddString("title", fChartTitle->Text());
			forward.AddString("alt", fChartAlt->Text());
			Window()->PostMessage(&forward);
			break;
		}

		case kMsgTableSize:
		{
			int32 rows = fRows->Value();
			int32 columns = fColumns->Value();
			if (rows == fTableRows && columns == fTableColumns)
				break;
			BMessage forward(MSG_TABLE_FORMAT);
			forward.AddInt32("rows", rows);
			forward.AddInt32("columns", columns);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgTableCheck:
		{
			BMessage forward(MSG_TABLE_FORMAT);
			forward.AddBool("header", fHeaderRow->Value() != 0);
			forward.AddBool("banded", fBanded->Value() != 0);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgShading:
		{
			int32 index = fShading->Value();
			if (index < 0 || index >= fShading->CountColors())
				break;
			BMessage forward(MSG_TABLE_FORMAT);
			rgb_color color = fShading->ColorAt(index);
			// White is no shading.
			if (index == 0)
				color.alpha = 0;
			forward.AddColor("shading", color);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgImageSize:
		{
			float width;
			float height;
			if (!writan_parse_length(fImageWidth->Text(), fUnits, &width)
				|| !writan_parse_length(fImageHeight->Text(), fUnits, &height)
				|| width < 4 || height < 4)
				break;
			BTextControl* source = NULL;
			message->FindPointer("source", (void**)&source);
			if (fKeep->Value() != 0 && fImageRatio > 0) {
				// The other side follows.
				if (source == fImageWidth)
					height = width / fImageRatio;
				else
					width = height * fImageRatio;
			}
			BMessage forward(MSG_IMAGE_FORMAT);
			forward.AddFloat("width", width);
			forward.AddFloat("height", height);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgImageOffset:
		{
			float x;
			float y;
			if (!writan_parse_length(fImageX->Text(), fUnits, &x)
				|| !writan_parse_length(fImageY->Text(), fUnits, &y))
				break;
			BMessage forward(MSG_IMAGE_FORMAT);
			forward.AddFloat("x", x);
			forward.AddFloat("y", y);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgKeep:
		{
			BMessage forward(MSG_IMAGE_FORMAT);
			forward.AddBool("keep", fKeep->Value() != 0);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgCaption:
		{
			BMessage forward(MSG_IMAGE_FORMAT);
			forward.AddString("caption", fCaption->Text());
			forward.AddString("alt", fAltText->Text());
			Window()->PostMessage(&forward);
			break;
		}

		case kMsgParagraphStyle:
		case kMsgCharacterStyle:
		{
			bool paragraph = message->what == kMsgParagraphStyle;
			BListView* list = paragraph ? fParagraphStyles : fCharacterStyles;
			StyleItem* item = static_cast<StyleItem*>(list->ItemAt(
				list->CurrentSelection()));
			if (item == NULL)
				break;
			BMessage forward(paragraph ? MSG_PARAGRAPH_STYLE
				: MSG_CHARACTER_STYLE);
			forward.AddInt32("style", item->ID());
			Window()->PostMessage(&forward);
			break;
		}

		case kMsgFont:
		{
			BMessage forward(MSG_FONT_FAMILY);
			forward.AddString("family", message->GetString("family", ""));
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgSize:
		{
			BMessage forward(MSG_FONT_SIZE);
			forward.AddFloat("size", message->GetFloat("size", 11));
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgStyle:
		{
			int32 face = message->GetInt32("face", 0);
			// One message, so the style is one undo step.
			BMessage bold(MSG_BOLD);
			bold.AddBool("on", (face & B_BOLD_FACE) != 0);
			bold.AddBool("italic", (face & B_ITALIC_FACE) != 0);
			Window()->PostMessage(&bold);
			break;
		}
		case kMsgColor:
		{
			int32 index = fColor->Value();
			if (index < 0 || index >= fColor->CountColors())
				break;
			BMessage forward(MSG_TEXT_COLOR);
			forward.AddColor("color", fColor->ColorAt(index));
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgAlign:
		{
			BMessage forward(MSG_ALIGN);
			forward.AddInt32("align", fAlignment->Value());
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgSpacing:
		{
			BMessage forward(MSG_LINE_SPACING);
			forward.AddFloat("spacing", message->GetFloat("spacing", 1));
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgLength:
		{
			BTextControl* control = NULL;
			if (message->FindPointer("source", (void**)&control) == B_OK)
				_SendParagraph(control, message->GetInt32("field", 0));
			break;
		}

		case kMsgPaper:
		{
			int32 index = message->GetInt32("index", -1);
			if (index < 0 || index >= kPaperCount)
				break;
			bool landscape = fPage.width > fPage.height;
			fPage.width = landscape ? kPapers[index].height
				: kPapers[index].width;
			fPage.height = landscape ? kPapers[index].width
				: kPapers[index].height;
			_SendPage();
			break;
		}
		case kMsgHeaderFooter:
			_SendPage();
			break;
		case kMsgHyphenate:
		{
			// Only words of this paragraph; the document's choice is
			// Tools > Hyphenation.
			BMessage paragraph(MSG_PARAGRAPH);
			paragraph.AddBool("hyphenate",
				fHyphenate->Value() == B_CONTROL_ON);
			Window()->PostMessage(&paragraph);
			break;
		}
		case kMsgColumns:
			fPage.columns = message->GetInt32("columns", 1);
			if (fPage.columns > 1 && fPage.column_spacing <= 0)
				fPage.column_spacing = 36;
					// Word's 1.27 cm
			_SendPage();
			break;
		case kMsgStartAt:
		{
			int32 start = fStartAt->Value();
			int32 current = fPage.first_page_number > 0
				? fPage.first_page_number : 1;
			if (start == current)
				break;
			fPage.first_page_number = start == 1 ? 0 : start;
			_SendPage();
			break;
		}
		case kMsgOrientation:
		{
			bool landscape = fOrientation->Value() == 1;
			if (landscape != (fPage.width > fPage.height)) {
				float width = fPage.width;
				fPage.width = fPage.height;
				fPage.height = width;
			}
			fPage.orientation = landscape ? BDocumentKit::B_PAGE_LANDSCAPE
				: BDocumentKit::B_PAGE_PORTRAIT;
			_SendPage();
			break;
		}
		case kMsgMargin:
		{
			BTextControl* control = NULL;
			float points;
			if (message->FindPointer("source", (void**)&control) != B_OK
				|| !writan_parse_length(control->Text(), fUnits, &points)
				|| points < 0)
				break;
			switch (message->GetInt32("field", 0)) {
				case 0:
					fPage.top_margin = points;
					break;
				case 1:
					fPage.bottom_margin = points;
					break;
				case 2:
					fPage.left_margin = points;
					break;
				case 3:
					fPage.right_margin = points;
					break;
				case 4:
					fPage.column_spacing = points;
					break;
			}
			_SendPage();
			break;
		}

		default:
			ChromeView::MessageReceived(message);
			break;
	}
}


// #pragma mark - Equation (round 8)


/*!	A structure or ready-made equation of the Equation tab, drawn as the
	page draws it, its name beside it.
*/
class EquationItem : public BMenuItem {
public:
	EquationItem(const char* label, const char* linear, int limits,
		BMessage* message)
		:
		BMenuItem(label, message),
		fLinear(linear),
		fLimits(limits),
		fPrepared(false)
	{
	}

	virtual void GetContentSize(float* _width, float* _height)
	{
		_Prepare();
		float scale = be_plain_font->Size() / 12;
		font_height height;
		Menu()->GetFontHeight(&height);
		float text = ceilf(height.ascent + height.descent);
		float gap = roundf(10 * scale);
		float preview = std::max(fMath.width, roundf(24 * scale));
		if (_width != NULL)
			*_width = preview + gap + Menu()->StringWidth(Label());
		if (_height != NULL) {
			*_height = std::max(text, ceilf(fMath.ascent + fMath.descent))
				+ roundf(6 * scale);
		}
	}

	virtual void DrawContent()
	{
		_Prepare();
		BMenu* menu = Menu();
		BPoint at = ContentLocation();
		BRect frame = Frame();
		float scale = be_plain_font->Size() / 12;
		float middle = (frame.top + frame.bottom) / 2;
		float baseline = middle + (fMath.ascent - fMath.descent) / 2;
		menu->PushState();
		DocumentLayout::DrawEquation(menu, fMath, at.x, baseline);
		menu->PopState();
		font_height height;
		menu->GetFontHeight(&height);
		float preview = std::max(fMath.width, roundf(24 * scale));
		menu->MovePenTo(at.x + preview + roundf(10 * scale),
			middle + (height.ascent - height.descent) / 2);
		menu->DrawString(Label());
	}

private:
	void _Prepare()
	{
		if (fPrepared)
			return;
		fPrepared = true;
		using namespace BDocumentKit::EquationTree;
		Arg nodes = ParseLinear(FromUTF8(fLinear));
		if (fLimits != kLimitDefault)
			SetLimits(nodes, fLimits);
		rgb_color color = ui_color(B_MENU_ITEM_TEXT_COLOR);
		font_family family;
		font_style style;
		be_plain_font->GetFamilyAndStyle(&family, &style);
		fMath = LayoutEquation(nodes, DocumentLayout::Fonts(), family,
			roundf(be_plain_font->Size() * 1.15f),
			((uint32)color.red << 16) | ((uint32)color.green << 8)
				| color.blue,
			false, "");
	}

	const char*	fLinear;
	int			fLimits;
	bool		fPrepared;
	MathLayout	fMath;
};


static BMenuItem*
section_heading(const char* text)
{
	BMenuItem* item = new BMenuItem(text, NULL);
	item->SetEnabled(false);
	return item;
}


BView*
SidePanel::_EquationCard()
{
	float scale = be_plain_font->Size() / 12;

	// Ready-made equations.
	BPopUpMenu* builtIns = new BPopUpMenu(B_TRANSLATE("Built-In"), false,
		false);
	for (const EquationBuiltIn* item = EquationBuiltIns(); item->id != NULL;
			item++) {
		BMessage* message = new BMessage(MSG_INSERT_EQUATION);
		message->AddString("linear", item->linear);
		builtIns->AddItem(new EquationItem(EquationText(item->label),
			item->linear, BDocumentKit::EquationTree::kLimitDefault,
			message));
	}
	BMenuField* builtInField = new BMenuField("built-in", NULL, builtIns);
	builtInField->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fEquationMenus[0] = builtIns;
	fEquationMenuCount = 1;

	fEquationForm = new BSegmentedControl("form",
		new BMessage(kMsgEquationForm));
	fEquationForm->AddSegment(B_TRANSLATE("Professional"));
	fEquationForm->AddSegment(B_TRANSLATE("Linear"));
	fEquationForm->SetEqualWidths(true);
	fEquationForm->SetAccentChosen(true);
	fEquationNormal = new BCheckBox("normal text", B_TRANSLATE("Normal text"),
		new BMessage(kMsgEquationNormal));
	fEquationSymbol = new BButton("symbol",
		B_TRANSLATE("Symbol" B_UTF8_ELLIPSIS), new BMessage(MSG_INSERT_SYMBOL));
	fEquationSymbol->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED,
		B_SIZE_UNSET));

	BGridLayout* tools = BLayoutBuilder::Grid<>()
		.Add(label("insert label", B_TRANSLATE("Insert")), 0, 0)
		.Add(builtInField, 1, 0)
		.Add(label("form label", B_TRANSLATE("Form")), 0, 1)
		.Add(fEquationForm, 1, 1)
		.Add(fEquationNormal, 1, 2)
		.Add(fEquationSymbol, 1, 3);
	tools->SetColumnWeight(1, 1);

	// The structure galleries, two in a row, their sections under a
	// heading each.
	BGridLayout* structures = BLayoutBuilder::Grid<>();
	int32 index = 0;
	for (const EquationGallery* gallery = EquationStructures();
			gallery->id != NULL; gallery++, index++) {
		BPopUpMenu* menu = new BPopUpMenu(EquationText(gallery->label), false,
			false);
		for (const EquationSection* section = gallery->sections;
				section->label != NULL; section++) {
			if (section != gallery->sections)
				menu->AddSeparatorItem();
			menu->AddItem(section_heading(EquationText(section->label)));
			for (const EquationTemplate* item = section->templates;
					item->id != NULL; item++) {
				BMessage* message = new BMessage(MSG_EQUATION_STRUCTURE);
				message->AddString("id", item->id);
				menu->AddItem(new EquationItem(EquationText(item->label),
					item->linear, item->limits, message));
			}
		}
		BMenuField* field = new BMenuField(gallery->id, NULL, menu);
		field->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
		structures->AddView(field, index % 2, index / 2);
		if (fEquationMenuCount < 16)
			fEquationMenus[fEquationMenuCount++] = menu;
	}
	structures->SetColumnWeight(0, 1);
	structures->SetColumnWeight(1, 1);

	BView* card = new BView("equation", 0);
	card->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(card, B_VERTICAL, roundf(12 * scale))
		.Add(panel_box(heading("equation heading", B_TRANSLATE("Equation")),
			tools))
		.Add(panel_box(heading("structures heading",
			B_TRANSLATE("Structures")), structures))
		.AddGlue();
	return card;
}


void
SidePanel::UpdateEquation(bool linear, bool normal)
{
	if (fEquationForm->Value() != (linear ? 1 : 0))
		fEquationForm->SetValue(linear ? 1 : 0);
	int32 value = normal ? B_CONTROL_ON : B_CONTROL_OFF;
	if (fEquationNormal->Value() != value)
		fEquationNormal->SetValue(value);
	fEquationNormal->SetEnabled(!linear);
}


}	// namespace Writan
