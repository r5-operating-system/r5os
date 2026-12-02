/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SidePanel.h"

#include <Box.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <CheckBox.h>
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
const rgb_color kTextColors[] = {
	{ 0, 0, 0, 255 }, { 89, 89, 89, 255 }, { 192, 0, 0, 255 },
	{ 230, 115, 0, 255 }, { 0, 128, 64, 255 }, { 0, 84, 166, 255 },
	{ 112, 48, 160, 255 }
};
const char* kTextColorNames[] = {
	B_TRANSLATE_MARK("Black"), B_TRANSLATE_MARK("Gray"),
	B_TRANSLATE_MARK("Red"), B_TRANSLATE_MARK("Orange"),
	B_TRANSLATE_MARK("Green"), B_TRANSLATE_MARK("Blue"),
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
	kMsgBold		= 'spbd',
	kMsgItalic		= 'spit',
	kMsgUnderline	= 'spul',
	kMsgStrikeout	= 'spst',
	kMsgColor		= 'spcl',
	kMsgHighlight	= 'sphl',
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


// A form label: right-aligned before its field (docs/STYLE.md).
static BStringView*
label(const char* name, const char* text)
{
	BStringView* view = new BStringView(name, text);
	view->SetAlignment(B_ALIGN_RIGHT);
	return view;
}


static BTextControl*
length_control(const char* name, uint32 field)
{
	BMessage* message = new BMessage(kMsgLength);
	message->AddInt32("field", field);
	BTextControl* control = new BTextControl(name, NULL, "", message);
	control->SetAlignment(B_ALIGN_RIGHT, B_ALIGN_RIGHT);
	control->SetExplicitMaxSize(BSize(be_plain_font->Size() * 7,
		B_SIZE_UNSET));
	return control;
}


SidePanel::SidePanel()
	:
	ChromeView("side panel", B_VERTICAL, B_USE_DEFAULT_SPACING, kEdgeLeft),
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

	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_DEFAULT_SPACING)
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
	fSize = new BTextControl("size", NULL, "", new BMessage(kMsgSize));
	fSize->SetExplicitMaxSize(BSize(be_plain_font->Size() * 5,
		B_SIZE_UNSET));
	fBold = new BCheckBox("bold", B_TRANSLATE("Bold"),
		new BMessage(kMsgBold));
	fItalic = new BCheckBox("italic", B_TRANSLATE("Italic"),
		new BMessage(kMsgItalic));
	fUnderline = new BCheckBox("underline", B_TRANSLATE("Underline"),
		new BMessage(kMsgUnderline));
	fStrikeout = new BCheckBox("strikeout", B_TRANSLATE("Strikeout"),
		new BMessage(kMsgStrikeout));
	fColor = new BColorDots("color", new BMessage(kMsgColor));
	fColor->SetColors(kTextColors, kTextColorCount);
	fHighlight = new BColorDots("highlight", new BMessage(kMsgHighlight));
	fHighlight->SetColors(kHighlightColors, kHighlightColorCount);

	fAlignment = new BSegmentedControl("alignment", new BMessage(kMsgAlign));
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_LEFT);
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_CENTER);
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_RIGHT);
	fAlignment->AddSegment(NULL, R5_GLYPH_ALIGN_JUSTIFY);
	fAlignment->SetEqualWidths(true);

	BPopUpMenu* spacingMenu = new BPopUpMenu("spacing");
	for (int32 i = 0; i < kSpacingCount; i++) {
		char label[16];
		snprintf(label, sizeof(label), "%g", kSpacings[i]);
		BMessage* message = new BMessage(kMsgSpacing);
		message->AddFloat("spacing", kSpacings[i]);
		spacingMenu->AddItem(new BMenuItem(label, message));
	}
	fSpacing = new BMenuField("spacing", NULL, spacingMenu);

	using namespace BDocumentKit;
	fSpaceBefore = length_control("space before", B_PARAGRAPH_SPACE_BEFORE);
	fSpaceAfter = length_control("space after", B_PARAGRAPH_SPACE_AFTER);
	fLeftIndent = length_control("left indent", B_PARAGRAPH_LEFT_INDENT);
	fRightIndent = length_control("right indent", B_PARAGRAPH_RIGHT_INDENT);
	fFirstIndent = length_control("first indent", B_PARAGRAPH_FIRST_INDENT);

	BBox* character = new BBox("character");
	character->SetLabel(B_TRANSLATE("Character"));
	BBox* paragraph = new BBox("paragraph");
	paragraph->SetLabel(B_TRANSLATE("Paragraph"));

	BLayoutBuilder::Grid<>(character, B_USE_SMALL_SPACING,
			B_USE_SMALL_SPACING)
		.SetInsets(B_USE_SMALL_SPACING, B_USE_BIG_SPACING,
			B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
		.AddMenuField(fFont, 0, 0, B_ALIGN_RIGHT)
		.Add(label("size label", B_TRANSLATE("Size:")), 0, 1)
		.Add(fSize, 1, 1)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING, 1, 2)
			.Add(fBold)
			.Add(fItalic)
			.End()
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING, 1, 3)
			.Add(fUnderline)
			.Add(fStrikeout)
			.End()
		.Add(label("color label", B_TRANSLATE("Color:")), 0, 4)
		.Add(fColor, 1, 4)
		.Add(label("highlight label", B_TRANSLATE("Highlight:")),
			0, 5)
		.Add(fHighlight, 1, 5);
	fFont->SetLabel(B_TRANSLATE("Font:"));

	BLayoutBuilder::Grid<>(paragraph, B_USE_SMALL_SPACING,
			B_USE_SMALL_SPACING)
		.SetInsets(B_USE_SMALL_SPACING, B_USE_BIG_SPACING,
			B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
		.Add(label("align label", B_TRANSLATE("Alignment:")), 0, 0)
		.Add(fAlignment, 1, 0)
		.AddMenuField(fSpacing, 0, 1, B_ALIGN_RIGHT)
		.Add(label("before label", B_TRANSLATE("Space before:")),
			0, 2)
		.Add(fSpaceBefore, 1, 2)
		.Add(label("after label", B_TRANSLATE("Space after:")),
			0, 3)
		.Add(fSpaceAfter, 1, 3)
		.Add(label("left label", B_TRANSLATE("Left indent:")),
			0, 4)
		.Add(fLeftIndent, 1, 4)
		.Add(label("right label", B_TRANSLATE("Right indent:")),
			0, 5)
		.Add(fRightIndent, 1, 5)
		.Add(label("first label", B_TRANSLATE("First line:")),
			0, 6)
		.Add(fFirstIndent, 1, 6);
	fSpacing->SetLabel(B_TRANSLATE("Line spacing:"));

	BView* card = new BView("text", 0);
	card->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(card, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.Add(character)
		.Add(paragraph)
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
	fPaper = new BMenuField("paper", B_TRANSLATE("Size:"), paperMenu);

	fOrientation = new BSegmentedControl("orientation",
		new BMessage(kMsgOrientation));
	fOrientation->AddSegment(B_TRANSLATE("Portrait"));
	fOrientation->AddSegment(B_TRANSLATE("Landscape"));
	fOrientation->SetEqualWidths(true);

	fTopMargin = length_control("top", 0);
	fBottomMargin = length_control("bottom", 1);
	fLeftMargin = length_control("left", 2);
	fRightMargin = length_control("right", 3);
	BTextControl* margins[] = {
		fTopMargin, fBottomMargin, fLeftMargin, fRightMargin
	};
	for (int32 i = 0; i < 4; i++)
		margins[i]->Message()->what = kMsgMargin;

	BBox* paperBox = new BBox("paper box");
	paperBox->SetLabel(B_TRANSLATE("Paper"));
	BLayoutBuilder::Grid<>(paperBox, B_USE_SMALL_SPACING,
			B_USE_SMALL_SPACING)
		.SetInsets(B_USE_SMALL_SPACING, B_USE_BIG_SPACING,
			B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
		.AddMenuField(fPaper, 0, 0, B_ALIGN_RIGHT)
		.Add(label("orientation label", B_TRANSLATE("Orientation:")), 0, 1)
		.Add(fOrientation, 1, 1);

	BBox* marginBox = new BBox("margin box");
	marginBox->SetLabel(B_TRANSLATE("Margins"));
	BLayoutBuilder::Grid<>(marginBox, B_USE_SMALL_SPACING,
			B_USE_SMALL_SPACING)
		.SetInsets(B_USE_SMALL_SPACING, B_USE_BIG_SPACING,
			B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
		.Add(label("top label", B_TRANSLATE("Top:")), 0, 0)
		.Add(fTopMargin, 1, 0)
		.Add(label("bottom label", B_TRANSLATE("Bottom:")), 0, 1)
		.Add(fBottomMargin, 1, 1)
		.Add(label("left label", B_TRANSLATE("Left:")), 0, 2)
		.Add(fLeftMargin, 1, 2)
		.Add(label("right label", B_TRANSLATE("Right:")), 0, 3)
		.Add(fRightMargin, 1, 3);

	BView* card = new BView("page", 0);
	card->SetViewColor(B_TRANSPARENT_COLOR);
	BLayoutBuilder::Group<>(card, B_VERTICAL, B_USE_DEFAULT_SPACING)
		.Add(paperBox)
		.Add(marginBox)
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
	fSize->SetTarget(this);
	fBold->SetTarget(this);
	fItalic->SetTarget(this);
	fUnderline->SetTarget(this);
	fStrikeout->SetTarget(this);
	fColor->SetTarget(this);
	fHighlight->SetTarget(this);
	fAlignment->SetTarget(this);
	fSpacing->Menu()->SetTargetForItems(this);
	BTextControl* lengths[] = {
		fSpaceBefore, fSpaceAfter, fLeftIndent, fRightIndent, fFirstIndent,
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
	}
	if (!fSize->TextView()->IsFocus()) {
		char size[16];
		snprintf(size, sizeof(size), "%g", character.size);
		if (strcmp(size, fSize->Text()) != 0)
			fSize->SetText(size);
	}
	fBold->SetValue((character.face & B_BOLD_FACE) != 0);
	fItalic->SetValue((character.face & B_ITALIC_FACE) != 0);
	fUnderline->SetValue((character.face & B_UNDERSCORE_FACE) != 0);
	fStrikeout->SetValue((character.face & B_STRIKEOUT_FACE) != 0);
	fColor->SelectColor(character.color);
	if (character.highlight.alpha == 0)
		fHighlight->SetValue(0);
	else
		fHighlight->SelectColor(character.highlight);

	fAlignment->SetValue(paragraph.alignment);
	BMenuItem* spacing = NULL;
	for (int32 i = 0; i < kSpacingCount; i++) {
		if (fabsf(kSpacings[i] - paragraph.line_spacing) < 0.01f)
			spacing = fSpacing->Menu()->ItemAt(i);
	}
	if (spacing != NULL)
		spacing->SetMarked(true);
	_SetLength(fSpaceBefore, paragraph.space_before);
	_SetLength(fSpaceAfter, paragraph.space_after);
	_SetLength(fLeftIndent, paragraph.left_indent);
	_SetLength(fRightIndent, paragraph.right_indent);
	_SetLength(fFirstIndent, paragraph.first_line_indent);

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
			float size = atof(fSize->Text());
			if (size >= 1 && size <= 999) {
				BMessage forward(MSG_FONT_SIZE);
				forward.AddFloat("size", size);
				Window()->PostMessage(&forward);
			}
			break;
		}
		case kMsgBold:
		case kMsgItalic:
		case kMsgUnderline:
		case kMsgStrikeout:
		{
			uint32 what = message->what == kMsgBold ? MSG_BOLD
				: message->what == kMsgItalic ? MSG_ITALIC
				: message->what == kMsgUnderline ? MSG_UNDERLINE
				: MSG_STRIKEOUT;
			BMessage forward(what);
			forward.AddBool("on", message->GetInt32("be:value", 0) != 0);
			Window()->PostMessage(&forward);
			break;
		}
		case kMsgColor:
		case kMsgHighlight:
		{
			BColorDots* dots = message->what == kMsgColor ? fColor
				: fHighlight;
			int32 index = dots->Value();
			if (index < 0 || index >= dots->CountColors())
				break;
			BMessage forward(message->what == kMsgColor
				? MSG_TEXT_COLOR : MSG_HIGHLIGHT);
			forward.AddColor("color", dots->ColorAt(index));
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
