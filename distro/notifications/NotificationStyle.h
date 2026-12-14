/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * The look of the notifications (29 Nov 2026): R5 (the default) or Classic,
 * Haiku's look. The R5 numbers are the owner's design at 12 points
 * (generated/NOTIFICATIONS-R5-LOOK-BRIEF.md), scaled with the font size;
 * the colours follow the theme's mode and accent, the corners the theme
 * (theme_corner_radius()).
 */
#ifndef _NOTIFICATION_STYLE_H
#define _NOTIFICATION_STYLE_H


#include <Font.h>
#include <GraphicsDefs.h>
#include <math.h>


class BBitmap;
class BView;
class BWindow;


struct NotificationLook {
	int32			style;
		// kNotificationStyleR5 or kNotificationStyleClassic
	bool			dark;
	bool			glass;
		// frosted glass shows now (GPU mode, the effect on)
	bool			animate;
		// the compositor runs and "Animations" is on
	float			unit;
		// be_plain_font->Size() / 12

	float			cardRadius;
	float			tileRadius;
	float			barRadius;

	rgb_color		card;
	rgb_color		border;
	rgb_color		header;
	rgb_color		title;
	rgb_color		content;
	rgb_color		important;
	rgb_color		error;
	rgb_color		track;
	rgb_color		fill;
	rgb_color		separator;

	BFont			headerFont;
	BFont			titleFont;
	BFont			contentFont;

	bool			IsR5() const
						{ return style == 0; }
	float			Size(float at12) const
						{ return roundf(at12 * unit); }
};


// The look now. update_notification_look() reads the theme and the effects
// again; the window calls it on a settings, colour, theme or effects change.
const NotificationLook&	notification_look();
void					update_notification_look(int32 style);

// A colour faded toward nothing by \a alpha (0 to 1), for the composite
// drawing mode: the R5 views draw with B_OP_ALPHA and B_ALPHA_COMPOSITE,
// so a glass view keeps its alpha.
rgb_color				faded(rgb_color color, float alpha);
void					begin_r5_drawing(BView* view);

// The view colour and the glass of one R5 view, or Haiku's panel colour
// and no glass for Classic.
void					style_notification_view(BView* view);

// The window: its look, corners, shadow and edge line for the style.
void					style_notification_window(BWindow* window);

// A copy of \a bitmap with its alpha times \a alpha (for a fading row).
BBitmap*				faded_bitmap(const BBitmap* bitmap, float alpha);

// The close cross of a row or a group, filling \a cross: libr5icons'
// R5_GLYPH_CROSS in \a color, faded by \a alpha (0 to 1).
void					draw_close_cross(BView* view, BRect cross, rgb_color color,
						float alpha);

// The R5 bar of a notification's progress and of the on-screen level: a
// \a track in \a bar and a \a fill from its left for \a progress (0 to 1),
// in the theme's corners (at most half the bar's height).
void					draw_level_bar(BView* view, BRect bar, float progress,
						rgb_color track, rgb_color fill);


#endif	// _NOTIFICATION_STYLE_H
