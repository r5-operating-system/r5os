/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The look of the notifications: R5 or Classic (NotificationStyle.h).
 */


#include "NotificationStyle.h"

#include <algorithm>
#include <new>
#include <string.h>
#include <strings.h>

#include <Bitmap.h>
#include <InterfaceDefs.h>
#include <View.h>
#include <Window.h>

#include <Notifications.h>
#include <R5Icons.h>
#include <Themes.h>
#include <WindowEffects.h>


using namespace BAppearanceKit;


static NotificationLook sLook;
static bool sLookValid = false;


static rgb_color
over(rgb_color base, rgb_color over, float amount)
{
	rgb_color result;
	result.red = (uint8)(base.red + (over.red - base.red) * amount + 0.5f);
	result.green = (uint8)(base.green + (over.green - base.green) * amount
		+ 0.5f);
	result.blue = (uint8)(base.blue + (over.blue - base.blue) * amount
		+ 0.5f);
	result.alpha = 255;
	return result;
}


//! \a color with \a amount (0 to 1) as its alpha: a layer that is drawn
//! with B_ALPHA_COMPOSITE over the card. On glass the compose lays it over
//! the same glass as the card (LIBR5.md, "What glass means for the
//! pixels"); an opaque colour hid the glass (29 Nov 2026).
static rgb_color
layer(rgb_color color, float amount)
{
	color.alpha = (uint8)(amount * 255.0f + 0.5f);
	return color;
}


static void
set_font(BFont& font, float size, bool medium)
{
	font = *be_plain_font;
	font.SetSize(size);
	if (!medium)
		return;
	// "13 px medium": the Medium style of the system family where it
	// exists, else bold
	font_family family;
	font_style style;
	be_plain_font->GetFamilyAndStyle(&family, &style);
	int32 count = count_font_styles(family);
	for (int32 i = 0; i < count; i++) {
		font_style candidate;
		uint32 flags;
		if (get_font_style(family, i, &candidate, &flags) == B_OK
			&& strcasecmp(candidate, "Medium") == 0) {
			font.SetFamilyAndStyle(family, candidate);
			return;
		}
	}
	font.SetFace(B_BOLD_FACE);
}


const NotificationLook&
notification_look()
{
	if (!sLookValid)
		update_notification_look(kDefaultNotificationStyle);
	return sLook;
}


void
update_notification_look(int32 style)
{
	NotificationLook& look = sLook;
	look.style = style == kNotificationStyleClassic
		? kNotificationStyleClassic : kNotificationStyleR5;
	look.unit = be_plain_font->Size() / 12.0f;
	look.dark = ui_color(B_PANEL_BACKGROUND_COLOR).IsDark();

	bool active = window_effects_active();
	uint32 effects = window_effects();
	look.glass = active && (effects & B_WINDOW_FROSTED_GLASS) != 0;
	look.animate = active && (effects & B_WINDOW_ANIMATIONS) != 0;

	// The corners of the theme in use: square with R5, round with R5
	// Modern (the radius its menus, cards and controls use)
	look.cardRadius = theme_corner_radius(B_THEME_CORNER_PANEL);
	look.tileRadius = theme_corner_radius(B_THEME_CORNER_CONTROL);
	look.barRadius = 0;

	// Every colour comes from the theme in use (ui_color(),
	// docs/APPEARANCE-KIT.md): the card is the panel colour pushed a step
	// deeper (dark) or lighter (light), the ink is the panel text laid on the
	// card, the marks are the accent and the failure colour.
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color ink = ui_color(B_PANEL_TEXT_COLOR);
	rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	rgb_color failure = ui_color(B_FAILURE_COLOR);
	rgb_color white = make_color(255, 255, 255, 255);
	rgb_color black = make_color(0, 0, 0, 255);

	if (look.dark) {
		look.card = over(panel, black, 0.35f);
		look.border = over(look.card, white, 0.14f * 0.5f);
			// 0.5 px drawn as one pixel at half the strength
		look.title = ink;
		look.content = over(ink, look.card, 0.18f);
		look.header = over(ink, look.card, 0.28f);
		look.important = over(accent, white, 0.30f);
		look.error = over(failure, white, 0.25f);
		look.track = layer(white, 0.15f);
		look.separator = layer(white, 0.08f * 0.5f);
	} else {
		look.card = over(panel, white, 0.30f);
		look.border = over(look.card, black, 0.16f * 0.5f);
		look.title = ink;
		look.content = over(ink, look.card, 0.22f);
		look.header = over(ink, look.card, 0.40f);
		look.important = accent;
		look.error = failure;
		look.track = layer(black, 0.12f);
		look.separator = layer(black, 0.08f * 0.5f);
	}
	look.fill = look.important;

	set_font(look.headerFont, roundf(11 * look.unit), false);
	set_font(look.titleFont, roundf(13 * look.unit), true);
	set_font(look.contentFont, roundf(12 * look.unit), false);

	sLookValid = true;
}


rgb_color
faded(rgb_color color, float alpha)
{
	if (alpha < 0)
		alpha = 0;
	if (alpha > 1)
		alpha = 1;
	color.alpha = (uint8)(color.alpha * alpha + 0.5f);
	return color;
}


void
begin_r5_drawing(BView* view)
{
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
}


void
style_notification_view(BView* view)
{
	const NotificationLook& look = notification_look();
	if (look.IsR5()) {
		view->SetViewColor(look.card);
		view->SetLowColor(look.card);
	} else {
		view->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		view->SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
	}
	if (view->Window() != NULL)
		set_view_glass(view, look.IsR5() && look.glass);
	view->Invalidate();
}


void
style_notification_window(BWindow* window)
{
	const NotificationLook& look = notification_look();
	if (look.IsR5()) {
		if (window->Look() != B_NO_BORDER_WINDOW_LOOK)
			window->SetLook(B_NO_BORDER_WINDOW_LOOK);
		set_window_corner_radius(window, look.cardRadius);
		set_window_shadow(window, B_WINDOW_SHADOW_FULL);
		set_window_edge_line(window, look.border,
			look.cardRadius > 0 ? 1 : 0);
	} else {
		if (window->Look() != B_BORDERED_WINDOW_LOOK)
			window->SetLook(B_BORDERED_WINDOW_LOOK);
		set_window_corner_radius(window, 0);
		set_window_shadow(window, B_WINDOW_SHADOW_DEFAULT);
		set_window_edge_line(window, make_color(0, 0, 0), 0);
		// Classic: as Haiku, no transition of its own
		set_window_transition(window, B_SLIDE_NONE, 0, 0, 0);
	}
}


static void
fade_pixel(uint8* pixel, void* factor)
{
	pixel[3] = (uint8)((pixel[3] * *(const uint32*)factor) >> 8);
}


BBitmap*
faded_bitmap(const BBitmap* bitmap, float alpha)
{
	if (bitmap == NULL)
		return NULL;
	uint32 factor = (uint32)(alpha * 256.0f);
	if (factor > 256)
		factor = 256;
	if (bitmap->ColorSpace() == B_RGBA32) {
		// an icon: its sharp picture for a larger desktop fades with it
		return r5_bitmap_copy_changed(bitmap, fade_pixel, &factor);
	}
	BBitmap* copy = new(std::nothrow) BBitmap(bitmap->Bounds(), 0,
		B_RGBA32);
	if (copy == NULL || copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	if (copy->ImportBits(bitmap) != B_OK) {
		delete copy;
		return NULL;
	}
	uint8* bits = (uint8*)copy->Bits();
	int32 length = copy->BitsLength();
	for (int32 i = 3; i < length; i += 4)
		bits[i] = (uint8)((bits[i] * factor) >> 8);
	return copy;
}


void
draw_close_cross(BView* view, BRect cross, rgb_color color, float alpha)
{
	if (view == NULL || !cross.IsValid() || alpha <= 0)
		return;
	// R5_GLYPH_CROSS draws its lines from grid 5 to 19 of 24: a glyph that
	// much larger puts the cross over "cross".
	float grow = roundf((cross.Width() + 1) * 5 / 14);
	BRect frame = cross.InsetByCopy(-grow, -grow);
	if (alpha >= 1.0f) {
		r5_glyph_draw(view, R5_GLYPH_CROSS, frame, color);
		return;
	}
	// fading out with its row: the glyph as a bitmap, its alpha scaled
	BBitmap* glyph = r5_glyph_bitmap(R5_GLYPH_CROSS, frame.Width() + 1,
		color);
	BBitmap* faint = glyph != NULL ? faded_bitmap(glyph, alpha) : NULL;
	if (faint != NULL) {
		view->PushState();
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		view->DrawBitmap(faint, BPoint(floorf(frame.left), floorf(frame.top)));
		view->PopState();
	}
	delete faint;
	delete glyph;
}


void
draw_level_bar(BView* view, BRect bar, float progress, rgb_color track,
	rgb_color fill)
{
	if (view == NULL || !bar.IsValid())
		return;
	const NotificationLook& look = notification_look();
	float radius = std::min(look.tileRadius, floorf((bar.Height() + 1) / 2));
	view->SetHighColor(track);
	if (radius > 0)
		view->FillRoundRect(bar, radius, radius);
	else
		view->FillRect(bar);
	progress = std::max(0.0f, std::min(1.0f, progress));
	if (progress <= 0)
		return;
	BRect done = bar;
	done.right = std::min(bar.right, done.left
		+ std::max(radius * 2, floorf((bar.Width() + 1) * progress)) - 1);
	view->SetHighColor(fill);
	if (radius > 0)
		view->FillRoundRect(done, radius, radius);
	else
		view->FillRect(done);
}
