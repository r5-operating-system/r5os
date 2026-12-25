/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: the card over the picture while the game stands still.
 */


#include "MessageCard.h"

#include <Button.h>
#include <Font.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextView.h>

#include <AccentButton.h>

#include <math.h>
#include <algorithm>


static const float kWidth = 400;
	// at a font size of 12


MessageCard::MessageCard()
	:
	BAppearanceKit::BCard("message card"),
	fFirstWhat(0)
{
	fTitle = new BStringView("title", "");
	BFont font(be_bold_font);
	font.SetSize(ceilf(be_plain_font->Size() * 1.25f));
	fTitle->SetFont(&font);
	fTitle->SetHighUIColor(B_DOCUMENT_TEXT_COLOR);
	// The card is transparent for its corners, so the game's picture is
	// drawn under all of it, and a label paints no background of its own.
	// With this the card paints its face under the label too.
	fTitle->SetFlags(fTitle->Flags() | B_TRANSPARENT_BACKGROUND);

	fText = new BTextView("text");
	fText->MakeEditable(false);
	fText->MakeSelectable(false);
	fText->SetFlags(fText->Flags() & ~B_NAVIGABLE);

	fFirst = new BAppearanceKit::BAccentButton("first", "", NULL);
	fSecond = new BButton("second", "", NULL);
	fFirst->SetFlags(fFirst->Flags() & ~B_NAVIGABLE);
	fSecond->SetFlags(fSecond->Flags() & ~B_NAVIGABLE);
		// the keyboard stays with the game

	BLayoutBuilder::Group<>((BGroupLayout*)GetLayout())
		.Add(fTitle)
		.Add(fText)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(fSecond)
			.Add(fFirst)
			.End();
}


void
MessageCard::SetTo(const char* title, const char* text, const char* first,
	uint32 firstWhat, const char* second, uint32 secondWhat)
{
	fTitle->SetText(title);
	fText->SetText(text);
	fFirstWhat = firstWhat;
	fFirst->SetLabel(first);
	fFirst->SetMessage(new BMessage(firstWhat));
	if (second != NULL) {
		fSecond->SetLabel(second);
		fSecond->SetMessage(new BMessage(secondWhat));
	}
	if (second == NULL && !fSecond->IsHidden(fSecond))
		fSecond->Hide();
	else if (second != NULL && fSecond->IsHidden(fSecond))
		fSecond->Show();
	fText->InvalidateLayout();
}


void
MessageCard::PlaceIn(BRect room, bool low)
{
	const float unit = be_plain_font->Size() / 12;
	const float width = floorf(std::max(100.0f,
		std::min(kWidth * unit, room.Width() - 16)));
	float minimum;
	float maximum;
	float height;
	GetLayout()->GetHeightForWidth(width, &minimum, &maximum, &height);
	height = ceilf(std::max(minimum, height));
	float top = low ? room.bottom - height - 8
		: room.top + (room.Height() - height) / 2;
	MoveTo(floorf(room.left + (room.Width() - width) / 2),
		floorf(std::max(room.top, top)));
	ResizeTo(width, height);
	Layout(true);
}


void
MessageCard::AllAttached()
{
	BCard::AllAttached();
	_SetTextColors();
}


void
MessageCard::MessageReceived(BMessage* message)
{
	BCard::MessageReceived(message);
	if (message->what == B_COLORS_UPDATED)
		_SetTextColors();
}


void
MessageCard::_SetTextColors()
{
	// BCard gives its labels its own face, but leaves a text view alone. The
	// face is a colour of its own on a dark theme (BCard has it by now).
	fText->SetViewColor(ViewColor());
	fText->SetLowColor(ViewColor());
	rgb_color color = ui_color(B_DOCUMENT_TEXT_COLOR);
	fText->SetFontAndColor(be_plain_font, B_FONT_ALL, &color);
	fText->Invalidate();
}
