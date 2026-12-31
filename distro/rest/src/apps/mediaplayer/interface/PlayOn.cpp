/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "PlayOn.h"

#include <AccentButton.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <LayoutBuilder.h>
#include <LayoutUtils.h>
#include <Note.h>
#include <R5Icons.h>

#include <math.h>

#include <algorithm>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MediaPlayer-PlayOn"


using BAppearanceKit::BAccentButton;
using BAppearanceKit::BNote;


// #pragma mark - PlayOnButton


PlayOnButton::PlayOnButton(BMessage* message)
	:
	BButton("play on", NULL, message),
	fPlaysElsewhere(false),
	fScale(1)
{
	SetToolTip(B_TRANSLATE("Play on"));
}


void
PlayOnButton::Draw(BRect updateRect)
{
	const rgb_color panel = LowColor();
	const bool blue = fPlaysElsewhere && IsEnabled();
	const rgb_color base = blue ? ui_color(B_STATUS_BAR_COLOR) : panel;
	const uint32 flags = be_control_look->Flags(this);
	BRect rect(Bounds());
	be_control_look->DrawButtonFrame(this, rect, updateRect, base, panel,
		flags & ~BControlLook::B_DISABLED);
	be_control_look->DrawButtonBackground(this, rect, updateRect, base, flags);

	// The symbols beside it have this tint of the panel (SymbolButton).
	rgb_color color = blue
		? (base.IsLight() ? make_color(0, 0, 0) : make_color(255, 255, 255))
		: tint_color(panel, IsEnabled() ? B_DARKEN_4_TINT : B_DARKEN_1_TINT);
	const float side = roundf(be_plain_font->Size() * 1.35f * fScale);
	const BPoint origin(roundf((Bounds().Width() - side) / 2),
		roundf((Bounds().Height() - side) / 2));
	SetDrawingMode(B_OP_OVER);
	r5_glyph_draw(this, R5_GLYPH_AIRPLAY,
		BRect(origin, BSize(side - 1, side - 1)), color);
	SetDrawingMode(B_OP_COPY);
}


BSize
PlayOnButton::MinSize()
{
	const float size = be_plain_font->Size() * fScale;
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(ceilf(size * 2.8f), ceilf(size * 1.9f)));
}


BSize
PlayOnButton::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(), MinSize());
}


BSize
PlayOnButton::PreferredSize()
{
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(), MinSize());
}


void
PlayOnButton::SetPlaysElsewhere(bool elsewhere)
{
	if (fPlaysElsewhere == elsewhere)
		return;
	fPlaysElsewhere = elsewhere;
	Invalidate();
}


void
PlayOnButton::SetScale(float scale)
{
	if (fScale == scale)
		return;
	fScale = scale;
	InvalidateLayout();
	Invalidate();
}


// #pragma mark - PlayOnView


PlayOnView::PlayOnView(BRect frame)
	:
	BView(frame, "plays elsewhere", B_FOLLOW_ALL,
		B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE)
{
	// As the film area itself, in every theme.
	SetViewColor(0, 0, 0);
	SetLowColor(0, 0, 0);
}


void
PlayOnView::SetText(const char* headline, const char* title)
{
	if (fHeadline == headline && fTitle == title)
		return;
	fHeadline = headline;
	fTitle = title;
	Invalidate();
}


void
PlayOnView::Draw(BRect updateRect)
{
	(void)updateRect;
	const float size = be_plain_font->Size();
	const float side = roundf(size * 4);
	const float line = ceilf(size * 1.5f);
	const float width = Bounds().Width() + 1;
	const float height = Bounds().Height() + 1;
	const float room = width - 2 * size;
	if (room <= 0 || height < line)
		return;

	// A small area keeps the words, and loses the symbol.
	const bool symbol = height >= side + 3 * line;
	const bool title = height >= 2 * line;
	const float total = (symbol ? side + roundf(size * 0.7f) : 0)
		+ (title ? 2 : 1) * line;
	float y = roundf((height - total) / 2);
	const rgb_color color = { 214, 220, 230, 255 };
	if (symbol) {
		const BPoint origin(roundf((width - side) / 2), y);
		r5_glyph_draw(this, R5_GLYPH_AIRPLAY,
			BRect(origin, BSize(side - 1, side - 1)), color);
		y += side + roundf(size * 0.7f);
	}

	SetDrawingMode(B_OP_OVER);
	const BString* texts[2] = { &fHeadline, &fTitle };
	for (int32 i = 0; i < (title ? 2 : 1); i++) {
		const BFont font(i == 0 ? be_bold_font : be_plain_font);
		SetFont(&font);
		SetHighColor(i == 0 ? make_color(255, 255, 255)
			: make_color(160, 170, 184));
		BString text(*texts[i]);
		font.TruncateString(&text, B_TRUNCATE_MIDDLE, room);
		font_height metrics;
		font.GetHeight(&metrics);
		DrawString(text.String(), BPoint(
			roundf((width - font.StringWidth(text.String())) / 2),
			y + roundf((line + metrics.ascent - metrics.descent) / 2)));
		y += line;
	}
	SetDrawingMode(B_OP_COPY);
}


// #pragma mark - PlayOnNote


PlayOnNote::PlayOnNote()
	:
	BGroupView("play on note", B_HORIZONTAL, B_USE_SMALL_SPACING),
	fNote(new BNote("")),
	fFirst(new BButton("first", "", NULL)),
	fSecond(new BAccentButton("second", "", NULL))
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fNote->SetKind(BAppearanceKit::B_NOTE_ERROR);
	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_INSETS)
		.Add(fNote, 10)
		.AddGroup(B_VERTICAL, 0, 0)
			.AddGlue()
			.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING)
				.Add(fFirst)
				.Add(fSecond)
			.End()
			.AddGlue()
		.End();
}


void
PlayOnNote::SetTo(const char* text, const char* first, uint32 firstWhat,
	const char* second, uint32 secondWhat)
{
	fNote->SetText(text);
	fFirst->SetLabel(first);
	fFirst->SetMessage(new BMessage(firstWhat));
	fSecond->SetLabel(second);
	fSecond->SetMessage(new BMessage(secondWhat));
	InvalidateLayout();
}


float
PlayOnNote::HeightFor(float width)
{
	float height = GroupLayout()->MinSize().height;
	if (GroupLayout()->HasHeightForWidth()) {
		float min;
		GroupLayout()->GetHeightForWidth(width, &min, NULL, NULL);
		height = std::max(height, min);
	}
	return ceilf(height);
}
