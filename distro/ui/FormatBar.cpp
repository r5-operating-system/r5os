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
#include "FormatBar.h"

#include <Button.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <Font.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <Messenger.h>
#include <PopUpMenu.h>
#include <String.h>
#include <TextControl.h>
#include <Window.h>

#include <R5Icons.h>

#include "ChromeView.h"
#include "RichTextView.h"
#include "SegmentedControl.h"
#include "ToolButton.h"

#include <math.h>
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "libr5ui: Format bar"


namespace BAppearanceKit {


enum {
	kMsgUndo		= 'fbUn',
	kMsgRedo		= 'fbRe',
	kMsgFamily		= 'fbFa',
	kMsgSize		= 'fbSi',
	kMsgBold		= 'fbBo',
	kMsgItalic		= 'fbIt',
	kMsgUnderline	= 'fbUl',
	kMsgColorMenu	= 'fbCm',
	kMsgHighMenu	= 'fbHm',
	kMsgColor		= 'fbCo',
	kMsgHighlight	= 'fbHi',
	kMsgAlign		= 'fbAl',
	kMsgBullets		= 'fbBu',
	kMsgNumbers		= 'fbNu',
	kMsgImage		= 'fbIb',
	kMsgLink		= 'fbLi',
	kMsgLinkChosen	= 'fbLc'
};


// Writan's colours (its side panel), so a mail and a document look alike.
static const rgb_color kTextColors[] = {
	{ 27, 27, 27, 255 }, { 194, 65, 12, 255 }, { 15, 61, 102, 255 },
	{ 21, 128, 61, 255 }, { 124, 58, 237, 255 }
};
static const char* kTextColorNames[] = {
	B_TRANSLATE_MARK("Black"), B_TRANSLATE_MARK("Rust"),
	B_TRANSLATE_MARK("Navy"), B_TRANSLATE_MARK("Green"),
	B_TRANSLATE_MARK("Purple")
};
static const int32 kTextColorCount
	= sizeof(kTextColors) / sizeof(kTextColors[0]);

static const rgb_color kHighlightColors[] = {
	{ 255, 255, 255, 0 }, { 255, 240, 0, 255 }, { 140, 230, 120, 255 },
	{ 120, 220, 240, 255 }, { 255, 170, 210, 255 }, { 255, 190, 110, 255 }
};
static const char* kHighlightColorNames[] = {
	B_TRANSLATE_MARK("None"), B_TRANSLATE_MARK("Yellow"),
	B_TRANSLATE_MARK("Green"), B_TRANSLATE_MARK("Blue"),
	B_TRANSLATE_MARK("Pink"), B_TRANSLATE_MARK("Orange")
};
static const int32 kHighlightColorCount
	= sizeof(kHighlightColors) / sizeof(kHighlightColors[0]);

static const float kSizes[] = { 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 28,
	36, 48 };
static const int32 kSizeCount = sizeof(kSizes) / sizeof(kSizes[0]);

static const alignment kAlignments[] = { B_ALIGN_LEFT, B_ALIGN_CENTER,
	B_ALIGN_RIGHT };
static const int32 kAlignmentCount
	= sizeof(kAlignments) / sizeof(kAlignments[0]);


static float
scaled(float value)
{
	return roundf(value * be_plain_font->Size() / 12);
}


// #pragma mark - LinkWindow


namespace {

/*!	Asks for the address of a link: a modal window over the program's
	window, with Remove link when the text already is a link.
*/
class LinkWindow : public BWindow {
public:
	LinkWindow(BWindow* parent, const char* url, bool removable,
		BMessenger target)
		:
		BWindow(BRect(0, 0, 0, 0), B_TRANSLATE("Link"),
			B_MODAL_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL,
			B_NOT_RESIZABLE | B_NOT_ZOOMABLE | B_NOT_MINIMIZABLE
				| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
		fTarget(target)
	{
		fAddress = new BTextControl("address", B_TRANSLATE("Address"), url,
			NULL);
		fAddress->TextView()->SetExplicitMinSize(
			BSize(scaled(300), B_SIZE_UNSET));
		BButton* remove = new BButton("remove", B_TRANSLATE("Remove link"),
			new BMessage(kMsgRemove));
		remove->SetEnabled(removable);
		BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
			new BMessage(B_QUIT_REQUESTED));
		BButton* ok = new BButton("ok", B_TRANSLATE("OK"),
			new BMessage(kMsgOK));

		BLayoutBuilder::Group<>(this, B_VERTICAL)
			.SetInsets(B_USE_WINDOW_SPACING)
			.Add(fAddress)
			.AddGroup(B_HORIZONTAL)
				.Add(remove)
				.AddGlue()
				.Add(cancel)
				.Add(ok)
			.End();
		SetDefaultButton(ok);
		fAddress->MakeFocus(true);
		AddToSubset(parent);
		CenterIn(parent->Frame());
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgOK:
			case kMsgRemove:
			{
				BMessage chosen(kMsgLinkChosen);
				chosen.AddString("url", message->what == kMsgOK
					? fAddress->Text() : "");
				fTarget.SendMessage(&chosen);
				Quit();
				break;
			}
			default:
				BWindow::MessageReceived(message);
				break;
		}
	}

private:
	enum {
		kMsgOK		= 'lwOk',
		kMsgRemove	= 'lwRm'
	};

	BTextControl*	fAddress;
	BMessenger		fTarget;
};

}	// namespace


// #pragma mark - BFormatBar


struct BFormatBar::Data {
	BRichTextView*		target;
	bool				watching;
	uint32				disabled;		// bits by format_bar_item

	BToolButton*		undo;
	BToolButton*		redo;
	BMenuField*			font;
	BMenuField*			size;
	BToolButton*		bold;
	BToolButton*		italic;
	BToolButton*		underline;
	BToolButton*		color;
	BToolButton*		highlight;
	BSegmentedControl*	alignment;
	BToolButton*		bullets;
	BToolButton*		numbers;
	BToolButton*		image;
	BToolButton*		link;

	Data()
		:
		target(NULL),
		watching(false),
		disabled(1 << B_FORMAT_IMAGE)
	{
	}
};


static BToolButton*
glyph_button(const char* name, r5_glyph glyph, uint32 what, const char* tip)
{
	BToolButton* button = new BToolButton(name, (int32)glyph,
		new BMessage(what));
	button->SetToolTip(tip);
	return button;
}


static BToolButton*
letter_button(const char* name, const char* letter, uint16 face,
	uint32 what, const char* tip)
{
	// The letters in their own face (B bold, I italic, U underlined), a
	// serif at 15 at font size 12, as in Writan's toolbar.
	BToolButton* button = new BToolButton(name, letter, new BMessage(what));
	BFont font(be_plain_font);
	if (font.SetFamilyAndFace("Noto Serif", face) != B_OK)
		font.SetFace(face);
	font.SetSize(scaled(15));
	button->SetFont(&font);
	button->SetToolTip(tip);
	return button;
}


static BToolSeparator*
separator()
{
	BToolSeparator* separator = new BToolSeparator();
	separator->SetExplicitSize(BSize(scaled(8),
		scaled(20) + 2 * scaled(3) - 1));
	return separator;
}


BFormatBar::BFormatBar(const char* name, BRichTextView* target)
	:
	BGroupView(name, B_HORIZONTAL, scaled(2)),
	fData(new Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	fData->target = target;
	_Build();
}


BFormatBar::~BFormatBar()
{
	delete fData;
}


void
BFormatBar::_Build()
{
	Data& d = *fData;
	d.undo = glyph_button("undo", R5_GLYPH_UNDO, kMsgUndo,
		B_TRANSLATE("Undo"));
	d.redo = glyph_button("redo", R5_GLYPH_REDO, kMsgRedo,
		B_TRANSLATE("Redo"));

	BPopUpMenu* fontMenu = new BPopUpMenu(B_TRANSLATE("Font"));
	int32 count = count_font_families();
	for (int32 i = 0; i < count; i++) {
		font_family family;
		uint32 flags;
		if (get_font_family(i, &family, &flags) != B_OK)
			continue;
		BMessage* message = new BMessage(kMsgFamily);
		message->AddString("family", family);
		fontMenu->AddItem(new BMenuItem(family, message));
	}
	d.font = new BMenuField("font", NULL, fontMenu);

	BPopUpMenu* sizeMenu = new BPopUpMenu("12");
	for (int32 i = 0; i < kSizeCount; i++) {
		BString label;
		label << (int32)kSizes[i];
		BMessage* message = new BMessage(kMsgSize);
		message->AddFloat("size", kSizes[i]);
		sizeMenu->AddItem(new BMenuItem(label.String(), message));
	}
	d.size = new BMenuField("size", NULL, sizeMenu);

	// The widths of Writan's toolbar at font size 12: font 150, size 58.
	d.font->SetExplicitMinSize(BSize(scaled(150), B_SIZE_UNSET));
	d.font->SetExplicitMaxSize(BSize(scaled(150), B_SIZE_UNSET));
	d.size->SetExplicitMinSize(BSize(scaled(58), B_SIZE_UNSET));
	d.size->SetExplicitMaxSize(BSize(scaled(58), B_SIZE_UNSET));

	d.bold = letter_button("bold", "B", B_BOLD_FACE, kMsgBold,
		B_TRANSLATE("Bold"));
	d.italic = letter_button("italic", "I", B_ITALIC_FACE, kMsgItalic,
		B_TRANSLATE("Italic"));
	d.underline = letter_button("underline", "U", B_UNDERSCORE_FACE,
		kMsgUnderline, B_TRANSLATE("Underline"));
	d.color = letter_button("color", "A", B_REGULAR_FACE, kMsgColorMenu,
		B_TRANSLATE("Text color"));
	d.color->SetColorBar(kTextColors[0]);
	d.highlight = glyph_button("highlight", R5_GLYPH_HIGHLIGHT, kMsgHighMenu,
		B_TRANSLATE("Highlight"));
	d.highlight->SetColorBar(kHighlightColors[0]);

	d.alignment = new BSegmentedControl("alignment",
		new BMessage(kMsgAlign));
	d.alignment->AddSegment(NULL, R5_GLYPH_ALIGN_LEFT);
	d.alignment->AddSegment(NULL, R5_GLYPH_ALIGN_CENTER);
	d.alignment->AddSegment(NULL, R5_GLYPH_ALIGN_RIGHT);
	d.alignment->SetFlags(d.alignment->Flags() & ~B_NAVIGABLE);
	d.alignment->SetAccentChosen(true);

	d.bullets = glyph_button("bullets", R5_GLYPH_BULLETED_LIST, kMsgBullets,
		B_TRANSLATE("Bulleted list"));
	d.numbers = glyph_button("numbers", R5_GLYPH_NUMBERED_LIST, kMsgNumbers,
		B_TRANSLATE("Numbered list"));
	d.image = glyph_button("image", R5_GLYPH_IMAGE, kMsgImage,
		B_TRANSLATE("Insert image"));
	d.link = glyph_button("link", R5_GLYPH_LINK, kMsgLink,
		B_TRANSLATE("Link"));

	BToolButton* toggles[] = { d.bold, d.italic, d.underline, d.bullets,
		d.numbers, d.link };
	for (size_t i = 0; i < sizeof(toggles) / sizeof(toggles[0]); i++)
		toggles[i]->SetToggle(true);

	BLayoutBuilder::Group<>(this)
		.SetInsets(scaled(10), scaled(4))
		.Add(d.undo)
		.Add(d.redo)
		.Add(separator())
		.Add(d.font)
		.Add(d.size)
		.Add(separator())
		.Add(d.bold)
		.Add(d.italic)
		.Add(d.underline)
		.Add(d.color)
		.Add(d.highlight)
		.Add(separator())
		.Add(d.alignment)
		.Add(separator())
		.Add(d.bullets)
		.Add(d.numbers)
		.Add(separator())
		.Add(d.image)
		.Add(d.link)
		.AddGlue();
}


void
BFormatBar::SetTarget(BRichTextView* target)
{
	if (target == fData->target)
		return;
	if (fData->watching && fData->target != NULL)
		fData->target->StopWatching(this, B_RICH_TEXT_CHANGED);
	fData->watching = false;
	fData->target = target;
	if (Window() != NULL && target != NULL) {
		target->StartWatching(this, B_RICH_TEXT_CHANGED);
		fData->watching = true;
	}
	_Update();
}


BRichTextView*
BFormatBar::Target() const
{
	return fData->target;
}


void
BFormatBar::SetItemEnabled(format_bar_item item, bool enabled)
{
	if ((int32)item < 0 || item > B_FORMAT_LINK)
		return;
	if (enabled)
		fData->disabled &= ~(1 << item);
	else
		fData->disabled |= 1 << item;
	_Update();
}


bool
BFormatBar::IsItemEnabled(format_bar_item item) const
{
	if ((int32)item < 0 || item > B_FORMAT_LINK)
		return false;
	return (fData->disabled & (1 << item)) == 0;
}


void
BFormatBar::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	Data& d = *fData;
	BControl* controls[] = { d.undo, d.redo, d.bold, d.italic, d.underline,
		d.color, d.highlight, d.alignment, d.bullets, d.numbers, d.image,
		d.link };
	for (size_t i = 0; i < sizeof(controls) / sizeof(controls[0]); i++)
		controls[i]->SetTarget(this);
	d.font->Menu()->SetTargetForItems(this);
	d.size->Menu()->SetTargetForItems(this);
	if (d.target != NULL && !d.watching) {
		d.target->StartWatching(this, B_RICH_TEXT_CHANGED);
		d.watching = true;
	}
	_Update();
}


void
BFormatBar::DetachedFromWindow()
{
	if (fData->watching && fData->target != NULL)
		fData->target->StopWatching(this, B_RICH_TEXT_CHANGED);
	fData->watching = false;
	BGroupView::DetachedFromWindow();
}


void
BFormatBar::MessageReceived(BMessage* message)
{
	BRichTextView* target = fData->target;
	if (target == NULL) {
		BGroupView::MessageReceived(message);
		return;
	}

	rich_text_format format;
	switch (message->what) {
		case B_OBSERVER_NOTICE_CHANGE:
			_Update();
			return;

		case kMsgUndo:
		case kMsgRedo:
			// BTextView's undo: Undo again redoes.
			target->Undo(be_clipboard);
			break;

		case kMsgFamily:
		{
			const char* family;
			if (message->FindString("family", &family) == B_OK)
				target->SetTextFamily(family);
			break;
		}
		case kMsgSize:
		{
			float size;
			if (message->FindFloat("size", &size) == B_OK)
				target->SetTextSize(size);
			break;
		}
		case kMsgBold:
		case kMsgItalic:
		case kMsgUnderline:
		{
			uint16 face = message->what == kMsgBold ? B_BOLD_FACE
				: message->what == kMsgItalic ? B_ITALIC_FACE
				: B_UNDERSCORE_FACE;
			target->GetFormat(&format);
			target->SetTextFace(face, (format.face & face) == 0);
			break;
		}
		case kMsgColorMenu:
			_ShowColorMenu(false);
			return;
		case kMsgHighMenu:
			_ShowColorMenu(true);
			return;
		case kMsgColor:
		case kMsgHighlight:
		{
			rgb_color color;
			if (message->FindColor("color", &color) != B_OK)
				break;
			if (message->what == kMsgColor)
				target->SetTextColor(color);
			else
				target->SetTextHighlight(color);
			break;
		}
		case kMsgAlign:
		{
			int32 index = fData->alignment->Value();
			if (index >= 0 && index < kAlignmentCount)
				target->SetTextAlignment(kAlignments[index]);
			break;
		}
		case kMsgBullets:
		case kMsgNumbers:
		{
			rich_text_list list = message->what == kMsgBullets
				? B_RICH_TEXT_BULLETS : B_RICH_TEXT_NUMBERS;
			target->GetFormat(&format);
			target->SetList(format.list == list ? B_RICH_TEXT_NO_LIST : list);
			break;
		}
		case kMsgImage:
			if (Window() != NULL)
				Window()->PostMessage(B_FORMAT_INSERT_IMAGE);
			return;
		case kMsgLink:
			_ShowLinkWindow();
			return;
		case kMsgLinkChosen:
		{
			const char* url;
			if (message->FindString("url", &url) == B_OK)
				target->SetLink(url);
			break;
		}
		default:
			BGroupView::MessageReceived(message);
			return;
	}
	target->MakeFocus(true);
	_Update();
}


void
BFormatBar::_Update()
{
	Data& d = *fData;
	BRichTextView* target = d.target;
	bool has = target != NULL;

	bool isRedo = false;
	undo_state state = has ? target->UndoState(&isRedo) : B_UNDO_UNAVAILABLE;
	d.undo->SetEnabled(IsItemEnabled(B_FORMAT_UNDO)
		&& state != B_UNDO_UNAVAILABLE && !isRedo);
	d.redo->SetEnabled(IsItemEnabled(B_FORMAT_REDO)
		&& state != B_UNDO_UNAVAILABLE && isRedo);

	d.font->SetEnabled(has && IsItemEnabled(B_FORMAT_FONT));
	d.size->SetEnabled(has && IsItemEnabled(B_FORMAT_SIZE));
	d.bold->SetEnabled(has && IsItemEnabled(B_FORMAT_BOLD));
	d.italic->SetEnabled(has && IsItemEnabled(B_FORMAT_ITALIC));
	d.underline->SetEnabled(has && IsItemEnabled(B_FORMAT_UNDERLINE));
	d.color->SetEnabled(has && IsItemEnabled(B_FORMAT_COLOR));
	d.highlight->SetEnabled(has && IsItemEnabled(B_FORMAT_HIGHLIGHT));
	d.alignment->SetEnabled(has && IsItemEnabled(B_FORMAT_ALIGNMENT));
	d.bullets->SetEnabled(has && IsItemEnabled(B_FORMAT_BULLETS));
	d.numbers->SetEnabled(has && IsItemEnabled(B_FORMAT_NUMBERS));
	d.image->SetEnabled(has && IsItemEnabled(B_FORMAT_IMAGE));
	d.link->SetEnabled(has && IsItemEnabled(B_FORMAT_LINK));
	if (!has)
		return;

	rich_text_format format;
	target->GetFormat(&format);

	BMenuItem* family = d.font->Menu()->FindItem(format.family);
	if (family != NULL)
		family->SetMarked(true);
	else {
		BMenuItem* marked = d.font->Menu()->FindMarked();
		if (marked != NULL)
			marked->SetMarked(false);
		d.font->MenuItem()->SetLabel(format.family);
	}
	BString size;
	size << (int32)roundf(format.size);
	BMenuItem* sizeItem = d.size->Menu()->FindItem(size.String());
	if (sizeItem != NULL)
		sizeItem->SetMarked(true);
	else {
		BMenuItem* marked = d.size->Menu()->FindMarked();
		if (marked != NULL)
			marked->SetMarked(false);
		d.size->MenuItem()->SetLabel(size.String());
	}

	d.bold->SetValue((format.face & B_BOLD_FACE) != 0);
	d.italic->SetValue((format.face & B_ITALIC_FACE) != 0);
	d.underline->SetValue((format.face & B_UNDERSCORE_FACE) != 0
		&& !format.link);
	d.color->SetColorBar(format.color);
	d.highlight->SetColorBar(format.highlight);
	for (int32 i = 0; i < kAlignmentCount; i++) {
		if (kAlignments[i] == format.align) {
			d.alignment->SetValue(i);
			break;
		}
	}
	d.bullets->SetValue(format.list == B_RICH_TEXT_BULLETS);
	d.numbers->SetValue(format.list == B_RICH_TEXT_NUMBERS);
	d.link->SetValue(format.link);
}


void
BFormatBar::_ShowColorMenu(bool highlight)
{
	BPopUpMenu* menu = new BPopUpMenu("colors", false, false);
	int32 count = highlight ? kHighlightColorCount : kTextColorCount;
	for (int32 i = 0; i < count; i++) {
		BMessage* message = new BMessage(highlight
			? kMsgHighlight : kMsgColor);
		message->AddColor("color", highlight
			? kHighlightColors[i] : kTextColors[i]);
		menu->AddItem(new BMenuItem(B_TRANSLATE_NOCOLLECT(highlight
			? kHighlightColorNames[i] : kTextColorNames[i]), message));
	}
	menu->SetTargetForItems(this);
	menu->SetAsyncAutoDestruct(true);
	BToolButton* button = highlight ? fData->highlight : fData->color;
	BPoint where = button->ConvertToScreen(button->Bounds().LeftBottom());
	menu->Go(where, true, false, true);
}


void
BFormatBar::_ShowLinkWindow()
{
	BRichTextView* target = fData->target;
	if (target == NULL || Window() == NULL)
		return;

	int32 start;
	int32 end;
	target->GetSelection(&start, &end);
	int32 linkStart;
	int32 linkEnd;
	bool inLink = target->GetLinkRange(start, &linkStart, &linkEnd);
	if (start == end && !inLink) {
		// A link needs text: the selection, or a link to change.
		target->MakeFocus(true);
		return;
	}

	BString url;
	if (inLink)
		url = target->LinkAt(linkStart);
	else {
		// Selected text that already is an address is the address.
		BString selected(target->Text() + start, end - start);
		if (selected.StartsWith("http://") || selected.StartsWith("https://")
			|| selected.StartsWith("mailto:")) {
			url = selected;
		} else if (selected.FindFirst('@') > 0
			&& selected.FindFirst(' ') < 0) {
			url << "mailto:" << selected;
		} else
			url = "https://";
	}
	LinkWindow* window = new LinkWindow(Window(), url.String(), inLink,
		BMessenger(this));
	window->Show();
}


void BFormatBar::_ReservedFormatBar1() {}
void BFormatBar::_ReservedFormatBar2() {}
void BFormatBar::_ReservedFormatBar3() {}
void BFormatBar::_ReservedFormatBar4() {}


}	// namespace BAppearanceKit
