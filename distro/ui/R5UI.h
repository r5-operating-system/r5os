/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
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
#ifndef R5_UI_H
#define R5_UI_H


#include <GraphicsDefs.h>
#include <Rect.h>


class BBitmap;
class BFont;
class BMessage;
class BView;


// Public UI helpers in libr5ui.so. The long description for developers
// is docs/LIBR5.md.
//
// The soname is libr5ui.so. The regular image and the minimum image
// both install it in /system/lib. A Jam program links libr5ui.so and
// includes this header. This is not libbe. Do not move these calls
// into libbe.
//
// Adding a function keeps the library compatible. Changing or removing
// a function breaks programs already built against this soname.


// Draw the screen picture used by Settings. bounds is the area the
// picture may use. The picture keeps a 4:3 shape and is centered.
// contentColor is the fill inside the frame. The return value is that
// inner rectangle, in the same coordinates, for anything the caller
// draws on top. The caller still draws its own label outside bounds.
BRect r5_screen_draw(BView* view, BRect bounds, rgb_color contentColor);

// Draw text centered in the inner rectangle from r5_screen_draw().
// A NULL or empty text draws nothing. Text that does not fit is skipped.
void r5_screen_caption(BView* view, BRect content, const char* text,
	rgb_color textColor);


// Draws an account picture: a round plate with a thin ring, and `icon`
// centered inside it. A bitmap whose side is the inner size is drawn
// pixel for pixel; any other size is filtered, never stretched with
// nearest-neighbor. `highlighted` gives the accent plate, used for an
// administrator or the selected account. Without an icon a plain person
// silhouette is drawn. The inner size is r5_avatar_icon_side(circle).
void r5_avatar_draw(BView* view, BRect circle, const BBitmap* icon,
	bool highlighted);

// The icon side, in pixels, that r5_avatar_draw() draws without
// filtering inside a plate of `circleSide` pixels.
float r5_avatar_icon_side(float circleSide);

// Deskbar styles (docs/design/DESKBAR-STYLES.md, 22 Nov 2026).
//
// The margin, in pixels, that a floating part of the desktop keeps from
// the screen edges: 14 at the default font size of 12, scaled with
// be_plain_font. Deskbar's "Keep away from the screen edges" uses it.
float r5_floating_margin();

// How R5's own Deskbar tray items draw their symbol. Deskbar sets it in
// its own process; a tray item (a replicant inside Deskbar) reads it when
// it draws. Elsewhere, and before Deskbar sets it, it is classic.
enum r5_tray_style {
	R5_TRAY_STYLE_CLASSIC = 0,
		// the item's own icon, as in Haiku
	R5_TRAY_STYLE_SYMBOLS = 1
		// one-colour 2 px line symbols in r5_deskbar_tray_color()
};

// Deskbar sends this to every tray view when the style changes, with
// int32 "style" and the colour "color". A view that does not know it
// ignores it, as any BView does.
#define R5_DESKBAR_TRAY_STYLE_CHANGED 'r5ts'

enum r5_tray_style r5_deskbar_tray_style();
rgb_color r5_deskbar_tray_color();
void r5_set_deskbar_tray_style(enum r5_tray_style style, rgb_color color);

// External review, 23 Nov 2026: the style and the colour together, as one
// tray item keeps them. It takes r5_deskbar_tray_look() when it is attached,
// then r5_tray_look_update() with each R5_DESKBAR_TRAY_STYLE_CHANGED (true
// when the message changed it), and draws from its own copy.
struct r5_tray_look {
	enum r5_tray_style	style;
	rgb_color			color;
};

struct r5_tray_look r5_deskbar_tray_look();
bool r5_tray_look_update(struct r5_tray_look* look, const BMessage* message);

// Added 25 Nov 2026 (issue #4615). Open the Settings application on one
// page, for example "wifi" or "notifications" (the ids in docs/SETTINGS.md).
// Settings is started when it is not running; when it runs, it shows that
// page. Called from inside Settings it goes to Settings itself. A NULL or
// empty pageId opens Settings on Home. Returns B_OK when the request was
// delivered, or the error from BRoster::Launch().
status_t r5_settings_open_page(const char* pageId);

// Added 30 Nov 2026 (issue #4720). Draw `bitmap` 1:1 (never scaled), centred
// inside `frame` on a whole-pixel origin, with B_OP_ALPHA and
// B_PIXEL_ALPHA / B_ALPHA_OVERLAY. The caller renders the bitmap at the exact
// rounded pixel size first and re-renders on B_FONTS_UPDATED.
void r5_draw_bitmap_1to1(BView* view, const BBitmap* bitmap, BRect frame);

// Added 30 Nov 2026. Write `size` bytes to `path` by a temporary file beside
// it (`path` + ".tmp"), BFile::Write, BNode::Sync, then BEntry::Rename onto
// `path` (replacing a file that is already there). On any failure the
// temporary file is removed and `path` is left as it was. `path` is an
// absolute path. `data` may be NULL only when `size` is 0.
status_t r5_replace_file(const char* path, const void* data, size_t size);

// Added 30 Nov 2026 (issue #4725). Draws a filled five-pointed star and then
// `text` after it, both in the accent colour (B_CONTROL_HIGHLIGHT_COLOR), in
// the view's current font, from `where` (left edge, baseline). The star is
// drawn because the UI fonts have no U+2605. For a mark such as "Default"
// on a card (BCardStripItem::SetMark()) and beside a name. Returns the width
// it used; a NULL view only measures.
float r5_draw_star_mark(BView* view, const BFont* font, BPoint where,
	const char* text);

#endif
