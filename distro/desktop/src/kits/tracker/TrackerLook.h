/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _TRACKER_LOOK_H
#define _TRACKER_LOOK_H


// The sizes and colors of a Tracker window and of a file panel
// (docs/design/tracker-window-mockup). The headings, the rows, the status
// line and the names in icon view ask here, so that they stay the same.


#include <GraphicsDefs.h>
#include <Point.h>


class BView;


namespace BPrivate {


// The sizes at the plain font's 12 points; tracker_px() scales them.
const float kTrackerHeadingHeight = 24.0f;
const float kTrackerStatusHeight = 24.0f;
	// one line of small text, the line that ends it included
const float kTrackerSmallText = 11.0f;
const float kTrackerColumnMargin = 10.0f;
	// left and right of a column's text: 20 between two columns
const float kTrackerNameWidth = 145.0f;
	// the least the Name column shrinks to while it follows the window


// pixels at 12 points, for the size the plain font has now
float tracker_px(float pixels);

// Haiku's controls (the theme Classic): it keeps all of Haiku's lines.
bool tracker_haiku_controls();

// Where the content starts: under the first menu title of the theme.
float tracker_left_line();

// The space beside a column's text, whole pixels.
float tracker_column_margin();

// A row's height for a value of TrackerSettings::ListRowHeight().
float tracker_row_height(int32 choice);

// The band of a selected row, and the plate behind a selected name in icon
// view: the accent as a light tint, gray in a window that is not active.
rgb_color tracker_band_color(rgb_color background, rgb_color text,
	bool active);

// The text beside the name, on the background or on the band.
rgb_color tracker_secondary_color(rgb_color background, rgb_color text,
	bool onBand);

// The text of the headings and of the status line. On glass it is the text
// color itself: a lighter one is hard to read there.
rgb_color tracker_panel_text_color(bool glass);

// The thin line under the headings and above the status line. It has alpha:
// draw it with B_OP_ALPHA and B_ALPHA_COMPOSITE.
rgb_color tracker_line_color();

// The small flat triangle of the headings and the status line, 8 by 4 round
// `center`. The view draws with B_OP_ALPHA.
const float kTrackerArrowWidth = 8.0f;
const float kTrackerArrowSpace = 6.0f;
	// between a text and the triangle after it
void tracker_draw_arrow(BView* view, BPoint center, bool up, rgb_color color);


} // namespace BPrivate


#endif	// _TRACKER_LOOK_H
