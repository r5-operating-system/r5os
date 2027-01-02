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
class BMenuField;
class BMessage;
class BString;
class BView;
class BWindow;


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
// it (`path` + ".tmp"), written, synced, then renamed onto `path`
// (replacing a file that is already there). On any failure the temporary
// file is removed and `path` is left as it was. `path` is an absolute path.
// `data` may be NULL only when `size` is 0. The new file is mode 0644 and
// belongs to the caller. Since 7 Dec 2026 the work is libr5admin's
// r5_admin_replace_file().
status_t r5_replace_file(const char* path, const void* data, size_t size);

// Added 7 Dec 2026. As r5_replace_file(), and the temporary file gets
// `mimeType` as its BEOS:TYPE before the rename, so `path` never shows up
// without its type (Tracker drew a just-saved document with the generic
// icon). B_BAD_VALUE for a NULL or empty `mimeType`. A disk that cannot store
// a type, such as a FAT stick, gets the file without it.
status_t r5_replace_file_typed(const char* path, const void* data,
	size_t size, const char* mimeType);

// Added 9 Dec 2026. BView::FillRoundRect() and BView::FillEllipse() in the
// view's high color, with the antialiased edge blended with what is already
// in the view (B_OP_ALPHA, B_PIXEL_ALPHA, B_ALPHA_COMPOSITE), on a panel and
// on glass alike. In B_OP_COPY Painter blends that edge with the view's low
// color instead, which leaves light or dark corners wherever the low color is
// not the color under the shape. A radius of 0 fills a square rect. The
// view's drawing and blending modes are put back; the high color is not
// changed.
void r5_fill_round_rect(BView* view, BRect rect, float xRadius,
	float yRadius);
void r5_fill_ellipse(BView* view, BRect rect);
void r5_fill_ellipse(BView* view, BPoint center, float xRadius,
	float yRadius);

// Added 12 Dec 2026 (#5321). Makes the rect a BMenuField gives the control
// look for its frame (its menu bar's frame plus BMenuField's margin) height
// tall, in BRect units, so the menu lines up with a text field beside it:
// pass the field's height less its frame insets
// (BAppearanceKit::BTextField::GetFrameInsets()). The menu bar's item
// margins grow by the same amount above and below the label, so the label
// stays in the middle. A menu field already that tall or taller is left as
// it is. Call it after the menu field has its menu and font, before it is
// laid out; placing both views in the same row (B_ALIGN_VERTICAL_CENTER)
// stays the caller's.
void r5_menu_field_set_frame_height(BMenuField* field, float height);

// Added 18 Dec 2026 (issue #5695). Find Settings pages whose name,
// description or keywords contain `query` (case-insensitive; NULL or ""
// returns every page, in list order). Pages whose name starts with
// `query` come first, then pages whose name contains it, then pages that
// match only on description or keywords, each group in list order.
// `results` gets one "id", "name" and "description" string and one "icon"
// message per page: the page's own icon as Settings shows it, an archived
// BBitmap of r5_settings_page_icon_side() pixels, or an empty message
// when the page has none. On a scaled desktop that message also holds a
// message "sharp", the archived sharp picture for r5_bitmap_set_sharp()
// (R5Icons.h). When the index is missing, in another language, font size
// or scale, or older than the newest Settings add-on, the call starts
// settings-index (a background program in /system/bin that loads the
// Settings add-ons without a window) and answers from the old index
// (or with no pages). Returns B_OK, or B_BAD_VALUE for a NULL results.
status_t r5_settings_find_pages(const char* query, BMessage* results);

// Added 18 Dec 2026 (issue #5695). The side, in pixels, of the page icons
// in r5_settings_find_pages(): 20 at the default font size of 12, scaled
// with be_plain_font (never smaller), the icon of a Deskbar menu row.
float r5_settings_page_icon_side();

// Added 18 Dec 2026 (issue #5695). The account picture of `accountName`,
// cut round to fill a circle of `side` by `side` pixels: transparent
// outside the circle, with a soft edge; a `side` of 0 or less gives the
// photo uncut, at its own size. NULL or "" is the calling person's own
// account. The caller's own account, and any account when the caller is
// uid 0 (Sign in, the lock screen and the administrator prompt run inside
// Sign in), is read from the account's own profile file in its home; for
// uid 0 that must be so, as asking Sign in from inside Sign in would wait
// for itself. Anyone else asks Sign in's profile request, which answers
// only for an account the caller may edit. Reads a file or sends a
// message: call it when a screen or list is built, not in Draw(). Returns
// a new bitmap that the caller deletes, or NULL when there is no picture.
BBitmap* r5_account_picture(const char* accountName, float side);

// Added 18 Dec 2026 (issue #5695). Turns the bytes of an account picture,
// as Sign in stores and sends them (the "picture" field of its profile
// reply), into a bitmap of the photo's own size. Returns a new bitmap that
// the caller deletes, or NULL when the bytes are not a picture.
BBitmap* r5_account_picture_from_data(const void* data, size_t size);

// Added 18 Dec 2026 (issue #5695). The photo cut round to fill a circle of
// `side` by `side` pixels, as r5_account_picture() gives it. Returns a new
// B_RGBA32 bitmap that the caller deletes, or NULL.
BBitmap* r5_account_picture_round(const BBitmap* photo, float side);

// Added 18 Dec 2026 (issue #5695). Draws an account in `circle`: `picture`,
// a round bitmap from r5_account_picture() of the circle's size, 1:1 with
// a thin ring, as Settings > Accounts shows it. Without a picture, or when
// its size is not the circle's, it draws r5_avatar_draw(view, circle,
// icon, highlighted) (the person icon on its plate).
void r5_account_picture_draw(BView* view, BRect circle,
	const BBitmap* picture, const BBitmap* icon, bool highlighted);

// Added 21 Dec 2026 (Appsolutely). The colour for text drawn on `fill`,
// such as a label on the accent: white on a dark fill, nearly black on a
// light one, so it stays readable whatever accent the theme has.
// BAccentButton, BToolButton and the store use it.
rgb_color r5_label_color_on(rgb_color fill);

// Added 21 Dec 2026 (Appsolutely). Marks every word of `query` (split at
// spaces, case ignored; a word of one character only when it is the whole
// query) that occurs in
// `text`, drawn with `font` from the baseline point `start`: a plate in the
// theme's window tab colour (Haiku's yellow tab, the mockup's <mark>) mixed
// into `row`, the colour behind the text, so it follows dark mode; a light
// plate when `selected`. Its corners follow theme_corner_radius(). Call it
// before drawing the text; it leaves the drawing mode B_OP_OVER and the
// high colour changed, so set the text's colour afterwards.
// BSummaryListItem::SetMatch() and the store's result rows use it.
void r5_draw_text_matches(BView* view, const BFont& font, const char* text,
	BPoint start, const char* query, rgb_color row, bool selected);

// Added 24 Dec 2026 (docs/design/SNAP.md, section 4). The part of screen `id`
// that is not the Deskbar's: the screen without the whole strip along the
// edge where the Deskbar is. BWindow::Zoom() fills the same area. A Deskbar
// that hides or raises itself (auto-hide, auto-raise) keeps no strip, and a
// screen without the Deskbar is given whole. The coordinates and units are
// those of BScreen::Frame(). The tab and border of a window go around its
// Frame(), so leave room for them. The answer is for now: ask again on
// B_SCREEN_CHANGED and before each use. B_BAD_VALUE for a NULL `_area`, or
// the error for a screen that is not there; `_area` is then unchanged.
status_t r5_screen_work_area(screen_id id, BRect* _area);

// Added 24 Dec 2026 (display scaling, docs/design/SCALING.md). A program works
// in the same units at every scale and app_server draws it larger, so most
// programs need none of these. One that makes a bitmap for the screen makes it
// `size * scale` large and draws it into a rectangle of `size`: then it is
// sharp. A window hears of another scale with B_SCREEN_CHANGED, which has it
// as float "r5:scale".

// The scale a screen is drawn at now: 1.0, 1.25, 1.5, 1.75, 2.0, 2.5 or 3.0.
// 1.0 in Safe mode, and with an app_server that has no scale. B_BAD_VALUE
// for a screen that is not there.
status_t r5_screen_scale(screen_id id, float* scale);

// The same for the screen `window` is on. Call it from the window's thread or
// with the window locked.
status_t r5_window_scale(const BWindow* window, float* scale);

// The scale R5 recommends for a screen: from its size in centimeters
// (BScreen::GetMonitorInfo()) and its mode, never one it has no room for. 1.0
// when the size is not known.
status_t r5_screen_recommended_scale(screen_id id, float* scale);

// The scales the person may choose, smallest first. `count` is the room in
// `scales` and becomes how many there are; 7 is always enough. A scale that
// leaves too little room for the Settings window is not in it. None when the
// desktop cannot be scaled now, as in Safe mode.
status_t r5_screen_scale_steps(screen_id id, float* scales, int32* count);

// What the person chose for that screen's monitor; 0 when they did not
// choose. It can be larger than r5_screen_scale() when the mode of the moment
// has no room for it.
status_t r5_screen_chosen_scale(screen_id id, float* scale);

// Chooses the scale of one screen, stored for the signed-in person and that
// screen's monitor, and shown at once. 0 forgets the choice. Only Settings
// calls this.
// B_BAD_VALUE when it is none of r5_screen_scale_steps(), B_NOT_SUPPORTED
// when the desktop cannot be scaled now.
status_t r5_set_screen_scale(screen_id id, float scale);

// Added 29 Dec 2026 (Tracker). A date for a list, short and in the person's
// own format: "Today, 9:12 AM", "Yesterday, 6:05 PM", "Dec 4", and
// "Aug 16, 2025" for another year. The clock follows the 12 or 24 hour
// choice. Without `withTime` the first two are "Today" and "Yesterday", for a
// narrow column. "Today" holds until midnight, so ask again on another day.
// Where the exact time matters, as in Get Info, show the full date.
// B_BAD_VALUE for a NULL `_text` or a time that is no date; `_text` is then
// unchanged.
status_t r5_recent_date_string(time_t when, bool withTime, BString* _text);

// Added 30 Dec 2026. The name of the graphics card of the main screen.
// B_NAME_NOT_FOUND when its driver does not know it; `_name` is then unchanged.
status_t r5_graphics_card_name(BString* _name);

// The name of the driver that renders on a card, as a person reads it: "Intel
// driver (i915)", or "R5 driver" when `driver` is NULL or empty. `maker` is
// r5_gpu_maker_name() and `driver` is r5_gpu_activity_info::driver, both from
// <SensorRoster.h>. Without a maker it is only the name of the driver.
status_t r5_graphics_driver_name(const char* maker, const char* driver,
	BString* _name);

// Added 2 Jan 2027 (Appsolutely). Draws the piece `source` of `picture`, in
// its pixels, whole into `frame`: in its own shape, as large as fits, in the
// middle. What stays free at the sides, or above and under it, continues the
// colors of the edge of the piece, so the frame is filled. Nothing is drawn
// when `source` has no pixel of the picture or `frame` is not valid. The state
// of the view is put back.
void r5_draw_picture_whole(BView* view, const BBitmap* picture, BRect source,
	BRect frame);

#endif
