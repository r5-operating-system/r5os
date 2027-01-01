# Icons

The Wave Pebble, the Deskbar button, the boot splash, and the boot-volume badge are the product mark. Their files, colors, and the generator are in [BRAND-GUIDE.md](BRAND-GUIDE.md). This page is the icon library, not that mark.

Public helpers for a bitmap or a button icon. They live in the shared library `libr5icons.so`. The screen picture is a different library, `libr5ui.so`, described in `docs/LIBR5.md`.

## For developers

The source is `distro/icons`. `scripts/apply-icons.py` copies it to `src/preferences/r5icons`, copies the header to `headers/os/interface/R5Icons.h`, and adds `libr5icons.so` to `HaikuImageGetSystemLibs` for the regular image and the minimum image. `scripts/apply-settings.py` runs that same step, because Settings links the library.

Include `<R5Icons.h>`. In a Jamfile, link the library by its file name:

```
Application Example :
	Example.cpp
	: be libr5icons.so [ TargetLibstdc++ ]
	;
```

`SubInclude` for `src preferences r5icons` has to come before the program that links it. `apply-icons.py` puts that include in `src/preferences/Jamfile`.

On a running system the file is `/system/lib/libr5icons.so`. The soname is `libr5icons.so`, with no version suffix, the same way `libbe.so` is named. The regular image and the minimum image both install it. A program that is linked against it will not start if that file is missing.

The C++ is MIT, so any application can link this library. Code added to it must be MIT-compatible. The four navigation pictures and the mail folder, queries folder and Trash (added 9 Dec 2026) are unmodified Tracker HVIF and stay under the Open Tracker license (`distro/icons/TRACKER_ICON_NOTICE.txt`). The open and closed locks are unmodified Haiku artwork, `Action_Login` and `Action_Logout`, under the MIT license (`distro/icons/HAIKU_ICON_NOTICE.txt`). Do not put a license header on `standard_icons.inc` or `lock_icons.inc`. Do not move these calls into `libbe`. `libbe` stays MIT. A program that does not link `libr5icons.so` is unchanged.

Adding a function, or a new `r5_icon` value at the end of the enum, keeps old programs working. Changing a function’s arguments, removing a function, or renumbering an icon breaks programs already built against this soname. Do that only with a written note in this file and in `CHANGELOG.md`.

The devel package lists every library from `HaikuImageGetSystemLibs` and every header under `headers/os`. A build of `haiku_devel.hpkg` therefore picks up `libr5icons.so` and `R5Icons.h` without a separate file list.

These calls do not open Tracker, and they do not read `libtracker.so`. Tracker’s resource ids are not a public interface. A program that needs an arrow or a home picture calls the function below and passes one of the names.

The preferences wrench is not used in R5: Settings took it off its icons on 31 Dec 2026 (owner).

## Overlays

`status_t r5_icon_apply_overlay(BBitmap* icon, const uint8* data, size_t size, float fraction)` (added 30 Nov 2026, issue #4725) lays an overlay icon over the lower right of a `B_RGBA32` icon: the HVIF `data` is rendered at `fraction` of the icon's side and blended with its alpha. Use 1.0 for an overlay drawn for the whole icon (such as Haiku's `Overlay_prefs`), a smaller fraction for a whole icon used as a badge. The overlay is a real Haiku icon, unmodified: the Printers page lays `HaikuDepot_StarBlue` (`distro/settings/default_star.inc`, MIT, `distro/icons/HAIKU_ICON_NOTICE.txt`) at 0.5 over the default printer's picture. Overlay the bitmap before handing it on (`BCardStripItem::SetPicture()` copies it). `r5_icon_apply_overlay_at(icon, data, size, fraction, corner)` (added 10 Dec 2026) is the same in a chosen corner, `R5_ICON_CORNER_TOP_LEFT`, `_TOP_RIGHT`, `_BOTTOM_LEFT` or `_BOTTOM_RIGHT`: the Settings page Online accounts lays Haiku's People icon (`application/x-vnd.Be-PEPL`) at 0.5 over the lower left of the Locale globe (`application/x-vnd.Haiku-Locale`) (owner, 9 Dec 2026).

## Thumbnails

Added 4 Dec 2026 (Tracker 2027, `docs/design/TRACKER-2027.md`, section 4). One store for the small picture of a file's contents, shared by Tracker, the file panel and any other program.

`BBitmap* r5_file_thumbnail_bitmap(const char* path, float side)` returns a square `B_RGBA32` bitmap of `side` pixels: the stored thumbnail, scaled and centred. The caller owns the bitmap. `NULL` when there is no thumbnail (or `path` cannot be read); show the file's icon then, from `r5_file_icon_bitmap()`. Returning `NULL` rather than the icon lets a caller such as Tracker tell the two apart.

`status_t r5_file_set_thumbnail(const char* path, const BBitmap* bitmap)` stores `bitmap` as the thumbnail of `path`, scaled down to at most 128 pixels and saved as WebP.

`bool r5_bitmap_has_visible_pixel(const BBitmap* bitmap)` (added 7 Dec 2026) is false for a missing or invalid bitmap, or a `B_RGBA32` bitmap whose alpha is 0 everywhere: a picture that draws as nothing. Such a picture is no thumbnail: `r5_file_thumbnail_bitmap()` returns `NULL` for a stored one, Tracker shows the file's icon instead, and the thumbnailer helper and Writan do not store it (the helper makes the thumbnail again).

- Where it goes: on a disk that keeps attributes and is writable, in Haiku's own attributes `Media:Thumbnail` (WebP) and `Media:Thumbnail:CreationTime` (`int64` seconds), so Haiku programs see the same picture. On a disk without attributes or a read-only disk (FAT, exFAT, NTFS, a CD), in `~/config/cache/thumbnails/<hash>.webp`, where the hash covers path, size and modification time. On a network share nothing is stored: `B_NOT_SUPPORTED`.
- A thumbnail counts only while its creation time is later than the file's modification time (Haiku's rule). A changed file shows its icon until a new thumbnail is made.
- The cache is kept under 512 MB: when it grows past that, the oldest files go until it is at three quarters.
- These calls do not make thumbnails. Tracker has the helper `thumbnailer` (`application/x-vnd.R5-Thumbnailer`, `/system/servers/r5_thumbnailer`) make them: it turns a file into a bitmap with the Translation Kit and stores it with `r5_file_set_thumbnail()`, so a broken file can only crash the helper.
- `BBitmap* r5_bitmap_icon_scaled(const BBitmap* bitmap, float side)`, added 7 Dec 2026, scales any bitmap to a square `B_RGBA32` bitmap of `side` pixels, kept in proportion and centred, on the CPU without app_server. The caller owns the result; `NULL` on bad input. It is the scaling the thumbnail store uses, so a picture read from Haiku's `Media:Thumbnail` attribute by another program looks the same as one from `r5_file_thumbnail_bitmap()`. Tracker uses it for the attribute it reads itself.
- Added 7 Dec 2026: `r5_thumbnail_cache_directory(path, create)` is the cache folder (`~/config/cache/thumbnails`, mode 0700) that the store and the helper share; `r5_translator_write_bitmap(bitmap, target)` writes a picture as `B_TRANSLATOR_BITMAP` for a thumbnail translator; `r5_media_length_string(length, buffer, size)` is the `M:SS` or `H:MM:SS` label on a video thumbnail. `docs/LIBR5.md`, "Thumbnails".
- `R5_TRANSLATOR_EXT_MAX_SIDE` (`"r5:max_side"`, `int32`), added 7 Dec 2026, is an `ioExtension` field for `BTranslatorRoster::Translate()`: the caller wants a picture no larger than that many pixels on its longer side. A translator that draws at any size (the PDF translator) draws it that small, which is much faster for a thumbnail; one that decodes stored pixels ignores it, so the caller still scales. The thumbnail helper passes 256.
- The translators that make a picture of a file that is not a picture are ordinary Translation Kit translators, so ShowImage and every other program get the same pictures: video frames (`distro/icons/videoframe`), the first page of a PDF (`distro/icons/pdf`, on PDFium; another page through `B_TRANSLATOR_EXT_DOCUMENT_INDEX`, the page count in `B_TRANSLATOR_EXT_DOCUMENT_COUNT`, as Haiku's TIFF translator), and the picture inside an ODT or DOCX file. The helper adds the format label of a document (the colours under "Document icons") and the film edge of a video.

## Sharp 1:1 drawing rule

`icon_pixels()` inside `libr5icons.so` truncates a fractional `side` to `(int32)side` and stays as shipped. To keep icons sharp without nearest-neighbour staircase edges or bilinear blur:

1. Compute the target size as a whole number first (`roundf(u * N)`).
2. Render the `B_RGBA32` bitmap at that exact size with `r5_vector_icon_bitmap()` / `r5_mime_icon_bitmap()` / `r5_icon_bitmap()`.
3. Draw it 1:1 at a whole-pixel origin with `r5_draw_bitmap_1to1()` (`<R5UI.h>`) or `DrawBitmap(bitmap, BPoint(floorf(x), floorf(y)))` with `B_OP_ALPHA` and `B_PIXEL_ALPHA` / `B_ALPHA_OVERLAY` — never pass a destination `BRect` of another size (a Haiku `BRect` of width `W` covers `W + 1` pixels).
4. Re-render the bitmap on `B_FONTS_UPDATED`, and on `B_SCREEN_CHANGED` for another scale of the desktop, rather than scaling the previous bitmap.

The size stays the size in the program's own units. On a larger desktop (Scale in Settings, Display) the bitmap has a sharp picture beside it, so do not multiply `side` by the scale.

## Sharp pictures

Added 24 Dec 2026, at the end of `<R5Icons.h>` (`docs/design/SCALING.md`, "Phase 3 as built"). A sharp picture is the same picture with more pixels. It belongs to a bitmap, and app_server draws it in the bitmap's place while the desktop is larger than 100 %. Every call here that makes an icon or a glyph gives the bitmap one, `r5_pebble_bitmap()` and `BIconUtils::GetVectorIcon()` too. Most programs need none of these calls.

| Call | What it does |
|---|---|
| `float r5_sharp_scale()` | How much larger a sharp picture is made: the largest scale of the screens in use. 1 at 100 % and without app_server. It reads shared memory, so it can be asked for every icon. A cache of icons keeps it beside the size. |
| `status_t r5_bitmap_set_sharp(BBitmap* bitmap, BBitmap* sharp)` | Gives a picture you drew yourself its sharp one, after both were drawn. The same colour space, `floorf(width * r5_sharp_scale())` wide, the height likewise, and neither with `B_BITMAP_ACCEPTS_VIEWS`. It takes `sharp` over, also when it fails. `NULL` takes the sharp picture away. |
| `const BBitmap* r5_bitmap_sharp(const BBitmap* bitmap)` | The sharp picture, or `NULL` when there is none or the bitmap was changed since. It belongs to the bitmap. |
| `status_t r5_bitmap_copy_sharp(const BBitmap* from, BBitmap* to)` | Gives `to` a copy of the sharp picture of `from`. The pixels of both must be the same, else `B_BAD_VALUE`. For after an `ImportBits()`, and for a bitmap that has to stay where it is because other threads draw it. |
| `BBitmap* r5_bitmap_copy(const BBitmap* bitmap)` | A copy with its sharp picture. `new BBitmap(bitmap)` copies without it. |
| `BBitmap* r5_bitmap_copy_changed(const BBitmap* bitmap, void (*change)(uint8* pixel, void* data), void* data)` | A copy with every pixel changed, also in the sharp picture: a grey or a faded icon. `B_RGBA32` only. |

A program may still write into the bitmap. app_server compares the pixels at each drawing and shows what the program wrote, enlarged.

## Predefined icons

| Name | Value | Picture |
|---|---|---|
| `R5_ICON_BACK` | 1 | Tracker’s back arrow (`R_ResBackNav`) |
| `R5_ICON_FORWARD` | 2 | Tracker’s forward arrow (`R_ResForwNav`) |
| `R5_ICON_UP` | 3 | Tracker’s up arrow (`R_ResUpNav`) |
| `R5_ICON_HOME` | 4 | The house Tracker draws on the home folder (`R_HomeDirIcon`) |
| `R5_ICON_UNLOCKED` | 5 | Haiku's open lock (`Action_Login`) |
| `R5_ICON_LOCKED` | 6 | Haiku's closed lock (`Action_Logout`) |
| `R5_ICON_MAIL_FOLDER` | 7 | The folder with a letter Tracker draws on the mail folder (`R_MailDirIcon`). Added 9 Dec 2026 for Sendan |
| `R5_ICON_QUERY_FOLDER` | 8 | The folder with a magnifier Tracker draws on the queries folder (`R_QueryDirIcon`). Added 9 Dec 2026 for Sendan |
| `R5_ICON_TRASH` | 9 | Tracker's empty Trash (`R_TrashIcon`). Added 9 Dec 2026 for Sendan |
| `R5_ICON_DOCUMENTS_FOLDER` | 10 | The Documents folder of a home. Added 10 Dec 2026, see "Standard folder icons" |
| `R5_ICON_PICTURES_FOLDER` | 11 | The Pictures folder. Added 10 Dec 2026 |
| `R5_ICON_VIDEOS_FOLDER` | 12 | The Videos folder. Added 10 Dec 2026 |
| `R5_ICON_MUSIC_FOLDER` | 13 | The Music folder. Added 10 Dec 2026 |
| `R5_ICON_SHARED_FOLDER` | 14 | The Shared folder, for everyone on this computer. Added 23 Dec 2026, see "Standard folder icons" |

The numbers are part of the contract. Do not change a number that already shipped. A new predefined icon is added at the end of `enum r5_icon`, with the next number, the unmodified picture, and a row in this table.

The bytes for 1–4 are unmodified HVIF from `src/kits/tracker/TrackerIcons.rdef`, stored in `distro/icons/standard_icons.inc`. The Open Tracker notice is `distro/icons/TRACKER_ICON_NOTICE.txt`. The lock bytes are unmodified HVIF in `distro/icons/lock_icons.inc`. The MIT notice is `distro/icons/HAIKU_ICON_NOTICE.txt`. Do not put a license header on either byte file. The C++ around the bytes is MIT.

```cpp
BBitmap* icon = r5_icon_bitmap(R5_ICON_BACK, 16);
if (icon != NULL) {
	// draw icon, then delete it
	delete icon;
}
```

`r5_icon_bitmap()` returns a new `B_RGBA32` bitmap, or `NULL` when the name is unknown or the side is below 1. The caller deletes the bitmap. `side` is the edge in pixels.

## Any other icon

Three calls take an icon the program already knows. Each returns a new bitmap of the requested side, or `NULL`. The caller deletes it.

- `r5_vector_icon_bitmap(data, size, side)` draws HVIF bytes. This is any vector icon the program loaded itself.
- `r5_file_icon_bitmap(path, side)` draws the icon of a file or folder through `BNodeInfo`. This is the public node API.
- `r5_mime_icon_bitmap(type, side)` draws the icon of a MIME type through `BMimeType`. Example: `"application/x-vnd.Haiku-About"`.

A file or type that has no icon returns `NULL`.

## Buttons

A text button such as Revert has a height that comes from the font. An icon button next to it has to use that same height or the row looks uneven.

Pass that height. The call makes the button a square of that height and draws the icon inside, one pixel clear of the border. It does not change the label. Leave the label empty when the button should show only the picture. `SetToolTip()` can still say “Back” or “Home”.

```cpp
float height = revert->PreferredSize().height;
r5_button_set_icon(back, R5_ICON_BACK, height);
r5_button_set_icon(home, R5_ICON_HOME, height);
r5_button_set_lock(lock, true, height);
```

`r5_button_set_lock(button, locked, height)` draws `R5_ICON_LOCKED` when `locked` is true and `R5_ICON_UNLOCKED` when it is false. It does not change the label and it does not open a password window. The caller decides what a click does. Settings uses it for the lock on the bottom row, before Revert.

The same height is accepted by:

- `r5_button_set_vector(button, data, size, height)`
- `r5_button_set_file_icon(button, path, height)`
- `r5_button_set_mime_icon(button, type, height)`

Each returns `B_OK` when the icon was set. The button is still resized to the square when the pointer is valid, including when the picture itself could not be loaded, so the row does not jump. A `NULL` button or a height below 1 returns `B_BAD_VALUE` and does not resize.

Settings links `libr5icons.so` and calls `r5_button_set_lock()` for the lock, after the plain font is applied, so the height matches Revert and Defaults.

## Line glyphs

Haiku's icon set has no power symbol, no circular arrow, no clock face for a small label, and no eye. For those, `libr5icons.so` draws a line glyph in code. A glyph has one color, given by the caller, so it follows the text color and dark mode. It is drawn on a 24 by 24 grid with round line ends. A ring is drawn as one line through the same coordinates as a straight line, so the stem of the power symbol sits exactly in the middle of its ring. These are small symbols beside text, not icons in the Haiku style; a full icon still comes from Haiku's HVIF set.

| Glyph | Number | Picture |
|---|---|---|
| `R5_GLYPH_POWER` | 1 | A ring open at the top, with a short stem |
| `R5_GLYPH_RESTART` | 2 | A ring open at the right, with an arrow head at the top |
| `R5_GLYPH_CLOCK` | 3 | A clock face with two hands |
| `R5_GLYPH_EYE` | 4 | An open eye (show the password) |
| `R5_GLYPH_EYE_OFF` | 5 | The eye with a line through it (hide the password) |
| `R5_GLYPH_LOG_OUT` | 6 | An open door frame with an arrow out to the right |
| `R5_GLYPH_BLUETOOTH` | 7 | The Bluetooth rune: a stem with two arrow heads crossing it |
| `R5_GLYPH_CROSS` | 8 | A cross of two diagonal lines (the lower face button of a PlayStation-style game controller) |
| `R5_GLYPH_CIRCLE` | 9 | A ring (the right face button) |
| `R5_GLYPH_SQUARE` | 10 | A square outline (the left face button) |
| `R5_GLYPH_TRIANGLE` | 11 | A triangle outline, point up (the upper face button) |
| `R5_GLYPH_WIFI` | 12 | The Wi-Fi symbol: a dot and three arcs (a tray symbol, below) |
| `R5_GLYPH_VOLUME` | 13 | A filled speaker with one sound wave |
| `R5_GLYPH_VOLUME_OFF` | 14 | The speaker with a cross where the wave was (muted) |
| `R5_GLYPH_NETWORK` | 15 | Three boxes on a wire (a wired network); boxes of 7, so they stay open at tray size |
| `R5_GLYPH_NETWORK_OFF` | 16 | The same with a slash through it (no connection) |
| `R5_GLYPH_AIRPLAY` | 17 | A screen open at the bottom, with a triangle under it |
| `R5_GLYPH_MAIL` | 18 | An envelope |
| `R5_GLYPH_MAIL_NEW` | 19 | A smaller envelope with a filled dot at its corner (new mail) |
| `R5_GLYPH_SUN` | 20 | A ring with eight short rays (the Light button of the Theme page, 23 Nov 2026) |
| `R5_GLYPH_MOON` | 21 | A crescent (the Dark button of the Theme page, 23 Nov 2026) |
| `R5_GLYPH_BACK` | 22 | A chevron pointing left (Aomi back, 25 Nov 2026) |
| `R5_GLYPH_FORWARD` | 23 | A chevron pointing right |
| `R5_GLYPH_RELOAD` | 24 | A ring open at the upper right, with an arrow head |
| `R5_GLYPH_STAR` | 25 | A five-point star (bookmark) |
| `R5_GLYPH_DOWNLOAD` | 26 | An arrow down into a tray |
| `R5_GLYPH_MENU` | 27 | Three horizontal lines |
| `R5_GLYPH_LOCK` | 28 | A padlock |
| `R5_GLYPH_SEARCH` | 29 | A circle and a handle |
| `R5_GLYPH_MASK` | 30 | A domino mask (a private window) |
| `R5_GLYPH_PLUS` | 31 | A plus |
| `R5_GLYPH_HOME` | 32 | A house |
| `R5_GLYPH_UNDO` | 33 | An arrow to the left with a hook back under it (Writan) |
| `R5_GLYPH_REDO` | 34 | The mirror image of Undo |
| `R5_GLYPH_ALIGN_LEFT` | 35 | Four lines, the short ones at the left |
| `R5_GLYPH_ALIGN_CENTER` | 36 | Four lines, the short ones in the middle |
| `R5_GLYPH_ALIGN_RIGHT` | 37 | Four lines, the short ones at the right |
| `R5_GLYPH_ALIGN_JUSTIFY` | 38 | Four lines of the same length |
| `R5_GLYPH_BULLETED_LIST` | 39 | Three dots, each with a line |
| `R5_GLYPH_NUMBERED_LIST` | 40 | A 1 and a 2 beside three lines |
| `R5_GLYPH_TABLE` | 41 | A box with two rows and a column line |
| `R5_GLYPH_IMAGE` | 42 | A frame with a sun and hills |
| `R5_GLYPH_HIGHLIGHT` | 43 | A marker over a line; the program draws the colour under it |
| `R5_GLYPH_PANEL` | 44 | A window with a panel at the right |
| `R5_GLYPH_PREVIEW` | 45 | The two squares of the zoom box, the front one at the lower right (Tracker's preview button, 4 Dec 2026) |
| `R5_GLYPH_KEYBOARD` | 46 | A keyboard: the body, two rows of four keys and the space bar (the keyboard item of the installer's Deskbar pill, 7 Dec 2026) |
| `R5_GLYPH_TERMINAL` | 47 | A screen with a ">" prompt and a cursor line (the Terminal item of the recovery pill, 8 Dec 2026) |
| `R5_GLYPH_DRIVE` | 48 | A drive with a slot and its light (the DriveSetup item of the recovery pill, 8 Dec 2026) |
| `R5_GLYPH_LINK` | 49 | Two links of a chain on the diagonal (the link button of Sendan's formatting bar, 9 Dec 2026) |
| `R5_GLYPH_PAPERCLIP` | 50 | An upright paperclip (a message with an attachment in Sendan's list, 9 Dec 2026) |
| `R5_GLYPH_FLAG` | 51 | A pole with a notched pennant (a flagged message in Sendan's list, 9 Dec 2026) |
| `R5_GLYPH_GRID` | 52 | A square of 3 x 3 cells (the board size in Doubles, 15 Dec 2026) |
| `R5_GLYPH_TROPHY` | 53 | A cup with two handles on a stem and a foot (the high scores in Doubles, 15 Dec 2026) |
| `R5_GLYPH_MORE` | 54 | Three dots in a row (more, such as About, in Doubles, 15 Dec 2026) |
| `R5_GLYPH_PENCIL` | 55 | A pencil on the slant, point at the lower left (notes in Sudoku, 15 Dec 2026) |
| `R5_GLYPH_LIGHT_BULB` | 56 | A light bulb with its screw base (a hint in Sudoku and Patience, 15 Dec 2026) |
| `R5_GLYPH_CARD` | 57 | An upright playing card with a diamond pip (the moves in Patience, 16 Dec 2026) |
| `R5_GLYPH_PEOPLE` | 58 | Two people, one in front of the other (Switch user in the Deskbar menu, 18 Dec 2026) |
| `R5_GLYPH_TV` | 59 | A screen on a foot (a TV in the window "Play on", 30 Dec 2026) |
| `R5_GLYPH_COMPUTER` | 60 | A laptop ("This computer" in "Play on", 30 Dec 2026) |
| `R5_GLYPH_SPEAKER` | 61 | A speaker box (a device with sound only in "Play on", 30 Dec 2026) |
| `R5_GLYPH_PLAY` | 62 | A triangle to the right (play, MediaPlayer, 31 Dec 2026) |
| `R5_GLYPH_PAUSE` | 63 | Two upright lines (pause, MediaPlayer, 31 Dec 2026) |
| `R5_GLYPH_PREVIOUS` | 64 | A triangle to the left against a line (the previous song or film, MediaPlayer, 31 Dec 2026) |
| `R5_GLYPH_NEXT` | 65 | A triangle to the right against a line (the next one, MediaPlayer, 31 Dec 2026) |
| `R5_GLYPH_FULL_SCREEN` | 66 | Four corners to the outside (full screen, MediaPlayer, 31 Dec 2026) |
| `R5_GLYPH_LEAVE_FULL_SCREEN` | 67 | Four corners to the middle (leave full screen, MediaPlayer, 31 Dec 2026) |

The numbers are part of the contract, the same as `r5_icon`. A new glyph is added at the end of `enum r5_glyph`, with a row in this table.

The tray glyphs (Bluetooth, Wi-Fi, Volume, Network, AirPlay, Mail) are drawn with a line of 1.6 on the 24 grid, one weight for the Deskbar tray; the other glyphs with 2.2 (23 Nov 2026).

A glyph is painted four times as large into a bitmap and then averaged down, so rings and slanted lines are smooth at button size (2 Dec 2026). The line keeps the weight of the grid, at least one pixel. The glyph is moved so its center lies on a pixel center when the line is an odd number of pixels wide, and straight horizontal and vertical lines are put on the pixel grid, so they stay sharp. The arrow head of `R5_GLYPH_RESTART` is a filled triangle. A glyph drawn straight into a view, when the bitmap cannot be made, is not snapped.

- `r5_glyph_draw(view, which, frame, color)` draws into a view. The view's state is the same afterwards.
- `r5_glyph_bitmap(which, side, color)` returns a new `B_RGBA32` bitmap with the glyph on a transparent background. The caller deletes it.
- `r5_button_set_glyph(button, which)` puts the glyph before the label, in `B_CONTROL_TEXT_COLOR`, at the size of the button's font. Unlike `r5_button_set_icon()`, it does not make the button square. Call it again after `B_COLORS_UPDATED`.

```cpp
restart->SetFont(&font);
r5_button_set_glyph(restart, R5_GLYPH_RESTART);
```

## Level glyphs

A level glyph shows how full something is: a signal strength or a battery charge. Wi-Fi and Bluetooth draw it with the same call, so the two look alike. It has four steps. The filled steps are in the foreground color; the empty ones are a faint tint of it over the background, so it follows the text color and dark mode.

| Glyph | Number | Picture |
|---|---|---|
| `R5_LEVEL_SIGNAL` | 1 | Four bars of rising height, left to right |
| `R5_LEVEL_BATTERY` | 2 | A battery body with a cap on the right and four segments inside |
| `R5_LEVEL_WIFI` | 3 | The Wi-Fi symbol, a line symbol: the dot and the three arcs are the four steps (a tray symbol, below) |
| `R5_LEVEL_BATTERY_SYMBOL` | 4 | A round battery with a cap line and a fill that grows in four steps, a line symbol (a tray symbol, below) |

| Style | Number | Look |
|---|---|---|
| `R5_LEVEL_STYLE_NORMAL` | 0 | Filled steps in the foreground color |
| `R5_LEVEL_STYLE_DISABLED` | 1 | Greyed, for example while disconnected |
| `R5_LEVEL_STYLE_OFF` | 2 | Outlines only |

The numbers are part of the contract, the same as `r5_glyph`. A new level glyph or style is added at the end, with a row here.

- `r5_level_glyph_draw(view, which, frame, level, foreground, background, style)` draws into a view, with `level` of the four steps filled; a level below 0 or above 4 is clamped. The view's state is the same afterwards.

`DrawWiFiSignalBars()` in `<R5WiFiGlyphs.h>` calls it with `R5_LEVEL_SIGNAL`; its bars are the same pixels as before the move. `libr5wifi.so` and NetworkStatus link `libr5icons.so` for it.

```cpp
r5_level_glyph_draw(this, R5_LEVEL_BATTERY, frame, 3,
	ui_color(B_LIST_ITEM_TEXT_COLOR), ui_color(B_LIST_BACKGROUND_COLOR),
	R5_LEVEL_STYLE_NORMAL);
```

## On-screen level icons

The level window of `osd_server` (the volume, brightness, microphone and keyboard light keys) shows one icon left of its bar. They are HVIF resources in `distro/rest/src/servers/osd/osd_server.rdef`, named `volume`, `volume-muted`, `brightness`, `brightness-off`, `microphone-on`, `microphone-off` and `keyboard-light-0` to `keyboard-light-2`, drawn with `r5_vector_icon_bitmap()` at the size they are shown.

`scripts/generate-level-icons.py` writes them between its two markers in the rdef; `--check` fails when the rdef differs. Do not edit those lines by hand. The volume icon is Haiku's round Speaker (`distro/rest/src/servers/osd/icons/haiku-speaker.svg`, the export of Haiku's `Speaker` icon), unchanged, with Haiku's red cross from Speaker Box Muted when muted; `microphone-off` has the same cross, the same size and place (every level icon has one cross); the bar next to it shows how loud, as the bar next to the sun shows how bright (owner, 14 Dec 2026). The others are drawn in the same style: a yellow body with a dark outline. A change of shape goes through the script and the owner.

## Tray symbols

Added 22 Nov 2026 for the Deskbar style Default (R5) (`docs/design/DESKBAR-STYLES.md`, step 5). In Default (R5), R5's own tray items draw a plain line symbol in one colour, the Deskbar text colour (`#1d2a40` on the light glass), with the tray line of 1.6 on the 24 grid (see Line glyphs), at the size of the item and on the baseline of the clock. No colours of their own: no green, no red, no coloured fills, no bevels. A state shows in the shape: fewer arcs, an empty battery, a cross through the speaker, a slash through the network, a dot on the envelope. Only a warning may use a colour: the battery under 15 % that is not charging is drawn in `B_FAILURE_COLOR`. In Classic (Haiku) every tray item draws its own icon as before. Application icons are never changed: they stay the real Haiku icons.

How an item knows the style: Deskbar sets it in its own process with `r5_set_deskbar_tray_style()` (`<R5UI.h>`, libr5ui), and sends `R5_DESKBAR_TRAY_STYLE_CHANGED` (`'r5ts'`, with int32 `"style"` and the colour `"color"`) to every tray view when it changes. A tray item is a replicant inside Deskbar, so it reads the same value with `r5_deskbar_tray_style()` and `r5_deskbar_tray_color()` when it draws; outside Deskbar (in its own program) the style is always classic. A view that does not know the message ignores it, as any `BView` does, so `BDeskbar` and `instantiate_deskbar_item` are unchanged and other programs' items keep drawing themselves.

| Item | Symbol in Default (R5) |
|---|---|
| Network, wired | `R5_GLYPH_NETWORK`, `R5_GLYPH_NETWORK_OFF` when it is down |
| Network, Wi-Fi | `R5_LEVEL_WIFI` with the lit arcs (1 while connecting, 0 when off) |
| Volume (desklink) | `R5_GLYPH_VOLUME`, `R5_GLYPH_VOLUME_OFF` when muted |
| Battery (PowerStatus) | `R5_LEVEL_BATTERY_SYMBOL`, the fill in four steps; the label in the tray colour |
| Bluetooth | `R5_GLYPH_BLUETOOTH` in the tray colour, faint when off |
| Play on (a TV and AirPlay) | `R5_GLYPH_AIRPLAY` |
| Mail | `R5_GLYPH_MAIL`, `R5_GLYPH_MAIL_NEW` with new mail |
| ProcessController | its bars, in the tray colour, the empty part a faint tint of it |

```cpp
void
MyTrayView::Draw(BRect)
{
	if (r5_deskbar_tray_style() == R5_TRAY_STYLE_SYMBOLS) {
		r5_glyph_draw(this, R5_GLYPH_MAIL, Bounds(),
			r5_deskbar_tray_color());
		return;
	}
	// the item's own icon
}

void
MyTrayView::MessageReceived(BMessage* message)
{
	if (message->what == R5_DESKBAR_TRAY_STYLE_CHANGED) {
		Invalidate();
		return;
	}
	BView::MessageReceived(message);
}
```

Such an item links `libr5ui.so` and `libr5icons.so`. A program for Haiku that does not do this keeps its own icon in every style.

## The pebble

The R5 wave pebble has one source (owner, 9 Dec 2026): `distro/artwork/r5-symbol.hvif`, made by `scripts/generate-r5-artwork.py`, which also writes `distro/artwork/r5-symbol.svg` from the same shape (one path, no second shape). It has no gloss line and no shadow. A program takes it from the private header `R5Pebble.h` (`distro/desktop/headers/private/interface/`, `UsePrivateHeaders interface`), which the generator writes with the same bytes, and draws it with one call:

```cpp
#include <R5Pebble.h>

BBitmap* pebble = r5_pebble_bitmap(side);	// side x side pixels
```

- `r5_pebble_bitmap()` rounds the side to whole pixels and renders the vector at exactly that size, so the pebble is sharp at every size (16, 32, 55, 132 pixels). Draw it 1:1 at a whole-pixel point (`r5_draw_bitmap_1to1()`, `BIconView`); never scale the bitmap and never cut its edge off.
- Its only movement is a fade: out and in again, like a loading screen (the start splash, the installer while it copies), or in once (About R5). It does not grow, shrink or turn.
- The boot loader cannot draw a vector. The start picture `r5-os-splash.png` and `.bgr` (58 pixels) is rendered by the same generator from the same shape, and app_server's splash copies those pixels from the screen, so the boot picture and the splash have exactly the same size.
- The About R5 program icon (`AboutSystem.rdef`) is written by `generate-r5-artwork.py --install`. The Settings program icon is no longer the pebble (owner, 19 Dec 2026; see "The Settings application icon").
- `R5Pebble.h` holds GPL-3.0-or-later artwork. It is not part of `libr5icons.so`, which stays MIT; every program that shows the pebble compiles it in, as before.
- Exception (owner, 13 Dec 2026): the 3D demo WavePebble 3D draws the pebble as a glass stone with light, shadow and motion; the mesh comes from the same generator. Its program icon (`distro/apps/pebble3d/WavePebble3D.rdef`) is the pebble in perspective (owner, 20 Dec 2026; `docs/design/ICON-PERSPECTIVE.md`, section 16, "W3"): leaning back on Haiku's floor axes, with a rim, the black line and its shadow, like R5's other program icons. Every shape is the pebble's own two paths with its own style (the face), the same gradient darker (the rim), black with a stroke (the line) or the shadow colour; only shape matrices place them, so no coordinate is drawn by hand. Before 20 Dec 2026 it was the flat pebble with a soft light at the bottom. `generate-r5-artwork.py --install` writes it and `--check` compares it; `pebble-one-source` checks that it holds the pebble's style and paths. The stone of the demo is `R5Pebble3D.h`, from the same generator (`docs/design/PEBBLE-3D.md`).
- Exception (owner, 23 Dec 2026): Tracker's icons of the system folder and the boot disk show the pebble of the WavePebble 3D icon, smaller; see "The system folder, Downloads and the boot disk". `pebble-one-source` checks that they hold the pebble's style and paths.
- No other file in `distro/` may hold the pebble: no HVIF bytes (binary, `0x..` array or rdef hex) and no drawing coordinates. The check `pebble-one-source` of `scripts/check-pr-policy.py` fails a pull request that adds one.

To change the pebble, change the generator or the SVG, run `python3 scripts/generate-r5-artwork.py --install` in WSL (Windows renders the text of the PNGs a little differently), and then `--check`.

## The icon view

R5's program, document, folder and device icons are drawn as Haiku draws them (Haiku Icon Guidelines; `docs/design/ICON-PERSPECTIVE.md`). Line glyphs, tray symbols, level icons and badges are flat and are not covered. The pebble keeps its own rule ("The pebble"). Lengths are units of HVIF's 64 grid.

1. **View.** Seen from above and to the left of the object's front corner. Edges on the floor from that corner: to the left 1 unit up per 2 units (26.57°), to the right 1 unit up per 1 unit (45°). Vertical edges are exactly vertical. Other edges may lean up to 8° more for perspective, the same way within one icon. A sheet lying on the floor uses the same two axes, either way round.
2. **Light.** From the upper left. Faces towards the viewer are lighter at the top, top faces lighter on the left, right-hand faces are the darkest.
3. **Shadow.** The object's shape cast on the floor, straight to the right. One black shape at 35 to 50 % (R5's own icons: alpha 104, 41 %), not cut off at the edge of the grid.
4. **Outline.** Black around the whole object, 2 units wide, 1 px at 32. Inner lines only where parts overlap.
5. **Color.** No color with one channel full and the others empty. Light ends pastel, shade still saturated.
6. **Size.** Drawn for 32 px, looked at in 16 and 64 px too. The longest side is 56 to 64 units and the object stands on a floor at 60 to 64.
7. **Gloss.** Only on curved glass or metal.

Icon-O-Matic measures this while you draw: Settings › Check shows the panel. A warning is advice; it never stops a save. These are its numbers, at the top of `distro/rest/src/apps/icon-o-matic/IconCheck.cpp`; change both together.

| Row | Measured | Warns |
|---|---|---|
| Outline | The dark share of the object's edge at 32 px | Under 90 % |
| Shadow direction | How far the dark see-through shapes reach past the solid ones | No shadow, or more than 1 unit further left than right |
| Shadow strength | The highest alpha of those shapes | Under 30 % or over 60 % |
| Pure colors | The share of the picture at 64 px in such a color | Over 2 % |
| Floor axes | The share of the straight slanted edges of 4 units or longer within 4° of an axis | Under 5 % |
| Size | The longest side of the solid part at 64 px | Under 56 |

All 29 Haiku icons of the design document pass. Of the 21 icons in `icons/`, nine are smaller than 56 and Login's outline warns too (the line round its padlock is thin at 32 px: 71 % in the Python measurement, 56 % as R5 draws it). The direction of the light, the height of the floor and gloss are not measured: numbers do not judge them reliably.

## The NVMe drive icon

An NVMe drive has an icon of its own (owner, 20 Dec 2026; `docs/design/ICON-PERSPECTIVE.md`, section 15): an M.2 drive lying on the floor, a green board with its gold contacts under an aluminium heat spreader, drawn with `scripts/floor_icon.py`. The NVMe driver hands it out for `B_GET_VECTOR_ICON` (`kDriveIcon` in `nvme_disk.cpp`); `scripts/generate-nvme-icon.py` writes it, `--check` compares. Other disk drivers keep Haiku's hard disk. The driver still names `devices/drive-harddisk` for `B_GET_ICON_NAME`; the image ships no icon by that name, so `get_device_icon()` falls back to the driver's vector icon.

Tracker shows it on the desktop and in its windows for a volume on `/dev/disk/nvme/` (and for the boot disk when it is one) from its own copy, `distro/desktop/src/kits/tracker/r5_nvme_drive_icon.h`, which the same generator writes: disk nodes are `0600` root (`docs/MULTIUSER.md`), so Tracker, running as the session's account, cannot open the device to ask the driver (`BVolume::GetIcon()`). Other drives keep R5's drive icon. DriveSetup started by an account cannot ask the driver either and shows its default picture.

## The flat screen and Personalization

The Screen program's icon is a flat screen on a stand (owner, 20 Dec 2026; `docs/design/ICON-PERSPECTIVE.md`, section 17, "F1"), in place of Haiku's CRT monitor. It is the vector_icon of `distro/rest/src/preferences/screen/Screen.rdef`, Haiku's file copied with the icon in an MIT snippet. Settings (the Display page), Information, Device Manager and Workspaces show the Screen program's icon by its signature, so they all show the flat screen.

The Personalization category of Settings has its own icon, F4: the same screen with a window with a yellow tab and colour swatches, in place of Haiku's Appearance glasses (`kPersonalizationIcon` in `distro/settings/personalization_icon.inc`, through the `icon` field of `kCategories` in `SettingsWindow.cpp`). The Appearance program keeps its own icon.

The Touch screen page of Settings has an icon of its own too (owner, 25 Dec 2026, #5671): the same screen with a white hand, one finger on a ring on the glass (`kTouchscreenIcon` in `distro/settings/touchscreen_icon.inc`, drawn by `module_page_icon()` in `SettingsWindow.cpp`).

`scripts/generate-screen-icons.py` writes them with `scripts/floor_icon.py`; `--check` compares. The stand is moved along u so it looks centred under the screen, as the perspective would otherwise put it to the right.


## The old CRT monitors

Six programs drew Haiku's CRT monitor. Since 20 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 19) they show the flat screen with their own picture on the glass: Terminal `>_` and lines of text on a dark screen; ActivityMonitor, ProcessController and Pulse one icon, a green trace over a grid on a dark screen; ScreenSaver stars and Zz on a dark screen; Screenshot (the program and the `screenshot` command) white crop corners on the blue screen. `scripts/generate-crt-icons.py` writes them with `build_screen()` of `scripts/generate-screen-icons.py` into copies of the programs' Haiku rdefs (`distro/rest/src/apps/terminal`, `activitymonitor`, `pulse`, `distro/rest/src/preferences/screensaver`, `distro/desktop/src/apps/processcontroller`, `screenshot`), the icon in an MIT snippet, and into the `App_Pulse` resource of Media's `MediaPageIcons.rdef` (the equalizer page). `--check` fails when one differs. Do not edit the bytes by hand.

## tv, SoundRecorder, ShowImage, SerialConnect and MediaConverter

Five programs showed objects of BeOS's time. Since 20 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 20): tv is a wide 16:9 television on two feet with a landscape; SoundRecorder a handheld digital recorder with a grille, a small screen with a sound wave and a red button; ShowImage two photos lying on the floor, the top one with a landscape; SerialConnect a USB-C plug with its cable; MediaConverter a blue film tile and an orange sound tile with an arrow between them. `scripts/generate-old-icons.py` writes them with `scripts/floor_icon.py` into copies of the programs' Haiku rdefs under `distro/rest/src/apps/` (an SPDX header naming Haiku, Inc., the icon in an MIT snippet); `--check` fails when one differs. Do not edit the bytes by hand.

## CPU Info, Quick Preview and Godot

Since 22 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 21). CPU Info and Quick Preview had no icon of their own: CPU Info is a processor with a metal lid lying on the floor, and its window shows that icon in place of ActivityMonitor's; Quick Preview is a standing window with a yellow tab and a landscape. `scripts/generate-info-icons.py` writes both; `--check` fails when one differs. The mount_server's NVMe board on Haiku's drive lasted until 23 Dec 2026 and is now only part of Disks; see "The servers and daemons".

Godot is its own logo as a board that stands on the floor: the logo's curves placed by a matrix, R5's sides, black line and shadow. `scripts/generate-godot-icon.py` writes it from `misc/logo/icon.svg` of godot-r5. The logo is CC-BY-4.0 (Andrea Calabró), which asks for the name and a note that it was changed: both are in `distro/godot/Godot.rdef` and `THIRD_PARTY_NOTICES.md`. A `project.godot` file is Haiku's empty sheet with that board on it (owner, 1 Jan 2027); the same script writes it into `distro/godot/x-godot-project.rdef`.

## Installer, CodyCam, Network, RemoteDesktop, DriveSetup, Disks and NetworkStatus

Since 22 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 22): Installer is Haiku's box with a USB stick in place of the CD; CodyCam a webcam on a foot; Network Haiku's globe with a router; RemoteDesktop one desktop on a screen and on a laptop; DriveSetup Haiku's drive with a pie chart. The box, the globe and the drive are Haiku's own shapes. The globe of Network and the drive of Disks are drawn smaller than Haiku's, so their black line is made wider again (`GLOBE_LINE` and `DRIVE_LINE`, 23 Dec 2026). `scripts/generate-modern-icons.py` writes them into copies of the programs' Haiku rdefs under `distro/rest/src/`, and the Installer's also into the "Install R5" card of the welcome screen (`firstbootprompt/BootPrompt.rdef`); `--check` fails when one differs. Settings and Device Manager show the Network and DriveSetup icons by signature, so they change too.

The picture a Mac shows for the R5 USB stick is `distro/rest/data/artwork/VolumeIcon.icns` (owner, 24 Dec 2026): Haiku's USB stick from the usb_disk driver, without Haiku's leaf and without an R5 logo. `scripts/generate-volume-icon.py` draws it from `icons.h`; `--check` fails when it differs.

The same script writes two more (section 24). Disks on the desktop is Haiku's drive with an NVMe board and a USB stick: `R_RootIcon` in R5's copy of `TrackerIcons.rdef` (`distro/desktop/src/kits/tracker/`), which keeps Haiku's Open Tracker header; the icon itself is an MIT snippet. `scripts/generate-tracker-type-files.py` copies that icon into the type file `application/x-vnd.be-root`, so run it after a change to Disks. NetworkStatus is a network plug with Haiku's status light, as program icon and as the picture of each of its five states in the Deskbar (`NetworkStatusIcons.rdef`): no cable without a device, a broken cable without a connection. The Deskbar shows those pictures in its classic style; the modern style draws symbols.

Since 22 Dec 2026 the script also writes BootManager and CharacterMap (section 27). BootManager is a disk with a power button in place of the boot; CharacterMap is four blocks with Å, ¥, é and & in place of the treasure map. The letters are from Manrope Bold; the ¥, the ring and the accent are drawn in the script.

## Memory, MIDI Monitor, MusicCollection, Wi-Fi and Bluetooth

Since 22 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 23): Memory is four cards with a pair open, MIDI Monitor a keyboard with a note, MusicCollection three albums in a row, and Wi-Fi and Bluetooth are the sign on a blue board, two of a kind. The first three had the icon of Pairs, the MIDI server and MediaPlayer, which keep it. `scripts/generate-program-icons.py` writes them into the programs' rdefs, and the Bluetooth icon also into the bluetooth_server's; `--check` fails when one differs. The Settings pages show the Wi-Fi and Bluetooth icons by signature. The Deskbar's Wi-Fi and Bluetooth items have icons of their own and stay.

## Notifications, printers and print servers

Since 23 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 28): Notifications and the notification server are two notifications with a red mark; a printer is a page that comes out of a slot; the print_server and the print_addon_server are a server of three layers with that page. `scripts/generate-print-icons.py` writes them; `--check` fails when one differs. The printer is the icon of Printers, of the printer drivers, of a printer in Tracker (`R_PrinterIcon`, `R_GenericPrinterIcon`) and of Sendan's Print button. PDFWriter has it with the red PDF label of its old icon. The check mark on the active printer and the two buttons of the print setup window are Haiku's.

## The Sounds icon

A wooden speaker with two blue sound waves (owner, 23 Dec 2026; `docs/design/ICON-PERSPECTIVE.md`, section 29), in place of Haiku's hand bell. `scripts/generate-sounds-icon.py` writes it into a copy of Haiku's `Sounds.rdef` under `distro/rest/src/`; `--check` compares. The Sound page of Settings shows it by the program's signature.

## Backgrounds, video, power, memory, Input, Device Manager and Time

Since 23 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 33): Backgrounds is a painted landscape with Haiku's brush; a video file is a clapperboard, which is also the badge of the Videos folder; power_daemon is the server of the print_server with a bolt; VirtualMemory is a memory module; Input is a keyboard with Haiku's mouse; Device Manager is a mainboard; Time is a calendar with a clock. Media, Devices and Clock keep the pictures that Input, Device Manager and Time had too. `scripts/generate-computer-icons.py` writes them; `--check` fails when one differs. After a change to the clapperboard, `scripts/generate-user-folder-icons.py` must run too. The pages Wallpaper, Mouse, Virtual memory and Date and time of Settings show these icons by signature. Haiku's brush and mouse are drawn smaller, so their black line is made wider again.

## The servers and daemons

Since 23 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 34) a server or daemon is one dark server with an object of its own in front, as print_server and power_daemon already were:

| Program | Object |
|---|---|
| app_server | Haiku's three blocks |
| input_server | Haiku's mouse |
| launch_daemon | A green start sign |
| mail_daemon | An envelope, also in the notification of new mail |
| media_server | A note |
| media_addon_server | A puzzle piece |
| midi_server | Piano keys |
| mount_server | A USB stick |
| net_server | Haiku's globe |
| package_daemon | The cardboard box of a package |
| registrar | A list with check marks |
| syslog_daemon | A page of the log |
| debug_server | A ladybug; the crash window keeps Haiku's own ladybug |
| bluetooth_server | The board of the Bluetooth program; the Deskbar symbol is not changed |
| keystore_server | Haiku's padlock, also in the window that asks for access to a key |
| notification_server | A notification with a red mark |
| dns_resolver_server | A signpost |
| nfs4_idmapper_server | A name card |
| airplay_server | The AirPlay sign of the Deskbar on a purple board |
| cast_server | A television (30 Dec 2026) |
| input_agent | Two keys |
| osd_server | A volume level; its icons on the screen are not changed |
| r5_thumbnailer | Four small pictures |
| sudo_server | A blue shield with a check mark |
| r5_vbox_clip | A clipboard |

airplay_deskbar and bluetooth_deskbar have no icon of their own (owner): they only put a symbol in the Deskbar and stop.

`scripts/generate-server-icons.py` writes them, and `scripts/generate-computer-icons.py` writes package_daemon and power_daemon; `--check` fails when one differs. Bluetooth and Notifications in Settings keep the icon without the server. A new server gets this server with its own object.

The icon of a USB floppy drive is a dark drive with a blue disk in it, in place of a floppy disk with the USB sign. It is `kFloppyIcon` in R5's copy of `icons.h` of the usb_disk driver. Tracker's `R_FloppyIcon`, which no program uses, is the same picture. `scripts/generate-computer-icons.py` writes both.

## The Patience and Doubles program icons

Both are drawn on Haiku's floor axes with the black line and the shadow straight to the right (owner, 20 Dec 2026; `docs/design/ICON-PERSPECTIVE.md`, sections 12 and 13), with the helpers in `scripts/floor_icon.py`. Patience: a deck of R5 blue backs with the ace of hearts lying on it, written by `scripts/generate-patience-cards.py` (`--icon` writes only the icon). Doubles: a 4 tile lying on a 2 tile in the game's colours, the 4 from Manrope Bold, written by `scripts/generate-doubles-icon.py`. Both have `--check`. Do not edit the bytes by hand.

## The Red Rocks program icon

It moved with the program to https://github.com/r5-operating-system/r5-apps: `redrocks/docs/RED-ROCKS.md`, "The icon". Its generator there uses `scripts/floor_icon.py` of this repository.

## The Login program icon

Login's program icon is an R5 sign-in card lying on the floor with Haiku's closed padlock in front (owner, 20 Dec 2026; `docs/design/ICON-PERSPECTIVE.md`, section 14). The card is drawn with `scripts/floor_icon.py`; the padlock is the `R5_ICON_LOCKED` picture (`Action_Logout`, `distro/icons/lock_icons.inc`), scaled and placed, with its black line widened so that it is as wide as the card's (owner, 22 Dec 2026). `scripts/generate-login-icon.py` writes it into `distro/login/Login.rdef`; `--check` compares. It replaces Haiku's Login icon (the dog with a card).

## The Shortcuts and Keymap icons

Haiku's own icons with the black line of the others (owner, 22 Dec 2026; `docs/design/ICON-PERSPECTIVE.md`, section 25). Haiku draws the line round Keymap's keys 3 units wide in place of 4, and in Shortcuts the line round the pressed keys blue. In R5 the pressed keys themselves are blue, without Haiku's leaf. `scripts/generate-key-icons.py` writes both into the copies in `distro/rest/src/preferences/`, and `--check` fails when one differs. Settings shows both icons by the program's signature.

## The Tracker and Deskbar icons

Haiku's own icons with R5's windows (owner, 22 Dec 2026; `docs/design/ICON-PERSPECTIVE.md`, section 26). The brown dog with a window and the desk with windows and cubes come from BeOS, so the dog, the desk, the cubes and the yellow tabs stay. The windows have R5's thin edge in place of thick gray frames, and the dog has light in its eyes. `scripts/generate-desktop-icons.py` writes them into copies of four rdef files in `distro/rest/src/`: both programs and the preferences programs of both. `--check` fails when one differs.

## The Aomi program icon

Aomi's program icon is Haiku's WebPositive icon in Aomi's colours (owner, 20 Dec 2026): the surfer, all white, on a globe of lagoon water without land, a blue board and a spray of lagoon water in place of the fire. WebPositive stays installed, so Aomi does not use its icon unchanged. `scripts/generate-aomi-icon.py` reads WebPositive's HVIF from the Haiku tree and changes only colour bytes and leaves out the land shape; it writes `Aomi.rdef` and `distro/artwork/aomi-icon.hvif`, and `--check` fails when either differs. Do not edit the bytes by hand. `distro/artwork/aomi-icon.svg` is the earlier icon (the pebble shape with a ring), kept as a record; nothing reads it. The design rounds are in `docs/design/ICON-PERSPECTIVE.md`, section 11.

## The Settings application icon

The Settings application icon is a blue gear standing upright on Haiku's floor axes (owner, 19 Dec 2026): eight square teeth, a hub with a bore, light from the upper left, the black Haiku outline and a shadow on the floor straight to the right. `scripts/generate-settings-icon.py` writes it into `Settings.rdef` as plain HVIF (flat and linear-gradient styles, straight-line paths, one path per shape); `--check` fails when the rdef differs. Do not edit the bytes by hand. The design, with the measurements against Haiku's own icons, is in pull request #5707 (`docs/design/ICON-PERSPECTIVE.md`, section 8).

The icon is used for the program, for Home (the row in the list and the header, `home_icon()` in `SettingsWindow.cpp`), for the Settings item in the Deskbar menu and for Settings pages in the new Deskbar menu (`r5_mime_icon_bitmap("application/x-vnd.R5OS-Settings", side)`). The pebble is drawn only when the icon cannot be loaded. About R5 keeps the pebble.

## The Writan program icon

Writan's program icon is a thick writing pad of white sheets on Haiku's floor axes with a blue fountain pen raised from it at 45 degrees, like StyledEdit's pencil (owner, 20 Dec 2026): light from the upper left, the black Haiku outline round the pad and round the pen, and a shadow on the floor straight to the right. `scripts/generate-writan-icon.py` writes it into `Writan.rdef` and `distro/artwork/writan-icon.hvif` as plain HVIF; `--check` fails when either differs. Do not edit the bytes by hand. The design rounds are in `docs/design/ICON-PERSPECTIVE.md`, section 10 (pull request #5710). There is no SVG of this icon: `distro/artwork/writan-icon.svg` is the earlier tile, kept as a record and as the base of Sendan's icon (`docs/WRITAN.md`, "Icons").

## The Sendan program icon

Sendan's program icon is an open envelope lying on Haiku's floor axes (owner, 20 Dec 2026): the front a V from the two back corners, with a thin line of 1.2 units along the opening, a letter with lines sticking out above the V, the flap open behind it as a triangle, and no stamp. The black Haiku outline goes round each part and one shadow falls on the floor straight to the right. `scripts/generate-sendan-icon.py` writes it into `Sendan.rdef` and `distro/artwork/sendan-icon.hvif` as plain HVIF; `--check` fails when either differs. Do not edit the bytes by hand. The design rounds are in `docs/design/ICON-PERSPECTIVE.md`, section 18. `distro/artwork/sendan-icon.svg` is the earlier tile (`docs/design/MAIL.md`, decision 25), kept for the mail mockups.

## The Postan icons

Postan, the Mastodon client (`docs/design/mastodon-mockup`, pull request r5os#6409), has five icons, chosen by the owner on 29 Dec 2026:

| File in `icons/hvif/` | Used for | Picture |
| --- | --- | --- |
| `postan` | The program | Two speech balloons, green behind yellow, the colours of Haiku's chat icon |
| `postan-login` | Login, type your server | A server with the yellow balloon |
| `postan-browser` | Continue in your browser | A browser window with Haiku's globe |
| `postan-code` | Enter the code | A plate with a code, and a key |
| `postan-not-found` | Login, when no server has that name | A server with a warning sign |

`scripts/generate-postan-icons.py` writes them, with the server of the server icons; `--check` fails when one differs. Do not edit the bytes by hand. They have nothing of Mastodon's own logo or mammoth: its trademark policy does not allow that. The owner did not choose an orange balloon, a white post, a megaphone, a notice board or a stack of posts for the program.

## The icon set in icons/

The icons R5 drew or changed are also in `icons/` at the top of the repository, for use outside R5 (owner, 21 and 26 Dec 2026): `icons/hvif/<name>.hvif`, the same icon as SVG in `icons/svg/<name>.svg`, `icons/overview.png` with all of them, and `icons/LICENSE` (MIT), which names every icon with a Haiku part. There are 157: programs, settings, disks, the servers and daemons, file types, the apps and games of the repository r5-apps, Postan with its sign-in windows, and the 37 icons in TowerUp. Not in it: everything with the pebble, and the System, Downloads, Videos and Shared folders, whose folder has the Open Tracker license. `scripts/export-icons.py` copies the icons from their sources and writes the SVG; `--check` fails when one differs, `--overview` writes the overview again, `--apps <checkout of r5-apps>` also reads the store apps. After a change to one of these icons, run it; a new icon gets a line in its `ICONS` table, in `icons/README.md` and, with a Haiku part, in `icons/LICENSE`. `appsolutely-installed` and the `towerup-` files in `icons/hvif/` are their own source.

## Standard folder icons

Added 10 Dec 2026 (owner). The standard folders of a home (Documents, Pictures, Videos, Downloads, Music; `docs/MULTIUSER.md`, "Standard folders") each have their own icon, the way Home has the house: Haiku's folder with a badge at the lower left.

| Folder | Badge | Source of the badge |
|---|---|---|
| Documents | The R5 document sheet without a label | Haiku's PDF document icon without its flag, as under "Document icons" |
| Pictures | A picture on two slides | Haiku's `File_Image_3` artwork |
| Videos | A clapperboard (until 23 Dec 2026 a video tape) | Drawn by R5, the icon of a video file; see "Backgrounds, video, power, memory, Input, Device Manager and Time" |
| Downloads | A green arrow (until 23 Dec 2026 a floppy with that arrow) | Drawn by R5 in Tracker's `R_DownloadDirIcon`; see the next section |
| Music | A note on two sheets | Haiku's `File_Audio` artwork |
| Shared (`R5_SHARED_FOLDER_PATH`, since 23 Dec 2026) | Two people, orange and blue | Drawn by R5, after the person on Haiku's People folder |

- The folder is the first eight shapes of Tracker's `R_HomeDirIcon`, the same folder as Home, Downloads and Mail.
- The badge of Documents, Pictures, Videos and Music is a whole icon, unmodified, scaled by a shape transform to 0.60 of the icon, its lower left corner where the floppy of Downloads sits. At 0.60 a badge covers as much of the icon as that floppy and arrow (owner's choice of three sizes, 10 Dec 2026).
- The icons are generated, not drawn: `scripts/generate-user-folder-icons.py` writes `distro/icons/user_folder_icons.inc` (`--check` compares). The `File_*` artwork is in `distro/icons/haiku-file-icons/`, unmodified HVIF exports from the haiku-icons collection (commit `e67ecc1ac7`), the same source as the locks.
- Programs draw them with `r5_icon_bitmap()` and `R5_ICON_DOCUMENTS_FOLDER` to `R5_ICON_SHARED_FOLDER`. Tracker does that for those five folders in its list of well-known folders (`WellKnowEntryList`, `IconCache.cpp`); Downloads stays `R_DownloadDirIcon`. Until 10 Dec 2026 Tracker looked for Haiku's `downloads` in lower case, so R5's `Downloads` showed a plain folder.
- The bytes of `user_folder_icons.inc` are Tracker's folder (Open Tracker license, `TRACKER_ICON_NOTICE.txt`) with Haiku icons (MIT, `HAIKU_ICON_NOTICE.txt`). The clapperboard and the two people are R5's, MIT. Do not put a license header on that file.
- The Shared link on the Desktop shows the icon of the folder it points to, as every link in Tracker does.

## The system folder, Downloads and the boot disk

Since 23 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 30) these Tracker icons no longer show Haiku's leaf, a floppy disk or a ladybug:

| Icon | Picture |
|---|---|
| `R_BeosFolderIcon`, the system folder | Haiku's folder with R5's pebble in perspective |
| `R_DownloadDirIcon`, Downloads | Haiku's folder with a green arrow |
| `R_BootVolumeIcon`, a spare picture that is not shown | Haiku's drive with that pebble |
| `kR5NVMeBootIcon` in `r5_nvme_boot_icon.h`, a spare picture that is not shown | R5's NVMe board with that pebble |

- `scripts/generate-tracker-folder-icons.py` writes them; `--check` compares. Run it again after a change to the pebble, to WavePebble 3D's icon or to the NVMe drive icon.
- The pebble is the one of WavePebble 3D's icon: the same paths and colours, smaller, with a wider line and without its shadow. In these icons it is MIT (owner, 23 Dec 2026), because nearly every program loads `libtracker.so`. The pebble itself stays GPL-3.0-or-later.
- The boot disk shows the same icon as any other drive, without a mark (owner, 20 and 23 Dec 2026). The two pictures with the pebble were only made so that no picture in Tracker has Haiku's logo. Do not show them unless the owner asks.

## Icons of file types

The icon of a file type belongs in the system's file type database (`distro/mime_db`, or Haiku's `src/data/mime_db`). An account keeps only an icon that was changed there, so it shows a new icon of the system at once (`docs/design/MIME-OWN-CHANGES.md`). Four types have the icon of `TrackerIcons.rdef`: files without a type (`R_FileIcon`), Disks (`R_RootIcon`), printers (`R_GenericPrinterIcon`) and print jobs (`R_SpoolFileIcon`). `scripts/generate-tracker-type-files.py` writes their files; run it after a change to one of those icons (`--check` compares).

## Software packages

Since 23 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 31): a software package (`application/x-scode-upkg`) is a narrow cardboard box closed with tape, and an `.hpkg` (`application/x-vnd.haiku-package`) has the three blocks of Haiku's application icon in front of it. `scripts/generate-package-icons.py` writes both into `distro/mime_db`; `--check` compares.

## Archives

Since 23 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 32): an archive is Haiku's folder with the back in a color of its own, a light front, and the letters of the format on the front, because Tracker opens an archive as a folder. Twelve types have it: ZIP, 7Z, RAR, TAR, GZ, BZ2, XZ, ZST, LZ, LHA, XAR and CAB. LZ, LHA and XAR have it to match, although they still open in Expander. `scripts/generate-archive-icons.py` writes them into `distro/mime_db`; `--check` compares. The Archives page of Settings shows the ZIP icon. A new archive type gets a line in `FORMATS` of that script.

## Fonts, e-books, old Office files and Recovery

Since 29 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 35). These file types had no icon of their own and showed Haiku's empty sheet, or were not known at all:

| Type | Picture |
|---|---|
| TrueType, OpenType and web fonts (`x-font-ttf`, `x-font-otf`, `font-woff`, `font-woff2`) | Haiku's empty sheet with the blue A of FontDemo, which is also on the Fonts folder, and a purple label TTF, OTF or WOFF |
| E-book (`epub+zip`) | A thick blue book with a red ribbon |
| DOC, XLS, PPT (`msword`, `vnd.ms-excel`, `vnd.ms-powerpoint`) | Haiku's sheet of DOCX, XLSX and PPTX, with a label in place of the flag |

Recovery is Haiku's drive with a green arrow back. `scripts/generate-file-type-icons.py` writes them into `distro/mime_db` and `Recovery.rdef`; `--check` compares.

`x-font-otf`, `font-woff2` and `epub+zip` are new types of R5. R5 looks at the contents of a file before its name, so two rules matter: an EPUB is known before ZIP, and DOC, XLS and PPT, which start with the same eight bytes, each look at their own first sector. An old Office file without that mark is known by its extension. Before, all of them were Word documents.

## Settings pages with an icon of their own

Since 31 Dec 2026 (owner, `docs/design/ICON-PERSPECTIVE.md`, section 36). Theme and Fonts both had the glasses of Haiku's Appearance, Connections and Discovery the icon of the Network category, and Game controllers that of Devices.

| Page | Picture | In `distro/settings/page_icons.inc` |
|---|---|---|
| Theme | A window with a yellow tab, half light and half dark | `kThemeIcon` |
| Fonts | The blue A of Haiku's FontDemo | `kFontsIcon` |
| Connections | A network switch with two cables | `kConnectionsIcon` |
| Discovery | A radar with the devices it found | `kDiscoveryIcon` |
| Game controllers | A light controller | `kGameControllersIcon` |
| Information | The processor of CPU Info; it was the pebble, as About R5 | `kInformationIcon` |
| System (the category) | The motherboard of Device Manager; it was the screen, as Display | `kSystemIcon` |

The last two came when the wrench went, which was all that told them apart; they are copies in Settings because the minimum image does not have those two programs. `module_page_icon()` and `kCategories` in `SettingsWindow.cpp` use them. The categories Network and Devices and the programs Appearance and Network keep their icons. `scripts/generate-settings-page-icons.py` writes the file; `--check` compares. Do not edit the bytes by hand.

## Document icons

Added 4 Dec 2026 (owner). The document icons of Writan are the base for every R5 document icon. A new document type that R5 gives its own icon uses the same look.

- The sheet is Haiku's own PDF document icon (`src/data/mime_db/application/pdf`, MIT) with its PDF flag left out; the rest of its shapes are unchanged.
- A level label at the lower right names the format in white capitals on one colour.
- At 16 and 22 pixels only the colour of the label shows, without letters.
- One colour per format. Taken so far: DOCX blue `#2B6CD6`, ODT green `#1F9D55`, RTF purple `#7C5CC4`, TXT grey `#6B7280`, DOC blue as DOCX, XLS green `#18843E`, PPT orange `#E27014`, fonts purple `#963EAA`, PDF red `#D63A2F` (the label on a PDF thumbnail; the PDF file icon stays Haiku's own). A new format takes a colour that is not in this list yet, and gets a line here.

The four icons are generated, not drawn by hand: `scripts/generate-writan-icons.py` reads Haiku's PDF icon from git and writes the HVIF files to `distro/artwork/writan-document-*.hvif`. Add a new format to that script's `DOCUMENTS` table instead of drawing a second icon. The sketch with Haiku's old icons beside them is `docs/design/writan-mockup/writan-icons.png`. Unlike the rest of `distro/artwork/`, these files are MIT: Haiku's MIT icon with an R5 label (`docs/LICENSING.md`).

These are document icons, not the line glyphs above.
