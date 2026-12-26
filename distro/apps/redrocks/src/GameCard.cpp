/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The card that lies over the picture while the game stands still.
 */


#include "GameCard.h"

#include <Button.h>
#include <LayoutBuilder.h>
#include <StringView.h>

#include <math.h>

#include <algorithm>

#include <AccentButton.h>


static const float kTitleSize = 1.35f;
static const float kSmallestSize = 7;


GameCard::GameCard(const CardText& text)
	:
	BCard("card", BAppearanceKit::B_CARD_PANEL, B_VERTICAL),
	fTitle(new BStringView("title", text.title)),
	fText(text.text != NULL ? new BStringView("text", text.text) : NULL),
	fMain(new BAppearanceKit::BAccentButton("main", text.mainLabel,
		new BMessage(text.mainMessage))),
	fOther(text.otherLabel != NULL ? new BButton("other", text.otherLabel,
		new BMessage(text.otherMessage)) : NULL),
	fLow(text.low)
{
	BLayoutBuilder::Group<> layout((BGroupLayout*)GetLayout());
	layout.Add(fTitle);
	if (fText != NULL)
		layout.Add(fText);
	BLayoutBuilder::Group<>::GroupBuilder buttons
		= layout.AddGroup(B_HORIZONTAL);
	buttons.AddGlue();
	if (fOther != NULL)
		buttons.Add(fOther);
	buttons.Add(fMain);

	// The picture is drawn under the whole card, whose corners are open. The
	// card paints its face around a child that is not see-through, so behind
	// the letters of a BStringView the picture would stay.
	BView* const children[] = { fTitle, fText, fOther };
	for (BView* view : children) {
		if (view != NULL)
			view->SetFlags(view->Flags() | B_TRANSPARENT_BACKGROUND);
	}
	_SetSize(be_plain_font->Size());
}


void
GameCard::AttachedToWindow()
{
	BCard::AttachedToWindow();
	fMain->SetTarget(Window());
	if (fOther != NULL)
		fOther->SetTarget(Window());
}


void
GameCard::_SetSize(float size)
{
	BFont font(be_bold_font);
	font.SetSize(roundf(size * kTitleSize));
	fTitle->SetFont(&font);
	font = *be_plain_font;
	font.SetSize(size);
	BView* const plain[] = { fText, fOther };
	for (BView* view : plain) {
		if (view != NULL)
			view->SetFont(&font);
	}
	font = *be_bold_font;
	font.SetSize(size);
	fMain->SetFont(&font);
	const float unit = size / 12;
	((BGroupLayout*)GetLayout())->SetInsets(roundf(16 * unit));
	((BGroupLayout*)GetLayout())->SetSpacing(roundf(10 * unit));
	InvalidateLayout(true);
}


void
GameCard::Place()
{
	if (Parent() == NULL)
		return;
	const BRect room = Parent()->Bounds();
	float size = be_plain_font->Size();
	_SetSize(size);
	BSize wanted = PreferredSize();
	while ((wanted.width > room.Width() || wanted.height > room.Height())
		&& size > kSmallestSize) {
		size -= 1;
		_SetSize(size);
		wanted = PreferredSize();
	}
	wanted.width = ceilf(wanted.width);
	wanted.height = ceilf(wanted.height);
	const float left = floorf((room.Width() - wanted.width) / 2);
	const float free = room.Height() - wanted.height;
	const float top = floorf(fLow ? free - std::min(free / 2, 12.0f)
		: free / 2);
	MoveTo(std::max(0.0f, left), std::max(0.0f, top));
	ResizeTo(wanted.width, wanted.height);
}
