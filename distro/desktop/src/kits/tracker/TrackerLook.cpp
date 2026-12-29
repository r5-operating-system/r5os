/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "TrackerLook.h"

#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <View.h>

#include <algorithm>

#include <math.h>

#include "TrackerDefaults.h"


namespace BPrivate {


static rgb_color
blend(rgb_color from, rgb_color to, float amount)
{
	rgb_color color;
	color.red = (uint8)roundf(from.red + (to.red - from.red) * amount);
	color.green = (uint8)roundf(from.green + (to.green - from.green) * amount);
	color.blue = (uint8)roundf(from.blue + (to.blue - from.blue) * amount);
	color.alpha = 255;
	return color;
}


//!	The control look's left inset of a \a type of background.
static float
left_inset(BControlLook::background_type type)
{
	if (be_control_look == NULL)
		return 1;

	float left = 0;
	float top = 0;
	float right = 0;
	float bottom = 0;
	be_control_look->GetBackgroundInsets(type, 0, left, top, right, bottom);
	return left;
}


float
tracker_px(float pixels)
{
	const float size = be_plain_font != NULL ? be_plain_font->Size() : 12.0f;
	return roundf(pixels * std::max(size, 8.0f) / 12.0f);
}


bool
tracker_haiku_controls()
{
	// Haiku's look returns 1, both R5 looks more (docs/LIBR5.md, "Following
	// the controls").
	return left_inset(BControlLook::B_MENU_BACKGROUND) <= 1;
}


float
tracker_left_line()
{
	return tracker_px(left_inset(BControlLook::B_MENU_BAR_BACKGROUND) > 6
		? 16 : 10);
}


float
tracker_column_margin()
{
	return tracker_px(kTrackerColumnMargin);
}


float
tracker_row_height(int32 choice)
{
	switch (choice) {
		case kListRowsCompact:
			return tracker_px(18);
		case kListRowsNormal:
			return tracker_px(24);
		default:
			return tracker_px(30);
	}
}


rgb_color
tracker_band_color(rgb_color background, rgb_color text, bool active)
{
	if (!active)
		return blend(background, text, 0.12f);

	float amount = background.IsDark() ? 0.36f : 0.18f;
	if (tracker_haiku_controls())
		amount = std::max(amount, 0.32f);
	return blend(background, ui_color(B_CONTROL_HIGHLIGHT_COLOR), amount);
}


rgb_color
tracker_secondary_color(rgb_color background, rgb_color text, bool onBand)
{
	if (onBand)
		return blend(background, text, 0.80f);
	return blend(background, text, background.IsDark() ? 0.70f : 0.66f);
}


rgb_color
tracker_panel_text_color(bool glass)
{
	const rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	if (glass)
		return text;
	return tracker_secondary_color(ui_color(B_PANEL_BACKGROUND_COLOR), text,
		false);
}


rgb_color
tracker_line_color()
{
	rgb_color color = ui_color(B_PANEL_TEXT_COLOR);
	color.alpha = 46;
	return color;
}


void
tracker_draw_arrow(BView* view, BPoint center, bool up, rgb_color color)
{
	const float half = tracker_px(kTrackerArrowWidth) / 2;
	const float side = up ? half / 2 : -half / 2;

	const uint32 flags = view->Flags();
	view->SetFlags(flags | B_SUBPIXEL_PRECISE);
	view->SetHighColor(color);
	view->FillTriangle(center + BPoint(-half, side),
		center + BPoint(half, side), center + BPoint(0, -side));
	view->SetFlags(flags);
}


} // namespace BPrivate
