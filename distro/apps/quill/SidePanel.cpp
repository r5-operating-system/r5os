/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SidePanel.h"

#include <CardLayout.h>
#include <CheckBox.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>

#include <ColorDots.h>
#include <R5Icons.h>
#include <SegmentedControl.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "Preferences.h"
#include "QuillDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SidePanel"


using BAppearanceKit::BColorDots;
using BAppearanceKit::BSegmentedControl;


namespace Quill {


const float kFontSizes[] = {
	8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28, 32, 36, 48, 72
};
const int32 kFontSizeCount = sizeof(kFontSizes) / sizeof(kFontSizes[0]);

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
	kMsgMargin		= 'spmg'
};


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
static BStringView*
label(const char* name, const char* text)
{
	BStringView* view = new BStringView(name, text);
	view->SetAlignment(B_ALIGN_RIGHT);
	// The label column of the mockup: 62 wide at font size 12.
	float width = roundf(62 * be_plain_font->Size() / 12);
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
	fUnits(QUILL_UNITS_CENTIMETERS)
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
	// Styles, and Table or Image, come with the next version.
	fTabs->SetSegmentEnabled(kStylesTab, false);
	fTabs->SetSegmentEnabled(kObjectTab, false);
	fTabs->SetValue(kTextTab);

	BView* cards = new BView("cards", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	cards->SetViewColor(B_TRANSPARENT_COLOR);
	fCards->AddView(new BView("styles", 0));
	fCards->AddView(_TextCard());
	fCards->AddView(_PageCard());
	fCards->AddView(new BView("object", 0));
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

	BPopUpMenu* sizeMenu = new BPopUpMenu("11 pt");
	for (int32 i = 0; i < kFontSizeCount; i++) {
		char text[16];
		snprintf(text, sizeof(text), "%g pt", kFontSizes[i]);
		BMessage* message = new BMessage(kMsgSize);
		message->AddFloat("size", kFontSizes[i]);
		sizeMenu->AddItem(new BMenuItem(text, message));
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

	// Lists come with the next version.
	BMenuField* list = new BMenuField("list", NULL,
		new BPopUpMenu(B_TRANSLATE("None")));
	list->SetEnabled(false);

	using namespace BDocumentKit;
	fSpaceBefore = length_control("space before", B_PARAGRAPH_SPACE_BEFORE);
	fSpaceAfter = length_control("space after", B_PARAGRAPH_SPACE_AFTER);
	fLeftIndent = length_control("left indent", B_PARAGRAPH_LEFT_INDENT);
	fRightIndent = length_control("right indent", B_PARAGRAPH_RIGHT_INDENT);
	fSpaceBefore->SetToolTip(B_TRANSLATE("Space before"));
	fSpaceAfter->SetToolTip(B_TRANSLATE("Space after"));
	fLeftIndent->SetToolTip(B_TRANSLATE("Left indent"));
	fRightIndent->SetToolTip(B_TRANSLATE("Right indent"));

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
		.Add(label("lines label", B_TRANSLATE("Lines")), 0, 1)
		.Add(fSpacing, 1, 1, 2)
		.Add(label("space label", B_TRANSLATE("Space")), 0, 2)
		.Add(fSpaceBefore, 1, 2)
		.Add(fSpaceAfter, 2, 2)
		.Add(label("indent label", B_TRANSLATE("Indent")), 0, 3)
		.Add(fLeftIndent, 1, 3)
		.Add(fRightIndent, 2, 3)
		.Add(label("list label", B_TRANSLATE("List")), 0, 4)
		.Add(list, 1, 4, 2);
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

	// Headers and footers come with the next version.
	BCheckBox* header = new BCheckBox("header", B_TRANSLATE("Header"), NULL);
	BCheckBox* footer = new BCheckBox("footer", B_TRANSLATE("Footer"), NULL);
	BMenuField* numbers = new BMenuField("numbers", NULL,
		new BPopUpMenu(B_TRANSLATE("Page 1 of 1")));
	BTextControl* startAt = new BTextControl("start at", NULL, "1", NULL);
	header->SetEnabled(false);
	footer->SetEnabled(false);
	numbers->SetEnabled(false);
	startAt->SetEnabled(false);

	fPaper->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	// An item over two columns limits both with its own maximum.
	BView* wide[] = { numbers, startAt, header, footer };
	for (size_t i = 0; i < sizeof(wide) / sizeof(wide[0]); i++)
		wide[i]->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));

	BGridLayout* page = BLayoutBuilder::Grid<>()
		.Add(label("paper label", B_TRANSLATE("Size")), 0, 0)
		.Add(fPaper, 1, 0, 2)
		.Add(label("turn label", B_TRANSLATE("Turn")), 0, 1)
		.Add(fOrientation, 1, 1, 2);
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
	BTextControl* lengths[] = {
		fSpaceBefore, fSpaceAfter, fLeftIndent, fRightIndent,
		fTopMargin, fBottomMargin, fLeftMargin, fRightMargin
	};
	for (size_t i = 0; i < sizeof(lengths) / sizeof(lengths[0]); i++)
		lengths[i]->SetTarget(this);
	fPaper->Menu()->SetTargetForItems(this);
	fOrientation->SetTarget(this);
}


void
SidePanel::ShowTab(int32 tab)
{
	if (tab != kTextTab && tab != kPageTab)
		return;
	fTabs->SetValue(tab);
	fCards->SetVisibleItem(tab);
}


void
SidePanel::_SetLength(BTextControl* control, float points)
{
	if (control->TextView()->IsFocus())
		return;
	BString text = quill_format_length(points, fUnits);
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
	char size[16];
	snprintf(size, sizeof(size), "%g pt", character.size);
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
	fUnits = QUILL_UNITS_POINTS;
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
}


void
SidePanel::_SendParagraph(BTextControl* control, uint32 field)
{
	using namespace BDocumentKit;
	float points;
	if (!quill_parse_length(control->Text(), fUnits, &points))
		return;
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
	Window()->PostMessage(&message);
}


void
SidePanel::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTab:
			fCards->SetVisibleItem(fTabs->Value());
			break;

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
				|| !quill_parse_length(control->Text(), fUnits, &points)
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
			}
			_SendPage();
			break;
		}

		default:
			ChromeView::MessageReceived(message);
			break;
	}
}


}	// namespace Quill
