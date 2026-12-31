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
#ifndef R5_ICONS_H
#define R5_ICONS_H


#include <GraphicsDefs.h>
#include <Rect.h>
#include <SupportDefs.h>


class BBitmap;
class BButton;
class BPath;
class BPositionIO;
class BView;


// Public icon helpers in libr5icons.so. The long description for
// developers is docs/ICONS.md.
//
// The soname is libr5icons.so. The regular image and the minimum image
// both install it in /system/lib. A Jam program links libr5icons.so and
// includes this header.
//
// Adding a function keeps the library compatible. Changing or removing
// a function, or renumbering r5_icon, breaks programs already built
// against this soname.
//
// The numbered values below are part of the call contract. Add a new
// icon at the end. Do not renumber one that already shipped.
//
// R5_ICON_BACK, R5_ICON_FORWARD, and R5_ICON_UP are the arrows Tracker
// draws in its location bar. R5_ICON_HOME is the house Tracker draws
// on the home folder. Those bytes are unmodified Tracker HVIF.
// R5_ICON_UNLOCKED is Haiku's Action_Login (open lock). R5_ICON_LOCKED
// is Haiku's Action_Logout (closed lock). None of these pictures
// includes the preferences wrench. About R5 does not use this header.
enum r5_icon {
	R5_ICON_BACK = 1,
	R5_ICON_FORWARD = 2,
	R5_ICON_UP = 3,
	R5_ICON_HOME = 4,
	R5_ICON_UNLOCKED = 5,
	R5_ICON_LOCKED = 6,
	// Added 9 Dec 2026 for Sendan's folder column (docs/design/MAIL.md):
	// the folders Tracker draws for the mail folder, the queries folder and
	// the empty Trash. Unmodified Tracker HVIF.
	R5_ICON_MAIL_FOLDER = 7,
	R5_ICON_QUERY_FOLDER = 8,
	R5_ICON_TRASH = 9,
	// Added 10 Dec 2026: the standard folders of a person's home
	// (docs/ICONS.md, "Standard folder icons"). Haiku's folder with a Haiku
	// icon as the badge, made by scripts/generate-user-folder-icons.py.
	// Downloads is Tracker's own folder icon.
	R5_ICON_DOCUMENTS_FOLDER = 10,
	R5_ICON_PICTURES_FOLDER = 11,
	R5_ICON_VIDEOS_FOLDER = 12,
	R5_ICON_MUSIC_FOLDER = 13,
	// Added 23 Dec 2026: the folder for everyone on this computer
	// (R5_SHARED_FOLDER_PATH in R5Admin.h), with two people on it.
	R5_ICON_SHARED_FOLDER = 14
};


// A new BBitmap of side x side pixels, or NULL. The caller deletes it.
// `side` is the edge in pixels and must be at least 1.
BBitmap* r5_icon_bitmap(r5_icon which, float side);

// Same, from HVIF bytes the caller already has. Any vector icon.
BBitmap* r5_vector_icon_bitmap(const uint8* data, size_t size, float side);

// The icon of a file or folder, through the public node API. Any path
// that has an icon. NULL if the path cannot be opened or has no icon.
BBitmap* r5_file_icon_bitmap(const char* path, float side);

// The icon of a MIME type, through the public MIME API. Any type the
// system knows, for example "application/x-vnd.Haiku-About".
BBitmap* r5_mime_icon_bitmap(const char* type, float side);


// Makes `button` a square of `buttonHeight` and draws the icon inside
// it, with the same outer height as a text button on that row. The
// label is left as the caller set it. An empty label keeps the icon
// centered. These calls do not draw the preferences wrench.
status_t r5_button_set_icon(BButton* button, r5_icon which,
	float buttonHeight);
status_t r5_button_set_vector(BButton* button, const uint8* data,
	size_t size, float buttonHeight);
status_t r5_button_set_file_icon(BButton* button, const char* path,
	float buttonHeight);
status_t r5_button_set_mime_icon(BButton* button, const char* type,
	float buttonHeight);

// Draws the open lock when `locked` is false, and the closed lock when
// `locked` is true. Same square and height as r5_button_set_icon().
// The label is left as the caller set it. No preferences wrench.
status_t r5_button_set_lock(BButton* button, bool locked,
	float buttonHeight);

// Line glyphs: small one-color symbols for which Haiku has no icon (the
// power symbol, a circular arrow, a clock face, an eye). They are drawn
// in code, in the color the caller passes, so they follow the text color
// and dark mode. The numbers are part of the call contract, the same as
// r5_icon. Add a new glyph at the end. docs/ICONS.md lists them.
enum r5_glyph {
	R5_GLYPH_POWER = 1,
	R5_GLYPH_RESTART = 2,
	R5_GLYPH_CLOCK = 3,
	R5_GLYPH_EYE = 4,
	R5_GLYPH_EYE_OFF = 5,
	R5_GLYPH_LOG_OUT = 6,
	R5_GLYPH_BLUETOOTH = 7,
	// The face button symbols of a PlayStation-style game controller.
	R5_GLYPH_CROSS = 8,
	R5_GLYPH_CIRCLE = 9,
	R5_GLYPH_SQUARE = 10,
	R5_GLYPH_TRIANGLE = 11,
	// Deskbar tray symbols (docs/design/DESKBAR-STYLES.md, step 5): one
	// colour, 2 px lines on the 24 grid, the state in the shape.
	R5_GLYPH_WIFI = 12,
	R5_GLYPH_VOLUME = 13,
	R5_GLYPH_VOLUME_OFF = 14,
	R5_GLYPH_NETWORK = 15,
	R5_GLYPH_NETWORK_OFF = 16,
	R5_GLYPH_AIRPLAY = 17,
	R5_GLYPH_MAIL = 18,
	R5_GLYPH_MAIL_NEW = 19,
	// The Light and Dark buttons of the Theme page (docs/design/THEMING.md).
	R5_GLYPH_SUN = 20,
	R5_GLYPH_MOON = 21,
	// Aomi and any other program (docs/ICONS.md). The mockup stand-ins
	// in docs/design/aomi-mockup/aomi.js, object I. Stop is R5_GLYPH_CROSS.
	R5_GLYPH_BACK = 22,
	R5_GLYPH_FORWARD = 23,
	R5_GLYPH_RELOAD = 24,
	R5_GLYPH_STAR = 25,
	R5_GLYPH_DOWNLOAD = 26,
	R5_GLYPH_MENU = 27,
	R5_GLYPH_LOCK = 28,
	R5_GLYPH_SEARCH = 29,
	R5_GLYPH_MASK = 30,
	R5_GLYPH_PLUS = 31,
	R5_GLYPH_HOME = 32,
	// Writan's toolbar (docs/design/WRITAN.md), any editor may use them.
	R5_GLYPH_UNDO = 33,
	R5_GLYPH_REDO = 34,
	R5_GLYPH_ALIGN_LEFT = 35,
	R5_GLYPH_ALIGN_CENTER = 36,
	R5_GLYPH_ALIGN_RIGHT = 37,
	R5_GLYPH_ALIGN_JUSTIFY = 38,
	R5_GLYPH_BULLETED_LIST = 39,
	R5_GLYPH_NUMBERED_LIST = 40,
	R5_GLYPH_TABLE = 41,
	R5_GLYPH_IMAGE = 42,
	R5_GLYPH_HIGHLIGHT = 43,
	R5_GLYPH_PANEL = 44,
	// Tracker's quick preview button (docs/design/TRACKER-2027.md): the two
	// squares of the zoom box in the window tab, as an outline.
	R5_GLYPH_PREVIEW = 45,
	// The keyboard item of the installer's Deskbar pill
	// (docs/design/INSTALLER.md, step 2): a keyboard with two rows of keys
	// and the space bar.
	R5_GLYPH_KEYBOARD = 46,
	// The Terminal and DriveSetup items of the recovery pill
	// (docs/design/INSTALLER.md, section 16): a screen with a prompt, and
	// a drive with its light.
	R5_GLYPH_TERMINAL = 47,
	R5_GLYPH_DRIVE = 48,
	// The link button of Sendan's formatting bar (docs/design/MAIL.md):
	// two links of a chain, slanted.
	R5_GLYPH_LINK = 49,
	// The marks of a message in Sendan's list (docs/design/MAIL.md): a
	// paperclip for an attachment, a flag for a flagged message.
	R5_GLYPH_PAPERCLIP = 50,
	R5_GLYPH_FLAG = 51,
	// The glyph row of the game Doubles (docs/design/DOUBLES.md), for any
	// game: a square board of 3 x 3 cells (the board size), a cup (the
	// high scores), and three dots in a row (more). Undo and new game are
	// R5_GLYPH_UNDO and R5_GLYPH_RELOAD.
	R5_GLYPH_GRID = 52,
	R5_GLYPH_TROPHY = 53,
	R5_GLYPH_MORE = 54,
	// The glyph row of Sudoku (docs/design/SUDOKU.md), for any game: a
	// pencil on the slant (notes) and a light bulb (a hint; Patience
	// uses it too).
	R5_GLYPH_PENCIL = 55,
	R5_GLYPH_LIGHT_BULB = 56,
	// An upright playing card with a diamond pip (the moves in Patience,
	// docs/design/PATIENCE.md).
	R5_GLYPH_CARD = 57,
	// Two people, one in front of the other (Switch user in the Deskbar
	// menu, docs/design/DESKBAR-MENU.md).
	R5_GLYPH_PEOPLE = 58,
	// The list of "Play on" (docs/design/CHROMECAST.md): a TV on its foot,
	// a laptop (this computer) and a speaker box. The button of that window
	// is R5_GLYPH_AIRPLAY.
	R5_GLYPH_TV = 59,
	R5_GLYPH_COMPUTER = 60,
	R5_GLYPH_SPEAKER = 61,
	// The buttons of a player (docs/design/mediaplayer-mockup): play and
	// pause, the previous and the next one, full screen and back. Stop is
	// R5_GLYPH_SQUARE.
	R5_GLYPH_PLAY = 62,
	R5_GLYPH_PAUSE = 63,
	R5_GLYPH_PREVIOUS = 64,
	R5_GLYPH_NEXT = 65,
	R5_GLYPH_FULL_SCREEN = 66,
	R5_GLYPH_LEAVE_FULL_SCREEN = 67
};

// Draws the glyph inside `frame` of `view`, in `color`. The view's
// drawing state is the same afterwards.
void r5_glyph_draw(BView* view, r5_glyph which, BRect frame,
	rgb_color color);

// A new B_RGBA32 bitmap of side x side pixels with the glyph on a
// transparent background, or NULL. The caller deletes it.
BBitmap* r5_glyph_bitmap(r5_glyph which, float side, rgb_color color);

// Puts the glyph before the label of `button`, in the control text
// color, at the size of the button's font. Unlike r5_button_set_icon(),
// the button keeps its own width and height. Call it again after
// B_COLORS_UPDATED so the glyph takes the new text color.
status_t r5_button_set_glyph(BButton* button, r5_glyph which);

// Level glyphs: a signal strength or a battery charge, drawn in code from a
// level. The numbers are part of the call contract; add new ones at the
// end. docs/ICONS.md describes them.
enum r5_level_glyph {
	R5_LEVEL_SIGNAL = 1,
		// Four bars of rising height, left to right
	R5_LEVEL_BATTERY = 2,
		// A battery body with a cap on the right, four segments inside
	R5_LEVEL_WIFI = 3,
		// The Wi-Fi symbol: a dot and three arcs, one step each (a line
		// symbol in the pen of r5_glyph_draw(), for the Deskbar tray)
	R5_LEVEL_BATTERY_SYMBOL = 4
		// A round battery with a cap and a fill that grows in four steps
		// (a line symbol, for the Deskbar tray)
};

enum r5_level_style {
	R5_LEVEL_STYLE_NORMAL = 0,
	R5_LEVEL_STYLE_DISABLED = 1,
		// Greyed, for example while disconnected
	R5_LEVEL_STYLE_OFF = 2
		// Outlines only
};

// Draws `which` inside `frame` of `view` with `level` of its four steps
// filled (0 to 4; values outside are clamped), in `foreground`, with the
// empty steps a faint tint of it over `background`. The view's drawing
// state is the same afterwards.
void r5_level_glyph_draw(BView* view, r5_level_glyph which, BRect frame,
	int32 level, rgb_color foreground, rgb_color background,
	r5_level_style style);

// Added 30 Nov 2026 (issue #4725). Lays an overlay icon (HVIF `data` of
// `size` bytes) over the lower right of `icon`, as Haiku lays the
// preferences wrench over a preferences icon: rendered at `fraction` of the
// icon's side (1.0: the whole icon, for an overlay drawn for that, such as
// Haiku's Overlay_prefs) and blended in place with its alpha. `icon` must be
// B_RGBA32. B_BAD_VALUE otherwise; the error of BIconUtils when the data
// does not render.
status_t r5_icon_apply_overlay(BBitmap* icon, const uint8* data, size_t size,
	float fraction);

// Added 4 Dec 2026 (Tracker 2027, docs/design/TRACKER-2027.md, section 4).
// The thumbnail of the file at `path`, `side` by `side` pixels, with the
// picture in its own shape centred on transparent pixels, as an icon is: the
// Media:Thumbnail attribute where the disk keeps attributes, otherwise the R5
// thumbnail cache. A thumbnail made before the file last changed does not
// count, nor does one that draws as nothing (r5_bitmap_has_visible_pixel(),
// since 7 Dec 2026). NULL when there is none; show the file's icon then
// (r5_file_icon_bitmap()). It never makes a thumbnail. The caller deletes the
// bitmap.
BBitmap* r5_file_thumbnail_bitmap(const char* path, float side);

// Added 4 Dec 2026. Stores `bitmap` (any color space) as the thumbnail of
// the file at `path`, scaled to at most 128 pixels on its longer edge, as
// WebP: in the Media:Thumbnail attribute with Media:Thumbnail:CreationTime
// where the disk keeps attributes, otherwise in ~/config/cache/thumbnails.
// B_NOT_SUPPORTED on a network share, which gets no thumbnails.
status_t r5_file_set_thumbnail(const char* path, const BBitmap* bitmap);

// Added 7 Dec 2026. false when `bitmap` is NULL or invalid, or is B_RGBA32
// with every alpha value at 0: a picture that would draw as nothing. Then
// show the file's icon instead, and do not store it as a thumbnail. true for
// a picture in any other color space.
bool r5_bitmap_has_visible_pixel(const BBitmap* bitmap);

// Added 7 Dec 2026. A copy of `bitmap` (any color space) as an icon:
// `side` by `side` pixels, B_RGBA32, the picture in its own shape centred on
// transparent pixels, scaled by averaging the pixels under each target
// pixel. Scaled on the CPU, without app_server. NULL on bad input or no
// memory. The caller deletes the bitmap.
BBitmap* r5_bitmap_icon_scaled(const BBitmap* bitmap, float side);

// Added 7 Dec 2026. A translator ioExtension field (int32): the caller
// wants a picture whose longer side is at most this many pixels, such as a
// thumbnail. A translator that draws its picture at any size (the PDF
// translator) draws it no larger; one that decodes stored pixels (an image,
// a video frame) ignores it, and the caller scales anyway.
#define R5_TRANSLATOR_EXT_MAX_SIDE "r5:max_side"

// Added 7 Dec 2026 (reuse audit W49). For a translator that makes a
// picture: writes `bitmap` to `target` in the translator bitmap format
// (B_TRANSLATOR_BITMAP: the TranslatorBitmap header, then the bits), as
// BBitmapStream gives it. The caller keeps `bitmap` and deletes it.
// B_BAD_VALUE for a NULL or invalid bitmap or a NULL target; the error of
// the stream or B_IO_ERROR when the target takes less than all of it.
status_t r5_translator_write_bitmap(BBitmap* bitmap, BPositionIO* target);

// Added 7 Dec 2026 (reuse audit W49). The length of a song or a film as a
// media player shows it: "M:SS", or "H:MM:SS" from one hour, rounded to the
// nearest second. Video thumbnails and Quick preview use it, so both show
// the same. Writes into `buffer` and returns it, like Haiku's
// string_for_size().
const char* r5_media_length_string(bigtime_t length, char* buffer,
	size_t bufferSize);

// Added 7 Dec 2026 (reuse audit W49). The R5 thumbnail cache of the person
// running the program: ~/config/cache/thumbnails. With `create` the folder
// is made, mode 0700, when it is not there. B_OK with the folder in `path`.
status_t r5_thumbnail_cache_directory(BPath& path, bool create);


// Added 10 Dec 2026 (Settings, Online accounts). As
// r5_icon_apply_overlay(), in the chosen corner: the Online accounts page
// lays People over the lower left of the Locale globe, where the wrench
// would be on the right. r5_icon_apply_overlay() is this call with
// R5_ICON_CORNER_BOTTOM_RIGHT.
enum r5_icon_corner {
	R5_ICON_CORNER_TOP_LEFT		= 0,
	R5_ICON_CORNER_TOP_RIGHT	= 1,
	R5_ICON_CORNER_BOTTOM_LEFT	= 2,
	R5_ICON_CORNER_BOTTOM_RIGHT	= 3
};

status_t r5_icon_apply_overlay_at(BBitmap* icon, const uint8* data,
	size_t size, float fraction, r5_icon_corner corner);


// Added 24 Dec 2026 (display scaling, docs/design/SCALING.md, phase 3).

// On a desktop larger than 100 % a bitmap is enlarged. A sharp picture is the
// same picture made with more pixels, which app_server draws in the bitmap's
// place. The bitmap keeps its size, so a layout and DrawBitmap() stay as they
// are. Every call above that makes a bitmap gives it one, and so does
// BIconUtils::GetVectorIcon(). These calls are for a picture a program makes
// itself.

// The sharp picture is shown as long as the bitmap has the pixels it had when
// it got it. A program that writes into the bitmap afterwards shows what it
// wrote, enlarged. A copy (new BBitmap(bitmap)) and an archive have none.

// How much larger to make it: the largest scale of the screens in use, 1 at
// 100 % and in a program without app_server. Cheap: no message. After
// B_SCREEN_CHANGED, make the pictures again.
float r5_sharp_scale();

// Gives `bitmap` its sharp picture, after both were drawn: the same color
// space, floorf(width * r5_sharp_scale()) by floorf(height * ...) pixels, and
// neither with B_BITMAP_ACCEPTS_VIEWS. The call takes `sharp` over, also when
// it fails. NULL takes the one it has away.
status_t r5_bitmap_set_sharp(BBitmap* bitmap, BBitmap* sharp);

// The sharp picture of `bitmap`, or NULL when it has none or was changed
// since. It belongs to the bitmap; do not write into it.
const BBitmap* r5_bitmap_sharp(const BBitmap* bitmap);

// Gives `to` a copy of the sharp picture of `from`, a bitmap with the same
// pixels: after an ImportBits(), or after a change of the scale, when a
// program made its icon again and keeps the bitmap other threads may be
// drawing. B_BAD_VALUE when the pixels are not the same; then nothing changes.
status_t r5_bitmap_copy_sharp(const BBitmap* from, BBitmap* to);

// A copy of `bitmap` with a copy of its sharp picture, or NULL. The caller
// deletes it. For a view that keeps a bitmap of its own.
BBitmap* r5_bitmap_copy(const BBitmap* bitmap);

// As r5_bitmap_copy(), with `change` called for every pixel (blue, green, red,
// alpha) of the copy and of its sharp picture: a gray or a faded icon.
// B_RGBA32 only; NULL for another color space.
BBitmap* r5_bitmap_copy_changed(const BBitmap* bitmap,
	void (*change)(uint8* pixel, void* data), void* data);


#endif
