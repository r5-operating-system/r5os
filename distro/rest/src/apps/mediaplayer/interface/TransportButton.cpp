/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "TransportButton.h"

#include <ControlLook.h>
#include <LayoutUtils.h>
#include <R5UI.h>
#include <Themes.h>
#include <Window.h>

#include <algorithm>
#include <math.h>


static const float kGlyph = 18;
static const rgb_color kDarkFace = { 61, 69, 86, 255 };

const float TransportButton::kWidth = 36;
const float TransportButton::kFlatWidth = 24;
const float TransportButton::kHeight = 28;


float
player_pixels(float size, float scale)
{
	return roundf(size * scale * std::max(be_plain_font->Size(), 9.0f) / 12);
}


rgb_color
player_ink(const BView* view)
{
	const rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	const bool dark = view->LowColor().IsDark();
	if (text.IsDark() != dark)
		return text;
	return dark ? make_color(234, 240, 247) : make_color(0, 0, 0);
}


TransportButton::TransportButton(const char* name, r5_glyph glyph,
	const char* toolTip, BMessage* message, bool hasFace)
	:
	BButton(name, NULL, message),
	fGlyph(glyph),
	fHasFace(hasFace),
	fOn(false),
	fDark(false),
	fHover(false),
	fScale(1)
{
	SetToolTip(toolTip);
}


void
TransportButton::Draw(BRect updateRect)
{
	const rgb_color panel = LowColor();
	const bool on = fOn && IsEnabled();
	rgb_color face = panel;
	if (fHasFace) {
		face = on ? ui_color(B_STATUS_BAR_COLOR)
			: fDark ? kDarkFace : ui_color(B_CONTROL_BACKGROUND_COLOR);
		uint32 flags = be_control_look->Flags(this);
		if (fHover)
			flags |= BControlLook::B_HOVER;
		BRect rect(Bounds());
		be_control_look->DrawButtonFrame(this, rect, updateRect, face, panel,
			flags);
		be_control_look->DrawButtonBackground(this, rect, updateRect, face,
			flags);
	} else if (IsEnabled() && (fHover || IsFocus())) {
		rgb_color tint = player_ink(this);
		tint.alpha = Value() == B_CONTROL_ON ? 60 : 30;
		if (IsFocus() && Window()->IsActive()) {
			tint = ui_color(B_KEYBOARD_NAVIGATION_COLOR);
			tint.alpha = 90;
		}
		const float radius = BAppearanceKit::theme_corner_radius(
			BAppearanceKit::B_THEME_CORNER_CONTROL);
		SetHighColor(tint);
		r5_fill_round_rect(this, Bounds(), radius, radius);
	}

	rgb_color color = player_ink(this);
	if (fHasFace && color.IsDark() == face.IsDark())
		color = r5_label_color_on(face);
	if (!IsEnabled())
		color = mix_color(face, color, 102);
	const float side = player_pixels(kGlyph, fScale);
	const BPoint origin(roundf((Bounds().Width() + 1 - side) / 2),
		roundf((Bounds().Height() + 1 - side) / 2));
	r5_glyph_draw(this, fGlyph, BRect(origin, BSize(side - 1, side - 1)),
		color);
}


void
TransportButton::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	const bool hover = dragMessage == NULL
		&& (transit == B_ENTERED_VIEW || transit == B_INSIDE_VIEW);
	if (hover != fHover) {
		fHover = hover;
		Invalidate();
	}
	BButton::MouseMoved(where, transit, dragMessage);
}


BSize
TransportButton::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(player_pixels(fHasFace ? kWidth : kFlatWidth, fScale) - 1,
			player_pixels(kHeight, fScale) - 1));
}


BSize
TransportButton::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(), MinSize());
}


BSize
TransportButton::PreferredSize()
{
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(), MinSize());
}


void
TransportButton::SetGlyph(r5_glyph glyph)
{
	if (fGlyph == glyph)
		return;
	fGlyph = glyph;
	Invalidate();
}


void
TransportButton::SetOn(bool on)
{
	if (fOn == on)
		return;
	fOn = on;
	Invalidate();
}


void
TransportButton::SetDark(bool dark)
{
	fDark = dark;
	Invalidate();
}


void
TransportButton::SetScale(float scale)
{
	if (fScale == scale)
		return;
	fScale = scale;
	InvalidateLayout();
	Invalidate();
}
