# LibR5

Shared libraries that R5 adds beside `libbe`. `libbe` stays the Haiku Interface Kit. A program written for Haiku links `libbe` and does not need these libraries. Its ABI does not change because these libraries exist.

Do not move a call from here into `libbe`. Do not add a function here only to rename a `libbe` call. A helper belongs here when R5 wrote it and more than one program uses it.

The C++ is MIT, so any application can link these libraries. Code added to them must be MIT-compatible. A program that does not link it is unchanged. The icon pictures have their own notices in `docs/ICONS.md`.

The R5Book (`docs/r5book/index.html`) shows each part with a picture, what it is for, its members, and an example, in the layout of the Be Book. A change to a public call here updates its R5Book page in the same change. This file stays the contract.

## Libraries

| Library | Header | Source | What it is |
|---|---|---|---|
| `libr5icons.so` | `<R5Icons.h>` | `distro/icons` | Icons and icon buttons, line glyphs (`r5_glyph_draw()`) and level glyphs for signal and battery (`r5_level_glyph_draw()`). `docs/ICONS.md` |
| `libr5ui.so` | `<R5UI.h>` | `distro/ui` | The screen picture, cards, the sidebar, the page heading, the administrator lock (`<AdminLock.h>`), the window effects (`<WindowEffects.h>`), the tilt level and axis bar (`<TiltLevel.h>`, `<AxisBar.h>`), the card strip (`<CardStrip.h>`), the colour dots and colour picker (`<ColorDots.h>`, `<ColorPicker.h>`), the segmented control (`<SegmentedControl.h>`), the tool button (`<ToolButton.h>`), a program's settings window (`<SettingsWindow.h>`) and About window (`<AboutPanel.h>`). It links `libr5icons.so` because a locked sidebar row draws `R5_ICON_LOCKED` |
| `libr5wifi.so` | `<R5WiFi.h>` | `distro/wifi/lib` | The Wi-Fi panel (`WiFiView`), the connect window (`WiFiConnectWindow`), the Wi-Fi state machine (`WiFiController`), the network list, and the Wi-Fi glyphs. From air/OS, MIT. Regular image only. It links `libr5icons.so`, which draws the signal bars, and `libr5ui.so` for the password field and the glass. See "Wi-Fi Kit" below |
| `libr5admin.so` | `<R5Admin.h>` | `distro/admin` | Admin requests: a request that changes the machine goes to a service's own port, where the kernel names the sender (uid, group, team). Login, bluetooth_server, `libr5ui.so`, `libr5bt.so`, Users and bluetooth_audio use it. Both images. See "Admin requests" below |
| `libr5bt.so` | `<R5Bluetooth.h>` | `distro/bluetooth/lib` | The Bluetooth panel (`BluetoothView`), its controller (`BluetoothController`) and state. R5's own, MIT. In the regular and the minimum image (since 25 Nov 2026); it needs `libbluetooth.so` and `libmedia.so`, which both images then install. It links `libr5icons.so` (the Bluetooth glyph and the signal bars) and `libr5ui.so` (`BCard`). See "Bluetooth Kit" below |
| `libr5game.so` | `<GameController.h>`, `<GameControllerView.h>`, `<GameControllerMotionView.h>`, `<HighScoreList.h>`, `<HighScoreView.h>`, `<PixelFont.h>`, `<PartyEffect.h>`, `<RumblePlayer.h>`, `<WaveEffect.h>`, `<GameTime.h>` | `distro/game/lib` | Game controllers: `BGameController` (the standard layout, name, vendor and product ID, battery, button labels, plug and unplug messages, rumble, trigger effects and motion), `BGameControllerView` (the live picture) and `BGameControllerMotionView` (tilt and turn). Since 15 Dec 2026 also the pieces a game needs, in namespace `BGameKit`: the high score list with name entry, the 5 x 7 pixel font, the party effects (since the same day also the card wave) and the rumble patterns. R5's own, MIT. Both images; the mapping database only in the regular image. It links `libr5icons.so` (the PlayStation glyphs) and `libr5ui.so` (`BTiltLevel`, `BAxisBar`). See "Game Kit" below |
| `libr5power.so` | `<PowerRoster.h>` | `distro/power/lib` | The Power Kit: `BPowerRoster` (batteries, the power source, the processor profile, sleep, the machine's power settings) and its watch message `kMsgPowerChanged`, and the chassis type (`r5_get_chassis_type()`, `<R5Chassis.h>`). R5's own, MIT; the battery reading is PowerStatus's former `ACPIDriverInterface`, moved here. Both images. It links `libr5admin.so` for the settings request. See "Power Kit" below |
| `libr5doc.so` | `<document/Document.h>` and the other headers in `headers/os/document` | `distro/doc` | The Document Kit (`namespace BDocumentKit`): a text document with sections, paragraphs and runs, edits with unlimited undo, and R5's base format for documents in the Translation Kit (`R5_DOCUMENT_FORMAT`). R5's own, MIT; it uses ICU for word counts. Both images, because the plain-text translator of the minimum image links it. Writan and the plain-text, RTF, ODT and DOCX translators use it. See "Document Kit" below |
| `libr5spell.so` | `<R5Spelling.h>` | `distro/spelling` | The Spelling Kit (`namespace BSpellingKit`): `BSpellChecker` (check a word, suggestions, the next misspelt word in a text, the menu items of a spelling menu), `BHyphenator` (where a word may be broken), the personal dictionary and the wavy underline. R5's own, MIT, from the documented Hunspell and TeX pattern formats; the dictionaries are data in the haiku package. Both images. Writan uses it. See "Spelling Kit" below |
| `libr5security.so` | `<R5Security.h>` | `distro/security` | The Security Kit (`namespace BSecurityKit`): `BSecureBuffer` (secret memory wiped on clear/free), `BRandom` (cryptographic random bytes), `BPasswordHash` (Argon2id key derivation and PHC password hashes), and `BSealedData` (XChaCha20-Poly1305 authenticated encryption in the `R5SD` format). R5's own C++ wrapper (MIT) over unmodified Monocypher 4.0.2 (CC0-1.0). Both images. See "Security Kit" below |
| `libr5archive.so` | `<R5Archive.h>` | `distro/archive` | The Archive Kit (`namespace BArchiveKit`): `BArchive` and `BArchiveEntry` (read an archive), `BArchiveWriter` (make one), `BArchiveRoster` (the installed formats and the choices of Settings, Archives), and `r5_archive_mount()` (open an archive as a read-only folder). Formats are add-ons in `add-ons/ArchiveReaders`: zip, and tar (with tar.gz, tar.bz2, tar.xz and tar.zst), 7z, rar and cab on libarchive. R5's own, MIT. Both images. It links `libr5admin.so` for the mount request. See "Archive Kit" below |
| `libr5storage.so` | `<R5Storage.h>` | `distro/storage` | An account's folders that `find_directory()` has no constant for: `r5_find_documents_directory()`, and since 10 Dec 2026 every standard folder (`r5_find_user_folder()`, `r5_user_folder_name()`). Since 8 Dec 2026 also the disk checks (`namespace BStorageKit`): `BSystemCheck` (the other operating systems on a disk, and whether R5 can go next to them), `r5_is_windows_volume()` and `r5_get_esp_system_folders()`; since 14 Dec 2026 `r5_is_haiku_loader()`; since 17 Dec 2026 `r5_install_file()`. R5's own, MIT. Both images. It links `libbe` only. Writan and the PDF printer use the folders; the Installer, installer-check, mount_server, DriveSetup and the update service the disk checks; Data translations (Settings page and launcher) `r5_install_file()`. See "Storage calls" and "Disk checks" below |
| `libr5media.so` | `<R5Media.h>`, `<CastKit.h>` | `distro/media/lib` | The Cast Kit (`namespace BCastKit`, added 30 Dec 2026): play a file on a TV in the home network, see "Cast Kit" below. Media calls (added 18 Dec 2026, #5679): the audio devices (`r5_media_get_audio_devices()`, the default one, choosing one), virtual surround (read, write through the lock, the value the running mixer started with) and restarting the media services. R5's own, MIT. Both images. It links `libbe`, `libmedia` and `libr5ui.so`. The Sound page of Settings, the Deskbar speaker (desklink) and Media use it. See "Media calls" below |
| `libr5graphics.so` | `<GraphicsKit.h>`: `<GPUDevice.h>`, `<VulkanView.h>`, `<VideoPicture.h>`, `<VideoView.h>` | `distro/graphics/lib` | The Graphics Kit (`namespace BGraphicsKit`, added 28 Dec 2026): `BGPUDevice` (the program's shared Vulkan device) `BVulkanView` (a view that a program draws in with Vulkan), `BVideoPicture` (one picture of a video) and `BVideoView` (a view that shows them). R5's own, MIT. Both images. It links only `libbe` and opens `libvulkan.so` itself. See "Graphics Kit" below |
| `libr5update.so` | `<R5Update.h>` | `distro/update/lib` | The client side of the R5 update service (`update_service`, uid 0): check now, the service's state, and Login's "this start reached Sign in". R5's own, MIT. Both images. It links `libr5admin.so`. See "Update service" below |
| `libr5networksettings.so` | `<NetworkSettingsAddOn.h>` | `distro/network/settings` | The classes and views the network settings add-ons share (added 24 Dec 2026, #5911). Haiku's code, MIT, moved out of the Network program. Both images. See "Network settings add-ons" below |

`libr5display.so` (`distro/display`, `docs/DISPLAY-CORE.md`) is not in this table: its header is private, and only the screen drivers use it.

`scripts/apply-icons.py` and `scripts/apply-r5ui.py` copy the sources into the Haiku tree, copy the header to `headers/os/interface/`, and add the library to the regular image and the minimum image. On a running system the files are `/system/lib/libr5icons.so` and `/system/lib/libr5ui.so`. The soname is the file name, with no version suffix, the same way `libbe.so` is named.

```
Application Example :
	Example.cpp
	: be libr5ui.so [ TargetLibstdc++ ]
	;
```

`SubInclude` for `src preferences r5ui` has to come before the program that links it.

Adding a function keeps old programs working. Changing a function's arguments, or removing a function, breaks programs already built against that soname. Do that only with a written note in this file and in `CHANGELOG.md`. The same rule is in `AGENTS.md`.

## Floating margin and tray style

Added 22 Nov 2026 for the Deskbar styles (`docs/design/DESKBAR-STYLES.md`), at the end of `<R5UI.h>`:

| Call | What it does |
|---|---|
| `r5_floating_margin()` | The margin, in pixels, a floating part of the desktop keeps from the screen edges: 14 at the default font size of 12, scaled with `be_plain_font`. Deskbar's "Keep away from the screen edges" uses it, so the margin is one R5 value, not a constant in Deskbar |
| `r5_deskbar_tray_style()`, `r5_deskbar_tray_color()` | How R5's own tray items draw their symbol: `R5_TRAY_STYLE_CLASSIC` (0, their own icon) or `R5_TRAY_STYLE_SYMBOLS` (1, one-colour line symbols in the colour returned). Read in the item's `Draw()`; outside Deskbar always classic |
| `r5_set_deskbar_tray_style(style, color)` | Deskbar sets it in its own process, then sends `R5_DESKBAR_TRAY_STYLE_CHANGED` (`'r5ts'`, with int32 `"style"` and the colour `"color"`, so an item can keep its own copy) to every tray view. Not for other programs |
| `r5_deskbar_tray_look()`, `r5_tray_look_update(look, message)` | External review, 23 Nov 2026. `struct r5_tray_look` holds the style and the colour together. A tray item takes `r5_deskbar_tray_look()` in `AttachedToWindow()`, then `r5_tray_look_update()` with each `R5_DESKBAR_TRAY_STYLE_CHANGED` (true when the message changed its copy), and draws from its own copy. The values behind all these calls change under one lock. Added at the end; nothing before it changed |

The rule for tray symbols, with an example, is in `docs/ICONS.md` ("Tray symbols").

## Work area

Added 24 Dec 2026 (`docs/design/SNAP.md`, section 4), at the end of `<R5UI.h>`:

| Call | What it does |
|---|---|
| `status_t r5_screen_work_area(screen_id id, BRect* _area)` | The screen without the whole strip along the edge where the Deskbar is, with 2 units between. In the coordinates and units of `BScreen::Frame()`, on the current workspace. A Deskbar with auto-hide or auto-raise keeps no strip; a screen without the Deskbar is given whole. `B_BAD_VALUE` for a NULL `_area`, or the error for a screen that is not there; `_area` is then unchanged |

The shape is that of `get_deskbar_frame()`. app_server works the area out, in `WorkArea.cpp`; no other code has the rule. Deskbar tells it which edge it keeps free (`TBarView::UpdateScreenEdge()`, `AS_R5_RESERVE_SCREEN_EDGE`), and the size of the strip follows from its window.

A window's `Frame()` is without its tab and border, so leave room for them. Ask again when you need the area: the Deskbar can move or grow, and there is no message for that.

**`BWindow::Zoom()`** fills the same area. libbe asks app_server itself, so a program that links only libbe gets it too, and the ABI is the same. What a program gets:

- **It does nothing special, or overrides the hook `Zoom(BPoint, float, float)`:** the rectangle that the hook gets lies in the work area, less the window's tab and border. `SetZoomLimits()` and `SetSizeLimits()` make it smaller, in the middle of the area. With Shift down it is the whole screen, as before.
- **It calls `Zoom(origin, width, height)` with a rectangle of its own:** exactly that rectangle. It is not cut or moved, also when it lies under the Deskbar. Use `r5_screen_work_area()` to work one out, as Tracker's `ResizeToFit()` and Mail do: start with `BScreen::Frame()`, which stays as it is when the call fails.

To know whether one spot is covered, for example for an icon, use `get_deskbar_frame()`: beside a Deskbar in a corner, the rest of its strip is free to use.

## Open a Settings page

Added 25 Nov 2026 (issue #4615), at the end of `<R5UI.h>`:

| Call | What it does |
|---|---|
| `status_t r5_settings_open_page(const char* pageId)` | Opens Settings (`application/x-vnd.R5OS-Settings`) on one page, by the id in `module_icon()` of `SettingsWindow.cpp` (for example `wifi`, `notifications`, `gamecontrollers`). Starts Settings when it is not running; a running Settings gets the request as `B_ARGV_RECEIVED` and shows the page. Called inside Settings (a page add-on), it posts the same arguments to `be_app`, because `BRoster::Launch()` of the own team sends nothing. A NULL or empty id opens Settings on Home. Returns `B_OK` when the request was delivered, else the error of `BRoster::Launch()` |

Use it instead of building `--page` arguments. The preference programs that hand over to Settings (`docs/design/SETTINGS-LAUNCHERS.md`) call it and quit.

## Find Settings pages

Added 18 Dec 2026 (issue #5695, `docs/design/DESKBAR-MENU.md`, decision D2), at the end of `<R5UI.h>`:

| Call | What it does |
|---|---|
| `float r5_settings_page_icon_side()` | The side of those icons: 20 pixels at font size 12, scaled with `be_plain_font` and never smaller, the icon of a Deskbar menu row |
| `status_t r5_settings_find_pages(const char* query, BMessage* results)` | Finds Settings pages whose name, description or keywords contain `query`, case-insensitive; NULL or "" returns every page. `results` is emptied first and gets one `"id"`, `"name"` and `"description"` string and one `"icon"` message per page. With a query, pages whose name starts with it come first, then pages whose name contains it, then pages that match only on description or keywords; each group, and the whole list without a query, is in the order of the Settings list (the categories with their pages, then About R5 and its pages). `"icon"` is the page's own icon as Settings shows it, an archived `BBitmap` of `r5_settings_page_icon_side()` pixels, or an empty message (About R5 itself, whose pebble every program draws itself). The keywords are the words the search of the Settings window compares (the page's description and keywords, its category, its id). Returns `B_OK`, or `B_BAD_VALUE` for a NULL `results` |

The call never loads a Settings add-on. It reads the index Settings writes every time it has loaded its add-ons: `~/config/cache/r5-settings/pages`, a flattened `BMessage` with the string `"language"` (the first preferred language), the int64 `"newest"` (the newest modification time, in seconds, of the `add-ons/Settings` folders and their files), the floats `"icon side"` and `"icon scale"` and, per page, the strings `"id"`, `"name"`, `"description"` and `"keywords"` and the message `"icon"` (on a scaled desktop with the message `"sharp"` in it, the archived sharp picture). When the file is missing, in another language, `"newest"` is not the time of the add-ons now, `"icon side"` is not `r5_settings_page_icon_side()` now (the font size changed), or `"icon scale"` is not `r5_sharp_scale()` now, the call starts `/system/bin/settings-index` in the background (at most once a minute per program) and answers from the old index, or with no pages. `settings-index` loads the add-ons without a window, writes the file and quits; Settings itself writes it each time it starts. It is a program of its own with `B_ARGV_ONLY | B_BACKGROUND_APP`, because the registrar puts an application in Recent with the flags of its file as it starts: writing the index is not opening Settings. Deskbar calls `r5_settings_find_pages()` once when it starts, so the index is ready for the first search. The time rule is in two places, `newest_settings_addon()` in `distro/ui/R5UI.cpp` and in `distro/settings/SettingsWindow.cpp`; a change of one is a change of both.

```cpp
BMessage pages;
r5_settings_find_pages("display", &pages);
const char* id;
for (int32 i = 0; pages.FindString("id", i, &id) == B_OK; i++)
	printf("%s: %s\n", id, pages.GetString("name", i, ""));
```

## Account pictures

Added 18 Dec 2026 (issue #5695), at the end of `<R5UI.h>`. One decoder for the picture Sign in keeps per account (`config/settings/r5-account/picture` in the account's home, at most 512 KiB, written by Sign in as the account's own file, mode 0600). Every place that shows an account uses it: Sign in (cards, list, banner), the lock screen, the administrator prompt, Settings › Accounts and the Deskbar menu.

| Call | What it does |
|---|---|
| `BBitmap* r5_account_picture(const char* accountName, float side)` | The picture of `accountName`, cut round to fill a circle of `side` by `side` pixels (`r5_account_picture_round()`); a `side` of 0 or less gives the photo uncut, at its own size. NULL or "" is the caller's own account. Who reads what: the caller's own account, and every account when the caller is uid 0, is read from the file in the account's home (`getpwnam()`), no part of the path followed when it is a link (`r5_admin_open_nofollow()`), and only a regular file of that account with one name. Sign in, the lock screen and the administrator prompt run inside Sign in as uid 0: they must read the file, because Sign in answers the profile request itself and would wait for itself. Anyone else asks Sign in's profile request (`kMsgAdminGetProfile`, through `r5_admin_send()`), which answers only for an account the caller may edit. Reads a file or sends a message: call it when a screen or a list is built, never in `Draw()`. Returns a new bitmap the caller deletes, or NULL when there is no picture |
| `BBitmap* r5_account_picture_from_data(const void* data, size_t size)` | Turns the bytes Sign in stores and sends (the `"picture"` field of its profile reply: width, height, bytes per row and colour space as int32, then the rows; B_RGBA32 or B_RGB32, at most 512 by 512) into a bitmap of the photo's own size. Returns a new bitmap, or NULL when the bytes are not a picture |
| `BBitmap* r5_account_picture_round(const BBitmap* photo, float side)` | The photo cut round: a B_RGBA32 bitmap of `side` by `side`, transparent outside the circle, with a one-pixel soft edge; each pixel is the mean of the photo's pixels under it. Returns a new bitmap, or NULL |
| `void r5_account_picture_draw(BView* view, BRect circle, const BBitmap* picture, const BBitmap* icon, bool highlighted)` | Draws an account in `circle`: the round `picture` of the circle's size 1:1 with a thin ring, as Settings › Accounts shows it; without one, or at another size, `r5_avatar_draw(view, circle, icon, highlighted)` |
| `rgb_color r5_label_color_on(rgb_color fill)` | Added 21 Dec 2026 (Appsolutely). The colour for text on `fill`, such as a label on the accent: white on a dark fill, nearly black on a light one, so it stays readable with any accent. `BAccentButton`, `BToolButton` and the store use it |
| `void r5_draw_text_matches(BView* view, const BFont& font, const char* text, BPoint start, const char* query, rgb_color row, bool selected)` | Added 21 Dec 2026 (Appsolutely). Marks each word of `query` (split at spaces, case ignored; a word of one character only when it is the whole query) in `text` drawn with `font` from the baseline point `start`: a plate in the theme's window tab colour (`B_WINDOW_TAB_COLOR`, Haiku's yellow tab) mixed into `row`, light when `selected`, corners from `theme_corner_radius()`. Call it before drawing the text; set the text colour afterwards. `BSummaryListItem::SetMatch()` and the store's rows use it |

**Why the picture is a raw bitmap (owner, 19 Dec 2026).** Sign in and its administrator service read other people's pictures as uid 0, from a file the person writes. Decoding a PNG or JPEG there would run a Translation Kit decoder as root on data anyone can make. The raw format (width, height, bytes per row and colour space as int32, then the rows) needs only size and length checks: B_RGBA32 or B_RGB32, at most 512 by 512, bytes per row at least four per pixel and at most 64 more, and exactly as many bytes as the rows. The file itself is at most 512 KiB, is not a link (no part of the path is followed), has one name and belongs to the account. The person picks a PNG or JPEG in Settings › Accounts, which decodes it as that person, takes the middle square at 256 by 256 (128 before 19 Dec 2026; those pictures keep working) and sends the raw bytes to Sign in. Every reader cuts the picture to its own circle with `r5_account_picture_round()`, which takes the mean of the photo's pixels under each pixel of the circle, so any stored size from 1 to 512 works.

`BUserCard::SetPicture()` and `BUserListItem::SetPicture()` (added 18 Dec 2026) take the uncut photo (`r5_account_picture(login, 0)`) and draw it with `r5_account_picture_draw()` in place of the avatar icon, cut once for the size they are shown at. `r5_avatar_draw()` itself is for icons: it draws them smaller than the circle and grays them for someone who is not an administrator.

```cpp
// when the list is built, not in Draw()
BBitmap* photo = r5_account_picture(login, 0);
card->SetPicture(photo);
delete photo;
```

## Display scale

Added 24 Dec 2026, at the end of `<R5UI.h>` (`docs/design/SCALING.md`, phase 2). app_server draws the desktop larger; programs keep counting in the same units. Most programs need none of these calls. Icons are sharp by themselves: the calls of `libr5icons.so` and `BIconUtils` attach a picture with more pixels (`docs/ICONS.md`, "Sharp pictures"; the six calls there were added on 24 Dec 2026, phase 3). A program that draws its own bitmap attaches one with `r5_bitmap_set_sharp()`, or makes the bitmap `size * scale` large and draws it into a rectangle of `size`.

| Call | What it does |
|---|---|
| `status_t r5_screen_scale(screen_id id, float* scale)` | The scale the screen is drawn at now: 1.0, 1.25, 1.5, 1.75, 2.0, 2.5 or 3.0. 1.0 when the desktop cannot be scaled, as in Safe mode. `B_BAD_VALUE` for a screen that is not there. |
| `status_t r5_window_scale(const BWindow* window, float* scale)` | The same for the screen the window is on. Call it from the window's thread or with the window locked. |
| `status_t r5_screen_recommended_scale(screen_id id, float* scale)` | The step R5 recommends, from the screen's size and mode. 1.0 when the size is not known. |
| `status_t r5_screen_scale_steps(screen_id id, float* scales, int32* count)` | The steps the person may choose, smallest first. `count` is the room in `scales` and becomes the number there are; 7 is always enough. None when the desktop cannot be scaled now. |
| `status_t r5_screen_chosen_scale(screen_id id, float* scale)` | What the person chose for that screen's monitor, 0 without a choice. It can be larger than `r5_screen_scale()` when the mode of the moment has no room for it. |
| `status_t r5_set_screen_scale(screen_id id, float scale)` | Chooses the scale of that screen, stores it for the signed-in person and the monitor, and shows it at once. 0 forgets the choice. Only Settings calls it. `B_BAD_VALUE` for a scale that is not one of the steps, `B_NOT_SUPPORTED` when the desktop cannot be scaled now. |

Each screen has a scale of its own (since 25 Dec 2026, phase 4), so ask for the screen you mean: `r5_window_scale()` for the one a window is on. A window is on the screen that holds most of it. It hears of a new scale with `B_SCREEN_CHANGED`, which has it in the added field `float "r5:scale"`, also when the person drags it to a screen with another scale and lets go. While it is dragged it keeps the scale it had.

## Sharp 1:1 bitmap drawing

Added 30 Nov 2026 (issue #4720), at the end of `<R5UI.h>`:

| Call | What it does |
|---|---|
| `void r5_draw_bitmap_1to1(BView* view, const BBitmap* bitmap, BRect frame)` | Draws `bitmap` at its exact pixel size (never scaled), centred inside `frame` on a whole-pixel origin (`floorf`), with `B_OP_ALPHA` and `B_PIXEL_ALPHA` / `B_ALPHA_OVERLAY`, then restores the view's drawing and blending modes |

**Drawing rule for sharp icons:** compute the icon size as a whole number (`roundf(u * N)`), render the `B_RGBA32` bitmap from HVIF at exactly that size, draw it 1:1 at a whole-pixel origin with `r5_draw_bitmap_1to1()` (or `DrawBitmap(bitmap, BPoint(floorf(x), floorf(y)))`, never a destination `BRect` of another size), and re-render the bitmap on `B_FONTS_UPDATED` and, for another scale of the desktop, on `B_SCREEN_CHANGED`. `BSidebarItem`, `BPageHeader`, `BActionCard`, `BCardStrip` (when not shrinking), Settings, and About R5 follow this rule. `BSidebarItem` draws Home's R5 pebble directly without a white disc behind it so the wave hole shows the row colour in light and dark themes.

## Round fills

Added 9 Dec 2026, at the end of `<R5UI.h>`. The shapes of `BView::FillRoundRect()` and `BView::FillEllipse()`, in the view's high color:

| Call | What it does |
|---|---|
| `void r5_fill_round_rect(BView* view, BRect rect, float xRadius, float yRadius)` | Fills `rect` with round corners. A radius of 0 fills a square rect |
| `void r5_fill_ellipse(BView* view, BRect rect)` | Fills the ellipse in `rect` |
| `void r5_fill_ellipse(BView* view, BPoint center, float xRadius, float yRadius)` | Fills the ellipse round `center` |

Each one draws with `B_OP_ALPHA`, `B_PIXEL_ALPHA` and `B_ALPHA_COMPOSITE`, so the antialiased edge is blended with what is already in the view, on a panel and on glass. Then it puts the view's drawing and blending modes back; the high color is not changed. In `B_OP_COPY`, the default, Painter blends that edge with the view's low color instead, which leaves light or dark corners wherever the low color is not the color under the shape (the Sign in field in build w39). Use these for a round shape of a single color in a view that draws its own surfaces. A shape with a pattern or a gradient keeps `BView`'s own call. libr5ui's own cards, notes, buttons, sidebar and fields use them, and so do the R5 programs that draw round shapes of their own.

A line round a round shape (a border, a focus or selection ring) is drawn the same way, not with a 1 px `StrokeRoundRect()` or `StrokeEllipse()`: a stroke keeps the straight sides on whole pixels but spreads each arc over two pixel rows, so the corners look paler than the sides. Fill the shape in the line colour, then fill it again inset by the line width (radius minus the width) in the opaque face colour. That is how the control look draws a text field, and how libr5ui's cards, choice cards, card strip, user card, note, accent button, segmented control and colour dots draw their lines.

## A date for a list

Added 29 Dec 2026 (Tracker), at the end of `<R5UI.h>`:

| Call | What it does |
|---|---|
| `status_t r5_recent_date_string(time_t when, bool withTime, BString* _text)` | A short date in the person's own format: "Today, 9:12 AM", "Yesterday, 6:05 PM", "Dec 4", and "Aug 16, 2025" for another year. Without `withTime` the first two are "Today" and "Yesterday". `B_BAD_VALUE` for a `NULL` `_text` or a time that is no date; `_text` is then unchanged |

The clock follows the 12 or 24 hour choice in Settings. Use it in a list, where people look for what is recent, and give the full date where the exact time matters, as Tracker's Get info does. The text holds until midnight: a list that stays open asks again on another day.

## Graphics card and driver names

Added 30 Dec 2026, at the end of `<R5UI.h>`, moved here from Settings so that every program uses the same words:

| Call | What it does |
|---|---|
| `status_t r5_graphics_card_name(BString* _name)` | The name of the graphics card of the main screen. `B_NAME_NOT_FOUND` when its driver does not know it; `_name` is then unchanged |
| `status_t r5_graphics_driver_name(const char* maker, const char* driver, BString* _name)` | The driver that renders, as a person reads it: "Intel driver (i915)", or "R5 driver" when `driver` is `NULL` or empty. `maker` is `r5_gpu_maker_name()`, `driver` is `r5_gpu_activity_info::driver`, both from `<SensorRoster.h>`. Without a maker it is only the name of the driver |

Users: Settings (Display and Information), Device Manager, Activity Monitor.

## A whole picture in a frame

Added 2 Jan 2027, at the end of `<R5UI.h>`:

| Call | What it does |
|---|---|
| `void r5_draw_picture_whole(BView* view, const BBitmap* picture, BRect source, BRect frame)` | Draws the piece `source` of `picture`, in its pixels, whole into `frame`: in its own shape, as large as fits, in the middle. What stays free beside it, or above and under it, continues the colors of the edge of the piece, so the frame is filled without bars. Draws nothing when `source` has no pixel of the picture or `frame` is not valid. The state of the view is put back |

It suits a piece with a quiet edge, such as a game's board with a little of its window round it. A busy edge gives stripes; then fill the frame from the top of the picture, as `BActionCard` does by default. Users: `BActionCard::SetPictureWhole()`, and Appsolutely's list rows.

## Screen picture

`r5_screen_draw()` draws the frame Settings uses for a screen. Notifications, Desktop and Deskbar, and Display all call it. The caller draws anything that sits on the glass, and any label outside the frame.

```cpp
#include <R5UI.h>

void
ExampleView::Draw(BRect updateRect)
{
	(void)updateRect;
	rgb_color fill = ui_color(B_CONTROL_BACKGROUND_COLOR);
	BRect content = r5_screen_draw(this, Bounds(), fill);
	r5_screen_caption(this, content, "21 dpi",
		make_color(255, 255, 255));
	// Draw a bar, a card, or nothing else inside content.
}
```

`bounds` is the area the picture may use. The picture keeps a 4:3 shape and is centered in that area. `contentColor` is the fill inside the frame. The returned rectangle is that fill, in the view's coordinates.

`r5_screen_caption()` draws one line centered in that rectangle. A NULL or empty string draws nothing. Text that does not fit is skipped. It does not draw a label under the frame. The caller does that in the area below `bounds`.

Pass `NULL` for the view and either call returns without drawing.

## Card

`BAppearanceKit::BCard` is a view with a group layout inside it. The header is `<Card.h>`, installed next to `<R5UI.h>`. It is not Haiku's `BCardView`. Children are added through `GetLayout()`, the same way as a `BGroupView`.

`B_CARD_DOCUMENT` fills with `B_DOCUMENT_BACKGROUND_COLOR`. `B_CARD_PANEL` fills with `B_PANEL_BACKGROUND_COLOR` tinted by `B_DARKEN_1_TINT`. The border is one pixel, `B_PANEL_BACKGROUND_COLOR` tinted by `B_DARKEN_2_TINT`. The corner radius is a quarter of `be_plain_font->Size()` (3 px at 12 pt). The inner margin is `B_USE_BIG_SPACING`. Every color comes from `ui_color()`.

On `B_COLORS_UPDATED` (a change of theme) the card takes its new face and passes it to the child views that still carry its old face, such as a `BStringView` that adopted the card's colors when it was attached (25 Nov 2026). A child with colors of its own, a text field's text view and a card inside the card keep theirs. The same happens when a document card is attached while its face is a color of its own (the dark theme): a child that was given `B_DOCUMENT_BACKGROUND_COLOR`, the light card face, takes the card's face (`AllAttached()`, 25 Nov 2026). A control (a `BControl`, such as a check box or a text field) sets the panel colors on itself when it is made; when the card is attached, a control that still has exactly those colors takes the card's face, so its label does not sit on a gray band (`AllAttached()`, 7 Dec 2026). Only views that show the card through them are searched (a transparent view color or the card's face); a child that paints a color of its own, such as a `BBox` or a tab page, keeps its controls as they are. A control added after the card is attached is not changed; give it the card's colors with `AdoptParentColors()`.

`Archive()` and `Instantiate()` keep the style. The archived class name is `BAppearanceKit::BCard`.

```cpp
#include <Card.h>
#include <LayoutBuilder.h>
#include <StringView.h>

BAppearanceKit::BCard* card = new BAppearanceKit::BCard("info",
	BAppearanceKit::B_CARD_PANEL);
BLayoutBuilder::Group<>((BGroupLayout*)card->GetLayout())
	.Add(new BStringView("title", "Processors"))
	.Add(new BStringView("value", "2"));
```

## Sidebar item

`BAppearanceKit::BSidebarItem` is one row in the sidebar. The header is `<SidebarItem.h>`.

A row with a label and an id is a Home row, a category, or a page. An empty label and an empty id is a separator: it cannot be selected, and it draws one line in `B_LIST_BACKGROUND_COLOR` tinted by `B_DARKEN_2_TINT`.

`Update()` sets the height from `u = be_plain_font->Size() / 13`. Home is `u*8` of top padding plus a row of `u*34`. A separator is `u*13` (`u*6`, a 1 px line, `u*6`). Any other row is `u*36` plus a `u*2` gap.

`DrawItem()` draws the icon only on a top-level row, with `B_OP_ALPHA` and `B_PIXEL_ALPHA` / `B_ALPHA_OVERLAY`. A child has no icon. Its text starts where the category name starts. Text that does not fit ends with an ellipsis.

Home and a selected row are bold. A category that is not selected uses a SemiBold face of the same family when that face exists, and bold otherwise. A child label is plain. The selection is a rounded rectangle in `B_STATUS_BAR_COLOR`, inset `u*6` from the left and right of the list, with corner radius `u*4` and text in `B_LIST_BACKGROUND_COLOR`. `B_LIST_SELECTED_BACKGROUND_COLOR` is gray in the default set (`{190, 190, 190}`), so it does not match the mockup. `B_STATUS_BAR_COLOR` is the R5 blue in the default set (`{50, 150, 255}`). A dark theme that changes the status bar changes this row too. That is accepted for now: the row follows one theme color, and that color is the one that already looks right. The row under the pointer gets the same rounded rectangle in 28/255 of `B_STATUS_BAR_COLOR` mixed into the list background; a separator, a disabled row and the selected row get no hover. The list redraws in full when its width changes (`B_FULL_UPDATE_ON_RESIZE`), so a scroll bar that hides at start leaves no old edge behind. A child that is not selected uses the list text mixed so that 80 percent of the color is the text and 20 percent is the list background. Category icons are `u*24`. Home draws a white circle of `u*24` (`B_LIST_BACKGROUND_COLOR`) and the pebble at `u*20` inside it. The circle is filled with `B_OP_COPY`, then the bitmap is drawn with alpha again, because the pebble's wave is a hole and a copy-mode blit turns that hole black or blue.

A folded category draws its count on the right at `u*11`, in `mix_color()` of the list background and the list text with amount 140 (the stand-in for `#64748b`). An unfolded category draws `B_DOWN_ARROW` there instead. A child with `B_SIDEBAR_BADGE_LOCKED` draws `R5_ICON_LOCKED` at `ComposeIconSize(B_MINI_ICON)`, with the bitmap alpha multiplied by 60 percent. The line under Home is `tint_color()` of the list background with `B_DARKEN_1_TINT` (the stand-in for `#e2e2e2`), inset `u*4`.

`Archive()` and `Instantiate()` keep the label, id, keywords, count, badge, emphasis, and icon. The archived class name is `BAppearanceKit::BSidebarItem`.

```cpp
#include <SidebarItem.h>

BAppearanceKit::BSidebarItem* home = new BAppearanceKit::BSidebarItem(
	"Home", "home", pebble);
home->SetEmphasized(true);
```

## Sidebar

`BAppearanceKit::BSidebar` is an outline list of `BSidebarItem` rows. The header is `<Sidebar.h>`. Categories are top-level items. Pages are added with `AddUnder()`. The scroll bar stays outside: the caller wraps the sidebar in a `BScrollView`.

`SetSingleExpand(true)` is the default. Unfolding one category folds the others. `ExpandOnly(NULL)` folds every category. While a filter is active, more than one category may stay unfolded.

`Draw()` paints one round rectangle behind an unfolded category and its pages. The fill is `mix_color()` of `B_LIST_BACKGROUND_COLOR` and `B_CONTROL_HIGHLIGHT_COLOR` with amount 40. The corner radius is a quarter of `be_plain_font->Size()`. The rows themselves draw the icon, the text, and the selection. The outline list's expander triangle is not drawn. `SetFooter()` draws a panel at the bottom of the list when the text is not empty and the rows leave room for it. The panel is inset `u*4`, padded `u*10`, and filled with `mix_color()` of the list background and `B_CONTROL_HIGHLIGHT_COLOR` at amount 18 (the stand-in for `#f3f6fb`). Its border is the same mix at amount 48 (the stand-in for `#dbe3ef`). The word "Tip:" is bold in `B_DOCUMENT_TEXT_COLOR`. The rest of the footer is `u*11` in `mix_color()` of the list background and the list text at amount 150 (the stand-in for `#475569`). That same mix, at amount 160, is the muted text on a card and under a page title. Card and heading borders use `tint_color()` of `B_PANEL_BACKGROUND_COLOR` with `B_DARKEN_2_TINT` (the stand-in for `#c4c4c4` and for the dashed `#b9b9b9`).

`ItemForId()` finds a row by its id. `SelectId()` unfolds the parent when there is one, selects the row, and scrolls it into view. It returns false when the id is missing. While it changes what is unfolded it clears the selection message, then puts that message back, so an arrow key does not open a page.

`SetFilter()` hides children whose label and keywords do not contain the text, ignoring case. A category with no remaining match is hidden. An emphasized row and a separator stay. Every category that still has a match is unfolded. An empty filter shows every row again and unfolds the category that was open before the filter. Hidden rows are kept and put back. They are not deleted.

`MouseDown()` on a category selects it and calls `ExpandOnly()`. `MouseDown()` on a page or on Home leaves the click to the outline list. `KeyDown()` moves with Up and Down and skips a separator. Right unfolds the selected category. Left folds it. Enter posts the selection message.

`Archive()` and `Instantiate()` keep whether one category unfolds at a time. The archived class name is `BAppearanceKit::BSidebar`. The rows are archived with the outline list.

```cpp
#include <Sidebar.h>

BAppearanceKit::BSidebar* list = new BAppearanceKit::BSidebar("sidebar");
list->AddItem(home);
list->AddItem(system);
list->AddUnder(display, system);
list->SetFilter("display");
```

## Action card

`BAppearanceKit::BActionCard` is a document card that sends a message. The header is `<ActionCard.h>`. It is a `BCard` with style `B_CARD_DOCUMENT` and a `BInvoker`. It has no child views. It draws itself.

The icon sits at the top left at `ComposeIconSize(40)`. The title uses `be_bold_font`. The summary uses `be_plain_font`, wraps to at most two lines, and the second line ends with an ellipsis. The gap and the inner margin are `be_control_look->DefaultItemSpacing()`.

A tag is a small round label. Its text is `be_plain_font` at 0.85 of that size, bold. The fill is `mix_color()` of `B_DOCUMENT_BACKGROUND_COLOR` and the tag color with amount 30. The text is the tag color tinted by `B_DARKEN_3_TINT`. The default tag color is `B_CONTROL_HIGHLIGHT_COLOR`. Tags wrap onto the next line.

The card follows the pointer, the pressed button, and the keyboard focus. Hover mixes 10/255 of `B_STATUS_BAR_COLOR` (the list's selection blue) into the document fill, draws the border in `B_STATUS_BAR_COLOR`, and adds a soft inner ring of 70/255 of that blue, as in the mockup. Pressed mixes 26/255 into the fill. Focus draws the focus ring inside the card ("Choice card"); a picture of `SetPicture()` is cut off inside that ring while the card has the focus. The corner radius is a quarter of `be_plain_font->Size()`.

A click on a tag sends the tag message with `int32` `"be:tag"` and string `"be:label"`. A click on the rest of the card calls `Invoke()`. Space and Enter do the same. The card is navigable. `AttachedToWindow()` aims the invoker at the window when no target was set.

`GetPreferredSize()` and `MinSize()` follow the text and the tags. A width of 0 is treated as 280. The caller may still set an explicit minimum, and Settings does that at 280 wide.

`Archive()` and `Instantiate()` keep the title, summary, tags, tag color, icon, invoke message (`"r5:invoke"`), and tag message. The archived class name is `BAppearanceKit::BActionCard`.

Added 21 Dec 2026 (Appsolutely round 2, the store's cards): `SetPicture(bitmap)` puts a picture, a screenshot, across the top of the card, inset as in `BChoiceCard`, scaled to the card's width with bilinear filtering and kept in shape; under it come the icon at 32, the title, one line of the summary and the tags. The bitmap is copied; `NULL` takes it away. With a picture the card may be narrower: its minimum size is 180 by 181 at font size 12 (the picture of 128, then the icon, title and one line). `SetFaintTags(true)` draws each tag as a small dot in the tag colour with gray text and no fill, so a label such as "Made for R5" falls back into the card; off draws the filled tags. `Picture()` and `FaintTags()` read them back. Both are archived (`"r5:picture"`, `"r5:faint"`). Changed and added 21 Dec 2026 (Appsolutely round 3, the Store look 1:1): the picture now fills the card's top edge to edge, 128 high at 12 points, drawn as a cover from its top (the mockup's `.app .pic`), with a line under it; its corners follow the card under R5 Modern. `SetPictureArea(true)` keeps that place, in a quiet face, while there is no picture yet, so a row of cards has one height while screenshots load. `SetTitleNote(note)` puts a short gray text at the right end of the title's line (a category's number of apps); the title is cut to leave room. `AddTag(label, dot)` adds a tag with its own dot colour in the faint style (a "Made for R5" gold dot among gray tags); `AddTag(label)` keeps the card's style. `SetHighlighted(true)` now also tints the face with the accent (23 of 255) and draws the title in the accent, as a chosen category. Filled tags and faint dots are round in every theme (owner, 25 Dec 2026). `MinSize()` follows `SetExplicitMinSize()`, as Haiku's views do; without one it stays 280 wide (180 with a picture). The icon given to `SetIcon()` is copied into a plain bitmap; before 21 Dec 2026 each copy was a bitmap that accepts views, which gave every card an offscreen window and its thread (`BPageHeader` likewise).

Added 2 Jan 2027 (Appsolutely): `SetPictureWhole(true)` shows the whole picture of `SetPicture()` in its place, drawn by `r5_draw_picture_whole()` ("A whole picture in a frame"), instead of filling the place from the picture's top. Off by default. `PictureWhole()` reads it back. It is archived (`"r5:picture_whole"`).

```cpp
#include <ActionCard.h>

BAppearanceKit::BActionCard* card = new BAppearanceKit::BActionCard(
	"system", new BMessage('open'));
card->SetTitle("System");
card->SetSummary("Display, sound, notifications, virtual memory, and this computer.");
card->SetIcon(icon);
card->AddTag("Display");
```

## Choice card

`BAppearanceKit::BChoiceCard` (7 Dec 2026) is one choice of several, shaped like `BRadioButton`. The header is `<ChoiceCard.h>`. It is a `BControl`: the label is the card's title, `Value()` is `B_CONTROL_ON` for the chosen card, and the message is sent when the user chooses it. The cards that share a parent form one group: turning one on turns the other `BChoiceCard`s in that parent off. `SetEnabled(false)` draws the card at half strength against its parent, and it cannot be chosen.

Optional parts: `SetSummary()` (gray text under the title, wrapped to at most four lines), `SetIcon()` (the `BControl` call, as in `BButton`: `BControl` keeps the icon and makes its gray copy with `B_CREATE_DISABLED_ICON_BITMAPS`, `IconBitmap()` returns it; drawn 1:1 at the left), `SetShowsMarker(true)` (the radio dot of `be_control_look` at the left, for a list of ways to do something), `SetTag()` (one small label beside the title, such as "Not available yet") and `SetUsage(systemFraction, usedFraction)` (an 8 pixel bar under the summary: the system part gray, the used part blue; `ClearUsage()` removes it). With the marker the card uses the larger measures of the mockup's option card (padding 14 by 16, title 14, summary 12.5 at 12 points); without it the measures of a disk card (padding 12 by 14, title 13.5, summary 12). `SetIconAbove(true)` (7 Dec 2026, `IconAbove()` reads it) makes a tall card for a choice between a few large options: the marker stays in its corner, the icon is drawn 1:1 in the middle with the title centred 20 pixels under it (bold, 16 at 12 points), and the tag and usage bar are not drawn. Since 8 Dec 2026 (the recovery app, screen `r2`) a `\n` in the title breaks it into at most two centred lines, and a summary is wrapped to the card and drawn centred 6 pixels under the title, in the summary's gray; a card without a summary is drawn as before. The caller sets the icon size (the welcome screen uses 96 at 12 points) and usually the card's height. It is archived as `r5:iconAbove`.

`SetPicture(const BBitmap*)` (9 Dec 2026, the Theme page, `Picture()` reads it) puts a picture across the top of the card: the card copies the bitmap and scales it to its width minus 6 pixels on each side (at 12 points), keeping its shape (bilinear), 6 pixels from the top; the title (bold 12.5) and the summary (plain 11.5) sit left under it, 7 pixels lower, one line each, cut with an ellipsis, so the cards of one row are equally high. The picture wins over the icon, the marker, `SetIconAbove()`, the tag and the usage bar, which are not drawn. A bitmap with transparent corners keeps them: the card face shows through. A card that is turned off draws the picture at half strength. The height follows the width; the least size is 90 pixels wide at that width's height, the preferred width 146. `NULL` turns it off. Hand in a bitmap at least as large as the picture will be shown (the Theme page draws its pictures at twice the size, 268 by 156 at 12 points), so it stays sharp. Archived as `r5:picture`.

`SetCornerAction(BMessage*)` (9 Dec 2026, `CornerAction()` reads it) puts a small round delete badge in the top right corner (18 pixels across, 4 from the top and the right, at 12 points; `B_FAILURE_COLOR` with a white cross, darker while pressed, so the themes and Classic follow it). A click on the badge, or Delete on the focused card, sends that message to the card's target (`Invoke(message)`) instead of choosing the card; a click elsewhere on the card chooses it as before. The card owns the message, as with `SetMessage()`; `NULL` removes the badge. `CornerFrame()` returns where the badge is drawn, or an invalid `BRect` without one. The badge stays round in every look. Archived as `r5:corner`.

`SetDashedBorder(bool)` (9 Dec 2026, `DashedBorder()` reads it) draws the border dashed, 4 on and 3 off on the straight sides with solid corners, for a card that adds something rather than being one of the choices (the Theme page's "Save as theme…"). The ring of the chosen card and the focus ring are solid. It is the same internal routine as the end card of `BCardStrip`. Archived as `r5:dashed`. Such a card is still a member of the group: the caller treats its message as an action and turns the card off again, as the Theme page does.

`SetPictureBeside(BSize)` (13 Dec 2026, the Wallpaper page, [#4996](https://github.com/r5-operating-system/r5os/issues/4996); `PictureBeside()` reads it) draws the card as a card of `BCardStrip`: the picture of `SetPicture()` kept in shape, never made larger, centred in a box of that size at the left; the bold title and the summary in the strip's small font beside it, one line each, cut with an ellipsis; chosen, it is filled lightly with `B_STATUS_BAR_COLOR` and ringed 2 pixels in it, with the focus ring inside while the card or its parent has the focus. It is drawn by the same internal routine as an item of `BCardStrip` (`CardDrawing.cpp`), so the two cannot drift apart. Its preferred width is the strip's card width. An empty size turns it off; it wins over the other layouts. Archived as `r5:beside`. Use it with `BCardStrip::AddCard()`.

`SetPicture()`, `SetCornerAction()`, `SetDashedBorder()` and `SetPictureBeside()` were added at the end of the class, without a virtual, so nothing that shipped changed: a card that uses none of them looks and behaves as before.

The chosen card has a border and a 1 pixel ring in `B_STATUS_BAR_COLOR`. The keyboard focus is a ring of its own inside the card (24 Dec 2026, [#5810](https://github.com/r5-operating-system/r5os/issues/5810)): 1 pixel in `B_KEYBOARD_NAVIGATION_COLOR`, 4 from the edge at 12 points, with corners that follow the card's. On a dark card a dark navigation color is mixed half with white, because the default dark blue does not show there. The border does not change with the focus, so a card that only has the focus does not look chosen, and a chosen card shows that it has the focus. `BActionCard`, `BCardStrip` and `BUserCard` draw the same ring, by one internal routine (`r5ui_draw_card_focus()` in `CardDrawing.cpp`). Space and Enter choose the focused card. Corners are square, and round (8 at 12 points) under a look that asks for the R5 style ("Following the controls"). A title and tag wider than the card are cut with an ellipsis (the title first), and the usage bar stays inside the card (7 Dec 2026). The height follows the width (`HasHeightForWidth()`). An explicit minimum or maximum height (`SetExplicitMinSize()`, `SetExplicitMaxSize()`) wins over the height for the width since 8 Dec 2026, so a row of cards can have one height; the icon, title and summary stay centred in it. `Archive()` and `Instantiate()` keep the title, summary, tag, marker, icon, usage bar (`r5:system`, `r5:used`), picture, corner action, dashed border and message. The card face, the line breaking and the tag are the same internal code as `BCard`, `BActionCard` and `BNote` (one wrap routine; a line break in the text starts a new line, a run of them one empty line). The view has a transparent background (`B_TRANSPARENT_BACKGROUND`): outside the round corners the parent shows, glass too, and the card paints no colour of its own there. On `B_FONTS_UPDATED` the text is wrapped again and the layout asked again; on `B_COLORS_UPDATED` it draws again.

What was checked first: `BRadioButton` has a label only; `BActionCard` sends a message but has no selection and no group; `BCardStrip` is one horizontal row with sideways scrolling, not a column or a grid of choices. The Theme page drew its own private cards (`ThemeCards`); since 9 Dec 2026 it uses this class, with `SetPicture()` and `SetCornerAction()` added for it ([#4995](https://github.com/r5-operating-system/r5os/issues/4995)). Since 13 Dec 2026 the Wallpaper page's picture cards are this class too, inside its `BCardStrip` (`SetPictureBeside()`, `BCardStrip::AddCard()`, [#4996](https://github.com/r5-operating-system/r5os/issues/4996)); the page looks as before.

```cpp
#include <ChoiceCard.h>

BAppearanceKit::BChoiceCard* erase = new BAppearanceKit::BChoiceCard("erase",
	"Erase disk and install R5",
	"Deletes all files on the selected disk.", new BMessage('how '));
erase->SetShowsMarker(true);
erase->SetValue(B_CONTROL_ON);
```

Users: the R5 installer (how to install, the disk and partition cards) the welcome screen of the installation media (Try R5 and Install R5, with `SetIconAbove()`), the recovery app (its three actions, with `SetIconAbove()` and a summary; the states, versions and drives), and the Settings Theme page (one card for each theme, five to a row, with `SetPicture()`; your own themes with `SetCornerAction()` for Delete; "Save as theme…" with `SetDashedBorder()`).

## Page header

`BAppearanceKit::BPageHeader` is the heading card at the top of a page. The header is `<PageHeader.h>`. It is a `BCard` with style `B_CARD_DOCUMENT`. It has no child views.

`SetEyebrow()` with NULL or an empty string hides that line and leaves no gap. The eyebrow uses `be_plain_font` at 0.9 of that size. When the font family has a style named SemiBold, that style is used. Otherwise the line stays plain. The color is the document text mixed so that 60 percent is the text and 40 percent is the document background.

The title uses `be_bold_font` at 8 points above that font's size. The subtitle uses `be_plain_font`, mixed so that 70 percent is the document text and 30 percent is the document background. Each line is cut with an ellipsis in the width left of the icon.

The icon is drawn in a square of 48 units (`be_plain_font` size / 13 * 48), vertically centered, 16 units from the right edge. Hand in a bitmap of exactly that size, as Settings does: a bitmap of another size is stretched to the square and loses its sharp edges (CPU Info did that until 22 Nov 2026). The preferred height follows the lines and the icon. The maximum width is unlimited and the maximum height is the preferred height.

`Invalidate()` runs on `B_COLORS_UPDATED` and `B_FONTS_UPDATED`. `Archive()` and `Instantiate()` keep the three lines and the icon. The archived class name is `BAppearanceKit::BPageHeader`.

```cpp
#include <PageHeader.h>

BAppearanceKit::BPageHeader* heading = new BAppearanceKit::BPageHeader("heading");
heading->SetEyebrow("System");
heading->SetTitle("Notifications");
heading->SetSubtitle("Manage alerts and notifications");
heading->SetIcon(icon);
```

## Screen arrangement

`BAppearanceKit::BScreenArrangement` draws one or more screens in their places on the desk, the way Display shows them. The header is `<ScreenArrangement.h>`. It is a `BView` and a `BInvoker`. A click, Space, or Enter sends the message from the constructor with `int32 "be:screen"` set to that screen's id. The target is the window unless `SetTarget()` names another. The view does not change the system. The caller applies a change.

```cpp
namespace BAppearanceKit {

struct screen_tile {
	int32		id;			// the caller's id for this screen
	BRect		frame;		// in desktop coordinates
	const char*	name;		// copied by SetScreens()
	bool		main;		// the Deskbar is on this screen
	bool		enabled;	// false draws it dimmed
};

class BScreenArrangement : public BView, public BInvoker {
public:
	BScreenArrangement(const char* name, BMessage* selectionMessage);

	status_t	SetScreens(const screen_tile* tiles, int32 count);
	int32		CountScreens() const;
	bool		ScreenAt(int32 index, screen_tile* tile) const;
	void		SetSelected(int32 id);
	int32		Selected() const;			// -1 when none
	void		SetDraggable(bool draggable);
	bool		IsDraggable() const;
	void		SetModificationMessage(BMessage* message);	// adopted
	BMessage*	ModificationMessage() const;
	void		SetCaption(const char* caption);	// NULL or "" hides it
	const char*	Caption() const;
	void		SetEnabled(bool enabled);
	bool		IsEnabled() const;

	// Added 1 Dec 2026 (#4747, Wallpaper)
	status_t	SetScreenBitmap(int32 id, const BBitmap* bitmap);	// NULL removes
	BRect		ScreenContentFrame(int32 id) const;

	// Added 24 Dec 2026 (display scaling)
	void		SetScreenCaption(int32 id, const char* caption);	// NULL or "" removes
};

}
```

`SetScreens()` copies the tiles and returns `B_BAD_VALUE` for a negative count or a NULL list with a count. Tiles are kept in id order. `ScreenAt()` fills the caller's tile. Its `name` stays valid until the next `SetScreens()`. Arrow keys move the selection to the nearest screen in that direction.

The picture is filled with the list background mixed toward `B_CONTROL_HIGHLIGHT_COLOR` by 18, and stroked with the same mix at 48. That is the Search tip blue (`#f3f6fb` and `#dbe3ef` on the light theme). Each screen is `r5_screen_draw()`, filled with `B_DESKTOP_COLOR`. A screen with `enabled` false is filled with the panel background tinted `B_DARKEN_1_TINT`. The main screen then draws the Deskbar strip the same way Desktop and Deskbar does, following the running Deskbar. A filled circle sits in the glass with the number, starting at 1 in id order. The selected circle uses `B_STATUS_BAR_COLOR`. The others use the control border. The name is one bold line under the frame, cut with an ellipsis. A selected screen has a ring in `B_STATUS_BAR_COLOR` just outside the frame. Keyboard focus strokes the view in `B_KEYBOARD_NAVIGATION_COLOR`. The caption is one line at the bottom left, in the document background mixed toward the document text by 140 (`#64748b` on the light theme).

One screen is centered and keeps its own shape. Its height is at most 60 percent of the view. It is not stretched across the width. More than one screen are scaled together so the gaps stay, and the group is centered. `SetEnabled(false)` ignores mouse and keys. Settings uses that when the administrator lock is closed. Dragging is off unless `SetDraggable(true)` and there are two or more screens. On release, a screen snaps so its edge meets the next one, with no gap and no overlap. A screen that is let go less than 3 units from where it was picked up stays where it was, and no modification message goes out (since 25 Dec 2026). While the mouse is down the screen follows it. The modification message, adopted by `SetModificationMessage()`, then goes to the target with `int32 "be:screen"` and `BPoint "be:origin"` (the new top left in desktop coordinates).

Sizes follow `u = be_plain_font->Size() / 13`. The circle is `u*22`, and `u*26` when selected. The ring is `u*3` thick and sits `u*2` outside the frame. The name is `u*10`. The caption is `u*11`, `u*12` in from the left and `u*8` up from the bottom. The minimum size is `u*220` by `u*100`. The preferred height is 140 at a 12 point font.

`SetScreenBitmap()` (added 1 Dec 2026, #4747) puts a picture inside the screen with that id: drawn over its desktop colour, scaled to the screen's glass with bilinear filtering, under the Deskbar strip and the number. The view keeps a copy; `NULL` removes it. The Wallpaper page shows each screen's wallpaper this way. `ScreenContentFrame()` is where that picture goes, in view coordinates, where the screen rests (also while it is dragged); it is not valid before the view drew the screen. The Wallpaper page uses it to drag a Manual picture. A tile with an empty `name` draws no name; the room under the screens stays.

`SetScreenCaption()` (added 24 Dec 2026) puts a second line under the name of the screen with that id, `u*10` in the hint colour. Display shows the scale there. The screens are then drawn a little smaller to make room; without such a line nothing changes. It stays with `SetScreens()`.

`Archive()` and `Instantiate()` keep the tiles, the selection, the caption, and whether it can be dragged; not the pictures or the second lines. The archived class name is `BAppearanceKit::BScreenArrangement`.

```cpp
#include <ScreenArrangement.h>

BAppearanceKit::BScreenArrangement* screens
	= new BAppearanceKit::BScreenArrangement("screens",
		new BMessage('pick'));
BAppearanceKit::screen_tile tile;
tile.id = 0;
tile.frame.Set(0, 0, 1279, 799);
tile.name = "Screen";
tile.main = true;
tile.enabled = true;
screens->SetScreens(&tile, 1);
screens->SetDraggable(false);
screens->SetCaption(NULL);
```

## User card

`BAppearanceKit::BUserCard` is a compact account card with an avatar, display name, and role badge. The header is `<UserCard.h>`. It is a `BControl` that sends a message when clicked or activated with Space or Enter. `SetSignedIn(true)` / `IsSignedIn()` (added 25 Nov 2026) marks an account that currently has a running session with a green dot (`B_SUCCESS_COLOR`) and "Signed in". Archived as `"r5:signedIn"`.

```cpp
#include <UserCard.h>

BAppearanceKit::BUserCard* card = new BAppearanceKit::BUserCard(
	"user", "user", "User", "Administrator", avatarBitmap,
	new BMessage('usel'));
card->SetSignedIn(true);
```

## User list item

`BAppearanceKit::BUserListItem` is a two-line item for `BListView` adhering to `docs/STYLE.md`. The header is `<UserListItem.h>`. It draws a circular avatar, the display name in bold on the first line, and `@login · role` on the second line. `SetSignedIn(true)` / `IsSignedIn()` (added 25 Nov 2026) draws a green dot (`B_SUCCESS_COLOR`) and "Signed in" on the right of the row. Archived as `"r5:signedIn"`.

```cpp
#include <UserListItem.h>

listView->AddItem(new BAppearanceKit::BUserListItem(
	"user", "User", "Administrator", avatarBitmap));
```

## Password control

`BAppearanceKit::BPasswordControl` is a password field with an integrated show/hide eye toggle button. The header is `<PasswordControl.h>`. The eye is `R5_GLYPH_EYE` while the password is hidden (a click shows it) and `R5_GLYPH_EYE_OFF` while it is shown. `SetPlaceholder("Enter password")` sets the gray text shown while the field is empty. `SetInvalid(true)` draws the border in `B_FAILURE_COLOR`. It is not a virtual method. `IsInvalid()` reads that flag. The flag is not archived. The field text is Manrope one step larger than body text (14 on 12), and the focus ring is drawn inside the control's own bounds. Since 9 Dec 2026 the frame is the control look's `DrawTextControlBorder()`: the same line, radius and focus ring as every `BTextControl`, following the theme. `Archive()` and `Instantiate()` keep whether the password is shown and the placeholder. They do not keep the password. The archived class name is `BAppearanceKit::BPasswordControl`. `SetModificationMessage()` (added 7 Dec 2026) is sent on every change of the text, as by `BTextControl`, also by `SetText()`; the control takes the message, and `ModificationMessage()` returns it. The control draws no label: put a `BStringView` beside it, as the Network shares window of Tracker does. Since 8 Dec 2026 (issue #5043) the typed password is wiped: the text view wipes its buffer on every change, on `SetText()` and when it is freed, and has no undo (libbe `BTextView` does this for any view that ever hid typing, `HideTyping(true)`, so a `BTextControl` used for a password gets it too); showing and hiding the password copies it through a `BSecureBuffer`. `Text()` points into that buffer: a caller that copies it (`BString`, `BMessage`) wipes its own copy. Since 7 Dec 2026 `MinSize()`, `MaxSize()` and `PreferredSize()` honour the explicit sizes (`SetExplicitMinSize()` and the others), as Haiku views do; a form can give it the height of a compact `BTextField`. The frame sits 2 mockup pixels inside the bounds (the focus ring), on every side. `SetShowsRevealButton(false)` (added 8 Dec 2026) leaves the eye out, so the password cannot be shown, and hides a shown one again; the text then uses the width of the eye. `ShowsRevealButton()` reads it. It is on by default and not archived. Recovery's sign in uses it (mockup `r1`). `GetFrameInsets(&left, &top, &right, &bottom)` (added 12 Dec 2026, #5321) says where the frame sits inside the bounds, the same as `BTextField::GetFrameInsets()` ("Text field"), because both draw the same frame; each argument may be `NULL`. Sign in, Recovery and the installer line up a label, a button, a menu or the strength bar with it instead of working out the ring themselves.

```cpp
#include <PasswordControl.h>

BAppearanceKit::BPasswordControl* password = new BAppearanceKit::BPasswordControl(
	"password", "Password", "", new BMessage('sign'));
```

`BAppearanceKit::BPasswordStrengthBar` was added on 24 Nov 2026 (accounts step 5). It is in the same header, and it draws the strength hint under a new password. It has four parts, lit from the left as far as the strength goes:

- red for weak;
- a mix of red and green for fair;
- green from good on.

`SetStrength(0..4)` sets the strength. `StrengthOf(password)` gives it: 0 for empty, 1 under 8 characters, and up to 4 for a long phrase that mixes kinds of characters. `HintFor(strength)` gives the line shown under the bar, for example "Weak. Use at least 8 characters.". Both are static.

Its users:

- "Add account" and "Change password" in Settings;
- the first-start screen of Sign in.

```cpp
BAppearanceKit::BPasswordStrengthBar* bar
	= new BAppearanceKit::BPasswordStrengthBar("strength");
int32 strength = BAppearanceKit::BPasswordStrengthBar::StrengthOf(text);
bar->SetStrength(strength);
hint->SetText(BAppearanceKit::BPasswordStrengthBar::HintFor(strength));
```

## Menu field height

Added 12 Dec 2026 (#5321), at the end of `<R5UI.h>`. `void r5_menu_field_set_frame_height(BMenuField* field, float height)` makes the frame of a `BMenuField` as tall as a text field's, so a menu and a field in one row have the same box. The frame is the rect the menu field gives the control look, its menu bar's frame plus `BMenuField`'s 2 pixel margin (`BMenuField::_DrawMenuBar()`). `height` is in `BRect` units: for a `BTextField`, its height less its frame insets. The bar grows by its item margins, the same amount above and below the label, so the label stays in the middle. A menu field already that tall or taller is not changed. Call it once the menu field has its menu and font, before the window is laid out. Putting the two views in one row, both `B_ALIGN_VERTICAL_CENTER`, stays the caller's.

What was checked first: Haiku sizes a `BMenuField` from its font and has no call to make it taller. HaikuDepot's filter row and Mail's header fields put a `BTextControl` beside a `BMenuField` and rely on the look giving both the same height. `BMenu::SetItemMargins()` is protected; libr5ui reaches it through `BPrivate::MenuPrivate`, as Tracker's `IconMenuItem.cpp` does, and then invalidates the bar's layout, because `SetItemMargins()` does not drop the preferred size the bar has cached.

```cpp
#include <MenuField.h>
#include <R5UI.h>
#include <TextField.h>

search->SetCompact(true);
float top, bottom;
search->GetFrameInsets(NULL, &top, NULL, &bottom);
r5_menu_field_set_frame_height(scope, search->MinSize().height - top - bottom);
search->SetExplicitAlignment(
	BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_VERTICAL_CENTER));
scope->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT, B_ALIGN_VERTICAL_CENTER));
```

Users: Sendan's search row, and Recovery's sign in (the Administrator menu above the password field, both 30 mockup pixels; the view's explicit height alone had left the menu's box at the menu's own height). With a `BPasswordControl`, take the insets from its own `GetFrameInsets()`.

## Text field

`BAppearanceKit::BTextField` (30 Nov 2026) is a one-line plain-text field with the same frame as `BPasswordControl` (the control look's text field frame): the same radius, the same focus ring, and the same height of 38 mockup pixels. The header is `<TextField.h>`. It is not a password field and it has no eye. Around the frame the parent shows, glass too (`B_TRANSPARENT_BACKGROUND`, 7 Dec 2026), as with `BPasswordControl`. `SetPlaceholder()` is the gray text while the field is empty. `SetRightHint()` is the gray text at the right edge, such as a home path. The control's message is sent on Enter and when the focus leaves a field whose text changed. `SetModificationMessage()` is sent on every change. `SetCompact(true)` uses 30 mockup pixels so the field lines up with a menu and a button on a Settings page. It is not archived. `SetIcon(bitmap)` (21 Dec 2026, Appsolutely's search field) is Haiku's `BControl` call, as on `BButton`: the field draws that picture 1:1 at the left inside its frame, 10 in at 12 points, and the text starts 8 after it; `NULL` takes it away. The caller makes the picture in the theme's colours and sets it again on `B_COLORS_UPDATED` (Appsolutely: `R5_GLYPH_SEARCH` from `r5_glyph_bitmap()`). It overrides an existing virtual of `BControl`, so the class keeps its size and its table of virtuals.

`GetFrameInsets(&left, &top, &right, &bottom)` (added 12 Dec 2026, #5321) says where the frame sits inside the bounds: the rect the field gives the control look. It is named after `BControlLook::GetFrameInsets()`; here it is the frame's place inside the bounds, not the content's place inside the frame. Each argument may be `NULL`. It is the focus ring less one pixel, because the look draws the ring's outer pixel inside that rect. Use it to line up another control with the field, such as a menu ("Menu field height").

What was checked first: `BTextControl` has no placeholder, no right-edge hint and not this frame. `BPasswordControl` hides the text and draws an eye.

```cpp
#include <TextField.h>

BAppearanceKit::BTextField* name = new BAppearanceKit::BTextField(
	"name", new BMessage('name'));
name->SetPlaceholder("name@example.com");
name->SetRightHint("home: /boot/home/users/");
name->SetCompact(true);
```

Users: Add account, Change password, and the name and email on the Users and Accounts page.

## Note

`BAppearanceKit::BNote` (30 Nov 2026) is a rounded note. The header is `<Note.h>`. The fill is the window-tab colour mixed into the document background by 70, so it follows the theme, with a border mixed a step further toward the tab colour. The text is `B_DOCUMENT_TEXT_COLOR`, wrapped to the width, in `be_plain_font`, with the line gap of the old account note. The corners outside the round box show the parent: the view has a transparent background (`B_TRANSPARENT_BACKGROUND`, 7 Dec 2026), so glass shows too. The height follows the width (`HasHeightForWidth()`). The preferred width is 376 mockup pixels. It is not archived. `SetSignInMetrics()` is the Sign in plate: the tab colour mixed by 60, and the line gap of the old guest note. The height is then the height for a width of 376 mockup pixels.

What was checked first: `BTextView` wraps text and does not draw this plate. `BCard` is a document or panel card.

```cpp
#include <Note.h>

BAppearanceKit::BNote* note = new BAppearanceKit::BNote(
	"Everything you make as Guest is deleted when you log out.");
note->SetSignInMetrics();
```

`SetKind(B_NOTE_ERROR)` (7 Dec 2026, added at the end) is the red note of a failure: the fill is `B_FAILURE_COLOR` mixed into the document background by 28, a border a step redder, dark red text, Haiku's `dialog-error` icon at 20 pixels before the text, and square corners unless the look asks for the R5 style. The icon is made once per size and kept while the program runs, not on every paint. `B_NOTE_DEFAULT` is the note above. The R5 installer uses it when an installation fails.

Users: the note in Change password, and the guest and first-start notes on Sign in.

## First start window

`BAppearanceKit::BFirstStartWindow` (25 Dec 2026) is the window of a program that needs something before it can start, such as the folder with a game's files. The header is `<FirstStartWindow.h>`. On glass it has the program's icon with a title and a line under it (`BPageHeader`), a card for each way to go on (`BActionCard`), a note when something is wrong (`BNote`), and Cancel. The person cannot resize it; the height follows what is in it.

`AddCard()` adds a card with the picture of a file type and gives it back, for a tag. `AddView()` puts any other view under it, for example a progress bar. `SetNote()` shows a text, and hides the note without one. `FitHeight()` is for after a view inside was shown, hidden or changed. Cancel asks the window to quit: say in `QuitRequested()` what that means. The program hands in all texts, also that of Cancel, and opens its own `BFilePanel`, because libr5ui does not link `libtracker.so`.

What was checked first: `BAlert` has no cards, and vkQuake2 had this window as its own code. Users: vkQuake2 and Red Rocks.

```cpp
#include <ActionCard.h>
#include <FirstStartWindow.h>

// In the constructor of a class that inherits BFirstStartWindow.
AddCard("choose", B_TRANSLATE("Choose the folder with your game files"),
	B_TRANSLATE("The files stay where they are."),
	"application/x-vnd.Be-directory", new BMessage(kMsgChoose));
```

## Icon view

`BAppearanceKit::BIconView` shows one bitmap at its own pixel size. The header is `<R5IconView.h>` (Haiku already has a private `IconView.h`). The view is exactly as large as the bitmap and never scales it, so a vector icon rendered at the size it is shown stays sharp. Render the bitmap at that size, for example with `r5_vector_icon_bitmap()`, and do not stretch it with `DrawBitmap(bitmap, rect)`: a stretch of even one pixel makes the edges jagged. `SetIcon()` keeps a copy. The background is the parent's color.

```cpp
#include <R5IconView.h>

BBitmap* pebble = r5_vector_icon_bitmap(data, size, 44);
BAppearanceKit::BIconView* logo = new BAppearanceKit::BIconView("logo", pebble);
delete pebble;
```

## Accent button

`BAppearanceKit::BAccentButton` is the main action of a window: a button filled with the selection blue (`B_STATUS_BAR_COLOR`) with a bold label, white on a dark accent and black on a light one. The header is `<AccentButton.h>`. It is a `BButton`, so the message, the target, `MakeDefault()` and Enter work as before. It is exactly as high as the plain `BButton` beside it, and its face fills the place where a plain button draws its border, so the two line up (owner, 7 and 26 Dec 2026). The label is one step larger than body text, and that does not make the button higher. It is as wide as its label; for the full row width set an explicit maximum width of `B_SIZE_UNLIMITED`. Use one per window. The other buttons stay plain `BButton`s. Its corners come from the theme (21 Dec 2026): square under R5 and Classic, 7 at 12 points under R5 Modern, the same as R5 Modern's plain buttons (it was 4).

```cpp
#include <AccentButton.h>

BAppearanceKit::BAccentButton* signIn = new BAppearanceKit::BAccentButton(
	"signin", "Sign in", new BMessage('sign'));
signIn->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
```

`SetDestructive(true)` (7 Dec 2026, added at the end) fills the button with `B_FAILURE_COLOR` instead of the accent, for an action that cannot be undone, such as "Erase and install". `IsDestructive()` reads it back; it survives a change of font size, and `Archive()` keeps it as `r5:destructive`. Keep Cancel as the default button beside it. The R5 installer's erase alert is the first user.

The corners are round (4 at 12 points) under a look that asks for the R5 style ("Following the controls") and square in the R5 and Classic looks (7 Dec 2026), like the cards and the other buttons there.

## Tilt level

`BAppearanceKit::BTiltLevel` (`<TiltLevel.h>`, added 17 Nov 2026) is a spirit level seen from above: a circle with a cross and a small centre ring, and a bubble in the accent colour (`B_CONTROL_HIGHLIGHT_COLOR`). `SetValue(x, y)` moves the bubble, each -1 to 1 (left to right, top to bottom; NaN is 0), clamped, and kept inside the circle; `X()` and `Y()` read it back. It redraws only when the value changed. It shows a value; the user does not edit it. The lines mix `B_PANEL_TEXT_COLOR` into the parent's colour, so it follows dark mode. Its size follows the plain font: at least 4, preferred 7.5, at most 10 line heights square. `SetEnabled(false)` draws it gray, the bubble included, as a disabled control; `IsEnabled()` reads it back (true at first). `Archive()` keeps the value (`"r5:x"`, `"r5:y"`) and a disabled state (`"r5:enabled"`). First user: `BGameControllerMotionView` (the tilt of a game controller); a second is any program that shows a two-axis value around a centre (a balance, a stick's position).

```cpp
#include <TiltLevel.h>

BAppearanceKit::BTiltLevel* level = new BAppearanceKit::BTiltLevel("tilt");
level->SetValue(motion.acceleration[0], motion.acceleration[2]);
```

## Axis bar

`BAppearanceKit::BAxisBar` (`<AxisBar.h>`, added 17 Nov 2026) is a horizontal rounded bar for a value from -1 to 1 that fills from the middle in the accent colour: to the right for a positive value, to the left for a negative one, with a tick at 0. `SetValue()` (clamped, NaN is 0) and `Value()`. For a value that has a centre: a turn rate, a stick axis, a balance. It is not a control (that is `BSlider`) and not progress (that is `BStatusBar`, which fills from the left). One line height high, at least 5 and preferably 14 line heights wide, as wide as the layout gives it. Dark mode as `BTiltLevel`. `SetEnabled()` and `IsEnabled()` as `BTiltLevel`: gray, the fill included, when disabled. `Archive()` keeps `"r5:value"` and a disabled state (`"r5:enabled"`).

```cpp
#include <AxisBar.h>

BAppearanceKit::BAxisBar* pitch = new BAppearanceKit::BAxisBar("pitch");
pitch->SetValue(motion.rotation[0] / 360);
```

What was checked first (`AGENTS.md`, LibR5): libr5ui had no level or centred bar; `r5_level_glyph_draw()` in libr5icons draws signal and battery steps, not a position. In Haiku, `BSlider` and `BChannelSlider` are controls the user drags, `BStatusBar` fills from the left only, and nothing draws a two-axis position; `BGameControllerView` draws sticks as part of its picture, not as a view of its own. So both are new, in libr5ui, because the Game Kit uses them and other programs can.

## Card strip

`BAppearanceKit::BCardStrip` (`<CardStrip.h>`, added 17 Nov 2026) is a horizontal row of cards of which one is chosen, a `BView` and a `BInvoker`. Each card is a `BAppearanceKit::BCardStripItem` (`<CardStripItem.h>`): a picture, a bold title and one smaller subtitle line in the quiet text colour. The item copies the picture it is handed and does not load one; `BCardStrip::PictureSize()` is the size a card shows at the current font size, so render pictures at that size. A click or the left and right arrow keys (Home, End) choose a card; the chosen one is filled lightly with the accent colour and has a 2-pixel accent border (and the focus ring of "Choice card" inside it while the strip has the focus). Then the strip sends its message with `"index"` (int32) to its target (the window unless `SetTarget()` says otherwise), once per change. `Select()` chooses without a message; -1 chooses nothing. When the cards do not fit, the strip scrolls sideways: the mouse wheel, an arrow at an end that hides cards, and the keys, which keep the chosen card in view. Without cards it draws one dashed card with `SetEmptyText(title, subtitle)` and, after `SetEmptyAction(label, message)`, a button whose message goes to the strip's target. Colours come from `ui_color()` (document background, document text, `B_STATUS_BAR_COLOR`), so it follows dark mode; sizes follow the plain font. The cards and the end card have a corner of a quarter of the font size, and 8 at 12 points under a look that asks for the R5 style, like `BChoiceCard` (9 Dec 2026, `docs/design/MAIL.md` decision 24). It is as high as one card plus a margin and as wide as the layout gives it, at least one card.

| Call | What it does |
|---|---|
| `BCardStrip(name, selectionMessage)` | The strip; it owns the message |
| `AddItem(item)`, `AddItem(item, index)`, `RemoveItem(index)`, `MakeEmpty()`, `CountItems()`, `ItemAt()`, `IndexOf()`, `InvalidateItem()` | The cards. The strip owns an added item and deletes it; an item belongs to one strip; the caller owns a removed item. The selection stays on the same card when one before it comes or goes |
| `Select(index)`, `CurrentSelection()`, `ScrollToSelection()` | The chosen card, without a message |
| `PictureSize()` | The picture size of a card, in pixels |
| `SetEmptyText(title, subtitle)`, `SetEmptyAction(label, message)` | The dashed card while the strip is empty; `NULL` as the label removes the button |
| `BCardStripItem(title, subtitle, picture)`, `SetTitle()`, `SetSubtitle()`, `SetPicture()`, `Title()`, `Subtitle()`, `Picture()` | One card; a change redraws it in its strip |
| `SetEndAction(title, message)`, `SetEndActionEnabled()`, `IsEndActionEnabled()` | Added 30 Nov 2026 (#4725). A dashed card after the last card: a plus in a ring and the title, in the dash of the Theme page's "Save as theme…" card. A click sends the message to the strip's target; it is never chosen. It also stands in an empty strip, instead of the empty card. Disabled: faded, no message. `NULL` title removes it |
| `BCardStripItem::SetStatusColor(color)`, `ClearStatusColor()`, `GetStatusColor(&color)` | Added 30 Nov 2026 (#4725). A dot before the subtitle: ready, warning or error |
| `BCardStripItem::SetLevels(levels, colors, count)`, `CountLevels()`, `LevelAt()`, `LevelColorAt()` | Added 30 Nov 2026 (#4725). Up to 16 bars along the bottom, one per value from 0 to 1, in its colour (a printer's ink) |
| `IndexAt(where)` | Added 1 Dec 2026 (#4747). The card under a point, or -1 (no card, the end card, or a scroll arrow). For a context menu: the Wallpaper page's right click ("Set for all screens", "Set for screen N") |
| `AddCard(BChoiceCard*)`, `CountCards()`, `CardAt(index)`, `IndexOfCard(card)` | Added 13 Dec 2026 (#4996, Wallpaper). The cards can be `BChoiceCard`s instead of items: the strip adds the card as its child, places it where an item would be, at an item's size, and moves it as the strip scrolls; the arrows at the ends and the line round the strip are drawn over the cards (`B_DRAW_ON_CHILDREN`). Make the card with `SetPictureBeside(PictureSize())` and it looks like an item; the strip keeps the picture box at `PictureSize()` when the font changes. The card is only drawn: its clicks and the mouse wheel go to the strip (a message filter), which chooses, scrolls and calls a subclass's `MouseDown()` (the right-click menu) as for an item, and keeps the keyboard focus, so the keys work as before. `Select()`, `CurrentSelection()`, `IndexAt()` and the `"index"` of the message count the cards; the strip turns the chosen card's value on. Use items or cards, not both (`AddCard()` refuses while there are items). The strip owns an added card; `MakeEmpty()` deletes the cards too |

When one card has a dot or bars, every card of that strip takes the taller layout (picture with title on top, subtitle under it, bars at the bottom), so the cards stay even. A strip without them is unchanged. A mark such as "the default" is an overlay on the picture: `r5_icon_apply_overlay()` (`<R5Icons.h>`) before `SetPicture()`.

`Archive()` keeps the items (`"r5:item"`, with the picture when `deep`, and `"r5:status"`, `"r5:level"`/`"r5:level_color"`), the selection, the message, the empty card and the end card (`"r5:end_title"`, `"r5:end_msg"`, `"r5:end_enabled"`); the button of the empty card is made again from `"r5:empty_label"` and `"r5:empty_msg"`. Both classes have a private data pointer, four reserved virtual functions and `_reserved[4]`. First user: Settings, Game controllers (one card per controller). Second: Settings, Printers (one card per printer, with HaikuDepot's blue star as an overlay on the default printer's picture, the state dot, the ink and the "Add a printer" end card). Possible second users: the Bluetooth devices, the sound outputs.

```cpp
#include <CardStrip.h>

BAppearanceKit::BCardStrip* strip = new BAppearanceKit::BCardStrip(
	"controllers", new BMessage(kMsgChosen));
strip->SetEmptyText("No controller",
	"Plug one in with USB, or pair one in Bluetooth.");
strip->SetEmptyAction("Open Bluetooth\xe2\x80\xa6", new BMessage(kMsgBluetooth));
BSize size = strip->PictureSize();
BBitmap* picture = BGameControllerView::PictureBitmap(vendor, product, family,
	size.width, size.height, ui_color(B_DOCUMENT_TEXT_COLOR));
strip->AddItem(new BAppearanceKit::BCardStripItem("DualSense Wireless Controller",
	"Bluetooth \xc2\xb7 80 %", picture));
delete picture;
```

What was checked first (`AGENTS.md`, LibR5): Haiku has no horizontal `BListView`; `BListView`, `BOutlineListView` and `BColumnListView` are vertical lists. In libr5ui, `BCard` and `BActionCard` are single cards, and a row of `BActionCard`s has no selection, no keys and no scrolling; `BSidebar` is a vertical list of categories. So the strip is new, in libr5ui, because the Game controllers page uses it and the Bluetooth and Sound pages can.

## Color dots

`BAppearanceKit::BColorDots` (`<ColorDots.h>`, added 1 Dec 2026, #4747) is a row of round colour dots of which one is chosen, a `BControl`. It is the accent control of the Theme page, moved here when the Wallpaper page (Solid color) became its second user; the Theme page looks as before. The caller hands in the colours with `SetColors(colors, count)` (copied). `Value()` is the index of the chosen dot, -1 for none. A click or the left and right arrow keys choose a dot and send the message once per change (with BControl's `"be:value"`, the index). `SelectColor(color)` chooses the dot of that colour without a message and returns its index, or -1. `CountColors()` and `ColorAt(index)` read the colours back.

Each dot is 20 by 20, 8 apart, 4 in from the edge; the chosen dot has a ring of its own colour 4 outside it with 2 of panel colour between (the Theme page's `box-shadow: 0 0 0 2px card, 0 0 0 4px accent`). Keyboard focus draws a ring in `B_KEYBOARD_NAVIGATION_COLOR` round the chosen dot (or the first). A very light dot (each channel above 220 on average, white) gets a thin edge in the panel colour tinted `B_DARKEN_2_TINT`, so it shows on a light panel. Disabled dots are faded toward the panel by 60 percent. Sizes follow the plain font (`size / 12`); minimum, preferred and maximum size are the same: one row. `Archive()` keeps the colours (`"r5:color"`, `B_RGB_COLOR_TYPE`). Private data pointer, four reserved virtual functions, `_reserved[4]`.

```cpp
#include <ColorDots.h>

static const rgb_color kColors[] = { {27, 27, 27, 255}, {51, 102, 152, 255} };
BAppearanceKit::BColorDots* dots = new BAppearanceKit::BColorDots("dots",
	new BMessage(kMsgColor));
dots->SetColors(kColors, 2);
dots->SelectColor(BScreen().DesktopColor());
```

What was checked first: Haiku's `BColorControl` is the 32 by 8 cell grid with sliders, not a row of choices; `BPrivate::BColorPreview` (libshared) shows one colour. The Theme page had the dots as a class of its own.

## Color picker

`BAppearanceKit::BColorPicker` (`<ColorPicker.h>`, added 1 Dec 2026, #4747) chooses a colour of one's own: a field of saturation (left to right) and brightness (top to bottom) for one hue, a hue bar beside it, a preview, and a Hex field (`#RRGGBB`). It is a `BControl`. A click or a drag in the field or the bar, or a Hex value with Enter, sends the message at once, as `BColorControl` does; there is no OK button (a Settings change is applied at once). `Value()` is the colour packed as `BColorControl` packs it (red in the high byte); `SetValue(rgb_color)` and `ValueAsColor()` use the colour itself. A grey keeps the hue the bar had, so the field does not jump to red. An invalid Hex text shows the chosen colour again.

The field is 200 by 150, the bar 16 wide and 10 to its right, the preview 110 by 40 and 12 right of the bar, the Hex field under the preview; sizes follow the plain font (`size / 12`), and the control has one fixed size. The marks are a white ring with a black edge in the field and a white band with a black edge on the bar, so they show on every colour. Frames use the panel colour tinted `B_DARKEN_2_TINT`; keyboard focus strokes the field in `B_KEYBOARD_NAVIGATION_COLOR`. `SetEnabled(false)` greys the preview and the Hex field and ignores the mouse. Written for R5; no code of another picker was used (the Icon-O-Matic picker in Haiku has its own licence that is not MIT). Private data pointer, four reserved virtual functions, `_reserved[4]`. First user: "Custom color…" on the Wallpaper page of Settings, in a small window of its own.

```cpp
#include <ColorPicker.h>

BAppearanceKit::BColorPicker* picker = new BAppearanceKit::BColorPicker(
	"picker", new BMessage(kMsgCustomColor));
picker->SetValue(BScreen().DesktopColor());
// In MessageReceived: rgb_color color = picker->ValueAsColor();
```

## Segmented control

`BAppearanceKit::BSegmentedControl` (`<SegmentedControl.h>`, added 2 Dec 2026, Writan round 1) shows a few choices side by side in one well, of which one is chosen, a `BControl`. It was the Theme page's own control for Mode and Arrows, moved here when Writan became its second user (the alignment in the toolbar and the side panel, and the panel's tabs); the Theme page looks as before. `AddSegment(label, glyph)` adds a segment with a label, an `r5_glyph` line glyph, or both (label NULL for a glyph alone, glyph 0 for none). `Value()` is the chosen index; a click or the left and right arrow keys choose a segment and send the message once per change (BControl's `"be:value"`). `SetSegmentEnabled()` grays one segment; `SetChosenFont()` sets the font of the chosen label (default: the view font in bold); `SetEqualWidths(true)` makes every segment as wide as the widest and shares a wider size among them; the sizes of `SetExplicitMinSize()`, `SetExplicitPreferredSize()` and `SetExplicitMaxSize()` count, as in every Haiku control (since 27 Dec 2026); `SetAccentChosen(true)` fills the chosen segment with the accent and draws its glyph and label white, the segments divided by a line in a box 28 high at font size 12 (Writan's toolbar and side panel), where the default is the well with a light chosen face (the Theme page). `B_SEGMENTED_CONTROL_NORMAL` is 28 high at font size 12 (as a button), `B_SEGMENTED_CONTROL_LARGE` 32. Sizes follow the plain font. Theme colours only. Corners: the well, the accent fill and the chosen face are round in every theme (9 and 7 at 12 points). Tabs stay round (owner, 21 Dec 2026): the rule that controls are square under R5 and Classic does not apply to this control; on 21 Dec 2026 it was made square under R5 for a few hours by mistake. Private data pointer, four reserved virtual functions, `_reserved[4]`.

```cpp
#include <SegmentedControl.h>

BAppearanceKit::BSegmentedControl* align = new BAppearanceKit::BSegmentedControl(
	"align", new BMessage(kMsgAlign));
align->AddSegment(NULL, R5_GLYPH_ALIGN_LEFT);
align->AddSegment(NULL, R5_GLYPH_ALIGN_CENTER);
```

What was checked first: Haiku has no segmented control; `BTabView` draws tabs over a page, not a choice.

## Settings window

`BAppearanceKit::BSettingsWindow` (`<SettingsWindow.h>`, added 2 Dec 2026, Writan round 1) is a program's own settings window in the frame of R5's Settings: the pages in a `BSidebar` on the left, the `BPageHeader` beside it, one page at a time under the heading (a `BCardLayout`), and Revert and Defaults at the bottom right. A change applies at once; there is no Save button. The window is opaque, like Settings. It was Aomi's settings window, made shared when Writan became the second user; Aomi now uses it. `AddPage(id, label, description, page)` adds a page (the window owns the view); `SelectPage(id)`, `CurrentPage()`, `SetRevertEnabled()` and `SetDefaultsEnabled()` steer it. The hooks are `Revert()`, `Defaults()`, `PageSelected(id)` and `PageIcon(id, side)`, which returns a new bitmap for the list and the heading (default: the program's icon). It is not for a page of the Settings program itself (that is a module, `distro/settings/ModuleAPI.md`). Each page sits in the deck at its own minimum size, so the window is never smaller than its tallest page and nothing is cut off; only a page that would make the window taller than the screen gets a vertical scrollbar, as the pages of Settings (18 Dec 2026, Media, #5680). `SetLockShown(true)` (added 18 Dec 2026, Media, #5680) puts the administrator lock at the left of Revert and Defaults, as high as they are, as in Settings: a click opens the prompt (`r5_admin_prompt_unlock()`) or locks again (`r5_admin_relock()`), and the lock follows a grant that runs out within 2 s. When it opens or closes, the window gets `kMsgAdminLockChanged`; a subclass that overrides `MessageReceived()` passes that message to `BSettingsWindow::MessageReceived()` first and then reads `IsUnlocked()`. The pages decide themselves what stays gray, with `r5_admin_enable_locked()`: while such a part is shown and the lock is closed, the row says "Click the lock to make changes." and a click on the part opens the prompt (24 Dec 2026, #5246). Private data pointer, four reserved virtual functions.

## About panel

`BAppearanceKit::BAboutPanel` (`<AboutPanel.h>`, added 2 Dec 2026, Writan round 1) is a program's About window in the look of About R5: a document card (`BCard`, `B_CARD_DOCUMENT`) with the program's icon, its name at twice the body size (the first word bold), "Version x.y • Part of R5 Operating System" from the version resource, and `SetDescription()`'s line; under it a card of `AddInfo(label, value)` cells, two to a row. Theme colours; glass behind the cards in the GPU mode. `SetVersionNote()` (added 25 Dec 2026) puts other words after the version: a program that someone else made and R5 changed says "Enhanced for R5 Operating System". Its second argument is for a version that the resource cannot hold, such as "3.04.r5.1". Device Manager had this window privately and moved onto it; Writan is the second user. Haiku's `BAboutWindow` keeps its own look and name. Private data pointer, four reserved virtual functions.

## Tool button

`BAppearanceKit::BToolButton` (`<ToolButton.h>`, added 2 Dec 2026, Writan round 1) is a flat button for a toolbar, a `BControl`: an `r5_glyph` line glyph (`BToolButton(name, glyph, message)`) or a short label in the view font (`BToolButton(name, label, message)`), and nothing else at rest. Under the mouse it gets a soft face, pressed or on a tint of `B_CONTROL_HIGHLIGHT_COLOR`; disabled, the glyph fades. It draws only with `B_OP_ALPHA` and `B_ALPHA_COMPOSITE`, so on glass (`set_view_glass()`) the blur shows around it, and on a plain panel it looks the same. A `BButton` with `SetFlat(true)` is not that: the control look fills the parent's colour behind it, which covers the glass. `SetToggle(true)` makes a click flip `Value()` before the message is sent (bold, the side panel). `SetColorBar(color)` draws a bar under the glyph or label in that colour (text colour, highlight), an outline when the alpha is 0; `RemoveColorBar()` takes it away. `SetGlyph()` changes the glyph. 28 by 28 at font size 12; a label button is wider when its label needs it. Sizes follow the plain font. Theme colours only, read on every draw. Not navigable by the keyboard (a toolbar repeats menu items). Private data pointer, four reserved virtual functions, `_reserved[4]`. Haiku's `BControl::SetIcon(bitmap, flags)` puts a picture left of the label (since 9 Dec 2026, Sendan round 1), as in Haiku Mail's toolbar: 5 in, the picture, 5, the label, 7; the button grows to fit. With `B_CREATE_DISABLED_ICON_BITMAPS` a disabled button shows Haiku's gray picture. Added 21 Dec 2026 (Appsolutely round 2, the bottom bar): `SetCount(n)` puts a small pill in the theme's red (`B_FAILURE_COLOR`) with the number in bold, white or dark as `r5_label_color_on()` picks, after the label or picture, as on Updates; 0 or less hides it, and the button grows to fit it. `SetFilledWhenOn(true)` fills a button that is on (a toggle that is on, or pressed) with the accent and draws its label white, as the chosen tab of a bottom bar, instead of the tint. Corners (21 Dec 2026, owner: square under R5, round under R5 Modern): the face and the colour bar are square under R5 and Classic; under R5 Modern the face has corners of 7 and the bar has corners of 2 (at 12 points). The count pill is round in every theme (owner, 25 Dec 2026). `Count()` and `IsFilledWhenOn()` read them back. Both are archived (`"r5:count"`, `"r5:filled"`). Users: Appsolutely.

`BAppearanceKit::BThinSlider` (`<ThinSlider.h>`, added 31 Dec 2026, the new MediaPlayer) is a horizontal `BSlider` without a frame, for the place in a song or a film and for the volume. At rest it is a line of 4, filled in the accent (`B_STATUS_BAR_COLOR`) up to the value; under the mouse, while it is dragged and with the keyboard focus the line is 8 high and has a round grip of 14. The view stays 20 high, so nothing around it moves. A click anywhere in it goes there. Values, messages, dragging and keys are those of `BSlider`; labels, limit labels, hash marks and bar colours are not drawn. `SetScale()` makes all of it larger, for controls in full screen. `SetFilled(false)` leaves the line empty while the grip still shows the value: a player that is muted. `SetMinimumWidth()` is the width with no room to grow, 60 at first. It draws with alpha only, so it sits on glass (`set_view_glass()`), and the line is dark on a light `LowColor()` and light on a dark one. `BarFrame()` lies half a grip inside the view at both ends. Sizes are at font size 12 and follow the plain font. Four reserved virtual functions, `_reserved[8]`. What was checked first: `BSlider` with `B_TRIANGLE_THUMB` or `B_BLOCK_THUMB` has a frame and a fixed bar height, and `BStatusBar` cannot be clicked. Users: MediaPlayer.

## Source list

`BAppearanceKit::BSourceListView` (`<SourceListView.h>`, added 9 Dec 2026, Sendan round 1) is the left column of a program that shows sources: a mail program's accounts and folders, a chat program's folders and channels. It is a `BOutlineListView` of `BSourceListItem` rows of three kinds. `B_SOURCE_LIST_GROUP` is a bold label after a triangle; a click folds or unfolds the rows added under it with `AddUnder()`. `B_SOURCE_LIST_ROW` is a row of 24 at 12 points with a 16 icon, a label and a count at the right (`SetCount()`, -1 for none); `SetEmphasized()` makes the label and count bold. `B_SOURCE_LIST_HEADING` is a small gray label that starts a section, such as Queries. Only rows are selected: Up and Down skip the rest, Left folds the selected row's group. `ItemForId()`, `SelectId()` (no selection message) and `SelectedId()` find rows by their id. `IconSize()` is the side to render an icon at. The selection is the accent with white text; under R5 Modern a pill 6 in from the sides with corners of 6. Colours come from `ui_color()`. After `set_view_glass()` the column is glass while the frosted window effect is on, and its view colour (the panel) without it; it follows `B_WINDOW_EFFECTS_CHANGED`. Keep a real view colour: `B_TRANSPARENT_COLOR` means "do not erase", and the part of the column that grows after the first draw would keep old pixels. The sizes are those of `docs/design/mail-mockup/sendan.html`. It is not `BSidebar`, which has rows of 38, one open category and a filter for a settings window. The rows archive; the list archives as a `BOutlineListView`.

## Summary list

`BAppearanceKit::BSummaryListView` (`<SummaryListView.h>`, added 9 Dec 2026, Sendan round 1) is a list of messages, chats or contacts. A `BSummaryListItem` has a title, a summary and a detail: in `B_SUMMARY_TWO_LINES` the title and the detail (a time) on the first line and the summary (a subject, the last chat message) on the second; in `B_SUMMARY_COMPACT` one line with the title (110), the summary and the detail (58) at 12 points; in `B_SUMMARY_ONE_LINE` (added 30 Dec 2026, "Play on") a row of 30 with the icon, the title and at the right the detail, for a short list of things to choose from (the summary, the marks and the badge do not show); `SetRowLayout()` chooses one (named so it does not hide `BView::SetLayout()`). `SetEmphasized()` makes the title and summary bold (unread), `SetIconDimmed()` draws the icon at half strength (read), `SetMarks()` puts up to four small icons at the right of the summary (a paperclip, a flag, a pin), `SetCount()` a round badge with a number, `SetData()` keeps the program's own pointer. `SetMatch(text)` (added 10 Dec 2026, Sendan's search) puts a marker plate behind each place the text occurs in the title and the summary, upper and lower case alike; `NULL` removes it. Since 21 Dec 2026 the plate is drawn by `r5_draw_text_matches()`: each word of the text is marked on its own, in the theme's window tab colour. The text is kept in the item's reserved words, so the class keeps its size. A row added with `AddUnder()` belongs to the conversation of the row above it, one step in, and that row gets a triangle that folds it. `AddHoverAction(message, icon, tip, alternateIcon, alternateTip)` adds a button that shows on the row under the mouse in place of the detail; a click sends the message with `"index"` to the list's target and does not select the row; on an emphasized row the alternate icon and tip are used, for a read or unread toggle. `SetHoverActionEnabled()` grays one. Selection and invocation are `BListView`'s. `BSummaryTitleView` is the strip of column titles above it, as Tracker shows them: `AddTitle(label, width)` (0 takes the rest), `SetLeftInset()`, and a click that sorts, sending `"column"` and `"ascending"`. `SetPlain(true)` (added 21 Dec 2026, Appsolutely round 3) draws it as the head of a table on a card (the mockup's `.vtab th`): the card's face, bold titles at 11 in a gray of the text colour, 8 in from each column, a line under them and no separators; without a sort message a click does nothing. `IsPlain()` reads it back; it is kept in the reserved words, so the class keeps its size. `GetColumnWidths()` gives the compact columns for those titles. Colours come from `ui_color()`; the hover tint and lines are mixes of the list colours, as `BSidebar` mixes them.

## Chrome

`<ChromeView.h>` (added 9 Dec 2026, Sendan round 1; the shape of Writan's chrome) holds the parts of a window around its content that show glass in the GPU mode. Each keeps the panel colour as its view colour, so app_server erases it with that colour, at alpha 0 on a glass view, and draws with `B_ALPHA_COMPOSITE`. `set_chrome_glass(root, glass)` makes a view and every view under it glass (`set_view_glass()` on each; a child with `B_TRANSPARENT_COLOR` gets the panel colour first); call it with the window locked, after `Show()`. `BChromeView(name, orientation, spacing, edge)` is a `BGroupView` with a hairline on one edge (`B_CHROME_EDGE_BOTTOM` under a toolbar, `_TOP` over a status line, `_LEFT` or `_RIGHT` beside a column). `BChromeMenuBar` draws only its titles and a hairline on glass, so the blur runs from the tab to the content, and is Haiku's `BMenuBar` without the frosted effect. `BToolSeparator` is the upright hairline between groups of a toolbar, 13 wide at font size 12 and 3 in from the top and bottom. The hairline is the panel colour at `B_DARKEN_2_TINT`. `SetBorders()` without `BControlLook::B_BOTTOM_BORDER` leaves the hairline of a `BChromeMenuBar` out, on glass and off it (29 Dec 2026, Tracker); `BMenuBar` itself does the same since then. Each follows `B_WINDOW_EFFECTS_CHANGED` when the window posts it to the view, and does not pass it on: a view hands a message it does not handle to its parent and, from the top view, to the window, which would post it again. A view of your own that the window posts this message to must not pass it on either. `BChromeMenuBar` keeps whether it is on glass, so the window posts that message to it as well. `set_chrome_glass()` does not change drawing modes: a `BStringView` draws its text in `B_OP_COPY`, so a label on glass gets `B_OP_OVER` from the program. Users: Tracker (the menu bar of its folder windows), Sendan (menu bar, toolbar) and, since 9 Dec 2026, Writan (menu bar, toolbar, side panel, status line, find bar; its separators keep their own size, 8 wide with a line 20 high, through `SetExplicitSize()`).

## Rich text and the format bar

`BAppearanceKit::BRichTextView` (`<RichTextView.h>`) and `BAppearanceKit::BFormatBar` (`<FormatBar.h>`) were added 9 Dec 2026 for Sendan's compose window (`docs/design/MAIL.md`). They are generic: a chat program is the next user. `libr5ui.so` links `libr5spell.so` for them, and `libr5doc.so` for `BDocumentKit::unflatten_run_array()`, which checks runs from a draft or the clipboard before `BTextView::UnflattenRunArray()` reads them (issue #5204; before, libr5ui kept its own copy of that check).

`BRichTextView` is a `BTextView` for formatted text that a program sends as e-mail or as a chat message. Bold, italic, underline, font, size and colour are `BTextView`'s own runs; the view adds a highlight behind the text, links, bulleted and numbered lists, and the wavy line under misspelt words. A list item is a paragraph that starts with its label and a tab, so a list stays a list through undo, cut and paste; Return continues a list and Return in an empty item ends it. Undo is `BTextView`'s single step. A picture sits in the text as characters of its own, so it moves and wraps with the text and Backspace takes it like a character; the view draws it over them. Copy, Cut and a drag give other programs the text with each picture as its name in brackets (`text/plain` and Be's `application/x-vnd.Be-text_run_array`, in the look of the text before the picture), and add `application/x-vnd.R5-rich-text`: a flattened `BMessage` with the text, its runs, its highlights, its links and its pictures, which a `BRichTextView` pastes or takes as a drop with all of them (highlights and links since 23 Dec 2026). A link in `text/plain` is its text; the address is only in the rich type. Pasted text keeps its own highlights and links, also in the middle of other ones. A picture's number is unique in the program, and a pasted or dropped picture gets a new one, so it never shows another view's picture. Text typed at or after a picture has the look of the text before it. The alignment is that of the whole text, because `BTextView` lays out every line with one alignment; the HTML repeats it on every paragraph. Alignment per paragraph comes when the view moves to Writan's text layout, once the Document Kit shares it ([#5147](https://github.com/r5-operating-system/r5os/issues/5147)); `SetTextAlignment()` stays the one place that changes. The view tells its watchers (`BHandler::StartWatching()`) `B_RICH_TEXT_CHANGED` with `"modified"` (bool): true when the text or its look changed, false when only the selection moved.

| Call | What it does |
|---|---|
| `BRichTextView(name, flags)` | The view; `B_PULSE_NEEDED` is in the default flags for the caret |
| `SetTextFace(face, on)`, `SetTextFamily()`, `SetTextSize()`, `SetTextColor()`, `SetTextHighlight(color)` | On the selection; with no selection, on what is typed next. A highlight with alpha 0 removes it |
| `SetLink(url)`, `LinkAt(offset)`, `GetLinkRange(offset, &start, &end)` | A link on the selection (NULL or "" removes it), the URL at a place, and its range |
| `SetList(list)`, `ListAt(offset)` | `B_RICH_TEXT_BULLETS`, `B_RICH_TEXT_NUMBERS` or `B_RICH_TEXT_NO_LIST` for the paragraphs of the selection |
| `SetTextAlignment(align)` | Left, centre or right, for the whole text |
| `GetFormat(&format)` | The look at the caret (`rich_text_format`), for a bar that shows it |
| `InsertImage(bitmap, source, name)`, `CountImages()`, `GetImageAt(index, &source, &name, &picture)` | A picture at the caret, no wider than the text; the pictures in the text now, in order. `source` is the address the HTML gives it (a mail uses `cid:`), `name` its text in the plain text and the HTML's `alt`; `picture`, when asked for, is a copy as large as it is shown, which the caller deletes |
| `GetHTML(&html)`, `GetPlainText(&text)` | The two parts of a `multipart/alternative` message. The view's own font and text colour are left to the reader; the alignment is on every paragraph; a picture is an `<img>`; a link becomes its text and then the URL in angle brackets in the plain text, a picture its name in brackets |
| `GetContent(&message)`, `SetContent(message)` | Everything (text, runs, highlights, links, pictures, alignment), to keep a draft and open it again |
| `SetSpellChecking(on, language)`, `IsSpellChecking()` | The underline and the right-click suggestions of the Spelling Kit (below); off by default |

`BFormatBar` is the row of controls over a `BRichTextView`: undo and redo, font and size, bold, italic and underline, text colour and highlight, the alignment (a `BSegmentedControl` of three), bulleted and numbered lists, a picture and a link. Its buttons are `BToolButton`s, so it sits on glass or on a plain panel; put it in a `BChromeView` for the hairline. It watches its target and shows the look at the caret. `SetItemEnabled(item, enabled)` turns one item off; the picture button is off until the program turns it on, and then it posts `B_FORMAT_INSERT_IMAGE` to the window, because what a picture becomes (an attachment, a picture in the message) is the program's choice (Sendan puts it in the text with `InsertImage()` and sends it inline). The link button asks for the address in a small window over the program's window.

What was checked first. The Document Kit (`BDocument`) holds a word processor's document with pages, sections and styles; it has no view and no HTML export, and Writan draws its own pages, so neither fits a message field. Haiku Mail's `TTextView` is plain text. Haiku's `BTextView` keeps the runs, the undo and the editing, so the new view is built on it rather than beside it. Reused: the Spelling Kit's `BSpellChecker` (the underline with `r5_spell_draw_underline()`, the suggestions with `AddMenuItems()`), `BToolButton`, `BSegmentedControl` and `BChromeView`, and Writan's text and highlight colours so a mail and a document look alike.

```cpp
#include <ChromeView.h>
#include <FormatBar.h>
#include <RichTextView.h>

BAppearanceKit::BRichTextView* text = new BAppearanceKit::BRichTextView("text");
text->SetSpellChecking(true);
BAppearanceKit::BChromeView* bar = new BAppearanceKit::BChromeView("format",
	B_HORIZONTAL, 0, BAppearanceKit::B_CHROME_EDGE_BOTTOM);
bar->AddChild(new BAppearanceKit::BFormatBar("format bar", text));

// When sending:
BString plain, html;
text->GetPlainText(&plain);
text->GetHTML(&html);
```

## Overlay scroll bar

`BAppearanceKit::BOverlayScrollBar` (`<OverlayScrollBar.h>`, added 13 Dec 2026, #5428; first user Aomi) is a thin scroll bar that floats over the edge of a view's own content and fades out when the scrolling stops, as the owner chose for Aomi on 13 Dec 2026: 6 pixels wide while it shows, 10 on a soft 14 pixel track while the pointer is on it or it is dragged (all at 12 points; the lengths follow the plain font), a pill in ink `#0f172a` (light) or white (dark, from the panel colour) at 45, 60 and 72 percent (50, 65, 78 in dark) with a 1 pixel edge in the other colour, so it shows on a page of any colour. It shows at once (0.12 s in) and fades out in 0.3 s, 0.8 s after the last scroll; it stays while pointed at or dragged. No blur: the track is the same tint with and without the GPU. A click beside the knob moves the value by the large step, Shift and a click puts the knob's middle under the pointer (and drags on from there). There is no "always show" setting.

It is not a view. Haiku has no child views one can see through, so the view the bar floats over (the target) draws it: the target calls `Draw(updateRect)` at the end of its own `Draw()`, and passes `MouseDown()`, `MouseMoved(where, transit)` and `MouseUp()` on first; a call that returns `true` was for the bar, and the target leaves that event alone. The values are those of `BScrollBar`: `SetRange(0, content - visible)`, `SetProportion(visible / content)`, `SetSteps()`, `SetValue()`. With no range the bar is not drawn. Unlike `BScrollBar`, `SetValue()` does not call `ValueChanged()`: it says where the content already is, and it is ignored while the knob is dragged. The bar calls the virtual `ValueChanged()` when the person moved it; a program subclasses it and scrolls its content there. `Flash()` shows the bar after the content scrolled. `CancelTracking()` ends a drag and forgets the pointer, without `ValueChanged()`; call it when the target is hidden or shown, its window is deactivated, or its content is replaced. A range that drops to nothing ends a drag by itself. `SetCornerSpace(true)` leaves the corner free for the other bar. `Frame()` is the area at the target's edge where it may draw; pointing there makes it wide. It is a `BHandler` for its fade timer and adds itself to the target's looper when it first needs the timer; create and use it in the target's thread. Not archived.

```cpp
class PageBar : public BAppearanceKit::BOverlayScrollBar {
public:
	PageBar(PageView* page)
		: BAppearanceKit::BOverlayScrollBar(page, B_VERTICAL), fPage(page) {}
	virtual void ValueChanged(float value) { fPage->ScrollContentTo(value); }
private:
	PageView* fPage;
};

// After the content scrolled or changed size:
fBar->SetRange(0, contentHeight - visibleHeight);
fBar->SetProportion(visibleHeight / contentHeight);
fBar->SetValue(scrollY);
fBar->Flash();
```

`SetArea(rect)` (23 Dec 2026) lets the bar float over a part of the target instead of its whole `Bounds()`; `Area()` gives it back. `BOverlayScrollView` uses it.

## Overlay scroll view

`BAppearanceKit::BOverlayScrollView` (`<OverlayScrollView.h>`, added 23 Dec 2026, #5661; first users the lists of Settings) is a `BScrollView` with overlay scroll bars. Give it a list where you would give the list to a `BScrollView`; the list itself needs no code for it. The bar shows while the list scrolls and while the pointer is at its edge. When every row fits there is no bar, and no room is kept for one.

```cpp
// a BListView, a BOutlineListView, or a group of rows with views in them
fList = new BListView("languages");
BScrollView* scroll = new BAppearanceKit::BOverlayScrollView("languages scroll",
	fList);

// a BColumnListView, which draws its own border
fTable = new BColumnListView("shortcuts", B_NAVIGABLE, B_FANCY_BORDER, false);
AddChild(new BAppearanceKit::BOverlayScrollView("shortcuts scroll", fTable, 0,
	false, true, B_NO_BORDER));
```

The arguments are those of `BScrollView`: name, target, flags, `horizontal` (false), `vertical` (true) and the border (`B_FANCY_BORDER`). A target that brings scroll bars of its own, a `BColumnListView`, loses them: each bar it shows is replaced by an overlay bar, and `horizontal` and `vertical` are not used. `BColumnListView` gives the room of a hidden bar to its titles and rows (R5's change in `ColumnListView.cpp`).

The target still has a `BScrollBar`: `list->ScrollBar(B_VERTICAL)` gives the range, the steps and the value, as in a `BScrollView`. It is hidden. So the arrow and page keys, the wheel, `ScrollTo()` and `ScrollToSelection()` work as before; with every row in view the wheel goes to the view around the scroll view, such as a page that scrolls. The `ScrollBar()` of the scroll view itself is `NULL`. `OverlayScrollBar(direction)` gives the bar that is drawn, while the view is in a window. Don't call `SetTarget()`: the target stays the one given to the constructor. Not archived.

The view draws the bars after its children (`B_DRAW_ON_CHILDREN`) and sees the mouse first, with a message filter in the window. A press at the edge of a list that can scroll is for the bar; with a mouse button already down the pointer is the list's, so selecting and dragging over the edge work as before. A text view does not go in it: `BTextView` draws outside `Draw()`, over the bar.

## Document Kit

`libr5doc.so` (`namespace BDocumentKit`, headers in `headers/os/document`, included as `<document/Document.h>`; added 2 Dec 2026, Writan round 1, `docs/WRITAN.md`) holds a text document as a word processor sees it, and R5's base format for documents in the Translation Kit. R5's own code, MIT. It links `libbe` and ICU (word counts by UAX #29).

| Class | Header | What it is |
|---|---|---|
| `BDocument` | `<document/Document.h>` | The document: title, author, language and status; the default look; its sections. `GetText()`, `CountWords()`, `CopyRange()`, `Flatten()` and `Unflatten()` (the base format), `GetStyledText()` and `SetToStyledText()` (Haiku's styled text). Since version 2: `ParagraphAt(position)` and `FlowAt()` in any flow, the styles (`CountStyles()`, `StyleAt()`, `FindStyle()`, `AddStyle()`, `SetStyle()`, `RemoveStyle()`, `AddStandardStyles()`, `ResolveStyle()`, `ApplyStyles()`) and the lists (`CountLists()`, `ListAt()`, `AddList()`, `GetList()`, `SetList()`, `RemoveList()`, `GetListLabel()`). Since 3 Dec 2026 (round 2b) `FlowAt(position)` gives the flow a position is in, a table cell too, and `GetText()`, `GetStyledText()` and `CountWords()` include the text of table cells. Since format version 3 (round 3a): links (`AddLink()`, `LinkAt()`, `FindLink()`), bookmarks (`AddBookmark()`, `BookmarkName()`, `FindBookmark()`, `GetBookmarkLocation()`, `RemoveBookmark()`, `CountBookmarks()`, `BookmarkIDAt()`) and footnotes and endnotes (`AddNote()`, `NoteAt()`, `NoteKind()`, `RemoveNote()`, `CountNotes()`, `NoteIDAt()`); `GetStyledText()` writes a note as `[1]` (an endnote `[i]`) with its text after the document, and a table of contents as its headings |
| `BSection` | `<document/Section.h>` | One `page_setup` (paper as it lies, orientation, four margins, points; since version 2 also `first_page_number` and the `B_PAGE_HEADER` and `B_PAGE_FOOTER` flags; since version 3 `columns`, 1 to 4, and `column_spacing`) and its blocks. A section starts on a new page. `Flow(B_BODY_FLOW)`, `Flow(B_HEADER_FLOW)` and `Flow(B_FOOTER_FLOW)` give its three flows |
| `BFlow` | `<document/Flow.h>` | Added 3 Dec 2026 (format version 2). Blocks in order: the body, the header or the footer of a section. `CountBlocks()`, `BlockAt()`, `AddBlock()`, `RemoveBlock()`, `MakeEmpty()`, `IsEmpty()` |
| `BStyle` | `<document/Style.h>` | Added 3 Dec 2026 (format version 2). A paragraph or character style: an ID unique in the document, a name, the style it is based on, the next style (after Return), and the character and paragraph fields it sets, each with a mask |
| `BBlock` | `<document/Block.h>` | One block of a flow: `B_PARAGRAPH_BLOCK`, and since 3 Dec 2026 `B_TABLE_BLOCK` and `B_IMAGE_BLOCK`, and since version 3 `B_CONTENTS_BLOCK`, `B_SHAPE_BLOCK` and `B_CHART_BLOCK`. Since round 3b `count_block_flows()` and `block_flow_at()` give the flows inside a block: the cells of a table, the text of a text box. A block of a kind the library does not know is kept as read and written back unchanged |
| `BTable` | `<document/Table.h>` | Added 3 Dec 2026 (round 2b). Rows and columns with a width per column (points); each cell is a `BFlow`. `table_format`: header rows, borders (`B_TABLE_NO_BORDERS`, `B_TABLE_ROW_BORDERS`, `B_TABLE_ALL_BORDERS`), `B_TABLE_BANDED`, border, header and band colours, border width, cell padding. `table_cell_format`: own shading (`B_CELL_SHADED`), vertical alignment, column and row span; a spanned cell keeps its flow. `InsertRow()`, `RemoveRow()`, `InsertColumn()`, `RemoveColumn()` (at least one of each stays), `CellAt(row, column)`, `CellAt(index)`. At most 10000 rows and 64 columns |
| `BImageBlock` | `<document/ImageBlock.h>` | Added 3 Dec 2026 (round 2b). A picture as its original bytes and MIME type (`SetData()`, at most 64 MB), shown at `image_format` width and height in points, with wrap (`B_IMAGE_WRAP_INLINE`, `_SQUARE_LEFT`, `_SQUARE_RIGHT`, `_TOP_BOTTOM`; since version 6 also `_SQUARE`, `_TIGHT`, `_BEHIND`, `_IN_FRONT`, and a place on the page), alignment, `B_IMAGE_KEEP_PROPORTIONS` and `B_IMAGE_MOVES_WITH_TEXT`; a caption and an alt text. The library does not decode the picture |
| `BContentsBlock` | `<document/ContentsBlock.h>` | Added 3 Dec 2026 (format version 3). A table of contents: a title and a `contents_format` (heading levels 1 to 3; `B_CONTENTS_PAGE_NUMBERS`, `B_CONTENTS_DOT_LEADERS`, `B_CONTENTS_LINKS`; `default_contents_format()` gives 3 levels and all three). It keeps no entries: the program that lays out the pages makes them from the paragraphs in Heading 1 to Heading <levels>, so it is always up to date |
| `BShapeBlock` | `<document/ShapeBlock.h>` | Added 3 Dec 2026 (format version 3, round 3b). A shape on a line of its own: `B_SHAPE_RECTANGLE`, `B_SHAPE_ELLIPSE`, `B_SHAPE_LINE`, `B_SHAPE_ARROW` or `B_SHAPE_TEXT_BOX`. `shape_format`: width and height in points, line colour and fill colour (alpha 0 for none), line width, its alignment on the line, and `B_SHAPE_FLIP_LINE` (a line from the left bottom to the right top); `default_shape_format()`. A text box keeps its text in `Flow()`; a location in it has `cell` 1, like a table cell. `ShapeKind()`, `SetShapeKind()`, `Format()`, `SetFormat()`, `AltText()`, `SetAltText()` |
| `BChartBlock` | `<document/ChartBlock.h>` | Added 3 Dec 2026 (format version 3, round 3b). A bar, line or pie chart (`B_CHART_BAR`, `B_CHART_LINE`, `B_CHART_PIE`) with its own copy of the numbers: 1 to `kMaxRows` (100) rows with a label each, 1 to `kMaxSeries` (12) series with a name each, a value per row and series (`SetSize()`, `RowLabel()`, `SetRowLabel()`, `SeriesName()`, `SetSeriesName()`, `Value()`, `SetValue()`), a title and alt text. `chart_format`: width, height, kind, alignment, and the flags `B_CHART_LEGEND` and `B_CHART_VALUES` (numbers on the chart); `default_chart_format()`. The library keeps the numbers; the program draws the chart |
| `BParagraph` | `<document/Paragraph.h>` | `paragraph_attributes` (alignment, line spacing, space before and after, three indents; since version 2 also the style, the fields set by hand, the list and its level, and the flags `B_PAGE_BREAK_BEFORE` and `B_KEEP_WITH_NEXT`; since version 3 `B_COLUMN_BREAK_BEFORE`), tab stops, and the text as runs; always at least one run. U+2028 is a forced line break |
| `BTextRun` | `<document/TextRun.h>` | UTF-8 text with one `character_attributes` (family, `BFont` face bits, size, colour, highlight with alpha 0 for none, language; since version 2 also the character style, the fields set by hand, and a field). Since version 3 also `link` (a link ID), `field_target` and `field_form`. A field (`B_FIELD_PAGE_NUMBER`, `B_FIELD_PAGE_COUNT`; since version 3 `B_FIELD_BOOKMARK`, `B_FIELD_REFERENCE` with a `reference_form` of `B_REFERENCE_PAGE`, `_TEXT` or `_DIRECTION`, and `B_FIELD_NOTE`) is one U+FFFC in a run of its own; the program that lays out the pages shows its value |
| `BDocumentEdit` | `<document/DocumentEdit.h>` | One change that can be undone, made by a static call (`InsertText`, `DeleteRange`, `ReplaceRange`, `SetCharacterAttributes`, `SetParagraphAttributes`, `SetTabStops`, `SetPageSetup`; since version 2 `SetParagraphStyle`, `SetCharacterStyle`, `SetStyle`, `RemoveStyle`, `StartList`, `SetList`; since 3 Dec 2026 `InsertBlock` and `ReplaceBlock`, kind `B_EDIT_BLOCKS`, with a `document_extent` and a `document_location`; since version 3 `InsertSection` and `RemoveSection`, kind `B_EDIT_SECTIONS`, and `InsertNote`, `SetLink` and `InsertBookmark`, kind `B_EDIT_REFERENCES`; since 3 Dec 2026 `InsertObject`) from the document as it is; keeps the blocks, the styles and lists, and the selection before and after. Since 6 Dec 2026 (B31) a call always returns an edit, NULL only when memory runs out: when the change can't be made, `InitCheck()` gives the reason (`B_BAD_VALUE` when the range is not in the document, `B_NO_MEMORY`), and `Do()` returns it without touching the document. `Join()` of a failed edit gives the failed one back; `TrackFormat()` passes it through. Since version 2 each round 1 call also takes a `document_extent`, with `ExtentBefore()` and `ExtentAfter()`; `Join(first, second)` makes two edits one undo step. A body selection that runs across sections is one undo step for delete, typing, paste and the character, paragraph, tab, style and list edits |
| `BEquation` | `<document/Equation.h>` | Added 6 Dec 2026 (format version 7, Writan round 8). An equation: fractions, scripts, radicals, large operators, brackets, functions, accents, matrices and the other structures of Office Math. `SetTo(text, syntax)` and `GetText(text, syntax)` in three syntaxes: `B_EQUATION_LINEAR` (UnicodeMath, Word's Linear view), `B_EQUATION_OFFICE_MATH` (an `m:oMath` element) and `B_EQUATION_MATHML` (a presentation `<math>` element); `InitCheck()` (`B_BAD_DATA` when the text held no equation, `B_NO_MEMORY`), `IsEmpty()`, `MakeEmpty()`, `IsDisplay()` and `SetDisplay()` (Word's equation on a line of its own), `GetFrameSize(fontSize, &width, &height)` for an ODF formula frame, and `WasCut()`: true when the text held more than an equation keeps (a matrix past 1000 rows or 64 columns, nesting past the limit, too many elements), so a reader can say so. An equation read from Office Math or MathML is written back as read until it changes |
| `BEditHistory` | `<document/EditHistory.h>` | `Do()`, `Undo()`, `Redo()` without a limit (since version 2 also `Undo()` and `Redo()` with a `document_extent`); typing in one word is one step until `BreakMerge()`; `MarkSaved()` and `IsSaved()` |

A place in the text is a `document_position` (section, block, byte offset in the block's UTF-8 text); a range is two positions; `compare_positions()` orders them. These keep their round 1 layout. Since version 2 a `document_location` (the same three, then the flow, a cell and the block in it for tables, 0 until then, and two reserved fields) and a `document_extent` (two locations in one flow) name a place in any flow; `BDocument::StartLocation()`, `EndLocation()`, `GetText()` and `CopyRange()` take them, and a `compare_positions()` overload orders them. A round 1 call works on the body flow. In a table cell `block` is the table, `cell` the cell's index plus one and `cell_block` the block in the cell; `position_block()` gives the block in the flow the location is in, and `BDocument::FlowAt(location)` that flow. An extent lies in one flow, or in one cell. Masks (`B_CHARACTER_*`, `B_PARAGRAPH_*`) name the fields an edit changes. `default_character_attributes()`, `default_paragraph_attributes()` and `default_page_setup(setup, letter)` (A4 with 2.5 cm margins, or Letter with 1 inch) give the standard values.

**The base format.** Type code `R5_DOCUMENT_FORMAT` (`'R5DC'`), MIME type `application/x-vnd.R5-document`, extension `.r5doc`. The stream is the 16-byte big-endian `r5_document_header` (magic, header size 16, version, data size) and then the flattened `BMessage` of the document. It is a fixed contract: version 2 since 3 Dec 2026 (version 1 files read as before); a new field is only added, never changed; a reader skips a field it does not know and gives a missing one its default. A translator for a document format translates between its format and this type, and also offers `B_STYLED_TEXT_FORMAT` so a Haiku program opens the file as styled text. The BFS attributes are `Document:Title`, `Document:Author`, `Document:Language`, `Document:Status` (`B_STRING_TYPE`), `Document:Pages` and `Document:Words` (`B_INT32_TYPE`); Writan writes them on save and installs them as the attribute list of the R5 document and ODT types, so Tracker shows them as columns.

**Styles and lists (version 2).** A paragraph or run keeps its look resolved, plus its style and the fields set by hand (`direct`). `BDocument::ResolveStyle()` walks a style's "based on" chain; `ApplyStyles(paragraph)` resolves a paragraph again from its style and the fields set by hand, so a changed style reaches every paragraph that uses it. `AddStandardStyles()` adds Body text, Title, Heading 1, Heading 2, Quote, Caption, Strong and Emphasis to a document without styles. A list is an ID with `B_LIST_LEVELS` (9) `list_format` levels (bullet or number, number style, start, the text after the number or the bullet, indent and hanging); `default_list_format()` gives the standard ones, `GetListLabel()` the label of an item ("•", "3.", "b."). `GetStyledText()` starts a list item with its label and leaves fields out.

**Tables and images (3 Dec 2026, still format version 2).** A table or an image is a block of the body between paragraphs; a flow always ends with a paragraph. `BDocumentEdit::InsertBlock(document, range, block)` puts a copy of a table or image in place of a range outside a cell: the text before stays a paragraph (an empty one goes), the text after starts the paragraph after the block, where the caret goes. `ReplaceBlock(document, position, block, before, after)` replaces the table or image at `position` with a copy of `block`, or removes it when `block` is NULL; every change of a table or an image (a row, a merge, a size, a caption) is one such edit and one undo step. Typing, deleting and the paragraph and character edits work inside one cell; `ReplaceRange()` over body text takes tables and images with it. In the archive a table is a block with `r5:kind` 2 (`rows`, `columns`, one `width` per column, the format fields, and one `cell` message per cell with its blocks and its format), an image a block with `r5:kind` 3 (`data` as `B_RAW_TYPE`, `mime`, `width`, `height`, `wrap`, `align`, `flags`, `caption`, `alt`). A program from before keeps them as unknown blocks.

**Columns, sections, links, bookmarks, notes and tables of contents (format version 3, 3 Dec 2026).** `R5_DOCUMENT_FORMAT_VERSION` is 3; a version 2 file reads as before. A section has its own page setup, now with up to four columns; `BDocumentEdit::InsertSection(document, position)` splits the body at a paragraph into a new section with the same page, `RemoveSection(document, section)` joins a section to the one before it. `B_COLUMN_BREAK_BEFORE` starts a paragraph in the next column. Links, bookmarks and notes are kept with the styles and lists (`link`, `bookmark` and `note` messages in the archive) and change with an edit like a style change. A link is an ID on the runs it covers (`character_attributes::link`, mask `B_CHARACTER_LINK`), its URL in `LinkAt()`; "#name" links to a bookmark. `SetLink(document, range, url)` sets or, with NULL, removes it. A bookmark is a name and a `B_FIELD_BOOKMARK` run at its place (`InsertBookmark()`); a cross-reference is a `B_FIELD_REFERENCE` run with the bookmark in `field_target` and what it shows in `field_form`. A footnote or endnote is a `B_FIELD_NOTE` run with the note ID in `field_target`, and its text a flow of its own: `document_location::flow` `B_NOTE_FLOW` with the ID in `note`. Its number is its place among the note runs of its kind; Writan numbers footnotes 1, 2, 3 and endnotes i, ii, iii. `InsertNote(document, range, kind, attributes)` puts the number in place of `range` and the caret in the new note. Copy and paste across documents carry links, bookmarks and notes with them. A `BContentsBlock` is a block with `r5:kind` 4 (`title`, `levels`, `flags`). The ODT translator reads and writes all of these (`text:a`, `text:bookmark`, `text:bookmark-ref`, `text:note`, `text:table-of-content`, `style:columns`, a master page per section); the RTF translator writes and reads HYPERLINK, PAGEREF, REF and TOC fields, `\bkmkstart`, `\footnote`, `\sect` with `\cols`, `\page` and `\column`.

**Shapes, text boxes and charts (format version 3, round 3b, 3 Dec 2026).** A shape or a chart is a block of the body, on a line of its own like an inline picture, and goes in with `InsertBlock()` and changes with `ReplaceBlock()`, so undo stays unlimited. A `BShapeBlock` is a block with `r5:kind` 5 (`shape`, `width`, `height`, `line color` and `fill color` as packed RGBA, `line width`, `align`, `flags`, `alt`, and for a text box `text`, its flow). A `BChartBlock` is a block with `r5:kind` 6 (`chart`, `width`, `height`, `align`, `flags`, `title`, one `row` and one `series` string each, `value` doubles row by row, `alt`). The text in a text box counts in `GetText()` and `CountWords()`, and links, bookmarks and notes in it are found like those in table cells. The ODT translator writes shapes as `draw:rect`, `draw:ellipse` and `draw:line` (an arrow with the "Arrow" marker), a text box as `draw:frame` with `draw:text-box`, and a chart as an embedded ODF chart object (`Object <n>/content.xml` with its own table), and reads all of them back, also LibreOffice's own rectangles and ellipses (`draw:custom-shape`). The RTF translator leaves shapes and charts out.

**Hyphenation (3 Dec 2026, round 5, no format change).** `BDocument::Hyphenation()` and `SetHyphenation()`: the layout may break words at the end of a line with a hyphen. Off by default. It is kept with the styles (`hyphenation` in the archive), so `BDocumentEdit::SetHyphenation(document, on, selection)` is one undo step like a style change. A paragraph with the flag `B_DONT_HYPHENATE` (`paragraph_attributes::flags`, mask `B_PARAGRAPH_FLAGS`) is left out. The DOCX translator reads and writes `w:autoHyphenation` in `settings.xml` and `w:suppressAutoHyphens`; the ODT translator `fo:hyphenate` in the default paragraph style and `fo:hyphenate="false"` on a paragraph. The hyphen points come from the Spelling Kit (`BHyphenator`). `BDocumentEdit::SetDocumentLanguage(document, language, selection)` changes `BDocument::SetLanguage()` as one undo step; the language is kept with the shared fields for that, in the same place of the archive as before.

**Opening a document from anywhere (3 Dec 2026).** `<document/DocumentLimits.h>` holds the caps every reader uses: the archive stays at 512 MB (`kMaxDocumentBytes`, so an older file still opens), styled text 64 MB, `document.xml` and `content.xml` 128 MB, any other zip part 32 MB, one picture 64 MB, and pictures and the other parts share 256 MB, and since 4 Dec 2026 every unpack counts, a part read twice too. Nesting 256, a flow 16 deep, a table 10000 rows by 64 columns and 50000 cells, a paragraph 1 MB, 64 tab stops. A value outside a cap is clipped. A table past 50000 cells keeps its first rows; the whole table is refused only when the archive names far more cells than it holds. `Unflatten()` returns an error when the archive itself is too big. `odt_to_document()` with a `BMessage*` records what an OpenDocument file left out, the same `r5:lost` strings as a Word file.

**What a translator leaves out (`r5:lost`, R5 extension).** The DOCX and ODT translators add one string per kind of content they could not keep to the `ioExtension` message of `Translate()`, under the name `r5:lost` (`B_STRING_TYPE`, one entry per kind, in English, for example "charts", "SmartArt", "sections", "pictures in notes"). A program shows them as a "can't keep" note and saves over the file only when the list is empty. A translator that does not know the name leaves it out; a program that does not read it is unchanged. Since 4 Dec 2026 a file past 1000 sections (`kMaxSections`) keeps its first sections and adds "sections".

**Checks added on 4 Dec 2026 (code review).** `BDocumentKit::unflatten_run_array(data, size)` (`<document/Document.h>`) checks a flattened `text_run_array` (magic, version, run count against `size`, and since 9 Dec 2026 font family and style names that end in NUL) before `BTextView::UnflattenRunArray()`; use it for run arrays from a file or the clipboard. `BEditHistory::UndoStep(document)` and `RedoStep(document)` undo or redo exactly one step and return a `status_t`. `kMaxSections` (1000) is in `<document/DocumentLimits.h>`. The zip budget counts every unpack, including a part read twice, and only the main part named by the caller (`document.xml` from the package relationships, `content.xml`) gets the 128 MB cap. Lengths read from a file are finite and clamped before they reach the kit, and `BSection::SetPageSetup()` keeps margins, columns and the page size in range. The three-argument `odt_to_document()` is unchanged. `InsertObject(document, position, block)` puts a copy of a table, image, contents block, shape or chart at `position.block` of that flow, including at the end when the next block is not a paragraph. `InsertBlock()` is unchanged.

**Tracked changes and comments (format version 4, 4 Dec 2026, round 6).** `R5_DOCUMENT_FORMAT_VERSION` is 4; a version 3 file reads as before. Changes and comments are kept with the styles and lists, so each change of them is a `BDocumentEdit` and one undo step. `BDocument::TrackChanges()` and `SetTrackChanges()` say whether a program records edits (`BDocumentEdit::SetTrackChanges()`). A change is an ID with what it did (`B_CHANGE_INSERT`, `B_CHANGE_DELETE`, `B_CHANGE_FORMAT`), an author and a time (`AddChange()`, `GetChange()`, `SetChangeKind()`, `RemoveChange()`, `CountChanges()`, `ChangeIDAt()`); a format change keeps the look before (`SetChangeFormat()`, `GetChangeFormat()`, for text or a paragraph). The text it touched carries the ID in `character_attributes::change` (mask `B_CHARACTER_CHANGE`), a paragraph end in `paragraph_attributes::change`. `AuthorIndex()` numbers the authors in order of appearance, so a program gives each a colour. `BDocumentEdit::TrackedInsertText()`, `TrackedReplaceRange()` and `TrackedDeleteRange()` are the round 1 calls under tracking: deleted text stays, marked, and deleting your own insertion removes it. `TrackFormat(document, edit, author, when)` wraps a character, paragraph or list edit so the look before is kept. `AcceptChanges()` and `RejectChanges()` act on the changes in an extent, `AcceptAllChanges()` and `RejectAllChanges()` on the whole document, in every flow. A comment is plain text by an author at a time (`AddComment()`, `GetComment()`, `SetCommentText()`, `SetCommentResolved()`, `RemoveComment()`, `CountComments()`, `CommentIDAt()`); on the text it is a `B_FIELD_COMMENT_START` and a `B_FIELD_COMMENT_END` run with its ID in `field_target`, and `GetCommentExtent()` gives the text between them. A reply has a `parent` and no runs. The edits are `InsertComment()`, `ReplyToComment()`, `SetCommentText()`, `SetCommentResolved()` and `RemoveComment()` (with its replies). Paste does not copy comment runs and clears `change`. The DOCX translator reads and writes `w:ins`, `w:del`, `w:rPrChange`, `w:pPrChange`, `w:trackRevisions`, `comments.xml` and `commentsExtended.xml`; the ODT translator `text:tracked-changes` and `office:annotation` (`docs/WRITAN.md`, round 6).

**More of a normal document (format version 5, 4 Dec 2026).** `R5_DOCUMENT_FORMAT_VERSION` is 5; an older file reads as before. Character flags `B_CHAR_HIDDEN`, `B_CHAR_SMALL_CAPS` and `B_CHAR_ALL_CAPS`, plus `spacing` and `position` (masks `B_CHARACTER_FLAGS`, `B_CHARACTER_SPACING`, `B_CHARACTER_POSITION`, not part of `B_CHARACTER_ALL`). Paragraph flag `B_CONTEXTUAL_SPACING`, and `shading`, `border`, `border_color`, `border_width` (masks `B_PARAGRAPH_SHADING` and `B_PARAGRAPH_BORDER`). Page flags `B_PAGE_TITLE` and `B_PAGE_EVEN`, and the flows `B_HEADER_FIRST_FLOW`, `B_FOOTER_FIRST_FLOW`, `B_HEADER_EVEN_FLOW` and `B_FOOTER_EVEN_FLOW`. Fields `B_FIELD_DATE`, `B_FIELD_TIME`, `B_FIELD_AUTHOR`, `B_FIELD_TITLE` and `B_FIELD_FILE_NAME`. Number style `B_NUMBER_DECIMAL_ZERO`. A list level's `pattern` (in the old reserved words, same size) is a label such as `"%1.%2."`; empty means the number of that level, then `text`. `BDocument::Subject()` and `Keywords()`. `BTable::RowHeight()`, `SetRowHeight()`, `RowMayBreak()` and `SetRowMayBreak()` (0 is an automatic height). These fields sit after the reserved words of the character and paragraph structs, because one reserved word could not hold them. Writan is not in production, so that growth is still allowed. The DOCX and ODT translators read and write them (`docs/WRITAN.md`).

**Kept as read, right to left and watermark (format version 5, 4 Dec 2026, round 2).** Still version 5; these were added before any version 5 file shipped. What a translator reads and the kit has no place for is kept, so that saving in the same format writes it back. A kept piece (`BDocument::AddKept(text, flags)`, `GetKept()`, `RemoveKept()`, `CountKept()`, `KeptIDAt()`) is the text it shows and what it is: `B_KEPT_EQUATION`, `B_KEPT_FIELD`, `B_KEPT_CONTROL`, `B_KEPT_FORM`, and `B_KEPT_BLOCK` when it stands for whole paragraphs. On the text it is one U+FFFC run with `B_FIELD_KEPT` (the program shows the kept text), or a `B_FIELD_KEPT_START` and a `B_FIELD_KEPT_END` run (they show nothing) around text the user can edit; `field_target` is the ID. `SetKeptMarkup(id, format, markup, links)` and `GetKeptMarkup()` hold its markup per format (`"docx"`, `"odt"`) in the translator's own notation; a writer of a format without markup for it writes the text. `CopyKept(other, id)` copies a piece into another document; `BDocumentEdit` paste uses it. `AddKeptPart(format, path, type, reference, data, size)`, `CountKeptParts()`, `GetKeptPart()` and `RemoveKeptParts()` keep the files of a package the translator does not read; a path that is there is replaced. Together they stay under `kMaxKeptBytes` (64 MiB) and `kMaxKeptParts` (1000) in `<document/DocumentLimits.h>`. Paragraph flag `B_RIGHT_TO_LEFT` makes right to left the paragraph's direction. `BDocument::Watermark(&format)` and `SetWatermark(text, &format)` hold one line of text behind every page; `watermark_format` has the family, the colour (alpha below 255 is half see-through), a width and height in points (0 is automatic) and `B_WATERMARK_DIAGONAL`; `default_watermark_format()` gives light grey, half see-through, diagonal.

**Floating pictures (format version 6, 4 Dec 2026, Writan round 7).** `R5_DOCUMENT_FORMAT_VERSION` is 6; an older file reads as before, and an older library reads a version 6 picture as in line with the text. `image_wrap` gains `B_IMAGE_WRAP_SQUARE` (4), `B_IMAGE_WRAP_TIGHT` (5), `B_IMAGE_WRAP_BEHIND` (6) and `B_IMAGE_WRAP_IN_FRONT` (7); 0 to 3 keep their meaning. `image_format` keeps its size: four of its reserved words became `horizontal` and `vertical` (`image_relative`: `B_IMAGE_RELATIVE_PARAGRAPH`, which is the column across, `_MARGIN`, `_PAGE`), `x` and `y` (points from the left and top of those), and one became `side` (`image_wrap_side`: `B_IMAGE_SIDE_BOTH`, `_LEFT`, `_RIGHT`, `_LARGEST`, the sides of a square or tight picture the text runs on). New flags: `B_IMAGE_POSITIONED` (the picture is at `x` and `y`; without it a floating picture follows `alignment` at the top of its place in the text) and `B_IMAGE_ALIGNED` (placed, but across by `alignment` within `horizontal`, not at `x`). `SetFormat()` clamps them. Archived as `horizontal`, `vertical`, `x`, `y` and `side`, each only when it is not the default.

**Page numbers for a translator (4 Dec 2026, Writan round 7, no format change).** The page numbers of a table of contents and of page references are not stored: they belong to a layout. A program that saves through `BTranslatorRoster::Translate()` may put them in the `ioExtension` message, in `<document/DocumentDefs.h>` names: per heading `R5_DOCUMENT_PAGES_HEADING_SECTION` and `R5_DOCUMENT_PAGES_HEADING_BLOCK` (`int32`, where the heading is in the body) with `R5_DOCUMENT_PAGES_HEADING_PAGE` (`int32`, the page number shown), and per bookmark `R5_DOCUMENT_PAGES_BOOKMARK` (`int32`, its ID) with `R5_DOCUMENT_PAGES_BOOKMARK_PAGE`. The DOCX and ODT translators write them as the result of the table of contents and of `PAGEREF` and `text:bookmark-ref`; without them they write the fields as before.

**Equations (format version 7, 6 Dec 2026, Writan round 8).** `R5_DOCUMENT_FORMAT_VERSION` is 7; an older file reads as before. A document keeps its equations by ID with the styles and lists: `BDocument::AddEquation()` (0 past `kMaxEquations` or `kMaxKeptBytes`), `GetEquation()`, `SetEquation()`, `CopyEquation(other, id)`, `RemoveEquation()`, `CountEquations()` and `EquationIDAt()`. On the text an equation is one U+FFFC run with `B_FIELD_EQUATION`, the ID in `field_target`; the program lays it out and draws it. `GetText()` gives that U+FFFC. `BDocumentEdit::InsertEquation(document, range, equation, attributes, &id)` puts one in place of a range; `SetEquation(document, id, equation, selection)` changes one, and changes of the same equation one after another merge into one undo step (`B_EDIT_EQUATION`) until `BEditHistory::BreakMerge()`. The Office Math of an equation counts toward `kMaxKeptBytes`, and a document keeps at most `kMaxEquations` (32768, `kMaxSharedEntries`, the cap of every shared table: styles, lists, links, bookmarks, notes, changes, comments, kept pieces). The DOCX translator reads and writes `m:oMath` and one-line `m:oMathPara`; the ODT translator a formula object with its MathML, in a frame anchored as a character, with the linear text as `svg:desc`. An equation the kit cannot read, or a display equation of more than one line, stays kept (`B_KEPT_EQUATION`) as before. When `BEquation::WasCut()` is true the translator adds "equation parts" to `r5:lost`.

**Rules and calls added in round 8 (6 Dec 2026).** Out of memory never leaves `libr5doc` as an exception: the public calls of `BFlow`, `BParagraph`, `BTable`, `BEquation`, `BEditHistory`, `BDocument` and `BDocumentEdit` catch `std::bad_alloc` and answer `B_NO_MEMORY`, and an object that could not be built says so in `InitCheck()`. `BSection::InitCheck()` is new: `B_NO_MEMORY` when a section has no room for its blocks. `BDocument::GetFlattenedStyledText(&text, &runs)` and `SetToFlattenedStyledText(text, length, runs, size)` are `GetStyledText()` and `SetToStyledText()` with the runs flattened as `BTextView::FlattenRunArray()` writes them; they need no app_server, so a translator without a `BApplication` can call them, and the two older calls now go through them. `BDocument::StyleRevision()` changes whenever a style or the default look changes, so a window fills its style lists again only then. `BImageBlock::DataHash()` is a hash of every byte of a picture, made when the data is set. `B_CHARACTER_LOOK` and `B_PARAGRAPH_LOOK` are the masks of every part of the look a style or direct formatting may set, including the version 5 parts that `B_CHARACTER_ALL` and `B_PARAGRAPH_ALL` leave out. `BListNumbering` gets four reserved words, as the other classes.

`scripts/apply-writan.py` copies `distro/doc` to `src/libs/r5doc` and the headers to `headers/os/document`, and adds the library to both images. Private data pointers and reserved slots in every class, as the other kits. R5Book: `document-kit.html`.

## Spelling Kit

`libr5spell.so` (`namespace BSpellingKit`, header `<R5Spelling.h>`, source `distro/spelling`; added 3 Dec 2026, Writan round 5) checks spelling and finds hyphenation points for any program. R5's own code, MIT, written from the documented formats (hunspell(5) for `.aff` and `.dic`, Liang's TeX patterns); no Hunspell or Hyphen code. It links `libbe`, and `libr5storage.so` to save the personal word list.

| Call or class | What it does |
|---|---|
| `r5_spell_get_languages(BMessage*)` | Every installed dictionary as a BCP 47 code in `"language"` (`"en-GB"`, `"en-US"`, `"fr-FR"`, `"nl-NL"`), sorted |
| `r5_spell_add_word(word)`, `r5_spell_remove_word(word)` | The personal dictionary, `~/config/settings/spelling/personal`, one word per line, shared by every program. Every checker of every program sees a change within a second |
| `r5_spell_draw_underline(view, start, width)` | The wavy line under a misspelt word, in `B_FAILURE_COLOR` (it follows light and dark), from `start` on the base line. Leaves the view's state as it was |
| `BSpellChecker(language = NULL)` | The dictionary of a language (NULL: the first preferred language of the Locale settings). `"nl"` finds `nl-NL`, `"en"` finds `en-US`. `InitCheck()` is `B_NAME_NOT_FOUND` without a dictionary. `Language()` names the dictionary used. A dictionary is read once per process and shared by every checker of that language |
| `Check(word, length = -1)` | True when the word is spelt right, its case included ("london" is wrong, "London" right), or in the personal dictionary, or ignored |
| `GetSuggestions(word, list, maxCount = 5)` | Corrections, best first, in the case of the word |
| `NextMisspelling(text, length, from, &start, &end)` | The next misspelt word from byte `from`. Words are letters and digits plus the dictionary's word characters, with an apostrophe, a hyphen or a full stop inside. Not checked: one letter, words with digits, words in capitals, web and mail addresses. "etc." is checked with its full stop |
| `Ignore(word)` | Accepts the word until the checker is deleted |
| `AddMenuItems(menu, word, replace, target)` | The suggestions in bold, each a copy of `replace` with the correction in `"text"` and the word in `"word"` (or "No suggestions"), a separator, then "Add to dictionary" (`B_SPELL_ADD_WORD`) and "Ignore" (`B_SPELL_IGNORE_WORD`), both with `"word"`. The program adds the word with `r5_spell_add_word()` or calls `Ignore()` |
| `BHyphenator(language = NULL)` | The hyphenation patterns of a language (`"en"` finds US English). `GetBreaks(word, length, offsets, maxCount)` gives the byte offsets before which a plain word may be broken; the minimum letters before and after a break come from the patterns (2 and 3 in English) |

Installed: English (US and UK), Dutch and French dictionaries in `/boot/system/data/spelling` (`<lang>_<COUNTRY>.aff` and `.dic`), hyphenation patterns for the same in `/boot/system/data/hyphenation` (`hyph-<lang>.pat.txt`, `.hyp.txt`, and the licence header in `licenses/`). The kit looks in every data directory (`BPathFinder`), so a dictionary in `~/config/non-packaged/data/spelling` is found too, and wins over the system's. Licences: `distro/spelling/data/README.md`.

```
Application Example :
	Example.cpp
	: be libr5spell.so [ TargetLibstdc++ ]
	;
```

`scripts/apply-writan.py` copies `distro/spelling` to `src/libs/r5spell`, the header to `headers/os/interface`, the data to `data/r5`, and adds the library to both images. Private data pointers and reserved slots, as the other kits. The engine is tested on a build host with `distro/spelling/tests` (`spelltest`). R5Book: `spelling-kit.html`.

## Archive Kit

`libr5archive.so` (`namespace BArchiveKit`, header `<R5Archive.h>`, source `distro/archive`; added 7 Dec 2026, Tracker 2027 step 6, `docs/design/TRACKER-2027.md` section 3a) reads and writes archives for any program. R5's own code, MIT. It links `libbe` and `libr5admin.so`.

A format is an add-on in `add-ons/ArchiveReaders`, found in every add-ons directory (`BPathFinder`) the way `BTranslatorRoster` finds translators, so an add-on in `~/config/non-packaged/add-ons/ArchiveReaders` is found too. The add-on exports `BArchiveAddOn* instantiate_archive_add_on()` and implements `BArchiveAddOn` (`CountFormats()`, `GetFormatInfo()`, `Identify()` with a score from 0 to 1 like a translator, `NewReader()`, `NewWriter()`), `BArchiveReader` and `BArchiveWriterAddOn`. Options for a writer are a `BMessage`: `"level"` (int32, `B_ARCHIVE_LEVEL_FAST`, `_NORMAL`, `_MAXIMUM`) and `"solid"` (bool), each only when the format lists the option in `archive_format_info::options`. `B_ARCHIVE_OPTION_ALWAYS_SOLID` (0x04, added 7 Dec 2026, #4974) says a format is always solid and "solid" cannot be turned off: `Solid()` is then true whatever the settings file says, `GetDefaultOptions()` passes `"solid"` true, and Settings, Archives shows "Solid" on and gray. 7z uses it, because libarchive's 7z writer puts every file in one solid block.

| Call or class | What it does |
|---|---|
| `BArchive(ref)`, `BArchive(path)`, `SetTo(BPositionIO*)` | Opens an archive with the add-on that scores highest. `InitCheck()`, `FormatName()`, `CountEntries()`, `GetNextEntry()`, `Rewind()`, `GetEntryAt()`, `FindEntry(path)`. The kit itself, whatever the add-on says, refuses an entry whose path starts with `/` or holds `..`, and a link to an absolute path or out of the archive: `GetEntryAt()` returns `B_NOT_ALLOWED` for it and `GetNextEntry()` skips it, so nothing that unpacks entries writes outside its folder |
| `BArchiveEntry` | One entry: `Path()` (relative, never `..` or a leading `/`), `Name()`, `IsFile()`, `IsDirectory()`, `IsSymLink()`, `Permissions()`, `Size()`, `ModificationTime()`, `GetData(BPositionIO**)` (the unpacked data; the caller deletes it), `ReadLink()` |
| `BArchiveWriter(directory, name, format, options)`, `(path, …)`, `(BPositionIO*, …)` | Makes an archive. `AddEntry(BEntry, pathInArchive)` adds a file, a link or a folder with what is in it; a file that grows meanwhile goes in at the size it had when it was added (fixed 11 Dec 2026 for zip: before, the whole entry failed); `AddData()`, `AddDirectory()`, then `Finish()`. A writer deleted before `Finish()` removes the file it made. Options a program leaves out come from Settings. `AddData()` with a size below 0 gathers the data first (in memory up to 32 MB, then in a temporary file when 512 MB stay free), so an add-on always gets the size. A path with `..` gives `B_NOT_ALLOWED`. The caller keeps a `BPositionIO*` target (the writer never deletes it; fixed 8 Dec 2026, before it was deleted, which crashed a stack `BMallocIO`); delete the writer first. Since 23 Dec 2026: the option `"attributes"` (bool, off by default, only for a format with `B_ARCHIVE_OPTION_ATTRIBUTES`, now zip; another format answers `B_NOT_SUPPORTED`) keeps the attributes of files and folders in Info-ZIP's BeOS extra field, which `unzip` and Expander put back. This kit's own reader does not yet, so a file taken out of the archive in Tracker has none. Zip has room for 64 KB per file, compressed; `CountAttributesLeftOut()` says how many did not fit. `AddFolder(entry, pathInArchive)` adds a folder without its contents. `Finish()` now also returns the error of a disk that refused the data |
| `BArchiveRoster::Default()` | `CountFormats()`, `GetFormatInfo()`, `FindFormat(name)`, `Identify(ref)`; the choices of Settings, Archives per format: `OpensAsFolder()`, `Level()`, `Solid()` and their setters, `GetDefaultOptions()`, `GetSettings()` and `SetSettings()` (all at once). Stored in `~/config/settings/r5/archives` |
| `r5_archive_mount(ref, &volume)` | Asks the mount_server, through its admin port (`r5_admin_send()`), to mount the archive read-only with archivefs. The server mounts only when the sender may read the file, the files in the volume are the sender's and closed to others, and it mounts under `/boot/system/var/r5-archives`, so Tracker shows no desktop icon. The same archive for the same account gives the same volume |
| `r5_archive_release(volume)` | The volume is no longer shown; the mount_server unmounts it as soon as no file in it is open (it tries every 3 seconds), and also when the program that asked has quit |
| `r5_archive_is_volume(volume)`, `r5_archive_volume_source(volume, &ref)` | Whether a volume is an archive, and which archive it shows |
| `r5_archive_clean_path(path, clean, size)` | For add-ons (7 Dec 2026). Writes `path` with `\` read as `/`, double and trailing slashes and `.` parts removed; a leading slash stays, and so does `..`, which the kit refuses afterwards. `B_BAD_VALUE` when nothing is left, `B_NAME_TOO_LONG` when it does not fit |
| `r5_archive_entry_data(size, &data)` | For add-ons (7 Dec 2026). A `BPositionIO` to unpack one entry into: memory up to 32 MB, else a temporary file (`BFdIO`, removed when deleted) only when `size` plus 512 MB stay free on its disk, else `B_DEVICE_FULL`. The add-on deletes it on failure and otherwise returns it from `OpenEntry()` |

The zip add-on (`ZipArchive`, `distro/archive/add-ons/zip`) reads and writes zip with miniz 3.0.2 (`distro/third_party/miniz`, MIT, the same `libminiz.a` as the ODT and DOCX translators). It keeps Unix permissions and links. miniz checks the central directory against the file; the add-on refuses more than 100000 entries, never unpacks past the size an entry declares, and unpacks an entry with `r5_archive_entry_data()`. archivefs (`distro/archive/archivefs`) is a userlandfs module with Haiku's file system interface, in the package `archivefs`; it reads entries with this kit, so every format an add-on reads opens as a folder. The mount_server mounts it as `archivefs:<uid>`, a userlandfs server of its own per account, and the module gives up uid 0 for the account's uid, gid and groups before it opens the archive: an archive is never parsed as root. Everything in the volume is the account's and closed to others (folders 0700, files 0600, 0700 when they run; the volume refuses every write, and a copy dragged out can be changed), by a path or by an `entry_ref`.

```
Application Example :
	Example.cpp
	: be libr5archive.so [ TargetLibstdc++ ]
	;
```

`scripts/apply-archive.py` copies `distro/archive` to `src/libs/r5archive`, `src/add-ons/archive` and `src/add-ons/kernel/file_systems/archivefs`, the header to `headers/os/storage`, and adds the library to both images. R5Book: `archive-kit.html`.

The formats after zip (the tar family, 7z, rar and cab; #4973 to #4976) are add-ons on libarchive 3.8.11 (7 Dec 2026, #4972), an R5 package built by `distro/libarchive/build-libarchive.sh`: `libarchive.so.13` in `/system/lib` of both images, the headers `archive.h` and `archive_entry.h` in `libarchive_devel` (regular image). Such an add-on's Jamfile uses the build feature: `UseBuildFeatureHeaders libarchive ;` and links `[ BuildFeatureAttribute libarchive : library ]`; it is not linked statically, and nothing in `libr5archive.so` itself links it. rar and cab are read only. No crypto library is linked, so an encrypted 7z or rar is refused. License report: `docs/LICENSING.md`, "libarchive (Archive Kit)".

These add-ons are in `distro/archive/add-ons/libarchive` (7 Dec 2026, #4973 to #4976), in the package `archive_formats` (`requires lib:libarchive`), in both images:

| Add-on | Formats (`name`, MIME type) | Reads | Writes | Options |
|---|---|---|---|---|
| `TarArchive` | `tar` (`application/x-tar`), `tar.gz` (`application/x-gzip`), `tar.bz2` (`application/x-bzip2`), `tar.xz` (`application/x-xz`), `tar.zst` (`application/zstd`) | yes | yes, pax restricted (ustar, pax only for long or UTF-8 names and big files) | level for the compressed four: gzip 1/6/9, bzip2 1/9/9, xz 1/6/9, zstd 1/3/19 (Fast/Normal/Maximum) |
| `SevenZipArchive` | `7z` (`application/x-7z-compressed`) | yes | yes, LZMA2 | level 1/6/9; always solid |
| `RarArchive` | `rar` (`application/x-rar`), RAR 4 and RAR 5 | yes | no | none |
| `CabArchive` | `cab` (`application/vnd.ms-cab-compressed`) | yes | no | none |

They share `LibArchiveAddOn.cpp` (a static library, not an interface): a format is a row in a table with the libarchive format and filter it must be, so a `.gz`, `.bz2`, `.xz` or `.zst` without a tar inside is not an archive (owner's choice 17). The reader walks the headers once when it opens and keeps one libarchive handle: a later entry is reached by reading on, an earlier one by starting again, so archivefs, which opens entries in order, unpacks a solid 7z or rar once. The limits are the zip add-on's (100000 entries, never past the declared size, and the kit's `r5_archive_entry_data()`). An entry whose header has no size is measured by reading it once when the archive opens. Hard links in a tar are files with the data of the entry they point to; devices and pipes are left out. An encrypted entry is shown but `GetData()` returns `B_NOT_SUPPORTED`. A tar header holds the size; the kit gives it, also for data of unknown size. "Open as folder" is on for every one of these formats (owner's choice 16).

Tracker opens an archive as a folder when its MIME type belongs to a format that Settings, Archives opens as a folder, and then also by its contents (`BArchiveRoster::Identify()`), with that format's choice: a `.tar.gz` and a plain `.gz` have the same type, and the plain one still opens in Expander. R5 adds the types `application/zstd` and `application/vnd.ms-cab-compressed` and sniff rules for `application/x-tar` and `application/x-7z-compressed` (`distro/mime_db`). The package also installs the Expander rules file `data/expander/rules/archive_formats` (source `distro/archive/add-ons/libarchive/archive_formats`): `bsdtar` for `.tar.xz`, `.tar.zst`, 7z, cab and rar, so Open with works for each. Expander reads rules files before its built-in rules and takes the first that matches, so this rar rule replaces the built-in one that needs `unrar`.

**The writer in use (#5005, 7 Dec 2026).** Tracker's Compress, Haiku's ZipOMatic add-on (`distro/archive/src/add-ons/tracker/zipomatic`, name and signature `application/x-vnd.haiku.zip-o-matic` unchanged), writes through `BArchiveWriter` instead of running `/bin/zip`. Its window has a Format menu with every format whose `abilities` hold `B_ARCHIVE_CAN_WRITE` (Zip marked) and a Compress button; the level and Solid come from Settings, Archives because it passes no options. It adds one entry per step of its `GenericThread`, so the count, the pause while the close question is up and Stop work between two files; Stop deletes the writer before `Finish()`, which removes the half-made archive. A folder is added with `AddDirectory()` (mode 0755) and its contents follow, so the writer gets folders first:

```cpp
// From ZipperThread: one step adds one entry.
BEntry entry(&pending.ref);
struct stat st;
entry.GetStat(&st);
if (S_ISDIR(st.st_mode)) {
	fWriter->AddDirectory(pending.path.String(), st.st_mtime);
	// ... queue the folder's entries as "<path>/<name>" ...
} else
	fWriter->AddEntry(entry, pending.path.String());	// file or link
// when the queue is empty:
fWriter->Finish();
```

When the writer made the file itself (the constructors with a folder or a path), `Finish()` gives it the format's type (`archive_format_info::mime_type`, `BNodeInfo::SetType()`), so Tracker opens a new archive as a folder at once; a `.tar.gz` gets the type of a `.gz` (`application/x-gzip`), which Tracker then opens by its contents. With a `BPositionIO` the program sets the type itself. The writer cleans a path as a reader does: it drops a `/` in front (`/a/b` is stored as `a/b`), and refuses a path with `..` (`B_NOT_ALLOWED`) and an empty one or a bare `/` (`B_BAD_VALUE`). A link to an absolute path or out of the archive is written, but `BArchive` does not give it back (see above). `distro/tests/archive/archive_writer_test.cpp`, run by `scripts/archive-writer-guest.sh`, writes a tree into every writable format and reads it back.

## Storage calls

`libr5storage.so` (header `<R5Storage.h>`, source `distro/storage`; added 7 Dec 2026) finds an account's folders that Haiku's `find_directory()` has no constant for. R5's own code, MIT. It links `libbe` only. Both images. The shape is `find_directory()`: a `BPath` to fill, `create` to make a missing folder, a `status_t`.

What was checked first (`AGENTS.md`, LibR5): `find_directory()` has `B_USER_DIRECTORY` and the config folders, but no Documents. No R5 library had a call for it; the PDF printer and Writan each needed one. The owner chose a library of its own (7 Dec 2026) instead of `libr5admin.so` or `libr5ui.so`, so a program that only wants a folder links nothing else.

| C call | What it does |
|---|---|
| `r5_find_documents_directory(BPath* path, bool create = false, uid_t user = R5_CURRENT_USER)` | Added 7 Dec 2026. `path` gets `Documents` in an account's home. Without `user` that is the home of the account the program runs as, from `find_directory(B_USER_DIRECTORY)` (`/boot/home/users/<name>` for every account since 9 Dec 2026). With a uid it is the home in that account's passwd entry, for a service that works for someone, such as the PDF printer in print_server; then the home and Documents must belong to that uid once they are open, else `B_PERMISSION_DENIED`. With `create`, a missing Documents is made, mode 0700 like the one Users & Accounts makes, and with a uid it gets that uid and its group. Without `create` a missing folder is `B_ENTRY_NOT_FOUND`. When Documents is a link, `path` is the folder it points to. `B_NAME_NOT_FOUND` when the uid has no passwd entry. A service that makes files in the folder opens it and checks the owner again itself, as `SaveToDocuments` does |
| `r5_user_folder_name(r5_user_folder folder)` | Added 10 Dec 2026 (`docs/MULTIUSER.md`, "Standard folders"). The name on disk of a standard folder of a home: `R5_USER_DOCUMENTS_FOLDER` (1) "Documents", `R5_USER_PICTURES_FOLDER` (2) "Pictures", `R5_USER_VIDEOS_FOLDER` (3) "Videos", `R5_USER_DOWNLOADS_FOLDER` (4) "Downloads", `R5_USER_MUSIC_FOLDER` (5) "Music". Not translated. `NULL` for any other value, so a loop from 1 to the first `NULL` visits every standard folder. The numbers stay; a new folder is added at the end. Users & Accounts and the sign-in make the folders from this list, and Tracker uses it to keep them where they are. The Desktop is `find_directory(B_DESKTOP_DIRECTORY)` and is not in the list |
| `r5_find_user_folder(r5_user_folder folder, BPath* path, bool create = false, uid_t user = R5_CURRENT_USER)` | Added 10 Dec 2026. `r5_find_documents_directory()` for any standard folder, with the same rules for `create`, `user`, links and the owner check. `B_BAD_VALUE` for an unknown folder. `r5_find_documents_directory()` is now this call with `R5_USER_DOCUMENTS_FOLDER`; it behaves as before |
| `r5_update_old_home_path(BString& path)` | Added 9 Dec 2026 (home layout, `docs/MULTIUSER.md`). For a path a program stored while the administrator's home was `/boot/home`: when `path` is `/boot/home` or in it, but not in `/boot/home/users` or `/boot/home/Shared`, it becomes the same place in the home of the account the program runs as (`find_directory(B_USER_DIRECTORY)`), where the move put it, and the result is `true`. Otherwise `path` stays and the result is `false`. Mail (the POP3 and IMAP folders, the outbox) and WebPositive (the download folder) use it for their stored settings. Extended 10 Dec 2026, before the first release (owner): also maps the old shared folder. `/boot/home/Shared`, or a path in it, becomes the same place in `/boot/home/users/Shared` (`R5_SHARED_FOLDER_PATH`), and the result is `true` |

```
Application Example :
	Example.cpp
	: be libr5storage.so [ TargetLibstdc++ ]
	;
```

`scripts/apply-storage.py` copies `distro/storage` to `src/libs/r5storage`, the header to `headers/os/storage`, and adds the library to both images.

## Media calls

`libr5media.so` (header `<R5Media.h>`, source `distro/media/lib`; added 18 Dec 2026, #5679) lists and chooses the sound devices and keeps the system mixer's settings that more than one program shows. R5's own code, MIT. It links `libbe`, `libmedia` and `libr5ui.so` (the driver settings and the lock). Both images. The calls are C functions with a `status_t`, like the Media Kit's own `shutdown_media_server()`.

What was checked first (`AGENTS.md`, LibR5): `BMediaRoster` has `GetDormantNodes()`, `GetAudioOutput()` and `SetAudioOutput()`, but listing the devices of one kind once each, choosing one without leaking the node, and the virtual surround file were Media's own code (`MediaWindow::_FindNodes()`, `_GetNode()`, `MediaViews.cpp`). The Sound page and the Deskbar speaker needed the same, so it moved here (owner, 18 Dec 2026). Media keeps no copy.

| C call | What it does |
|---|---|
| `r5_media_get_audio_devices(uint64 kind, BMessage* devices)` | The audio devices of `B_PHYSICAL_OUTPUT` or `B_PHYSICAL_INPUT`, raw and encoded, each once: a `device` field (`B_RAW_TYPE`, a `dormant_node_info`) and its `name`, at the same index. The message is emptied first |
| `r5_media_get_default_audio_device(uint64 kind, dormant_node_info* info)` | The device the media server uses now for that kind |
| `r5_media_set_default_audio_device(uint64 kind, const dormant_node_info& info)` | Makes it the device the media server uses. A node made for a device that had none is kept; the node used before is released, as Media did |
| `r5_media_virtual_surround()` | `true` when the driver settings file `virtual_surround` says `virtual_surround on` (`docs/VIRTUAL-SURROUND.md`) |
| `r5_media_set_virtual_surround(bool enabled, BString& error)` | Writes that file: directly when the program may, else through the lock (`r5_admin_set_driver_setting()`). `error` says why it failed |
| `r5_media_get_running_virtual_surround(bool* enabled)` | The value the running mixer started with: the file as it is, when it was not written after the media services started. `B_BUSY` when it was, `B_NAME_NOT_FOUND` when they are not running |
| `r5_media_restart_services()` | Media's "Restart media services": `shutdown_media_server()`, after which launch_daemon starts the media server again (`B_MEDIA_SERVER_STARTED`). It blocks for some seconds; call it from a thread of its own |
| `r5_media_get_equalizer(r5_media_equalizer* equalizer)` | Added 23 Dec 2026 (#5687). The equalizer between the system mixer and the output: on, bypass, the gain and ten bands in dB, whether the sound goes through it now (`active`) and, when it does not, why (`status`) |
| `r5_media_set_equalizer(const r5_media_equalizer& equalizer)` | Added 23 Dec 2026 (#5687). Changes it for the whole computer. The media server keeps the setting (`Media/MEqualizer` in root's home), connects the equalizer itself and does so again after a restart and with another output. An output that does not take it keeps its plain sound. `B_NOT_ALLOWED` unless the caller is the person on screen or an administrator, as for the default devices |
| `r5_media_get_video_decoders(r5_media_video_decoder* decoders, int32* count)` | Added 30 Dec 2026. The films that all programs decode now with the Media Kit: `team`, `hardware` (the graphics card does it), `width`, `height`, `format` ("H.264"). The decoder tells media_server every two seconds while it gives pictures, after 10 pictures and one second, so a thumbnail is not in the list; a film that is paused leaves it after 6 seconds. The kernel names the team. A program with its own decoder is not in it. `count` is the room in `decoders`; 16 is always enough. It waits for the media server: not for the thread of a window. User: Activity Monitor |

```
Application Example :
	Example.cpp
	: be media libr5media.so [ TargetLibstdc++ ]
	;
```

`scripts/apply-r5media.py` copies `distro/media/lib` to `src/libs/r5media`, the header to `headers/os/media`, and adds the library to both images. New calls are added at the end.

## Cast Kit

`<CastKit.h>` in `libr5media.so` (`namespace BCastKit`, added 30 Dec 2026) plays a film, a song or a picture on a TV in the home network (a Chromecast, or a TV with Google TV). R5's own code, MIT; no code of Google's Cast SDK. The design, with what was looked up and what is not known yet: `docs/design/CHROMECAST.md`. MediaPlayer, ShowImage and the Deskbar item "Play on" use it.

The TV fetches the file itself, over HTTP. `cast_server` (`distro/cast`) hands it out. It runs as the person who is signed in, never as root: it starts at the first `Load()`, refuses every other uid, and quits some seconds after the TV is done. One person plays on one TV at a time.

What was checked first: `BSoundPlayer` for the names of the calls, `BAlert` and `BSignInRequest` for the request, `BMediaRoster` for `StartWatching()`. Nothing in Haiku or R5 sends one file to another device; AirPlay sends the sound of the whole computer.

| Class or call | What it does |
|---|---|
| `r5_cast_get_type(ref, &type)` | The MIME type a TV knows this file by. `B_NOT_SUPPORTED` when no TV plays such a file. `B_OK` is no promise: a TV may still not know the video inside |
| `BCastDevice` | One device: `ID()` (stays the same when the name or the address changes), `Name()`, `Model()`, `Address()`, `Port()`, `HasDisplay()`; `Archive()` and the constructor with a `BMessage` |
| `BCastRoster` | `Update(timeout)` asks the network and waits that long, so call it from a thread; `CountDevices()`, `DeviceAt()`, by name |
| `BCastPlayer` | `Load(device, ref, position, &session)`, `Play()`, `Pause()`, `SeekTo()`, `SetVolume()`, `SetMuted()`, `Stop()`, `GetStatus(&status, timeout)` (a menu gives a short time). An object holds nothing, so any program of the person can show and stop what another started. `StartWatching(target)` sends `B_CAST_STATUS_CHANGED` at each change and once a second while the TV plays |
| `BCastStatus` | What the TV does: `Session()`, `State()`, `Failure()`, `Position()`, `Duration()`, `Volume()`, `HasVolume()` (false until the TV has told its volume; send no volume before that), `DeviceName()`, `Title()`, `IsPicture()` (no time and no pause). Another session than `Load()` gave: another window has the TV now |
| `BCastRequest(ref, currentDevice)` | The window "Play on": `Go(&answer)`, or `Go(invoker)`, which returns at once. The answer has `"status"` (`B_OK` or `B_CANCELED`) and `"device"`, or no `"device"` for this computer. `SetParent()`, `Cancel()` |

```cpp
#include <CastKit.h>

// in the window
fRequest = new BCastKit::BCastRequest(ref);
fRequest->SetParent(this);
fRequest->Go(new BInvoker(new BMessage(kMsgChosen), this));

// kMsgChosen
BMessage device;
if (message->GetInt32("status", B_ERROR) == B_OK
	&& message->FindMessage("device", &device) == B_OK) {
	BCastKit::BCastPlayer().Load(BCastKit::BCastDevice(device), ref);
}
```

A device that the network does not show can be written in `~/config/settings/r5_cast_devices`, one line each: the address, the port and a name. That is for a test against `scripts/cast-test-receiver.py`.

## Disk checks

Added 8 Dec 2026 to `libr5storage.so` (`<R5Storage.h>`, source `distro/storage/SystemCheck.cpp`). These are the checks of "Install next to Windows" (`docs/design/INSTALLER.md`). Until then they were installer code (`SystemCheck`), and PR #5039 compiled that file into mount_server and DriveSetup as a source copy. Now the Installer, installer-check, mount_server and DriveSetup link one implementation. What counts as Windows did not change.

What was checked first (`AGENTS.md`, LibR5): Haiku's disk device API (`BDiskDevice`, `BPartition`, `BDiskSystem`) gives partition types and file systems, but nothing that names another operating system, reads hibernation or the NTFS journal, or works out room for R5. No R5 library had it. The owner chose a public kit class (8 Dec 2026), in the same library as the storage calls.

Names: the class was `SystemCheck` and is now `BStorageKit::BSystemCheck`. The constants `SYSTEM_CHECK_*` and `kSystemCheckMayMount` are now `B_SYSTEM_CHECK_*` and `B_SYSTEM_CHECK_MAY_MOUNT`. The struct fields are lower case with underscores (`content_type`, `esp_folder`, `r5_maximum`, ...). `system_check_windows_volume()` is now `r5_is_windows_volume()`, and `system_check_esp_systems()` is now `r5_get_esp_system_folders()`. The single checks (BitLocker, NTFS journal, hibernation, raw signatures, start folder names) are internal to the library. These names shipped only inside programs, so nothing outside R5 breaks.

The calls take Haiku's disk device objects, whose headers are private (`UsePrivateHeaders storage` in the Jamfile, as DriveSetup and the mount_server already have).

| Call | What it does |
|---|---|
| `BSystemCheck(partition_id disk, uint32 flags = B_SYSTEM_CHECK_MAY_MOUNT)` | Checks one disk at once; `InitCheck()` is the result. It writes nothing; partitions are read through their device files, opened read-only. With `B_SYSTEM_CHECK_MAY_MOUNT` an NTFS or EFI partition that is not mounted is mounted read-only for the check and unmounted again, also when the check fails. A mount is a device update, so a window runs the check on a thread of its own. With flags 0 it mounts nothing |
| `Verdict()`, `Reasons()` | `B_SYSTEM_CHECK_POSSIBLE` when R5 can go next to the other systems, otherwise the most important reason (`system_check_verdict`, in order of importance). `Reasons()` has `1 << verdict` for every reason found |
| `CountSystems()`, `SystemAt()` | The other systems (`system_check_system`): a name for users ("Windows", "Ubuntu"), the start folder under EFI, the partition. Windows first |
| `CountPartitions()`, `PartitionAt()` | Every partition (`system_check_partition`): place, size, used bytes, what it holds as `B_SYSTEM_CHECK_*` bits, content type, volume name |
| `CountRooms()`, `RoomAt()`, `SuggestedRoom()` | Places R5 can take room from (`system_check_room`): free space first, then partitions that are shrunk, with what the other system keeps and R5's minimum, maximum and suggested size. `SuggestedRoom()` is the first usable one, or `NULL` |
| `Health()` | Media status, read-only and read errors of the disk (`system_check_health`) |
| `SystemNames()` | "Windows and Ubuntu", in English, for a log |
| `Archive(BMessage*)` | The whole answer as message fields |
| `r5_is_windows_volume(const BPartition* partition)` | True when the volume belongs to Windows: NTFS, and FAT or exFAT (the EFI system partition included) on a disk where `BSystemCheck` sees Windows (an NTFS or BitLocker partition, a Microsoft reserved or recovery partition, a dynamic disk, or Windows' start folder on a start partition that is already mounted). It reads only and never mounts. On the installation medium the mount_server and DriveSetup mount such a volume read-only (installer audit M4) |
| `r5_get_esp_system_folders(const char* mountPoint, BStringList* folders)` | Adds the folders under EFI of a mounted start partition that belong to another system ("Microsoft", "ubuntu", ...). BOOT, R5's and Haiku's own folders and a computer maker's tools (HP, Dell, ...) are not a system. Returns the error of opening EFI when there is none, and `B_BAD_VALUE` for a `NULL` argument |
| `r5_is_haiku_loader(const char* path)` | Added 14 Dec 2026. True when the file is a boot loader of Haiku's family, Haiku's or R5's (its data hold "Welcome to the Haiku boot loader!", which both log at the start, or "Haiku Boot Loader", the menu title of Haiku's and of older R5 loaders); false when it cannot be read. Until 24 Dec 2026 only the second text counted, and R5's own loader had lost it (#5930); `scripts/check-loader-mark.py` now looks for the texts in the loader of every build. R5 replaces such a loader on an EFI partition and never another system's. The Installer and the update service use it (moved from the Installer). Reads only |
| `r5_is_external_disk(const BDiskDevice* device)` | Added 9 Dec 2026 (installer and recovery audit A6). True for a disk that is plugged in from outside: removable media, or any disk under `/dev/disk/usb/` or `/dev/disk/mmc/`, also a USB hard disk or SSD that says it is fixed. Never the disk R5 started from; false when that disk is not known. Reads only. The mount_server, Recovery and DriveSetup use it to tell a USB disk from the computer's own disks |
| `r5_install_file(sourcePath, targetDirectory, targetName)` | Added 17 Dec 2026 (#5651). Moves `sourcePath` into `targetDirectory` as `targetName` when possible; otherwise copies (preserving attributes via `BCopyEngine`) into a hidden temporary file (`.<targetName>.tmp.<pid>`) inside `targetDirectory` and atomically renames it over the destination. On any error the temporary file is removed and an existing target file stays untouched. Used by `settings_datatranslations` and the `DataTranslations` launcher |
| `r5_save_file(path, data, size, mode)` | Added 1 Jan 2027 (#6518). Writes the data to a hidden file in the same folder, brings it to the disk and renames it over `path`. The file has the old contents or all of the new ones, also after a full disk or a stop halfway. A replaced file keeps its mode (and its owner when root saves it), a new one gets `mode` (0644); attributes are not kept. A link is followed. For small files a program has in memory. Used by the personal word list of `libr5spell.so` |

```
Application Example :
	Example.cpp
	: be libr5storage.so [ TargetLibstdc++ ]
	;
```

## Account picture

`r5_avatar_draw(view, circle, icon, highlighted)` in `<R5UI.h>` draws a round plate with a thin ring and the icon in the middle. `highlighted` gives the light accent plate (an administrator, as on Sign in); otherwise the plate is gray and the picture is drawn in gray. Without an icon it draws a plain person outline. `r5_avatar_icon_side(circleSide)` is the icon size that is drawn pixel for pixel; any other size is filtered. `BUserCard`, `BUserListItem` and the Sign in window use it.

```cpp
float side = r5_avatar_icon_side(44);
BBitmap* people = r5_mime_icon_bitmap("application/x-vnd.Be-PEPL", side);
r5_avatar_draw(this, BRect(0, 0, 43, 43), people, true);
```


## Replace a file

`r5_replace_file(path, data, size)` in `<R5UI.h>` (30 Nov 2026) writes `size` bytes to an absolute `path`. It writes a temporary file beside it (`path` + `.tmp`), syncs it, then renames it onto `path`, which replaces a file that is already there. On any failure the temporary file is removed and `path` is left as it was. `data` may be NULL only when `size` is 0. The new file is mode 0644 and belongs to the caller. Since 7 Dec 2026 the work is done by `r5_admin_replace_file()` in `libr5admin.so` ("Admin requests"), which a program without a user interface calls directly with its own mode and owner.

`r5_replace_file_typed(path, data, size, mimeType)` (7 Dec 2026) does the same and sets `mimeType` as the `BEOS:TYPE` of the temporary file before the rename, so the file never shows up in Tracker without its type. `B_BAD_VALUE` for a NULL or empty `mimeType`. A disk that cannot store a type (FAT, exFAT, NTFS, ext2) gets the file without it. Writan saves with it.

What was checked first: `BFile`, `BNode::Sync()` and `BEntry::Rename()` exist. No shipped call does the temporary file, the sync and the rename as one.

```cpp
const char* text = "vm true\n";
status_t status = r5_replace_file(
	"/boot/system/settings/kernel/drivers/virtual_memory",
	text, strlen(text));
```

Users: Virtual memory, Notifications, the Settings storage of a page, the driver settings in `libr5ui`, Connections, Writan and Quick preview's window place.

## Administrator lock

The machine-settings lock. The header is `<AdminLock.h>`. A program runs as the signed-in account. A change that needs an administrator goes to Sign in (Login, uid 0), which checks the grant and makes the change. Since 2 Dec 2026 the lock (`BAdminLockBar`, `r5_admin_prompt_unlock()`, the Unlock button of the shutdown warning) opens the administrator prompt (`BAdminKit::BAdminRequest`, "Admin requests" below): nothing is typed in the program's own window. An administrator also starts locked. A Yes is a grant for that program until it quits, the screen is locked, the account switches or logs out, or `r5_admin_relock()`. `r5_admin_query()` answers `unlocked` only for uid 0 or with a grant. `r5_admin_unlock(name, password, error)` still works as it did (the password goes to Login in one message and is not logged or kept), and its grant now also lasts until the program quits. Since 9 Dec 2026 (accounts and privilege audit P16) Login takes it only from a program of the account whose desktop is shown (not the guest, not a hidden desktop) and, after a wrong password, answers `B_BUSY` for 1, 2, 4 ... up to 300 seconds. The grant in `r5-machine-unlock` carries an "until" 15 minutes ahead, which Login renews while the program runs (P11); before, it was ten years ahead.

Since November 2026 this is part of `libr5ui.so` and is MIT. It was GPL-3.0-or-later and compiled into each program; the rights holder relicensed it so any program can use it, Device Manager included. Settings, Users, Time, Screen, Network, Printers, Repositories, VirtualMemory and Device Manager link it. Login's side (`distro/users/AccountAdmin.cpp`, `distro/login/DriverAdmin.cpp`) is MIT too since 12 Nov 2026; a program talks to it only through messages.

| Call | What it does |
|---|---|
| `r5_admin_query(administrator, unlocked)` | Asks Login. `unlocked` is true for an administrator or while a grant runs. Both are false when Login cannot be asked |
| `r5_admin_change_allowed()` | `unlocked` from `r5_admin_query()` |
| `r5_admin_prompt_unlock(target)` | Opens the unlock window. On success sends `kMsgAdminLockChanged` (`'r5ac'`) to `target` |
| `r5_admin_unlock(name, password, error)` | The same without a window |
| `r5_admin_relock()` | Ends this program's grant |
| `r5_admin_enable_locked(control, usable, unlocked)` | Enables a control that waits for the lock, or grays and marks it. `usable` says whether it would work with the lock open; a control that is gray for another reason gets no mark (24 Dec 2026, #5246) |
| `r5_admin_mark_locked(view, locked, clicks)` | Only the mark, for a view that grays itself. A click with the first mouse button on a marked view, or on a view in it, sends its window `kMsgAdminLockPressed` and goes no further. With `clicks` false the view keeps its clicks and calls `r5_admin_press_locked(view)` itself. The mark goes away with the view. Call it from the window's thread |
| `r5_admin_is_marked_locked(view)`, `r5_admin_shows_locked(view)` | Whether the view is marked; whether it or a view in it that is not hidden is marked. The window gets `kMsgAdminLockedParts` when that may have changed |
| `r5_admin_set_clock(seconds)`, `r5_admin_set_timezone(offset, name)`, `r5_admin_set_clock_gmt(gmt)` | The clock and time zone (Time, Settings) |
| `r5_admin_set_driver_blocked(driver, blocked, error)` | Turns a packaged driver under `/boot/system/add-ons/kernel/` off (`blocked` true) or on for the next start, in `/boot/system/settings/packages`. Login refuses drivers the system needs to start (the list of Haiku's Devices `IsCriticalDriver()`) |
| `r5_driver_settings_writable()` | True when this program may write the driver settings directory itself. That is `/boot/system/settings/kernel/drivers`, the directory `load_driver_settings()` reads in the kernel and the boot loader since the home layout of 9 Dec 2026, so in practice only a uid 0 program; any other goes through `r5_admin_set_driver_setting()` |
| `r5_driver_settings_read(file, key, value)` | The text after `key` on its line in that file. `B_NAME_NOT_FOUND` without the line. Reads the whole file (up to 1 MB). Only the system folder is read; the old place in `/boot/home` is not (#5165) |
| `r5_driver_settings_write(file, keys, keyCount, lines, replaceFile)` | Replaces the lines that start with one of `keys` by `lines` and keeps the rest; with `replaceFile` the file is only `lines`. Writes a temporary file and renames it. `file` is a name in that directory, no `/`. Always writes the system folder; without `replaceFile` it starts from the old file when only that one exists |
| `r5_admin_set_driver_setting(file, keys, keyCount, lines, replaceFile, error)` | The same write through Login, with the grant. Login only accepts the Media settings (`play_buffer_frames` and `record_buffer_frames` (128, 256) in `hda.settings` and `usb_audio`, `channel_layout` (1 to 16, `auto`) in `usb_audio`, and `virtual_surround` (`on`, `off`)) and the Virtual memory settings in `virtual_memory` (`vm` (`on`, `off`), `swap_auto` (`yes`, `no`), `swap_size` and `swap_volume_capacity` (non-negative 64-bit integers), `swap_volume_name`, `swap_volume_device` (`/dev/...`), and `swap_volume_filesystem`), and the Display page's screen places in `radeon_hd` (`multi_screen_place` (a monitor key, then x and y), `multi_screen_main` (a monitor key)), and the Screen program's boot mode in `vesa` (`mode`: width, height, bits per pixel) |
| `r5_show_shutdown_warning(reboot, sessions, target, proceedWhat, requireUnlock)` | Opens the modal shut-down / restart warning listing other signed-in accounts and their open app counts. With `requireUnlock` true (Sign in / Lock screen), the proceed button stays disabled until an administrator unlocks via `r5_admin_prompt_unlock()`; internal button and unlock messages are checked with `r5_admin_is_local()` and confirmation sends a locally marked `proceedWhat` message to `target` |

`BAppearanceKit::BAdminLockBar` is the lock row: a label and an Unlock button. Views in its window that are not exempt are disabled while the lock is closed; `SetExempt(view, true)` keeps one usable (the account's own account card in Users). `AdminLockBar` is a typedef for it, the name the preferences have always used. The class keeps `_reserved[4]` so it can get fields later.

```cpp
#include <AdminLock.h>

BLayoutBuilder::Group<>(this, B_HORIZONTAL)
	.Add(fRevertButton)
	.AddGlue()
	.Add(new BAppearanceKit::BAdminLockBar());
```

The message codes Login answers are in `distro/ui/AdminLockProtocol.h` (private) and `distro/users/AccountAdmin.h`, with the same values. A code that shipped does not change.

Since November 2026 every one of these calls reaches Login through `r5_admin_send()` ("Admin requests" below). Login's normal messenger only answers `kMsgAdminQuery`; an unlock, a grant and every change are only taken on its admin port, so the grant belongs to the team the kernel names.

## Admin requests

`libr5admin.so`, header `<R5Admin.h>`, source `distro/admin`, MIT, in both images.

**Look here first** for any request that a service carries out because of who sent it (an administrator, uid 0, a program with an unlock grant). Do not decide by `BMessage::ReturnAddress()` or `IsSourceRemote()`: the reply messenger is whatever the sender chose, also the messenger of Login or of another uid 0 program. Login and bluetooth_server decided that way until November 2026, so any program could act as an administrator. The kernel gives the uid, group and team of the writer of each port message together with the message (`_kern_r5_read_port_with_info_etc()`, `docs/KERNEL.md`, "Ports"), nobody can change those, and only the team that owns or made a port, or uid 0, can read it.

| Call | What it does |
|---|---|
| `r5_admin_port_start(name, handler, cookie, &port)` | Service: creates the admin port and its reading thread. For every request it calls `handler(request, sender, reply, cookie)` on that thread, one at a time, and sends `reply` back to the sender's reply port, only when that port belongs to the sender's team. The handler locks what it touches |
| `r5_admin_sender` | `uid`, `gid`, `team` of the sender, from the kernel |
| `r5_admin_port_reply(message, port)` | Service, in `MessageReceived()`: answers `R5_ADMIN_PORT_REQUEST` (`'r5AP'`) with int32 `"port"`. False for any other message |
| `r5_admin_port_stop(port)` | Service: deletes the port and waits for its thread. Not while holding the lock the handler takes |
| `r5_admin_sender_allowed(sender)` | Service: true for uid 0, a member of group `admin`, or a team with Login's grant (`/boot/system/settings/r5-machine-unlock`, read only when it is owned by uid 0 and not writable by group or others, since 8 Dec 2026). The rule Login and bluetooth_server's switch use. Added 22 Nov 2026, at the end, for the power service |
| `r5_admin_is_system_guest(uid)` | True when `uid` is the guest account R5 made itself: login name `guest`, home `/boot/home/users/guest`, and the uid in `/boot/system/settings/r5-guest-uid` (owned by uid 0, not writable by group or others). An older account that is only called `guest` is not the guest. Deskbar uses it for the guest menu. Added 24 Nov 2026, at the end |
| `r5_admin_send(service, request, reply, timeout)` | Client: asks `service` for its admin port, checks that the port belongs to the service's team, sends the request (at most 64 KB) and waits for the reply. The sent copy is cleared (it may hold a password). Since 8 Dec 2026 (installer audit M2): a caller that is not uid 0 sends only to a service whose team is uid 0, otherwise `B_NOT_ALLOWED`; a program that registered a service's signature while the service was not running gets nothing. Root may address a team of any account (Login does, to a session's programs) |
| `r5_admin_mark_local(message)`, `r5_admin_is_local(message)` | Added 25 Nov 2026 (issue #4639). A message that one part of a service posts to another part of the same team (its own window, its own `BMessageRunner`) gets a random token only that team knows; `r5_admin_is_local()` is true only with that token. Use it where `!IsSourceRemote()` was the check: the reply address is the sender's choice, also the service's own messenger. Login (sign in, unlock, lock, log out, restart, shut down), bluetooth_server (LE pairing answer, pulse) and keystore_server (its alerts) use it. Added at the end |
| `r5_admin_open_nofollow(base, relative, flags, createMode, fileMode)` | Added 25 Nov 2026 (issue #4643). For a uid 0 program that changes something in an account's home: opens `relative` under `base` one part at a time, never following a link (also not the last part of `base`); a link fails with `ELOOP`. With `createMode`, missing directories are made. `O_NOFOLLOW`, `O_NONBLOCK`, `O_CLOEXEC` are always added. Returns the descriptor or -1 with `errno`. Login, Users and `r5-desktop` use it. Added at the end |
| `r5_admin_set_owner(fd, uid, gid, mode)` | Added 25 Nov 2026 (issue #4643). `fchown()` and `fchmod()` on what was opened, so nothing outside the home changes owner; a regular file with more than one hard link is refused. Added at the end |
| `r5_admin_sender_elevated(sender)` | Added 2 Dec 2026 (the administrator prompt). Service: true for uid 0, or a team in Login's grant file (a Yes in the prompt, or the lock opened). Group `admin` alone is not enough. Every service that changes the machine uses it: package_daemon, sudo_server's installer step, bluetooth_server's switch, the power service, print_server. `r5_admin_sender_allowed()` keeps its old meaning. Added at the end |
| `BAdminKit::BAdminRequest` | Added 2 Dec 2026 (the administrator prompt), at the end of `<R5Admin.h>`. A program asks the user at the screen whether it may change the computer, in the style of `BAlert::Go()`. `BAdminRequest(reason)`: one short sentence in the program's words, shown under "Wants to:". `Go(timeout)` waits (from a thread of its own, never a window's): `B_OK` for Yes (at once for uid 0 or a program that already has a Yes), `B_CANCELED` for No, `B_NOT_ALLOWED` when this program may not ask (not on the shown desktop, the guest, a locked screen), `B_TIMED_OUT`. `Go(BInvoker*)` asks in a thread and sends the invoker's message with int32 `"status"`, then deletes the invoker. Login shows the question on its own desktop (uid 0) over a dimmed picture of the screen (blurred in the GPU mode); an administrator answers Yes or No, a standard account picks an administrator and types that password. A program in an installed system package shows "Verified publisher" and the package vendor ("R5 Operating System" for a package of R5's own build, since 9 Dec 2026, #5086); any other program "Publisher: Unknown", with an orange band and No as the default. No answer in two minutes is No. A Yes is a grant for that team until it quits, or until lock, switch user, log out or relock. Protocol on Login's admin port: `'r5ev'` (string `"reason"`; replies `"error"` `B_OK`, or `B_WOULD_BLOCK` with int32 `"ticket"`), then `'r5es'` with the ticket every 250 ms until the answer; only the team that asked gets it |
| `r5_admin_verify_password(userName, password)` | Added 2 Dec 2026 (#4786), at the end of `<R5Admin.h>`. The single password-verification rule shared by Login and `sudo_server`. Checks `/etc/passwd` and `/etc/shadow` (Argon2id via `BSecurityKit::BPasswordHash::Verify()`, or legacy scrypt/DES via `crypt()` with constant-time compare). An account without a stored password is always refused (owner's decision, 9 Dec 2026; before, an empty password was accepted on the live medium). Sign in on the live medium lets its passwordless account in by its own check (`LoginApp::ValidateLogin()`), not through this call. Locked accounts (`!` or `*`) are refused. Sleeps one second on failure. Never logs the password |
| `r5_admin_new_input_filter()` | Added 2 Dec 2026 (#4786), at the end of `<R5Admin.h>`. Returns a `BMessageFilter` (caller owns it, for `BWindow::AddCommonFilter()`) that refuses scripting messages (`HasSpecifiers()`), accepts `B_MOUSE_DOWN` only while a real mouse button is held down over the deepest hit view, and accepts Enter/Space `B_KEY_DOWN` only while that physical key is held down on the focused view. Since 9 Dec 2026 (accounts and privilege audit P4) the key check also covers the `bytes` field (what `BButton` acts on), Tab, every key with Command, Control or Option, and `B_FUNCTION_KEY`: such a key passes only while it is physically down, its `bytes` match `raw_char`, the keymap gives that character for that key, and it goes to the window or its focus view. Plain typing is not checked. Since 9 Dec 2026 (review A follow-up) "physically down" is `r5_admin_event_is_real()` (input_server sent that event, with those characters; a key let go before the window reads it still counts), a `B_MOUSE_DOWN` must be real too, and its first `be:view_where`, `where` and `screen_where` must be the pointer from `GetMouse()`, to 1 pixel. Shared by Login's administrator prompt (`ElevationWindow`), Safe mode password reset window, and `keystore_server`'s `AppAccessRequestWindow` |
| `r5_admin_active_session(login)` | Added 7 Dec 2026 (reuse audit W49), at the end of `<R5Admin.h>`. The login name of the account whose desktop is shown, from Login's `/boot/system/settings/r5-desktop-session` (the first line). The file counts only when it is a regular file owned by uid 0 that group and others cannot write; it is opened with `O_NOFOLLOW` and checked with `fstat()`. `B_OK`; `B_ENTRY_NOT_FOUND` when nobody is shown; `B_NOT_ALLOWED` when the file is not safe to trust. It never calls `getpwnam()`, so the registrar may use it. Login, `r5-desktop`, the registrar, `debug_server`, `mount_server` and the Bluetooth audio add-on read the file only through it. `libbe` (the MIME database location) cannot link this library and makes the same checks itself |
| `r5_admin_signed_in_sessions(logins)` | Added 7 Dec 2026, at the end. Everyone who is signed in, shown or hidden, from `/boot/system/settings/r5-desktop-sessions`: one login name per string, in file order, without empty lines or repeats; the same file checks. Returns the count, 0 when nobody is signed in or the file is not safe |
| `r5_admin_replace_file(path, data, size, mode, uid, gid, mimeType)` | Added 7 Dec 2026, at the end. Replaces the file at the absolute `path` in one step, for programs and kits without a user interface (`net_server`, `libr5archive`, Login). A leftover `path.tmp` is removed, a new one is made with `O_CREAT \| O_EXCL \| O_NOFOLLOW` (so a link put there is never followed), written, given `mode`, the owner `uid`:`gid` (`(uid_t)-1`, the default, keeps the caller's; through `r5_admin_set_owner()`) and, with `mimeType`, that `BEOS:TYPE`; then `fsync()` and `rename()` onto `path`. On any error `path.tmp` is removed and `path` is unchanged. `data` may be NULL only when `size` is 0. A disk that cannot store the type (FAT, exFAT, NTFS, ext2) gets the file without it. One that cannot store `mode` (NTFS) gets the file only when `uid` is `(uid_t)-1` and `mode` lets everyone read it; a private file is refused there. libr5ui's `r5_replace_file()` and `r5_replace_file_typed()` are built on it |
| `r5_admin_in_admin_group(login)` | Added 7 Dec 2026, at the end. True when `login` is a member of group `admin` (`getgrnam_r()`, safe from any thread). Not the same as allowed to change the machine now: that is `r5_admin_sender_elevated()`. `r5_admin_sender_allowed()` and `sudo_server` use it |
| `r5_admin_valid_login_name(name)` | Added 7 Dec 2026 (the R5 installer), at the end of `<R5Admin.h>`. The one rule for an account's login name, used by Settings (Add account), Sign in (`AccountAdmin`), `sudo_server` and the installer: 1 to 31 characters, small letters, digits, `_` and `-`, starting with a small letter or `_`; `root`, `sshd`, `ftp`, `nobody`, `guest`, `shared`, `admin` (the administrators' group) and `user` (the image's administrator) are refused: the union of the four old lists. Since 9 Dec 2026 also the image's other group names `users`, `wheel` and `party` (installer security audit L5), so no account shares its name with a group. It does not look whether the name is taken. What was checked first: the four programs each had their own copy, with small differences in the refused names |
| `r5_admin_suggest_login_name(realName, name, size)` | Added 7 Dec 2026, at the end of `<R5Admin.h>`. A login name from a real name: the first word, small ASCII letters and digits, at most 24 characters ("Ada Lovelace" gives "ada"). `B_OK`, or `B_BAD_VALUE` with an empty `name` when there is no letter. It does not look whether the name is taken: Settings adds a number when it is (`account_suggest_username()`); the installer does not, because the accounts of the new disk are not the live system's |
| `r5_admin_valid_real_name(realName)` | Added 7 Dec 2026, at the end of `<R5Admin.h>`. The one rule for a real name ("Your name"), a field of the passwd file: at most 80 bytes, no colon, no new line, no carriage return. Empty is valid (the name is optional in Settings); `NULL` is not. Used by `sudo_server`, `AccountAdmin` (first password and a change of name) and the installer, which also needs a name that is not empty. What was checked first: `AccountAdmin` and `sudo_server` each had the same check written out |
| `r5_admin_check_login_name(name)` | Added 7 Dec 2026 (the R5 installer), at the end of `<R5Admin.h>`. The login-name rule with the reason, so a form can say why a name is refused: `B_OK` for a valid name, `B_NAME_IN_USE` for a name kept for the system (the eleven names above), `B_BAD_VALUE` for a name that breaks the format, and for `NULL`. `r5_admin_valid_login_name()` is now a wrapper: true exactly when this gives `B_OK`. It does not look whether the name is taken. The installer and Settings (Add account) show the reason under the Username field; Settings also skips such a name when it suggests one (`account_suggest_username()`). Since 10 Dec 2026 `shared` in any capitalisation (`Shared`, `SHARED`) gives `B_NAME_IN_USE` before the format is checked, so the form says the name is reserved: it is the shared folder in `/boot/home/users` |
| `r5_efi_add_boot_entry(partitionPath, loaderPath, &number)`, `r5_efi_set_boot_next(number)` | Added 7 Dec 2026, at the end. The firmware's start menu on a UEFI computer, through sudo_server. See "Firmware boot entry" below |
| `r5_efi_add_extra_boot_entry(partitionPath, loaderPath, description, &number)` | Added 8 Dec 2026, at the end (update service, step 3). A second firmware entry that does not go first. See "Firmware boot entry" below |
| `r5_is_live_medium()` | Added 8 Dec 2026, at the end of `<R5Admin.h>`. True when this system runs from the R5 installation medium (Try R5): `/boot/system/settings/r5-live-medium` is a regular file, not a link (`lstat()`), owned by uid 0, that group and others cannot write. `distro/image/r5_late_image` puts it in the image; the installer leaves it out, so an installed R5 gives false. Sign in, `AccountAdmin`, `r5_admin_verify_password()` (an empty password) use it, and the installer's `install_full_screen()`, so the full-screen welcome screen and its Install R5 card show only on the medium. What was checked first: `R5Admin.cpp` and `AccountAdmin.cpp` each had the same check as a static, and the welcome screen had none (independent review of #5023) |
| `r5_admin_assign_seat_devices()` | Added 8 Dec 2026, at the end of `<R5Admin.h>` (installer security audit C1). Root only. Gives the seat devices to the account whose desktop is shown (`r5_admin_active_session()`), mode `0600`, or back to root when nobody is shown: `/dev/graphics`, `/dev/joystick` and `/dev/ports` through the devfs generic syscall `r5_devfs` (`<r5_devfs_defs.h>`, which also covers a device published later), and every CD, DVD and Blu-ray drive (`B_GET_GEOMETRY` type `B_CD`). Hard disks stay `0600` root. Like logind's uaccess on Linux. Login calls it in `write_desktop_session()`, `set_active_session()` and `clear_desktop_session()`; the mount_server at start and on `B_DEVICE_ADDED`. Returns the number of CD and DVD drives given, or an error |
| `r5_is_recovery_system()` | Added 8 Dec 2026, at the end of `<R5Admin.h>` (recovery partition, `docs/design/INSTALLER.md`, section 16). True when this system is the recovery system: `/boot/system/settings/r5-recovery` is a regular file, not a link, owned by uid 0, that group and others cannot write. The installer writes it on the recovery partition only. The same shape as `r5_is_live_medium()`. Used by mount_server (only removable drives are mounted), Deskbar's recovery pill and the recovery app |
| `r5_admin_volume_administrators()` | Added 8 Dec 2026, at the end of `<R5Admin.h>` (recovery). The administrators (group `admin`) of the R5 on another volume, mounted at an absolute path: its own `system/settings/etc/group` and `passwd`, read without following a link and only as regular files of at most 1 MiB. Login names and full names, in passwd order. The registrar is not asked: those accounts are not the running system's. The recovery app's sign-in list |
| `r5_admin_verify_volume_password()` | Added 8 Dec 2026, at the end of `<R5Admin.h>` (recovery). True when the login is an administrator of the R5 on that volume and the password matches that volume's `shadow` entry. The hash check is the one of `r5_admin_verify_password()` (Argon2id through the Security Kit, legacy `crypt()` with a constant-time compare, locked accounts refused), shared in `R5Admin.cpp`; unlike it, an account without a password is always refused. Sleeps one second on failure; never logs the password. The recovery app's sign-in |
| `r5_admin_replace_home_file(home, relative, data, size, mode, mimeType)` | Added 9 Dec 2026 (root services audit R10), at the end of `<R5Admin.h>`. For a service that runs as uid 0 and keeps a file in an account's home (`/boot/home/users/<name>`, from the passwd entry; for uid 0 `find_directory()` gives root's own home, so a service names the account's home itself): the account owns that home, so a link put there would send a plain `open()` of root anywhere. Writes `relative` (no `.` or `..`) under `home` (`NULL`: `find_directory(B_USER_DIRECTORY)`) without following a link anywhere on the way. Missing directories are made, `0755`, and given to the owner of `home`. The file is always new: `<name>.tmp` with `O_CREAT \| O_EXCL \| O_NOFOLLOW` in the same directory, written, given `mode`, the owner of `home` and, with `mimeType`, that `BEOS:TYPE`, synced, then `renameat()` onto `<name>`. On any error the old file is unchanged. `r5_admin_replace_file()` is not enough there: it follows a link in the directories above the file. The media_server, the mixer, the multi_audio add-on, the Bluetooth audio add-on, mount_server and notification_server write in a home only through it |
| `r5_admin_read_home_file(home, relative, data, maxSize)` | Added 9 Dec 2026 (root services audit R10, R19), at the end of `<R5Admin.h>`. The read that goes with it: no link anywhere on the way, `O_NONBLOCK` (a FIFO put there never blocks the service), only a regular file with one hard link that belongs to the owner of `home` or to uid 0, at most `maxSize` bytes, into a `BMallocIO` at position 0. `B_ENTRY_NOT_FOUND`, `B_NOT_ALLOWED` (a link, a FIFO, a hard link, another owner) or `B_BAD_DATA` (too large) |
| `r5_admin_become(uid)` | Added 9 Dec 2026 (root services audit R11, R18), at the end of `<R5Admin.h>`. A uid 0 program gives up uid 0 for good, for the account `uid`: its primary group, its other groups (`getgrouplist()`), `setgid()`, `setuid()`, and then `setuid(0)` must fail. `B_OK` when the program already runs as `uid`, `B_NOT_ALLOWED` as someone else, `B_BAD_VALUE` for uid 0, `B_NAME_NOT_FOUND` for an unknown account. For a helper that reads data from the network or a medium for an account: `cddb_lookup` runs as the account whose desktop is shown. The archive file system has the same rule in its own `become()` |
| `r5_admin_guard_alert(alert)` | Added 9 Dec 2026 (root services audit R11), at the end of `<R5Admin.h>`. For a `BAlert` that a uid 0 service shows and whose answer it acts on, called before `Go()`: the alert takes only real clicks and keys (`r5_admin_new_input_filter()`), and a button message only when the alert's own button sent it (`r5_admin_mark_local()`), so another program cannot press "Force unmount" by sending the alert window the message. On an error the alert is unchanged and is not to be shown: the service takes the safe answer. The mount server uses it for its mount and force unmount questions. Since 9 Dec 2026 (review A) it marks every button, not only the first three, puts its filters before BAlert's own key filter (which pressed the button whose shortcut was the `"byte"` of any `B_KEY_DOWN`, 0 for a button without one), and takes a key only when `r5_admin_event_is_real()` is true. It is used by the mount server (mount and force unmount), and since issue #5155 by the registrar (the shut down window and the shut down question), print_server (replace printer, default printer), FirstBootPrompt and the installer. A window that is not a `BAlert` and acts on its answer in a uid 0 program (package_daemon's problem and result windows) uses the same parts by hand: `r5_admin_mark_local()` on its buttons' messages, `r5_admin_new_input_filter()`, and `r5_admin_is_local()` in its handler |
| `r5_admin_proxy_start(publicPort, innerPort, &proxy)`, `r5_admin_proxy_sender(proxy, message, &sender)`, `r5_admin_proxy_add_route(proxy, token, port)`, `r5_admin_proxy_stop(proxy)` | Added 9 Dec 2026, at the end of `<R5Admin.h>` (root services audit R2, R9). A port proxy for a service that takes ordinary `BMessage`s from every program (the launch_daemon behind `BLaunchRoster`) and decides by the sender. The service makes its looper port without the old name (`innerPort`) and the port under the old name (`publicPort`), and starts the proxy. Its thread reads each message on `publicPort` with the sender the kernel names, stamps int32 `_r5_sender_uid`, `_r5_sender_gid`, `_r5_sender_team` and a 32-byte secret (`_r5_proxy_secret`, from `/dev/urandom`; a stamp the sender wrote is removed first), and forwards it with `BMessage::Private::SendMessage()`, so the target token, the reply address and a waiting sender stay. A KMessage (code `'KMSG'`, from libroot's `get_launch_data()`) is forwarded as a KMessage with the same stamps, its target token and its reply port; one that already carries a stamp is refused with an answer of `B_NOT_ALLOWED`. One thread forwards for everyone: a forward waits at most 2 seconds for a full target port, and an error answer at most 0.1 second for a full reply port; the message is then dropped, and a waiting sender gets `B_NO_REPLY` (or the error, for a KMessage). `r5_admin_proxy_sender()` is true only for a message with this proxy's secret. A route sends the messages for one handler token to another port (a second looper behind the same name, at most eight). No secret within five seconds: `B_NOT_INITIALIZED`, and the service does not start (fail closed). Writing to a port is open to every team, so a message on `innerPort` without a stamp is refused unless `r5_admin_is_local()`. A `BMessageRunner`, a `PostMessage()` or a `BMessenger` of the service's own looper writes to `innerPort` unstamped: mark the message with `r5_admin_mark_local()` before `StartSending()` or the send, or point a messenger for the looper alone (`BMessenger(NULL, looper)`) at `publicPort` (`BMessenger::Private::SetTo(team, publicPort, token)`), where it is stamped with the service's own uid. A messenger for a handler does not work for this: `BMessage` puts a message for a handler of the same team straight into its looper's queue, past every port, so it never has a stamp. When a kit sends to such a handler (`BPathMonitor`), check what the message is about instead. A message the kernel sends (system watching, `B_SYSTEM_OBJECT_UPDATE`) has no stamp either: check what it says against the system (the team is really gone) instead of trusting it |
| `r5_add_on_path_is_trusted(path)` | Added 9 Dec 2026, at the end of `<R5Admin.h>` (root services audit R1, R4, R8). True when `path` is code a uid 0 team may load. See "Trusted add-ons" below |
| `r5_admin_is_account_home(home)` | Added 10 Dec 2026, at the end of `<R5Admin.h>` (the shared folder moved to `/boot/home/users/Shared`, `docs/MULTIUSER.md`). True when `home` is where an account lives: `/boot/home/users/<name>` with `<name>` one path part that does not start with a dot, or `/boot/home` itself (the administrator of a disk from before the home layout of 9 Dec 2026, until its first sign-in moves it). False for the shared folder (`Shared` in any capitalisation), for `/boot/home/users` itself, for a path with a further folder or a trailing slash, and for `NULL`. Only the text is looked at, not the disk or the passwd file. Code that walks `/boot/home/users` or reads a passwd home asks this first: Login's account list (`is_listed_account()`), deleting an account's files, `lock_private_homes()`, Deskbar's account count, Recovery's list of homes and the installer. The same header names the folders: `R5_ACCOUNT_HOMES_PATH` (`/boot/home/users`) and `R5_SHARED_FOLDER_PATH` (`/boot/home/users/Shared`). Any caller, any uid |
| `r5_admin_event_is_real(message)` | Added 9 Dec 2026, at the end of `<R5Admin.h>` (review A and its follow-up; it replaced `r5_admin_key_is_down()` before that was merged). For a window of a uid 0 program: true when the `B_KEY_DOWN`, `B_UNMAPPED_KEY_DOWN` or `B_MOUSE_DOWN` is an event input_server sent from a device in the last 3 seconds. input_server gives each such event a new random 16-byte id (`be:r5_event`) and keeps the last 64 with their `key`, `modifiers`, `raw_char`, `byte`, `bytes`, `buttons` and `when`; the call sends those fields of the message (the first value of each) to input_server's admin port (`IS_R5_CHECK_INPUT_EVENT`), which says whether one of them has that id and the same fields. Another program can write any message to the window's port, but knows only the ids of the events it was sent itself, and cannot change a field without losing the match. An event an input agent gave back has no id. A key let go before the window reads it still counts. False when input_server cannot be asked (fails closed). Any caller, any uid. `r5_admin_guard_alert()`, `r5_admin_new_input_filter()` and Team Monitor use it; Team Monitor also takes only keys from after it was shown |
| `r5_admin_write_machine_file(target, data, size, error)` | Added 10 Dec 2026, at the end of `<R5Admin.h>` (issue #5196). Replaces one settings file of the computer under `/boot/system/settings` through Login's admin port (`kMsgAdminWriteMachineFile`), where the kernel names the sender. Login writes it for uid 0 or a team with a grant (a Yes in the administrator prompt), and only the files it knows: the network files, `Repositories_settings`, `package-repositories/<name>`, the stick tools' driver settings, and `networktime settings` (a flattened `BMessage`; Time's Network time tab). Written as root's own file, mode 0644, beside it and renamed. Login's text, when it gives one, goes to `error`; `B_NAME_NOT_FOUND` when Sign in does not run. In libr5admin, not libr5ui, so a kit or a command-line tool can use it too. Settings' Connections, Discovery and computer name, libnetapi, libpackage and `r5-machine-file` still build the same request themselves |
| `r5_admin_forget_sessions()` | Added 16 Dec 2026, at the end of `<R5Admin.h>`. Removes both of Login's session files, the shown person (`r5_admin_active_session()`) and everyone signed in (`r5_admin_signed_in_sessions()`). The system launch_daemon calls it once at the start, before any job runs: a start that did not go through Sign in (the welcome screen of the installation media, the recovery partition) or that followed a power cut kept the names of the last start, and uid 0 programs (cddb_lookup, debug_server, mount_server, the team monitor) took that person for shown. uid 0 only (`B_PERMISSION_DENIED`); `B_OK` also when neither file was there |
| `r5_admin_has_no_password(userName)` | Added 1 Jan 2027 (#6610), at the end of `<R5Admin.h>`. True when the account exists and has no password stored, like the one of Try R5. `r5_admin_verify_password()` refuses that account whatever is typed, so Login and `sudo_server` ask this first and say why. A locked account (`!` or `*`) has a password. Reads `/etc/shadow`: uid 0 only, false for everyone else |

**Passwords in a request (issue #5043, 8 Dec 2026).** A request may hold a password. Where each copy is wiped:

- the client's flattened copy and its copy of the message: `r5_admin_send()`;
- the kernel's port buffer: since 8 Dec 2026 the kernel zeroes every port message when it is freed (`put_port_message()` in `port.cpp`), read or not;
- the service's read buffer and what the handler left in the request: `r5_admin_port_start()`'s thread;
- the caller's own `BMessage`: the caller, with `BSecurityKit::BSecureBuffer::WipeMessageField()`. `MakeEmpty()`, `RemoveName()` and the destructor free without wiping.

The field the user typed in wipes itself: `BTextView` wipes its text buffer once it has hidden typing, and turns off its undo (see "Password control"). What stays: the key presses on their way from input_server through app_server to the window, which are short `B_KEY_DOWN` messages, and a password sent with a plain `BMessenger::SendMessage()` to another team, which libbe flattens into a buffer it frees without wiping. Use `r5_admin_send()` for a password.

Services: Login (accounts, unlock, relock, clock, time zone, driver blocking and driver settings; its normal messenger only answers the query) and bluetooth_server (`BT_MSG_R5_SET_RADIO`, administrator or grant; `BT_MSG_R5_AUDIO_*`, uid 0) and the power service (`kMsgPowerSetSettings`, through `BPowerRoster::SetSettings()`). Since 2 Dec 2026 they take a change only from uid 0 or a team with a grant (`r5_admin_sender_elevated()`), and Login also answers the administrator prompt (`'r5ev'`, `'r5es'`). The R5Book page is `docs/r5book/admin-kit.html`.

**The wire format, shared with libbe (9 Dec 2026, audit R7 and R15).** A request is written to the admin port with code `'r5AR'`, the reply port in the int32 field `"r5:reply port"`, at most 64 KB; the answer comes back with code `'r5AA'`. That format and the client's checks (the port belongs to the service's team; a caller that is not uid 0 talks only to a uid 0 team) are in one private, header-only file, `headers/private/shared/R5AdminWire.h` (`distro/rest/headers/private/shared`): `r5_admin_wire_find_port()` and `r5_admin_wire_call()`, all `static inline`. `r5_admin_send()` uses it, and so does libbe's `_control_input_server_()` (`Input.cpp`), which cannot link libr5admin. libbe exports nothing new and its ABI does not change. input_server answers libbe's requests (`get_key_info()`, `modifiers()`, `get_key_map()`, every `set_*()` call, `find_input_device()` and the rest) on its admin port with the sender the kernel named. Its public port still answers a program that sends there itself, without a sender: key info and modifiers are zeros, and every change is refused. app_server takes the input stream with `r5_admin_wire_call()` (`IS_ACQUIRE_INPUT`). The screen bounds from app_server and the input method menu in Deskbar go with `r5_admin_wire_post()`: written to the admin port without a reply port, so the drawing thread does not wait for input_server, as Haiku did not. The kernel still names the sender, and requests on one port are read in order. libmidi2's `BMidiRoster` uses the same header for midi_server (issue #5150): every request goes to midi_server's admin port with `r5_admin_wire_call()`, the app's registration and the delete of an endpoint with `r5_admin_wire_post()`, and midi_server matches each request to the app by the team the kernel named, never by the reply address. Do not add a second copy of the format; include the header.


## Trusted add-ons

A program that runs as uid 0 loads code only from the system. Since 9 Dec 2026 the runtime_loader refuses, for a team whose effective uid is 0, a `load_add_on()` (and a `dlopen()` with a path) of a file that is not trusted, with `B_NOT_ALLOWED` and a line on the team's standard error. A file is trusted when:

- its normalized path is inside `/boot/system/add-ons`, `/boot/system/lib`, `/boot/system/apps`, `/boot/system/preferences`, `/boot/system/servers` or `/boot/system/bin`, or the same folder under `/boot/system/non-packaged`. A program is loaded as an add-on for its replicant: the Deskbar of the installer, which runs as uid 0, loads NetworkStatus and PowerStatus from `/boot/system/apps` that way;
- it is a regular file owned by uid 0 that group and others cannot write;
- every folder from `/boot/system` down to it is owned by uid 0 and not writable by group or others, so nobody else can swap the file after the check;
- for an add-on, the name given is not a symbolic link (a library may be found through its soname link; its target is checked).

The runtime_loader checks the file it has already opened, and that it is the same file as the trusted path, so it cannot be swapped between the check and the load (for `dlopen()` since review C, 9 Dec 2026).

Everything that comes in a package passes (packagefs reports uid 0 and mode `0555` folders). A program's own `add-ons` folder next to it, `~/config` and `/tmp` do not, for uid 0. Programs of an account are unchanged.

`r5_add_on_path_is_trusted(path)` in `libr5admin.so` (`<R5Admin.h>`) is the same check for any caller. A service that takes a path from an account calls it first, to refuse with a clear error before the loader does: app_server for a decorator (`AS_SET_DECORATOR`, the preview, the saved choice) and a control look (`AS_SET_CONTROL_LOOK` and the saved one). media_server uses the same check (`r5_trusted_add_on.h`) when an add-on is registered, and takes a registration only from a uid 0 team.

The check itself is one private header, `headers/private/system/r5_trusted_add_on.h`, built into the runtime_loader and `libr5admin.so`. It uses only system calls, because the runtime_loader has no libroot. A name that a service appends to a system folder (a print driver or transport, a screen saver, a userlandfs file system) is first checked with `r5_is_plain_add_on_name()` (`headers/private/shared/r5_add_on_name.h`): not empty, no `/`, not `.` or `..`.

```cpp
if (!r5_add_on_path_is_trusted(path.String()))
	return B_NOT_ALLOWED;
```

Users: app_server (decorators, control looks). Each desktop, that is each account, has its own decorator since 9 Dec 2026, saved in that account's `config/settings/system/app_server/decorator_settings`; Sign in (uid 0) always has the system one. Appearance and Settings list only the system decorators and control looks.

## Firmware boot entry

Added 7 Dec 2026 in `libr5admin.so`, `<R5Admin.h>`, for the installer (`docs/design/INSTALLER.md`, step 3). Two quiet C calls: the work is done by sudo_server (uid 0) after an admin request, so a program never touches the firmware itself. Only uid 0 (the installer) gets `B_OK`; anyone else gets `B_NOT_ALLOWED`. Since 8 Dec 2026 that includes a program with a Yes from the administrator prompt: a Yes is for a settings change, not for what the firmware starts before R5 (installer audit M1).

| Call | What it does |
|---|---|
| `r5_efi_add_boot_entry(partitionPath, loaderPath, &number)` | Adds the entry "R5 Operating System" that starts `loaderPath` (NULL for `\EFI\BOOT\BOOTX64.EFI`) on the EFI system partition `partitionPath` (its device path, as `BPartition::GetPath()` gives it, `/dev/disk/.../N`), and puts it first in `BootOrder`. Every other entry stays, in its order, Windows' included. When an entry already starts that file on that partition, it is used again, so a second call adds nothing. `number` gets the entry's number. `B_BAD_TYPE` when the partition is not an EFI system partition of a GPT or MBR disk; `B_NOT_SUPPORTED` without UEFI variables after the start (a BIOS start, safe mode), and on a hybrid ISO such as the R5 USB stick, where the firmware only sees the CD view and an entry could not start it |
| `r5_efi_set_boot_next(number)` | Starts entry `number` once at the next start (`BootNext`); the firmware forgets it after that start, so the start after it follows `BootOrder` again. `B_ENTRY_NOT_FOUND` when there is no such entry |
| `r5_efi_add_extra_boot_entry(partitionPath, loaderPath, description, &number)` | Added 8 Dec 2026. Like `r5_efi_add_boot_entry()`, with the menu line `description` (printable ASCII, 1 to 64 characters), and the firmware's first entry stays first: an entry that already starts that file on that partition keeps its place in `BootOrder` (its line is rewritten when it differs), a new one goes to the end. The update service uses it for "R5 Operating System, previous loader" (`\EFI\BOOT\BOOTX64_prev.EFI`). uid 0 only (`kMsgSudoEfiAddExtraBootEntry`); the same errors |

Only `Boot####`, `BootOrder` and `BootNext` of the global GUID are written, never a Secure Boot variable; the kernel refuses everything else (`docs/EFI-RUNTIME.md`, "Boot variables from userland"). On any error every variable is as it was, and the fallback file `\EFI\BOOT\BOOTX64.EFI` still starts R5 on most computers.

What was checked first: Haiku has no call for firmware variables (its EFI loader only reads them before the start), and R5's EFI module only read them. `makebootable` and the Installer's `InstallEFILoader()` write files, not variables.

```cpp
#include <R5Admin.h>

BPath esp;
efiPartition->GetPath(&esp);
uint16 number;
status_t status = r5_efi_add_boot_entry(esp.Path(), NULL, &number);
if (status == B_OK)
	status = r5_efi_set_boot_next(number);
```

Users: the Installer (after the loader is written). Test: `distro/tests/kernel/efi_boot_test.cpp`, `scripts/efi-boot-root.sh`.

## Update service

Added 8 Dec 2026 (`docs/design/X1-TEST-UPDATER.md`, step 1). `libr5update.so`, header `<R5Update.h>`, source `distro/update/lib`. The R5 update service, `update_service` (`distro/update/server`), is a launch_daemon service that runs as uid 0, not in Safe mode. It takes requests only on its admin port (`r5_admin_send()`, "Admin requests"), where the kernel names the sender. The Software update page in Settings (under About R5, 13 Dec 2026) and the `r5update` command use these calls; a program never talks to package_daemon for an update itself.

| Call | What it does |
|---|---|
| `r5_update_check_now()` | Fetches the channel now instead of at the next interval. `B_OK` when the check started; `B_NOT_ALLOWED` without an administrator's Yes (`r5_admin_sender_elevated()`); `B_NAME_NOT_FOUND` when the service does not run |
| `r5_update_get_status(BMessage* status)` | The service's state. String `"state"`: `off` (no channel file, or one the service does not trust), `idle`, `checking`, `downloading`, `installing`, `restarting`, `failed`. String `"channel"` (the URL, absent without one), bool `"test"`, int32 `"build"` and string `"build id"` (the channel build that is installed), string `"error"` (why the last check failed), int64 `"last check"` (`real_time_clock()`), string `"log key"` (this computer's log key, hex, test channel only). Since 8 Dec 2026 (step 2): string `"start"` (`new`, `same`, `fallback` or `old state`; absent before Sign in), string `"package state"` (the old state that runs; absent for the newest), bool `"confirmed"`. Since 11 Dec 2026: int32 `"running build"` and string `"running build id"`, the build whose packages run; after a fall-back that is the build before the one installed last, which `"build id"` still names (and which is not installed again). Anyone may ask |
| `r5_update_report_started()` | Login calls it once when Sign in is on screen at the start of a boot. It returns at once; a thread of its own tells the service, and tries again for two minutes when the service is not running yet. The service takes it only from uid 0 |
| `r5_update_get_boot_try(r5_boot_try_info* info)` | Step 2, 8 Dec 2026. The boot counter `R5BootTry` (`docs/BOOT-TRY.md`): `mode` (`R5_UPDATE_BOOT_TRY` or `R5_UPDATE_BOOT_FELL_BACK`), `tries_left`, `failed_starts`, `fallback_state`. `B_ENTRY_NOT_FOUND` when there is none (the normal case), `B_BAD_DATA` for one the loader would ignore |
| `r5_update_arm_boot_try(const char* fallbackState)` | Step 2. Before the restart into a new build: start the newest package state once, then `fallbackState` (`state_...`). `B_BAD_VALUE` for anything that is not a state name |
| `r5_update_confirm_boot_try(bool newestStarted)` | Step 2. A start reached Sign in. The newest state runs: the variable goes. An old state runs: a "fell back" variable stays with its failed starts at 0, a "try" variable stays as it is. `B_OK` without a variable |
| `r5_update_install()` | Added 13 Dec 2026, at the end. "Install and restart": installs the build that waits in state `ready` (a channel that is not the test channel downloads in the background and waits for this click) and restarts. `B_NOT_ALLOWED` without an administrator's Yes; `B_ENTRY_NOT_FOUND` when nothing is ready |
| `r5_update_get_history(BMessage* history)` | Added 13 Dec 2026. The earlier package states, newest first: string `"state"` (`state_...`), int64 `"time"` (the folder's creation time, when the change that put those packages aside was installed), string `"packages"` (the package names put aside, joined by `", "`), int64 `"size"`, and string `"running"` (the old state that runs; absent for the newest). Anyone may ask |
| `r5_update_go_back(const char* state)` | Added 13 Dec 2026. "Go back to before <date>": the service makes copies of the packages that were active in `state` the newest again, in one package_daemon transaction, for each package name that is active now with another file; packages added since stay, and one that was removed since comes back only when another needs it (28 Dec 2026) (as recovery's Restore, `docs/design/INSTALLER.md` section 16). The state folders are not touched. The boot counter is armed as for an install and the computer restarts. The build installed last stays remembered, so the channel does not install it again; a newer build does. Administrator only |
| `r5_update_set_channel(bool on)` | Added 13 Dec 2026. The channel file is the switch: off renames `channel` to `channel.off` in `/boot/system/settings/r5-update/`, on renames it back; nothing else is written. `B_ENTRY_NOT_FOUND` with no file to switch, `B_FILE_EXISTS` when both are there. Administrator only |
| `r5_update_refresh_recovery()` | Added 13 Dec 2026 (step 4). Asks the service to copy the build that runs to the recovery partition; the reply comes when the copy started, the status fields `"recovery"` and `"recovery time"` say how it went. Only a build the service installed from a signed list (kept in `/boot/system/settings/r5-update/installed-list`, root, 0600), in its newest state, after a confirmed start; every running package is checked against the list's size and sha256 first. The service mounts the partition of type "R5 recovery" on the disk `/boot` is on at `/r5-update-recovery` (root, 0700), checks the recovery marker, installs offline without an old state, and unmounts. A partition that is already mounted is left alone (`"recovery"` says so). Outside the test channel the service does this by itself after every confirmed new start; in the test channel only on this request. Administrator only |
| `r5_update_install_offline(targetRoot, packages, count, flags, oldState, oldStateSize, _replaced)` | Added 13 Dec 2026 (step 4). Installs package files on an R5 volume that does not run, mounted at `targetRoot`, with no package_daemon: each file replaces the active package of the same package name there (read from the package), one the target lacks is skipped unless an installed one requires it and nothing there provides it (since 28 Dec 2026), or the flag `R5_UPDATE_OFFLINE_ADD_MISSING` asks for all of them (the recovery partition), one whose file on the target is damaged or gone is known by its file name (since 23 Dec 2026), the same file (size and sha256) is left. It writes what package_daemon writes: the new files under names of their own, `administrative/state_<date>` with the old `activated-packages`, then the new `activated-packages` in one rename, then the old files into the state folder (`R5_UPDATE_OFFLINE_KEEP_OLD_STATE`) or away. A failure before that rename leaves the target as it was. uid 0 only; the boot volume is refused; `B_DEVICE_FULL` without room. Post-install scripts and the writable files of a package are not run on the target (package_daemon does those only for its own volume). Users: the update service's recovery copy; recovery's Restore is next |

The messages on the admin port are `R5_UPDATE_CHECK_NOW` (`'r5uc'`), `R5_UPDATE_GET_STATUS` (`'r5us'`) and `R5_UPDATE_STARTED` (`'r5ug'`), and since 13 Dec 2026 `R5_UPDATE_INSTALL` (`'r5ui'`), `R5_UPDATE_GET_HISTORY` (`'r5uh'`), `R5_UPDATE_GO_BACK` (`'r5ub'`), `R5_UPDATE_SET_CHANNEL` (`'r5uo'`) and `R5_UPDATE_REFRESH_RECOVERY` (`'r5ur'`); every reply has int32 `"status"`. Status fields added on 13 Dec 2026: string `"channel file"` (`on`, `off`, `none`), bool `"off test"` and string `"off channel"` (a switched-off channel), int32 `"ready build"`, string `"ready build id"` and one string `"package"` and int64 `"package size"` per changed package of the build the last check found, string `"recovery"` and int64 `"recovery time"`; the state `ready` (`R5_UPDATE_STATE_READY`). The service's signature is `application/x-vnd.R5OS-update_service`.

The three boot counter calls do not go to the update service but to sudo_server (`kMsgSudoBootTryRead`, `kMsgSudoBootTryArm`, `kMsgSudoBootTryConfirm` in `SudoProtocol.h`), which carries them out for uid 0 only; anyone else gets `B_NOT_ALLOWED`, also with a Yes from the administrator prompt. `B_NOT_SUPPORTED` when the firmware's variables cannot be reached (a BIOS start, safe mode, a virtual machine without UEFI).

**The channel file.** `/boot/system/settings/r5-update/channel`, JSON, owned by uid 0 and not writable by group or others; the service ignores any other file and its state is then `off`. No file: the service does nothing. Fields: `url` (`https://host[:port][/path]`, no slash at the end), `trust` (`pinned`, the default, or `ca`), `certificate` (with `pinned` only: the server's PEM certificate), `public_key` (64 hex digits, the Ed25519 key that signs the list), `test` (the test channel), `interval` (seconds, 10 to a week; 30 in the test channel), `keep_states` (earlier states kept, 1 to 50; 10 in the test channel, 3 otherwise). `py scripts\x1-channel.py serve` prints the test channel's file. **The product channel** (9 Dec 2026): `url` `https://r5-operating-system.github.io/r5os/updates` (Alpha 1 has the address without `/updates`, where nothing may ever be published: there is no update from Alpha 1, owner, 28 Dec 2026), `trust` `ca`, `public_key` the R5 release key (`distro/release/r5-release-key.pem`), `interval` 6 hours, `keep_states` 3 (`distro/update/product-channel.json`, `scripts/product-channel.py`). The image gets it from the late image script only while the release key is in the tree. While R5 runs from its install medium (`r5_is_live_medium()`) the service leaves every channel alone (state `off`); the Installer copies the file to the installed system. The site is built by `.github/workflows/update-channel.yml` (`scripts/update-site.py`) from the last three published releases, never from git.

**What one check does**, in this order; any error stops it, logs it and changes nothing:

1. HTTPS `GET <url>/channel.json` and `GET <url>/channel.sig`. With `trust` `ca` a response counts only when the server's certificate passed OpenSSL's normal checks against the system's CA certificates and the host name; the listener refuses every failure. With `pinned`, a response counts only when the server showed exactly the pinned certificate. The pinned certificate is self-signed, so OpenSSL always hands it to the request's listener, which compares it with the pin (the same `X509_print_ex()` text `BCertificate::String()` makes); a certificate that passes the normal checks without the listener is refused as well. No redirects. At most 1 MB.
2. The Ed25519 signature of `channel.json` with the channel's key (`r5_security_ed25519_verify()`). Nothing of the list is read before it matches. The list may name `packages_path` (default `packages`; segments of `a-z0-9_-`), the folder below `url` the packages come from (`builds/<build>/packages` on the product site, which holds three builds). Each package entry has `name` (letters, digits, `_`, `.`, `~` and `+`, not starting with `.`: Haiku's package-name rule as far as it fits a file name; a Haiku package name holds no `-`), `file`, `size` and `sha256`, and since 28 Dec 2026 `provides` and `requires` (the lines of the package's own info) and `since`. `file` is `<name>.hpkg`, as the jam build leaves it, or `<name>-<version>-<revision>-<arch>.hpkg`; anything else refuses the list.
3. A build id the service installed before is never installed again, also when the computer went back to the older state: a broken build stays out until the channel has a new one. Since 9 Dec 2026 the product channel also never goes back: a list whose `build` is not higher than the build that runs (`R5_OS_BUILD`) and than the last build the service installed is left alone (state `idle`), so an old signed list cannot put an older build back. Going back is the boot menu's older states. The test channel does not have this check, because its test builds share a build number.
4. Each listed package whose package is active on this computer (matched by package name, not file name) and whose size or sha256 differs is downloaded to `/boot/system/packages/administrative/r5-update/` (root, mode 0700) and its size and sha256 are checked, once after the download and once right before the transaction. A listed package this computer does not have comes along in two cases (28 Dec 2026): a package of the update requires it and nothing on the computer provides it, or it is new since the build that runs (`since`, the first channel build that had it, is higher than `R5_OS_BUILD`). Any other one was removed by somebody and stays away. When a requirement cannot be met, the check fails with `state` `failed` before anything is downloaded.
5. One `BActivationTransaction` through `BDaemonClient`: the new files are activated and the active packages they replace are deactivated, by their own file names. A new file never has the name of the one it replaces: package_daemon would accept that, but packagefs checks a package to activate against the packages active at that moment and refuses it ("Name in use", `Volume::_ChangeActivation()` in packagefs; QEMU, 8 Dec 2026). Every build has the same version in its file names, so a new file keeps the list's name when that differs from the installed one, and otherwise becomes `<name>-<build id>.hpkg`. The list check and the next update read both as package `<name>`, and the loader accepts `haiku.hpkg` and `haiku-….hpkg`. package_daemon keeps the old ones in `state_<date>`. A build whose transaction failed is not fetched again until the channel offers another build id (or the service restarts).
6. The state is saved (`/boot/system/settings/r5-update/state`, root, 0600) as "installed, not confirmed".
7. Step 3: when the list names the build's EFI loader (`loader_sha256`, the sha256 of `haiku_loader.efi`) and `/boot/system/haiku_loader.efi` now has that hash, the loader on the EFI system partition of the disk `/boot` is on is compared with it. When it differs, in this order: the one there is kept as `EFI/BOOT/BOOTX64_prev.EFI`; the firmware gets the entry "R5 Operating System, previous loader" for it (`r5_efi_add_extra_boot_entry()`, after its other entries); only then is the new one written as `BOOTX64.EFI`. If the copy or the entry fails, `BOOTX64.EFI` is not touched. Each file goes in under a `.part` name, is read back and checked, and is renamed into place; FAT may refuse a rename onto an existing name, and then the old name is removed first. If the rename fails after that, `BOOTX64_prev.EFI` is copied back to `BOOTX64.EFI`. The partition is mounted read-write for this and left as it was (a read-only mount by the mount_server comes back read-only). A disk with no or two EFI system partitions, or a computer without its own `BOOTX64.EFI`, is left alone. Any failure here is logged and does not stop the update: the loader that is there starts the new state too.
8. The boot counter is armed (`docs/BOOT-TRY.md`): one start of the new build, then the state that runs now. Without UEFI variables the service says so in syslog and goes on without a fall-back. The computer restarts without asking (`BRoster::Private::ShutDown()`).

After the restart, `r5_update_report_started()` from Login marks the start. The service asks package_daemon which state runs and confirms the start to the boot counter at once, in the test channel too (owner, 8 Dec 2026). The test channel then sends the logs of that start, tried again at every interval because the network may come up after Sign in; confirming does not wait for them. After a confirmed start of the newest state it removes the downloads and the oldest state folders beyond `keep_states` (only the oldest: the loader builds an old state from the newer ones); while an old state runs it removes none. Until the start is confirmed, nothing new is installed. The logs of every start in the test channel: a zip (`BArchiveWriter`) of the files in `distro/update/server/log-files.inc` (the list `scripts/read-stick-logs.py` reads too), the output of `listdev`, `ifconfig`, `uname -a` and `sysinfo`, and `r5-update.txt` (the build id and build that run, since 11 Dec 2026 also the build installed last, the start: `new`, `same`, `fallback` or `old state`, the package state, the boot counter before and after the confirmation, time, and since 11 Dec 2026 a line `not collected: <name> (<path>): <error>` for each listed file that is there but could not be added after three tries, or `not collected: syslog: no syslog was found`; `serve` prints those lines), at most 48 MB, with HTTPS `POST /logs`, signed with this computer's own log key (`/boot/system/settings/r5-update/log-key`, root, 0600, made on first use). `r5update status` shows its public key; the server takes logs only from a key that was confirmed there once (`py scripts\x1-channel.py trust <key>`). The product channel sends nothing.

Since 13 Dec 2026 (step 4): the install to another volume (`r5_update_install_offline()`) and the recovery copy. A channel that is not the test channel no longer installs at once: after the download the state is `ready` until `r5_update_install()`.

The `r5update` command: `r5update status` prints the state and how this start went; `r5update check` asks for a check now (an administrator, or `sudo`); `sudo r5update counter` shows the boot counter. Since 13 Dec 2026: `r5update history`, and with `sudo` `r5update install`, `r5update back <state>`, `r5update channel on|off` and `r5update recovery`.


## Window effects

The shadow and the frosted glass of windows, in the GPU mode (`docs/APP-SERVER-COMPOSITOR.md`). The header is `<WindowEffects.h>`, namespace `BAppearanceKit`, in `libr5ui.so`. Free functions, like `ui_color()` and `set_decorator()`: each one sends one message to app_server over the program's own `BPrivate::AppServerLink` (codes `AS_R5_GET_WINDOW_EFFECTS` to `AS_R5_SET_WINDOW_EFFECT_STRENGTH`, at the end of `ServerProtocol.h`). Nothing is in `libbe`. `B_TRANSPARENT_COLOR` keeps its Haiku meaning ("do not erase") and never becomes glass. In the CPU mode every call is accepted and stored, and nothing changes on screen. A program that does not link `libr5ui.so` looks as it did.

| Call | What it does |
|---|---|
| `window_effects()` | The user's effects: `B_WINDOW_SHADOW` (`0x1`), `B_WINDOW_FROSTED_GLASS` (`0x2`), `B_WINDOW_ANIMATIONS` (`0x4`: windows fade in and out and the workspace switch slides). All set when app_server cannot be asked |
| `set_window_effects(effects)` | Sets them for the whole desktop, at once. app_server keeps them in its `appearance` file; a file without the keys means all three on. `B_BAD_VALUE` for an unknown bit. Settings and the Appearance program use it; a program normally does not |
| `window_effect_strength()` | `B_WINDOW_EFFECTS_QUIET` (1), `B_WINDOW_EFFECTS_BALANCED` (2, the default) or `B_WINDOW_EFFECTS_GLASSY` (3). One step sets the shadow and the glass together |
| `set_window_effect_strength(strength)` | Sets the step. `B_BAD_VALUE` outside 1 to 3 |
| `set_window_glass(window, glass)` | The window's background is glass: its top view gets the background of a glass view (below). Call it after the `BWindow` constructor |
| `set_view_glass(view, glass)` | One view's background is glass. The view must be attached and its window locked; the call syncs the window first, so app_server knows the view. `B_BAD_VALUE` for a view of another team or one that is not attached |
| `gpu_draws_text()` | M12 (Q13 of `docs/APP-SERVER-GPU-DRAWING.md`): `true` while the GPU draws the letters (Skia, `gpu_draw` on and the GPU mode active). Skia's own subpixel filter has no "average weight", so the Antialiasing tab of Settings and Appearance hides that slider then. `false` while Painter draws the letters, and when app_server cannot be asked. Code `AS_R5_GPU_DRAWS_TEXT`. Added at the end; nothing before it changed |
| `set_window_shadow(window, kind)` | Deskbar styles (22 Nov 2026). The shadow of the program's own window, GPU mode only: `B_WINDOW_SHADOW_DEFAULT` (0, as the decorator gives it, the default), `B_WINDOW_SHADOW_FULL` (1, the full soft shadow of the effect step whatever the focus, also for a window without a decorator), `B_WINDOW_SHADOW_EDGE` (2, the same without the offset down, for a window against a screen edge). `B_BAD_VALUE` for another kind or a window of another team. Code `AS_R5_SET_WINDOW_SHADOW`. Added at the end; nothing before it changed |
| `window_effects_active()` | True while the compositor shows the effects (the GPU mode); false in the CPU mode (Safe mode, no GPU) and when app_server cannot be asked. Deskbar asks it to choose between glass and its opaque surface. Code `AS_R5_WINDOW_EFFECTS_ACTIVE`. Added at the end |
| `B_WINDOW_EFFECTS_CHANGED` (`'r5we'`) | External review, 23 Nov 2026. app_server sends this message to every program when the effects change (`set_window_effects()`, `set_window_effect_strength()`) or when the compositor turns off (from the GPU to the CPU mode), as Haiku sends `B_COLORS_UPDATED` for colours. Fields: bool `"active"` (as `window_effects_active()`) and uint32 `"effects"` (as `window_effects()`). It reaches the application's looper; Deskbar draws its style again on it. Added at the end |
| `set_window_edge_line(window, color, width)` | The line along the outer edge of the program's own window, carried round the arc of its round corners by the compositor (stepped in the CPU mode, where app_server paints the stepped rim of a window without a decorator), for a window without a decorator line such as Deskbar's borderless window; the program draws the straight sides. A decorator's own line comes first. Width 0 (the default) is none, at most 4. Code `AS_R5_SET_WINDOW_EDGE_LINE`. Added at the end |
| `set_window_corner_radius(window, radius)` | Rounds the four corners of the program's own window, radius in pixels (0 square, the default; at most 64). The frame stays the same rectangle; the corners leave what the window shows and gets clicks for, in both modes (blended in the GPU mode, stepped in the CPU mode), and content in a corner is clipped. A window whose decorator returns an outline (decorator ABI 2) uses the decorator's. A round window gets the full soft shadow of the effect step, and the decorator's edge line runs on round the corner. Scale with the font size (18 at 12 points). `B_BAD_VALUE` for a negative radius or a window of another team. Code `AS_R5_SET_WINDOW_CORNER_RADIUS`. Added at the end; nothing before it changed |
| `set_window_transition(window, edge, distance, showDuration, hideDuration)` | Notifications (29 Nov 2026). How the program's own window shows and hides in the GPU mode with `B_WINDOW_ANIMATIONS` on, also a window without a decorator: on every `Show()` it moves `distance` pixels from `edge` (`B_SLIDE_FROM_LEFT` 1, `B_SLIDE_FROM_TOP` 2, `B_SLIDE_FROM_RIGHT` 3, `B_SLIDE_FROM_BOTTOM` 4; `B_SLIDE_NONE` 0 only fades) into its place and fades in over `showDuration`, ease-out; on `Hide()` or `Quit()` it fades out over `hideDuration` where it is, without the shrink of a decorated window. Both durations 0 (the default) give the window back the compositor's own open and close. app_server keeps the values on the window and reads them at the next show or hide; the compositor draws it with the effects pipeline's window mode, the offset in the push constants' `sourceX`/`sourceY` (signed). What slides past the window's own footprint is not drawn; the shadow and glass show when the slide ends, as for every opening window. Nothing moves in the CPU mode. Distance 0 to 64, durations 0 to 1 s; `B_BAD_VALUE` otherwise or for a window of another team. Code `AS_R5_SET_WINDOW_TRANSITION`. Added at the end; nothing before it changed |
| `set_window_corner_radii(window, leftTop, rightTop, leftBottom, rightBottom)` | Added 28 Dec 2026, for a window that lies against the edge of another window of the program (the bar of TowerUp). As `set_window_corner_radius()`, with a radius for each corner: 0 leaves that corner square. `set_window_corner_radius()` is this call with four times the same radius. The units are the program's own, as for `Frame()` and for `set_window_corner_radius()`: app_server multiplies them by the scale of the screen. At most 64 each. `B_BAD_VALUE` for a negative radius or a window of another team. Code `AS_R5_SET_WINDOW_CORNER_RADII` |
| `get_window_frame_radii(window, &leftTop, &rightTop, &leftBottom, &rightBottom)` | Added 28 Dec 2026. The corners of the frame that the window decorator draws round one of the program's own windows now, from the decorator's outline (`Decorator::GetOutline()`), in the same units as `set_window_corner_radii()`. 0 for a square frame and for a window without one (`B_NO_BORDER_WINDOW_LOOK`, full screen). A corner that the program itself set on the window does not count. A radius belongs to the outside of the frame: for something that lies inside it, take off the border (`Frame().left - DecoratorFrame().left`). Ask again on `B_THEME_CHANGED`, `B_COLORS_UPDATED` and `B_FONTS_UPDATED`, after `SetLook()`, and in `WindowActivated()`, because Appearance can change the decorator alone and no message tells the program. A pointer may be NULL. `B_BAD_VALUE` for a window of another team; then nothing is written. `theme_corner_radius()` is something else: the radius for surfaces that a program draws itself. Code `AS_R5_GET_WINDOW_FRAME_RADII` |
| `set_window_tab_button(window, what)` | Added 28 Dec 2026, for a program that uses the tab of the theme as a button (the tab on the bar of TowerUp). The decorator the user chose draws the tab of the program's own window as that of the active window, also after another decorator, look or theme; `Window::IsFocus()` and the focus do not change. Nothing but the tab shows: the border and the content are in none of the regions of the window, so it can stand on the edge of another window of the program. The width of the window is the most the tab can have. A click on the tab or on its close box sends `BMessage(what)` to the window, and the box no longer sends `B_QUIT_REQUESTED`. As for the close box, the click counts at the release of the primary button, in the part where the press was. A double click is two clicks. Nothing is sent while a modal window waits. The mouse and the window modifier keys do not move, resize, slide or activate the window; it cannot be stacked or tiled (`B_NOT_ALLOWED` from `BWindowStack`), it leaves a group it is in, and it has no shadow, whatever `set_window_shadow()` says. `MoveTo()`, `ResizeTo()` and `Activate()` still work; `B_AVOID_FOCUS` keeps the keyboard away from it. `what` 0 gives the ordinary window back. `B_BAD_VALUE` for a window of another team. Code `AS_R5_SET_WINDOW_TAB_BUTTON` |

What glass means for the pixels: app_server fills the view's background with its view colour and alpha 0. What the program draws on it with `B_OP_ALPHA` and `B_ALPHA_COMPOSITE` keeps its alpha (Painter's composite modes are made for a transparent target); every other drawing mode writes alpha 255 and stays opaque, as on a normal view, with antialiased edges blended against the view colour. The compose shows the view colour with the blur behind it showing through by the step's "see-through" value, and composite pixels over the blur by their alpha. Child views with their own colour stay opaque. In a window that has a glass view, a bitmap with alpha 0 drawn with `B_OP_COPY` is see-through there too, because the compose uses the alpha of the whole content area of such a window.

A Vulkan view on glass (#5613): make the view a glass view with a view colour (not `B_TRANSPARENT_COLOR`), and ask the swapchain for `VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR` when the surface's capabilities offer it, clearing to transparent black. What the program does not cover then shows the window's glass, on the GPU desktop (zero-copy or not) and over the view colour in the CPU mode. A premultiplied swapchain is always laid over the view colour; a view with `B_TRANSPARENT_COLOR` is laid over the colour of the nearest parent that has one (glass only when the view itself is a glass view). `VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR` stays the default and covers the whole view. Doubles' `GlassBoardView` is the example (`docs/APP-SERVER-COMPOSITOR.md`, "See-through views").

```cpp
#include <WindowEffects.h>

MyWindow::MyWindow()
	: BWindow(BRect(100, 100, 500, 400), "Glass", B_TITLED_WINDOW, 0)
{
	BAppearanceKit::set_window_glass(this, true);
}

void
MyView::Draw(BRect)
{
	// smooth text over the glass
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	DrawString("Hello", BPoint(20, 40));
}
```

Link `libr5ui.so`. `r5-effects-test` (in `/system/bin`) is a small user of every call: `r5-effects-test shadow off`, `r5-effects-test strength glassy`, `r5-effects-test glass 30`.

## Themes

Added 23 Nov 2026 (`docs/design/THEMING.md`). The header is `<Themes.h>`, namespace `BAppearanceKit`, in `libr5ui.so`. A theme is a saved combination of parts that exist on their own (the decorator, the control look, the scroll bars, the Deskbar style, the mode with an accent, the window effects); applying one sets each part the way Appearance and Desktop and Deskbar do. There is no drawing engine. A `theme_info` struct with free functions, in the style of Haiku's `menu_info` and `scroll_bar_info`; the struct has reserved space at the end. Nothing is in `libbe`.

| Call | What it does |
|---|---|
| `get_theme(info)` | The theme in use. Every part is read from the system (another page or program may have changed it); `~/config/settings/r5/theme`, written by `set_theme()`, adds the theme's name and base, its accent (while the mode is the same) and the R5 Modern scroll bar style (while the controls are the same). Before any theme was applied, the name is the built-in theme the system matches, else "R5" |
| `set_theme(info, parts)` | Applies `parts` (`B_THEME_WINDOWS`, `B_THEME_CONTROLS`, `B_THEME_SCROLL_BARS`, `B_THEME_DESKBAR`, `B_THEME_COLORS`, `B_THEME_EFFECTS`, `B_THEME_ALL_PARTS`) at once and keeps `info` as the theme in use. The colours are set when the colours or the controls change. When the controls or the scroll bar style change, every running program takes the new look without a restart (below). `B_BAD_VALUE` for a bad name; otherwise the first error of a part (the other parts are still applied, and a part that failed is not kept as the one in use). An add-on name with a `/` is refused, so a theme file can only name add-ons in the add-ons folders |
| `count_themes()`, `get_theme_at(index, info)` | The built-in themes first (R5 Modern, R5, Classic (Haiku)), then the saved ones by name |
| `find_theme(name, info)` | A built-in or saved theme by name; `B_ENTRY_NOT_FOUND` |
| `is_built_in_theme(name)` | True for the three built-in names, in any case |
| `save_theme(info, parts)` | Writes `parts` of `info` to `~/config/settings/r5/themes/<info->name>`, replacing a saved theme of that name. `B_NOT_ALLOWED` for a built-in name; `B_BAD_VALUE` for an empty name, `.`, `..`, a name with `/`, `"`, `\` or a control character, or no parts |
| `remove_theme(name)` | Deletes a saved theme; `B_NOT_ALLOWED` for a built-in one |
| `theme_matches(theme, base)` | True when `theme` shows the same as `base` for every part `base` holds; the Theme page shows "(changed)" when it is false |
| `get_theme_colors(info, colors)` | The `ui_color` set of a theme's mode, accent and controls, as `set_ui_colors()` takes it. Every colour a theme sets is in it, so one set replaces another completely; the desktop colour is not |
| `count_theme_accents()`, `theme_accent_at(index, mode)`, `theme_accent_name(index)` | The accent swatches of the Theme page (Blue, Teal, Purple, Pink, Orange, Graphite), a little lighter in dark mode |
| `B_THEME_CHANGED` (`'r5th'`) | Sent to every program (`BRoster::Broadcast()`) after `set_theme()`: string `"name"`, string `"base"`, uint32 `"parts"` (what was applied), int32 `"mode"`. It reaches the application's looper. A program that draws with `ui_color` and `be_control_look` need not handle it; one that shows the theme (a theme picker) reads `get_theme()` again |
| `B_THEME_FORMAT_VERSION` | The version of the theme file format this library writes (1) |
| `B_THEME_SCROLL_BAR_THIN`, `B_THEME_SCROLL_BAR_WIDE` | The scroll bar widths the Theme page offers, 10 and 18 at 12 points |
| `theme_corner_radius(kind)` | Added 29 Nov 2026 (notifications). The corner radius of the theme in use, in pixels at the current font size, for a program that draws its own surfaces: 0 while the parts are square (R5, Classic (Haiku)); with the R5 Modern controls, or another look that asks for the R5 style ("Following the controls"), at 12 points `B_THEME_CORNER_PANEL` 10 (a window without a title, the radius of R5's menus), `B_THEME_CORNER_CARD` 8 (as `BCard` and boxes), `B_THEME_CORNER_CONTROL` 7 (as buttons and fields). Ask again on `B_COLORS_UPDATED`. Added at the end |

`theme_info` fields (the struct keeps `_reserved[15]` at the end for later fields; fill one with `get_theme()`, `find_theme()` or `get_theme_at()` and change what you need, so a later field is never garbage): `name`, `base` (the theme it started from), `parts`, `decorator` (the add-on's file name, `""` for Haiku's built-in Classic (Haiku)), `control_look` (the add-on's file name, `""` for Haiku's controls), `modern_scroll_bars`, `double_arrows`, `deskbar_style` (`B_THEME_DESKBAR_R5`, `B_THEME_DESKBAR_CLASSIC`), `deskbar_layout` (`B_THEME_DESKBAR_VERTICAL`, `_COMPACT`, `_HORIZONTAL`), `deskbar_rounded`, `deskbar_floating`, `mode` (`B_THEME_LIGHT`, `B_THEME_DARK`), `accent` (alpha 0: the colour set's own), `effects`, `effect_strength`, `scroll_bar_width` (at 12 points; 0 is the look's own width).

### Theme files

A theme file is driver settings text (`<driver_settings.h>`), one key per line, `#` for a comment, a value with spaces in double quotes. Saved themes are in `~/config/settings/r5/themes/` (one file per theme, named after it); a file copied in by hand is found by the `name` inside it. The theme in use is `~/config/settings/r5/theme`. The sample is `docs/theme-kit/Evening`.

| Key | Values | Part |
|---|---|---|
| `format` | the format version; 1 now | |
| `name`, `base` | the theme's name; the theme it started from | |
| `windows` | a decorator add-on's file name in `add-ons/decorators`, `""` for Classic (Haiku) | `B_THEME_WINDOWS` |
| `controls` | a control look add-on's file name in `add-ons/control_look`, `""` for Haiku's | `B_THEME_CONTROLS` |
| `scroll_bars`, `arrows`, `scroll_bar_width` | `modern` or `haiku`; `single` or `double`; 8 to 32 at 12 points (left out: the look's own) | `B_THEME_SCROLL_BARS` |
| `deskbar_style`, `deskbar_layout`, `deskbar_rounded`, `deskbar_floating` | `r5` or `classic`; `vertical`, `compact` or `horizontal`; `true` or `false` | `B_THEME_DESKBAR` |
| `mode`, `accent` | `light` or `dark`; `#rrggbb` or `default` | `B_THEME_COLORS` |
| `shadow`, `glass`, `animations`, `strength` | `true` or `false`; `quiet`, `balanced` or `glassy` | `B_THEME_EFFECTS` |

A key that is not there is a part the theme does not hold; applying the theme leaves that part as it is. Versioning: keys are only ever added, never renamed or given a new meaning; a reader takes every older format and the keys it knows of a newer one, and ignores the rest. An add-on name with a `/` is refused, so a theme file can only name add-ons in the add-ons folders (system, home, non-packaged).

### Following the controls

Tabs (`BSegmentedControl`), labels (tags, count badges) and the small dots beside a text are round in every theme, also under R5 and Classic (owner, 21 and 25 Dec 2026). What follows is about buttons, fields, cards and lists.

`BCard`, `BPageHeader` (a card), `BSidebar` and `BSidebarItem` follow the control look in use, with no new call. While the look asks for the R5 style (it returns more than Haiku's 1 for `B_MENU_BACKGROUND` in `GetBackgroundInsets()`; R5 Modern does), a card's corner is 8 at 12 points (was a quarter of the font size, 3), the open category block of a sidebar is 6 in from the list's sides with corners of 8, and the selected row is a pill 4 further in inside that block, corners of 6. The rows, their text and the list's width do not move. With Haiku's and R5's controls they draw as before. Owner's S1 and S3, 23 Nov 2026.

Text fields (9 Dec 2026): `BTextControl`, `BTextField` and `BPasswordControl` all draw their frame with the look's `DrawTextControlBorder()`; under the R5 style that is one line, a radius of 7 at 12 points and a 1 pixel soft focus ring in `B_CONTROL_HIGHLIGHT_COLOR`, drawn as filled shapes so the corners have the colour of the sides. R5's `BTextControl` puts its text view the look's `B_TEXT_CONTROL_FRAME` inset in on the left and right (R5 Modern: 4 at 12 points; Haiku's 2 at the top and bottom, and 2 on every side in the other looks), so the square text view never covers the round corners. A look that asks for the R5 style and has rounder fields returns a larger left and right inset there. Round shapes of one colour are filled with `r5_fill_round_rect()` and `r5_fill_ellipse()` ("Round fills"), because `B_OP_COPY` blends an antialiased edge with the view's low colour instead of with what is under it.

### Making an add-on that fits a theme

A control look is a `BControlLook` add-on with `extern "C" BControlLook* instantiate_control_look(image_id)` in `add-ons/control_look`; the template is `distro/desktop/src/add-ons/control_look/ExampleControlLook/` (on top of `HaikuControlLook`, like Haiku's FlatControlLook and R5 Modern). Draw with the colours the control passes and `ui_color()` only, so the light and dark sets work; scale with `be_plain_font`; inset the rect in every `Draw*()` method exactly as Haiku does, on the sides in `borders`; give the scroll bar width through `GetScrollBarWidth()` (Haiku's hook, which `BScrollBar` and `BScrollView` ask); a left inset larger than Haiku's 1 for `B_MENU_BAR_BACKGROUND` in `GetBackgroundInsets()` moves the first title of a menu bar on the left edge of a framed window in by the difference (R5's `BMenuBar`; R5 Modern returns 8 more, for its round corner); more than 1 for `B_MENU_BACKGROUND` asks for the R5 menu style, with `B_MENU_ITEM_BACKGROUND` as the padding round an item (docs/design/THEMING.md, "Menus"). A decorator follows the same colour rule (`DesktopSettings::UIColor()`), and decides light or dark with the panel colour. R5Book, "Making themes", has the whole recipe.

Live switching: after it set the control look, `set_theme()` sends `B_COLORS_UPDATED` with an int64 `"r5:control_look"` to every program (`BRoster::Broadcast()`). R5's `BWindow` loads the control look app_server names when it sees a new value, and draws again. The previous look stays in memory until the program quits. A program does not have to do anything.

Dark mode for a program: use `ui_color()` (and `SetViewUIColor()`, `SetHighUIColor()`) and `be_control_look`, and avoid fixed colours; where a colour of its own is needed, decide light or dark with `ui_color(B_PANEL_BACKGROUND_COLOR).IsDark()`. The Settings pages and the controls use `ui_color`; Deskbar's Default (R5) style and the R5 decorators decide with `IsDark()` and then use the mockup's own light or dark values.

```cpp
#include <Themes.h>

using namespace BAppearanceKit;

theme_info theme;
if (find_theme("R5 Modern", &theme) == B_OK) {
	theme.mode = B_THEME_DARK;
	set_theme(&theme, theme.parts | B_THEME_COLORS);
}
```

Link `libr5ui.so`. `r5-effects-test theme list|get`, `theme <name> [light|dark]`, `theme mode light|dark` use these calls.

## Icon overlays

`libr5icons.so`, `<R5Icons.h>`, added 30 Nov 2026 (issue #4725): `status_t r5_icon_apply_overlay(BBitmap* icon, const uint8* data, size_t size, float fraction)` blends an HVIF overlay over the lower right of a `B_RGBA32` icon at `fraction` of its side. `docs/ICONS.md`, "Overlays". Added 10 Dec 2026: `r5_icon_apply_overlay_at(icon, data, size, fraction, corner)` does the same in a chosen corner (`R5_ICON_CORNER_TOP_LEFT`, `_TOP_RIGHT`, `_BOTTOM_LEFT`, `_BOTTOM_RIGHT`); the first call is the second with `_BOTTOM_RIGHT`. The Online accounts page lays People at the lower left of the Locale globe.

## Thumbnails

`libr5icons.so`, `<R5Icons.h>`, added 4 Dec 2026 (Tracker 2027): `BBitmap* r5_file_thumbnail_bitmap(const char* path, float side)` returns a file's stored thumbnail as a square bitmap, or `NULL` when there is none (show `r5_file_icon_bitmap()` then); `status_t r5_file_set_thumbnail(const char* path, const BBitmap* bitmap)` stores one, in Haiku's `Media:Thumbnail` attributes or, on a disk without attributes, in `~/config/cache/thumbnails`. `docs/ICONS.md`, "Thumbnails". Added 7 Dec 2026: `bool r5_bitmap_has_visible_pixel(const BBitmap* bitmap)` is false for a picture that draws as nothing (no bitmap, or `B_RGBA32` with every alpha at 0), so it is not stored or shown as a thumbnail.

Added 7 Dec 2026: `BBitmap* r5_bitmap_icon_scaled(const BBitmap* bitmap, float side)` scales any bitmap to a square `B_RGBA32` bitmap of `side` pixels, in proportion and centred, on the CPU; the caller owns it. `R5_TRANSLATOR_EXT_MAX_SIDE` (`"r5:max_side"`, `int32`) is an `ioExtension` field that asks a translator that draws at any size (the PDF translator) for a picture no larger than that; other translators ignore it. `docs/ICONS.md`, "Thumbnails".

Added 7 Dec 2026 (reuse audit W49), at the end of `<R5Icons.h>`:

| Call | What it does |
|---|---|
| `r5_translator_write_bitmap(bitmap, target)` | For a translator that makes a picture: writes `bitmap` to `target` as `B_TRANSLATOR_BITMAP`, through `BBitmapStream`. The caller keeps and deletes `bitmap`. `B_BAD_VALUE` for a NULL or invalid bitmap or target; `B_IO_ERROR` when the target takes less. The PDF, video frame, ODT and DOCX translators use it |
| `r5_media_length_string(length, buffer, bufferSize)` | The length of a song or a film as a player shows it: `M:SS`, or `H:MM:SS` from one hour, rounded to the nearest second. Writes into `buffer` and returns it, like Haiku's `string_for_size()`. Video thumbnails and Quick preview use it |
| `r5_thumbnail_cache_directory(path, create)` | `~/config/cache/thumbnails` of the account running the program; with `create` the folder is made, mode 0700. The thumbnail store and the thumbnail helper use it |

## Level glyphs

`libr5icons.so`, `<R5Icons.h>`. The full contract with the pictures is in `docs/ICONS.md` ("Level glyphs"); the R5Book page is `docs/r5book/icons-kit.html#r5_level_glyph`.

```
void r5_level_glyph_draw(BView* view, r5_level_glyph which, BRect frame,
	int32 level, rgb_color foreground, rgb_color background,
	r5_level_style style);
```

`which` is `R5_LEVEL_SIGNAL` (1, four rising bars) or `R5_LEVEL_BATTERY` (2, a battery with four segments). `level` is how many of the four steps are filled; values outside 0 to 4 are clamped. The empty steps are a faint tint of `foreground` over `background`. `style` is `R5_LEVEL_STYLE_NORMAL` (0), `R5_LEVEL_STYLE_DISABLED` (1, greyed) or `R5_LEVEL_STYLE_OFF` (2, outlines only). The view's drawing state is the same afterwards. `DrawWiFiSignalBars()` uses it. The line glyph for Bluetooth is `R5_GLYPH_BLUETOOTH` (7) with `r5_glyph_draw()`.

## Wi-Fi Kit

`libr5wifi.so`, headers in `headers/os/net/`: `<R5WiFi.h>` (`WiFiController`, `WiFiState`, `WiFiNetworkInfo`, `WiFiLinkDetails`, the message codes), `<R5WiFiView.h>` (`WiFiView`), `<R5WiFiListView.h>` (`NetworkListView`, `SignalView`), `<R5WiFiJoinOther.h>` (`JoinOtherWindow`), and the header-only `<R5WiFiGlyphs.h>`, `<R5WiFiIconPaths.h>` and `<R5WiFiNetworkList.h>`. The R5Book page is `docs/r5book/wifi-kit.html`.

The code is air/OS's WiFi preferences (MIT, jmgasper; `THIRD_PARTY_NOTICES.md`). R5 moved the window's content into `WiFiView` so that the WiFi program (`distro/wifi/app`) and the Wi-Fi page in Settings (`distro/settings/WiFiModule.cpp`) share one panel, renamed the headers with an `R5WiFi` prefix, and gave `WiFiController` and `WiFiView` `_reserved[8]`. `WiFiState` and the structures it holds are read with `Unarchive()`; fields are only added at the end. `WiFiLinkDetails` is embedded in `WiFiState` before `networks`, so a field added to `WiFiLinkDetails` moves `networks`. Programs read the state from the message (`Unarchive()`), not by copying the struct, and ignore message fields they do not know. A new `WiFiState` field goes after `networks`. A new `WiFiLinkDetails` field goes at the end of that struct, and the message name is new.

| Call | What it does |
|---|---|
| `WiFiView(bool settingsPage = false)` | The whole panel. It starts a `WiFiController` when attached to a window and stops it when detached. `settingsPage` drops the icon and insets and leaves the window's default button alone |
| `WiFiView::IsJoining()` | Added 25 Dec 2026. True from the choice of a network until its answer. The answer is lost when the view goes, so Settings waits with making the page again |
| `WiFiController(target, component, scanInterval)`, `Start()` | The state machine on its own thread. Stop it with `B_QUIT_REQUESTED` |
| `kMsgWiFiScan`, `kMsgWiFiJoin`, `kMsgWiFiLeave`, `kMsgWiFiForget`, `kMsgWiFiSetPower`, `kMsgWiFiSelectDevice`, `kMsgWiFiRefresh`, `kMsgWiFiSetScanInterval` | Requests to the controller. The fields are in the R5Book page |
| `kMsgWiFiStateChanged`, `kMsgWiFiJoinResult` | What the target receives |
| `DrawWiFiTrayIcon()`, `DrawWiFiSignalBars()`, `DrawWiFiLock()` | Header only. `DrawWiFiSignalBars()` calls `r5_level_glyph_draw()`, so a program that uses it links `libr5icons.so` |
| `WiFiLinkDetails` `standard`, `width`, `streams`, `rxKbps` | Added at the end. `standard` is `"Wi-Fi 4"`, `"Wi-Fi 5"` or `"Wi-Fi 6"`, or empty. `width` is MHz. `streams` is the spatial streams of the last transmit. `rxKbps` is the receive rate, or 0: the MT7921 driver does not report one yet. Older readers ignore the message fields `"standard"`, `"width"`, `"streams"` and `"rx kbps"`. Since 17 Nov 2026, `standard` is only what the link uses; a link without HT, VHT or HE leaves it empty |
| `WiFiLinkDetails` `routerStandard` | Added at the end (17 Nov 2026). What the access point offers, from its beacon: `"Wi-Fi 4"`, `"Wi-Fi 5"`, `"Wi-Fi 6"`, or empty. It can be newer than `standard`. The stack answers it (`IEEE80211_IOC_HAIKU_ROUTER`, `0x6007`), so it works with every FreeBSD-stack driver. `WiFiView` shows it only in the tool tip of the current network ("Router: Wi-Fi 6", plus "Your router supports Wi-Fi 6." when the link uses less), never in the status line. Message field `"router standard"` |
| `WiFiLinkLine(link)` | `"Wi-Fi 6 · 600 Mbit/s"`. Uses `rxKbps` when it is set, otherwise `txKbps`. Empty when both the standard and the rate are unknown |
| `r5_wifi_link_line(line)` | The same line from the associated wireless adapter. It does not start a `WiFiController`. `B_ERROR` when nothing is associated or nothing to show. The Deskbar network menu calls it, so that replicant links `libr5wifi.so` for this one line |
| `WiFiConnectWindow` | One connect window for the panel and the Deskbar. Title "Connect to Wi-Fi". The password field is `BAppearanceKit::BPasswordControl`. `BAppearanceKit::set_window_glass(window, true)` runs as soon as the `BWindow` exists. Connect automatically is on. The password is stored by `WiFiController` after the link is up, and only when that box is on |
| `r5_wifi_security_name(authentication)` | The translated security name used by the panel and the Deskbar |
| `r5_wifi_connect_subtitle(subtitle, authentication, bars, routerStandard)` | Security, a signal word from `bars` (0 to 4), and `routerStandard` when that pointer is set |
| `r5_wifi_connect_dialog(device, name, subtitle, authentication, bars)` | Blocks until the join succeeds (`B_OK`) or the window is closed (`B_CANCELED`). A second call returns `B_BUSY`. The Deskbar network item uses it. It starts its own `WiFiController`. A timeout says the router was not reached. The red line and the red field border are used when the result carries bool `"key_failed"`. The supplicant sends that on a 4-way mismatch and on a rejected SAE confirm |
| `kMsgWiFiConnectClosed` | The connect window tells `WiFiView` it has closed, so the view drops its pointer |
| `r5_wifi_current_ssid(ssid, deviceName)` | Added at the end (9 Dec 2026). The network the first wireless adapter is associated with; `deviceName`, when set, gets that adapter's interface name. `B_ERROR` when none is associated. It does not start a `WiFiController`. The Deskbar network menu uses it to name and tick the joined network (moved from NetworkStatus' own `WiFiWindow.cpp`) |

`BNetworkRoster::AddPersistentNetwork(const wireless_network&, const char* password)` is an addition to Haiku's `libbnetapi.so` (air/OS), not to this library; the one-argument call stays. `scripts/apply-wireless.py` copies the library, the WiFi program and the headers, and adds `libr5wifi.so` and WiFi to the regular image.

## Bluetooth Kit

`libr5bt.so`, header `<R5Bluetooth.h>` in `headers/os/interface/` (beside `R5Icons.h` and `Card.h`). The plan is `docs/BLUETOOTH.md` (step 3a). The R5Book page is `docs/r5book/bluetooth-kit.html`.

The classes are top-level, like the Wi-Fi Kit, not in `namespace BAppearanceKit`. They sit on top of Haiku's `libbluetooth.so` and `bluetooth_server`, which Haiku programs keep using as they are. `BluetoothController` and `BluetoothView` had `_reserved[8]`; the controller now keeps the last paired-device answer there (`_reserved[6]` left) and the view its pairing status and My devices (`_reserved[3]` left). `BluetoothState` and the structures it holds are read with `Unarchive()`; fields and message names are only added at the end.

| Call | What it does |
|---|---|
| `BluetoothView(bool settingsPage = false)` | The whole panel: the box My devices (the paired devices, each with Connected or Not connected, and beside the list a `BCard` panel with the chosen device's kind, status, Classic or Low Energy, address, and Disconnect and Forget); the box Devices nearby (the scan, without the paired devices) with Pair and Scan, down to the last line; and that last line, without a box: the check box "Bluetooth on", the radio in use or a note in a fainter color, and a radio menu when there is more than one radio. While Bluetooth is off both lists are drawn faint. Each device row draws `r5_level_glyph_draw(R5_LEVEL_SIGNAL)` when the radio reported a signal strength. It starts a `BluetoothController` when attached to a window and stops it when detached. `settingsPage` drops the window insets |
| `BluetoothView::IsPairing()` | Added 25 Dec 2026. True while a device is being paired. The answer is lost when the view goes, so Settings waits with making the page again |
| `BluetoothView::SetRadioSwitchAllowed(bool)` | The switch is system-wide. A program keeps it disabled while `r5_admin_change_allowed()` is false; the rest of the panel stays usable. On by default. The bold titles are named `"my devices title"`, `"devices title"` and `"device name"`, so a host can give them its own bold font |
| `BluetoothController(target)`, `Start()` | The controller on its own thread. It reads the switch and the radios by `hci_id` from `bluetooth_server` every 3 seconds, with a 2-second timeout, and acquires only radios it does not know yet (`LocalDevice::GetLocalDevice(hci_id)`). `bluetooth_server` is a system service (uid 0) that launch_daemon starts at boot and again after it stops. When it is not running the controller asks launch_daemon once to start its job (`BLaunchRoster::Start()`; `BRoster::Launch()` would start a second server as the account signed in) and reports `BLUETOOTH_SERVICE_STOPPED` while it is gone. Stop it with `B_QUIT_REQUESTED`: libbluetooth's own calls have no timeout, so a window must not `Lock()` it |
| `kMsgBluetoothScan`, `kMsgBluetoothCancelScan`, `kMsgBluetoothSetRadio` (`"on"`), `kMsgBluetoothSelectRadio` (`"hci_id"`), `kMsgBluetoothRefresh`, `kMsgBluetoothPair` (`"bdaddr"`, `"name"`, `"class"`; added in step 4: pairs with a device from the scan through Create Connection, like Haiku's `RemoteDevice::Connect()`, and stops a running scan first), `kMsgBluetoothForget` (`"bdaddr"`, `"name"`; forgets a paired device's keys and ends its link), `kMsgBluetoothDisconnect` (`"bdaddr"`; ends the link and keeps the keys), `kMsgBluetoothUseForSound` (`"bdaddr"`, `"use"`; writes bluetooth_audio's choice for this account and sets "Bluetooth audio" as the Media output, or clears the choice and sets the first other audio output) | Requests to the controller |
| `kMsgBluetoothStateChanged`, `kMsgBluetoothRadioResult` (`"on"`, `"status"`), `kMsgBluetoothPairResult` (`"paired"`, `"name"`; added in step 6: how a `kMsgBluetoothPair` ended, from `bluetooth_server`; `BluetoothView` shows it in its status line), `kMsgBluetoothForgetResult` (`"forgotten"`, `"name"`) | What the target receives |
| `BluetoothPairedDevice` (`info`, `lowEnergy`, `hid`, `connected`, `Kind()`; added at the end: `battery`, `IsAudio()`, `IsGameController()`), `BluetoothState::UnarchivePaired(const BMessage&, std::vector<BluetoothPairedDevice>&)`, `BluetoothState::UnarchiveSoundDevice(const BMessage&, bdaddr_t&)` | `battery` is percent, or -1: LE devices with the Battery Service report it while connected (read once at connect, then by notification), and Classic headsets over HFP while their HFP session runs (since step 7b). `UnarchiveSoundDevice()` gives the headset this account's sound goes to (`"sound:address"`). | My devices. The controller asks `bluetooth_server` every 3 seconds (`BT_MSG_R5_GET_PAIRED`: names and states, never keys) and adds the answer to `kMsgBluetoothStateChanged` as `"paired:*"` fields, so `BluetoothState` keeps its size. A dual-mode device paired both ways is one entry. `Kind()` is the class-of-device kind, or "Input device" for LE HID |
| `BluetoothDeviceInfo::Kind()`, `DisplayName()`, `AddressString()`, `SignalLevel()` | The kind from the class of device (Bluetooth Assigned Numbers, "Class of Device"); the name, else the kind, else the address; `00:11:22:33:44:55`; 0 to 4 bars, 10 dB per bar from -90 dBm (one bar) to -60 dBm (four bars), R5's display choice, or -1 without a signal strength |

A scan is an inquiry of 10 × 1.28 s, libbluetooth's default (`BT_DEFAULT_INQUIRY_TIME`), through `DiscoveryAgent::StartInquiry()` and a `DiscoveryListener`, as Haiku's Bluetooth preferences do. `LocalDevice` and `DiscoveryAgent` have private destructors in libbluetooth, so the controller acquires each radio once and keeps it; the `RemoteDevice` objects of a scan are deleted when the next scan starts or the controller stops. Every inquiry answer is reported, the repeats too (a message filter on the listener), so a device's signal bars follow its newest strength. Remote names are only what the device sent in the inquiry; the controller does not ask a device for its name.

The switch: HCI has no power-off command for a radio. Off means that `bluetooth_server` writes Write Scan Enable `0x00` (no inquiry scan, no page scan) to every radio, refuses inquiry, periodic inquiry, Create Connection and Remote Name Request, refuses a Write Scan Enable that is not `0x00`, refuses `BT_REQ_CREATE_CONN`, and rejects incoming connection requests (Reject Connection Request, reason `0x0D`). The choice is in `B_SYSTEM_SETTINGS_DIRECTORY/bluetooth/r5_radio` (`radio on` or `radio off`, mode 0600), written by `bluetooth_server` through a temporary file and a rename, so it survives a restart. The server is a system service (uid 0, `distro/bluetooth/launch/bluetooth`, regular and minimum image), so `/boot/system/settings/bluetooth` is root's alone, mode 0700; the pairing keys are there too (`paired_devices`, 0600), one set for everyone who signs in. On allows scans and connections again and does not change the scan mode. The server messages are `BT_MSG_R5_GET_RADIO` (the switch and the radios by `hci_id`) and `BT_MSG_R5_SET_RADIO` in `bluetoothserver_p.h`. The server carries out `BT_MSG_R5_SET_RADIO` only for a sender that may change a machine setting: uid 0, a member of group `admin`, or a team with a grant in Login's `/boot/system/settings/r5-machine-unlock` (the rule of `sender_may_change()`); otherwise it answers `B_NOT_ALLOWED`.

`RemoteDevice::GetRSSI()` is an addition to Haiku's `libbluetooth.so` (R5, MIT snippet), not to this library. In the same change both `RemoteDevice` constructors set the signal strength to `HCI_RSSI_INVALID` and the name to incomplete; Haiku left them unset. `scripts/apply-bluetooth.py` copies the library and the header, and adds `libr5bt.so` to the regular image.

## Game Kit

`libr5game.so`, headers `<GameController.h>` and `<GameControllerView.h>` in `headers/os/device/` (beside `Joystick.h`). The plan and the license check of the mapping database are `docs/GAME-CONTROLLERS.md` (option B). The R5Book page is `docs/r5book/game-kit.html`. Both images have the library in `/system/lib`; the soname is `libr5game.so`. `scripts/apply-game.py` copies it.

The classes are top-level, like the Bluetooth Kit. `BJoystick` in `libdevice` is unchanged (apart from RenkuOS `244bf43292`, which frees the data of an earlier `Open()`), and a program that only uses `BJoystick` is unchanged. `BGameController` and `BGameControllerView` have a private data pointer, four reserved virtual functions and `_reserved[8]` and `_reserved[4]`; calls and enum values are only added at the end.

| Call | What it does |
|---|---|
| `CountDevices()`, `GetDeviceName(index, name, size)`, `RescanDevices()` | The controllers under `/dev/joystick` and its directories, by the name `Open()` takes (`usb/0`, `bluetooth/0`), sorted |
| `Open(deviceName)`, `Close()`, `IsOpen()`, `Update()` | As `BJoystick`: `Open()` asks the driver what the controller is (`R5_JOYSTICK_GET_INFO`), finds its mapping and opens it through `BJoystick` in enhanced mode; `Update()` reads it once, every frame |
| `IsButtonDown(game_controller_button)`, `ButtonValues()`, `AxisValue(game_controller_axis)`, `HasMapping()`, `HasButton()`, `HasAxis()` | The standard layout in SDL's order: `B_CONTROLLER_BUTTON_A` (0, the lower face button), `_B`, `_X`, `_Y`, `_BACK`, `_GUIDE`, `_START`, `_LEFT_STICK`, `_RIGHT_STICK`, `_LEFT_SHOULDER`, `_RIGHT_SHOULDER`, `_DPAD_UP`, `_DPAD_DOWN`, `_DPAD_LEFT`, `_DPAD_RIGHT`, `_MISC1`, `_PADDLE1` to `_PADDLE4`, `_TOUCHPAD` (20); `B_CONTROLLER_AXIS_LEFT_X` (0), `_LEFT_Y`, `_RIGHT_X`, `_RIGHT_Y`, `_LEFT_TRIGGER`, `_RIGHT_TRIGGER` (5). Sticks -32768 to 32767, left and up negative; triggers 0 to 32767. Without a mapping the buttons stay up and the axes at 0 |
| `CountRawAxes()`, `RawAxisValue()`, `CountRawButtons()`, `IsRawButtonDown()`, `CountRawHats()`, `RawHatValue()` | What the controller reports, in the driver's order. A hat is 0 (centered), 1 (up), 3 (right), 5 (down), 7 (left), the even numbers in between |
| `Name()`, `DeviceName()`, `VendorID()`, `ProductID()`, `Connection()`, `Family()`, `BatteryLevel()` | The product name (the driver's, else the database's, else "Game controller"); the IDs (0 when the driver does not know them); `B_GAME_CONTROLLER_CONNECTION_USB`, `_BLUETOOTH` or `_OTHER`; `B_GAME_CONTROLLER_FAMILY_UNKNOWN` (0, no mapping), `_XBOX`, `_PLAYSTATION`, `_NINTENDO`, `_SEGA_GENESIS` (4); the battery in percent, or -1 |
| `LabelStyle()`, `static LabelStyleFor(vendor, product)`, `static SetLabelStyle(vendor, product, labels)`, `static ResetLabelStyles()` | The face-button labels the user chose for a controller model: `B_GAME_CONTROLLER_LABELS_AUTOMATIC` (0, the family's own), `_XBOX` (1, A B X Y) or `_PLAYSTATION` (2, cross, circle, square, triangle). `LabelStyle()` never returns Automatic. Stored in `B_USER_SETTINGS_DIRECTORY/game_controllers` (a flattened `BMessage`, `"labels vvvv:pppp"` as int32). Only Settings calls the setters |
| `static StartWatching(BMessenger)`, `static StopWatching(BMessenger)` | `B_GAME_CONTROLLER_ADDED` (`'gcad'`) and `B_GAME_CONTROLLER_REMOVED` (`'gcrm'`) with the string `"device"`. One looper per team watches `/dev/joystick` and its directories with node monitoring and compares the device list after every change |
| `static LayoutFor(vendor, product)`, `static SetLayout(vendor, product, family)` | Added after step 8. The layout the user chose for a model: `B_GAME_CONTROLLER_FAMILY_UNKNOWN` is automatic (the database); `_XBOX`, `_PLAYSTATION`, `_NINTENDO` or `_SEGA_GENESIS` give that shape and a fixed mapping in the HID order of that family's controllers (below). `"layout vvvv:pppp"` (int32) in the same file. Only Settings calls the setter |
| `static GetSavedMapping(vendor, product, text, size)`, `static SetSavedMapping(vendor, product, text)`, `HasSavedMapping()` | Added after step 8. A setup made button by button (Settings, "Set up buttons…"): SDL's mapping keys, `"a:b0,b:b1,dpup:h0.1,leftx:a0,+righttrigger:a4,"`; buttons and hats as the raw calls number them, axes in the order of `RawAxisValue()`, `+`/`-` half an axis, `~` turned round. `NULL` or `""` removes it; text that does not parse is `B_BAD_VALUE`; none saved is `B_ENTRY_NOT_FOUND`. `"mapping vvvv:pppp"` (string) in the same file. `HasSavedMapping()`: the open controller uses one |
| `BGameControllerView(name)`, `SetDevice(deviceName)`, `Controller()`, `SetFamily(family)`, `Family()`, `SetLabels(labels)` | The picture of the controller's model, chosen by vendor and product ID (since 17 Nov 2026; `docs/GAME-CONTROLLERS.md`, section 7): the Gamepad Line Art Pack (CC0) and R5's own Genesis / M30 drawing, as filled outlines (even-odd, no stroked `BShape`), scaled to the view, in the document text color mixed toward the background, so dark mode works; below 250 pixels wide the line is drawn thicker. With a device it reads the controller every 16 ms while attached to a window and draws only when something changed; a pressed control fills with `B_STATUS_BAR_COLOR` under the line, a pressed stick fills its cap, a moved stick shows a ring in that color off centre, and analog triggers are small caps over the shoulders with "L2 60%" beside them (not for the M30 and the Joy-Cons). Without a device it draws the still picture of a family (DualSense, Xbox Series, Switch Pro, M30); `B_GAME_CONTROLLER_FAMILY_UNKNOWN` and a controller without a mapping get the picture built from what it reports, where `SetLabels()` chooses the face labels. The view color is its background: a host on a filled box sets it |
| `SetTriggerMark(game_controller_trigger, position)` | Added 17 Nov 2026, at the end: a tick across the L2 or R2 cap where a trigger effect starts, `position` 0 (released) to 1 (pulled all the way); below 0 removes it. Drawn only on a picture with analog trigger caps. Settings sets it from "Starts at" |
| `static PictureBitmap(vendorID, productID, family, width, height, lineColor)` | Added 17 Nov 2026, at the end: the still drawing of a model, chosen as `SetDevice()` chooses it (vendor and product ID, else the family's own picture), as a new `B_RGBA32` bitmap of `width` by `height` pixels (at most 4096 each): transparent background, the line in `lineColor`, kept in shape and centred, bolder below 250 pixels wide, the printed labels only where they are 6 points or larger. Without a model and with `B_GAME_CONTROLLER_FAMILY_UNKNOWN` a plain outline of a controller body. The caller owns the bitmap; `NULL` for a size below one pixel or when it could not be made. Needs a `BApplication`. For a card or a list row: Settings draws the cards of its `BCardStrip` and the gray example without a controller with it |

The mapping: the driver gives the bus, the vendor and product ID, the version, the product name, the battery and the HID usage of every axis (`R5_JOYSTICK_GET_INFO` in `<joystick_driver.h>`, an R5 snippet: `B_JOYSTICK_DRIVER_BASE + 82`, `r5_joystick_info` with its own `size` so fields can be added at the end). usb_hid fills it from the device descriptor and the product string, bluetooth_hid from what bluetooth_server read in the SDP Device ID record (only a USB-IF vendor ID, `VendorIDSource` 2) and the device's name, i2c_hid from its HID descriptor. `BGameController` reads the Windows entries of `gamecontrollerdb.txt` (GUID `03000000vvvv0000pppp000000000000`, any bus and version): DirectInput numbers buttons by HID usage, as hid_shared does, and axes by usage (X, Y, Z, Rx, Ry, Rz, sliders), so R5 sorts the driver's axes by usage first. A trigger on a whole axis runs from 0 at one end to 32767 at the other, as in SDL. R5's own entries would go first, in `r5_gamecontrollerdb.txt` beside the database (MIT); none ship yet. Both files are read from `game_controllers` under `B_SYSTEM_NONPACKAGED_DATA_DIRECTORY`, then `B_SYSTEM_DATA_DIRECTORY`.

Since the boot of 17 Nov 2026 with the 8BitDo M30 (`2dc8:0651`, over Bluetooth: the d-pad did nothing and a button lit the wrong key), `Open()` takes the standard layout from, in this order: a saved setup, a chosen layout, the database; and it fits a database line to what the HID descriptor says:
- A Windows line for the controller's own bus first (GUID bytes 0 and 1: `03` USB, `05` Bluetooth), else the first line of any bus. A controller can report other buttons over Bluetooth than over a cable; the database has no Windows Bluetooth line for the M30, so its USB line stays a guess.
- Buttons by HID usage: DirectInput's button n is the n-th Button usage the report has, while hid_shared numbers a button by its usage (usage 1 is button 0) and leaves gaps. `r5_joystick_info` has a new field at the end, `button_usages[4]` (bit n: usage n + 1 exists), filled by hid_shared; with an older driver nothing is renumbered.
- The d-pad: the controller's hat switch when it has one; without one, the X and Y axes when no stick reads them (Bluetooth pads without sticks report it either way); a d-pad on buttons stays. Sources the controller does not have (a button usage, an axis or a hat beyond its count) are dropped.
- The fixed layouts (HID usage - 1 for buttons; sticks by usage: X and Y left, Z and Rz right, or Rx and Ry when there is no Z; triggers on Rx and Ry when the right stick leaves them free, else on buttons): Xbox and Nintendo in the W3C standard gamepad order (A 0, B 1, X 2, Y 3, shoulders 4 and 5, triggers 6 and 7, back 8, start 9, stick presses 10 and 11, guide 12; the Switch Pro Controller numbers the same places); PlayStation as the DualShock 4 and DualSense (square 0, cross 1, circle 2, triangle 3, then the same, touchpad 13); Sega Genesis as the database's Windows lines number the M30 (A 0, B 1, X 3, Y 4, C 6, Z 8, L 9, R 7, select 10, start 11, home 2), no sticks. A starting point for a controller the database gets wrong, not a check of a real one.
- The saved setup is used as it was set up: nothing is fitted or moved.

`ResetLabelStyles()` removes only the label choices since the same file holds layouts and setups (it used to remove the file); its arguments and its meaning are unchanged.

The watcher is one looper per team in this library. The last `StopWatching()` quits it, and a static destructor of the library quits one still running when the library is unloaded or the team exits: a looper whose code is unloaded crashes `BApplication::_WindowAt()` when the application quits (Settings unloads its add-ons, and this library with them, before `~BApplication` walks its loopers).

The family: no mapping is Unknown; a chosen layout gives its own family; a name with "M30", "Genesis", "Mega Drive" or "Saturn" is Sega Genesis; vendor `0x054C` is PlayStation, `0x057E` Nintendo; every other mapped controller is Xbox (the standard layout). The Sega picture (R5's M30 drawing) lights C and Z for the right and left shoulder of the standard layout, and L and R for the triggers, where the database puts the 8BitDo M30's extra buttons; not checked with the controller.

`gamecontroller_test` (regular image, `/bin`) is the test without hardware: the parser and the descriptor-first rules, the installed database, a virtual controller on bluetooth_hid read through `BGameController`, two synthetic pads with the M30's IDs (one with a hat, one with the d-pad on X and Y), a saved setup and a chosen layout, the plug and unplug messages, and the drawing. `gamecontroller_test --hold <seconds>` keeps that virtual controller for a look at the Settings page.

### Feel and motion (added 17 Nov 2026)

Option C, phase 1 (`docs/GAME-CONTROLLERS.md`): rumble, trigger effects and motion for the DualSense, the DualSense Edge and the DualShock 4 over USB and Bluetooth, and rumble on any controller whose report descriptor has HID PID force feedback (USB HID PID 1.0, usage page `0x0F`). The calls are added at the end of `BGameController`, after `HasSavedMapping()`, with two enums and a struct before the class; nothing that shipped changed. A call the open controller cannot do returns `B_NOT_SUPPORTED`; before `Open()` every call returns `B_NO_INIT`. None of it is tested with a real controller.

| Call | What it does |
|---|---|
| `CanRumble()`, `SetRumble(strong, weak, duration)`, `StopRumble()` | `strong` is the heavy, low-frequency motor (the left one), `weak` the light, fast one (the right), each 0 to 1. After `duration` (µs) the library stops it from a thread of its own; 0 keeps it until the next call; a negative one is `B_BAD_VALUE`. A PID controller gets one effect: a sine (Set Periodic Report) when it offers one, else a constant force, with the larger of the two values as the magnitude and a period of 60 ms (strong) or 20 ms (weak). `Close()` stops it |
| `HasTriggerEffects()`, `SetTriggerEffect(game_controller_trigger, game_controller_trigger_effect, start, strength)` | DualSense and Edge only. `B_CONTROLLER_TRIGGER_LEFT` (0) or `_RIGHT` (1); `B_TRIGGER_EFFECT_OFF` (0), `_RESISTANCE` (1), `_CLICK` (2), `_VIBRATION` (3); `start` is where on the pull it begins and `strength` how hard, each 0 to 1. The controller's simple modes (`0x05`, `0x01`, `0x02`, `0x06`); `Close()` sets both triggers free |
| `HasMotion()`, `SetMotionEnabled(bool)`, `IsMotionEnabled()`, `GetMotion(game_controller_motion*)` | `game_controller_motion` has `timestamp` (`system_time()` when the report came), `acceleration[3]` in g and `rotation[3]` in degrees per second (x pitch, y yaw, z roll), and `_reserved[4]`. `Update()` reads the newest report; `GetMotion()` is `B_NOT_ALLOWED` while motion is off and `B_ENTRY_NOT_FOUND` until the first sample. Uncalibrated: 8192 counts per g and 16 per degree per second, SDL's values without the controller's calibration report; the axes as SDL documents its sensors (x right, y up, z toward the player), not checked with a controller |

Per model, all built in user space (`GameControllerReports.cpp`, from SDL's `SDL_hidapi_ps4.c` and `SDL_hidapi_ps5.c` as a reference for the layouts, facts only, zlib):
- DualSense: output report `0x02` (48 bytes) on USB, `0x31` (78 bytes, with `0x00`, `0x10` and a CRC-32 of `0xA2` and bytes 0 to 73 in bytes 74 to 77) on Bluetooth. The motors and both trigger effects are sent every time, with the improved rumble of firmware 2.24 and later (the firmware report `0x20` is read on USB; over Bluetooth and on the Edge it is assumed). Motion from input report `0x01` on USB and `0x31` on Bluetooth.
- DualShock 4: output report `0x05` (32 bytes) on USB, `0x11` (78 bytes, `0xC4`, CRC) on Bluetooth, with only the rumble flag, so the light bar keeps its colour. Motion from `0x01` on USB and `0x11` on Bluetooth.
- Over Bluetooth both controllers send only their short report `0x01` until their first output report, then only their full report. `SetMotionEnabled(true)` sends one; a rumble or trigger effect does too. bluetooth_hid then builds the short report from every full one, so `BJoystick` programs keep their buttons and sticks (`R5HIDReports.h` in hid_shared).
- HID PID: Device Control (Device Reset, Enable Actuators) and Device Gain at the first rumble, then Create New Effect (feature) and the effect block index from PID Block Load (feature) when the controller manages its own effects, else block 1; Set Effect, Set Periodic or Set Constant Force and Effect Operation Start Solo per rumble; Effect Operation Stop to stop. Feature reports are only carried over USB; a Bluetooth PID controller that needs them answers the error.

The driver side, three additive calls in `<joystick_driver.h>` (an R5 snippet), answered by hid_shared for usb_hid and bluetooth_hid (i2c_hid and hyperv/hid answer `B_NOT_SUPPORTED`). Each takes a structure whose pointer and lengths come from the caller; hid_shared copies them with `user_memcpy()` after `IS_USER_ADDRESS()` on both ends:
- `R5_JOYSTICK_SEND_REPORT` (`B_JOYSTICK_DRIVER_BASE + 83`, `r5_joystick_report`): an output or feature report the report descriptor declares with that type and ID, at most as long as declared (padded with zeros to that length), report ID first when the device uses IDs. usb_hid sends an output report on the interrupt OUT pipe when there is one (one at a time, one second at most), else as `SET_REPORT`, and a feature report as `SET_REPORT`; bluetooth_hid hands an output report to bluetooth_server (its queue now holds up to 512 bytes per report), a feature report is `B_NOT_SUPPORTED`.
- `R5_JOYSTICK_GET_REPORT` (`+ 84`): `R5_JOYSTICK_REPORT_INPUT` gives the last input report with that ID as it came, its first 128 bytes, with `timestamp` (four IDs are kept; usb_hid only sees reports while the joystick is open); `R5_JOYSTICK_REPORT_FEATURE` reads a declared feature report with `GET_REPORT` (usb_hid only).
- `R5_JOYSTICK_GET_DESCRIPTOR` (`+ 85`, `r5_joystick_descriptor`): the report descriptor as the device gave it (at most 4096 bytes), or `B_BUFFER_OVERFLOW` with the full length when it did not fit.

### Feel and motion, phase 2 (added 17 Nov 2026)

The calls above now also work for the Nintendo Switch Pro Controller (`057E:2009`, USB and Bluetooth), the left and right Joy-Con (`057E:2006`, `057E:2007`, Bluetooth), the Xbox Wireless Controllers over Bluetooth Classic and Low Energy (`045E:02E0`, `02FD`, `0B05`, `0B0C`, `0B13`, `0B20`, `0B21`, `0B22`), and Xbox One and Series controllers over USB (any device whose first interface is class `0xFF`, subclass `0x47`, protocol `0xD0`: the Gaming Input Protocol, GIP). One pair of calls is added at the end of `BGameController`, after `GetMotion()`; nothing that shipped changed.

| Call | What it does |
|---|---|
| `HasTriggerRumble()`, `SetTriggerRumble(left, right, duration)` | The small motors in the triggers of Microsoft's own Xbox controllers (over Bluetooth and USB; not on other makers' GIP pads), each 0 to 1. After `duration` (µs) the library stops them; 0 keeps them until the next call; a negative one is `B_BAD_VALUE`. `StopRumble()` and `Close()` stop them with the main motors. Not the DualSense's adaptive triggers (`SetTriggerEffect()`) |

What each model gets:

| Model | Rumble | Motion | Trigger rumble | Battery (`BatteryLevel()`, the Bluetooth item in Deskbar) |
|---|---|---|---|---|
| Switch Pro Controller | HD rumble, output `0x10`: the high band (frequency code `0x74`) for `weak`, the low band (`0x3D`) for `strong`, both sides alike, resent every 50 ms while it runs (the controller stops a rumble it hears nothing of) | Yes: subcommand `0x40`, then the newest of the three samples in report `0x30`, in the axes of the PlayStation controllers; scaled with the factory calibration read from SPI flash `0x6020` (24 bytes), else the nominal 4096 counts per g and 14.2842 per degree per second | No | Bluetooth: from every full report or subcommand reply (0 to 8, in steps of 12.5 %) |
| Joy-Con (left, right) | The same HD rumble | No: the sensors are only in the full report mode, which changes a Joy-Con's buttons | No | No (no full reports) |
| Xbox over Bluetooth | Output `0x03`: the motors enabled (`0x0F`), left trigger, right trigger, strong, weak, each 0 to 100, 2.55 s and repeated (the library stops it) | No | Yes (Microsoft) | Report `0x04`: the low two bits, as 10, 40, 70 or 100 % |
| Xbox over USB (GIP) | The GIP rumble packet `09 00 seq 09 00` with the same bytes | No | Yes (Microsoft) | No |

The driver side (R5 snippets in hid_shared's `R5HIDReports.h`, usb_hid's `HIDDevice.cpp` and `QuirkyDevices.cpp`, and bluetooth_hid's `HIDDevice.cpp`):
- **Switch Pro Controller over USB.** Its own report descriptor does not describe the reports it sends, so usb_hid uses an R5 one: the simple report `0x3F` the controller has over Bluetooth (16 buttons, a hat, four 16-bit axes), and the vendor reports `0x21`, `0x30`, `0x81` in and `0x01`, `0x10`, `0x80` out, 63 bytes each. When the device is added usb_hid sends the handshake `80 02`, high speed `80 03`, the handshake again and "USB only" `80 04`, then the subcommands rumble on (`0x48`), the full report mode (`0x03 0x30`) and the first player light (`0x30 0x01`), each after the answer to the one before (at most 100 ms each). Each full report becomes a simple report for the joystick; `R5_JOYSTICK_GET_REPORT` still gives the full one.
- **Switch controllers over Bluetooth.** When bluetooth_server gives their IDs (`R5_BTHID_SET_INFO`), bluetooth_hid sends rumble on, (Pro Controller only) the full report mode, and the first player light, one subcommand after each reply (report `0x21`), each sent again after 40 reports without a reply, three times. For the Pro Controller it builds the simple report `0x3F` from each full one when the controller's descriptor has that report in the expected size.
- **GIP.** usb_hid takes the interface (a quirk entry like Haiku's Xbox 360 one) with an R5 report descriptor: input `0x20` with A B X Y LB RB, both triggers as buttons past a third, View Menu LS RS Guide Share, a hat, X Y Z Rz for the sticks (Y down) and Rx Ry for the triggers (0 to 1023), in the order of libr5game's fixed Xbox layout; output `0x09` (12 bytes after the command) for the rumble. When the device is added, and again when it announces itself, usb_hid sends power on, the guide light, "security passed" and the motor set-up; it acknowledges every packet that asks for it and turns the input packet `0x20` and the guide button packet `0x07` into the R5 report. The Series controller's Share button is read too; Elite paddles are not.
- **`r5_joystick_info`** gets `flags` at the end (a caller with a smaller `size` does not see it): `R5_JOYSTICK_FLAG_STANDARD_LAYOUT` (`0x1`, the driver gives the controller in the order of libr5game's fixed layout of its family, so `BGameController` uses that layout, not the database) and `R5_JOYSTICK_FLAG_GIP` (`0x2`, rumble is output `0x09`). usb_hid sets both for a GIP controller.
- **bluetooth_server** reads the PnP ID (`0x2A50`) of a Low Energy device's Device Information service and hands vendor, product and version to bluetooth_hid, so an Xbox controller with Low Energy firmware has its IDs (before this, no Low Energy controller had any).

Limits: the Joy-Cons over USB (only in the charging grip, `057E:200E`) and as a pair, the Switch 2 controllers, the user calibration of the Switch IMU (`0x8026`), the Switch stick calibration, the Xbox 360 controllers' rumble, Elite paddles, the GIP chatpad, headset and other accessories, and the Xbox controllers' battery over USB are not done.

`BGameControllerMotionView` (`<GameControllerMotionView.h>`): the controller's motion as a `BTiltLevel` ("Tilt") and three `BAxisBar`s ("Pitch", "Roll", "Yaw" over "Turn"), from the Appearance Kit. `SetMotion(const game_controller_motion&)` shows a sample: the level from the acceleration's x and z, the bars from the rotation, full at `TurnRange()` degrees per second (360 unless `SetTurnRange()` changed it). `Reset()` puts everything back in the middle. `SetEnabled(false)` draws the level, the bars and their labels gray, as a disabled control (the Game controllers page does this for its example without a controller); `IsEnabled()` reads it back. The program reads the controller; the view only shows. A private data pointer, four reserved virtual functions and `_reserved[4]`. The library now links `libr5ui.so`.

`gamecontroller_feel_test` (regular image, `/bin`) is the test without hardware: a virtual DualSense on bluetooth_hid with report IDs and the full report `0x31` in and out, the three driver calls (and what they refuse, kernel addresses included), the buttons and motion from full reports only, the exact rumble and trigger reports with their CRC in bluetooth_hid's output queue, a timed rumble that stops, `Close()` freeing the triggers, the two widgets drawing, `PictureBitmap()`, and `BCardStrip` (items, selection by `Select()` and the keys, the selection message, the archive, the drawing with cards and empty). `scripts/test-game-feel.sh` runs the host unit test of the report builders, the CRC, the motion parser, the short report and the PID reports; `scripts/fuzz-bt.sh hid` fuzzes the descriptor parser and the report code.

### The pieces a game needs (added 15 Dec 2026)

Namespace `BGameKit`, in the same library and the same header folder (`headers/os/device/`), for Doubles (`docs/design/DOUBLES.md`) and the next games (Haiku's Sudoku, issue #5602). What was checked first: Haiku has no high score list (Sudoku, BlackBox and the other games keep none), no pixel font (BFont draws outline fonts), no confetti or fireworks and no rumble patterns; WavePebble 3D's frame counter has a 3 x 5 font of its own, inside the program. So all four are new, here, because more than one game uses them. Each class has a private data pointer and `_reserved[4]`; `BHighScoreView` also four reserved virtual functions. Calls and enum values are only added at the end.

| Class or call | What it does |
|---|---|
| `BHighScoreList(settingsName, variant)`, `InitCheck()`, `Variant()`, `Load()`, `Save()` | The top 10 (`B_HIGH_SCORE_COUNT`) of one variant of a game ("4x4", "easy"), kept per person in the file `settingsName` of `B_USER_SETTINGS_DIRECTORY`: a flattened `BMessage` that may hold the game's own settings too; only the field `"high scores <variant>"` is read and written, the rest of the file is kept. `Save()` writes a new file beside it and renames it over the old one (`r5_replace_file()`). The constructor reads it |
| `CountEntries()`, `GetEntry(index, high_score_entry*)` | A row: `name` (UTF-8 as typed, at most `B_HIGH_SCORE_NAME_LENGTH` = 10 characters), `score`, `detail` (what the game shows beside the score: the highest tile, a time in seconds), `when` (`real_time_clock_usecs()`) and `_reserved[4]` |
| `PlaceFor(score)`, `Add(name, score, detail)`, `SetName(index, name)`, `MakeEmpty()` | The place a score would get (0 the top), or -1; a score of 0 never makes the list. `Add()` puts it in its place, drops the last row of a full list and returns the place; nothing is saved until `Save()` |
| `static GetDefaultName(name, size)`, `static IsNameCharacter(character)`, `static CleanName(name, clean, size)` | The name a new row starts with: the account's full name from `getpwuid()`, else the login name, cleaned and cut to 10 characters. Allowed: letters and digits of any script (`BUnicodeChar`), the space and `. - _`; the name is saved as typed, and the pixel font draws a character it does not have as `?` |
| `BHighScoreView(name)`, `SetList(list)`, `SetTitle(title)`, `SetDetail(high_score_detail, label)`, `SetTarget(BMessenger)` | The list as an arcade machine shows it, in the pixel font with a one-pixel shadow, straight on the window's glass (no card or box; it keeps the panel colour as its view colour, so it is erased before each draw, and draws with `B_ALPHA_COMPOSITE`; the program makes it glass with `set_view_glass()` after `Show()`). Light theme: title and names slate; dark theme: the title in the tab gold and the names light slate; column heads and the detail in R5 blue. `B_HIGH_SCORE_DETAIL_NONE` (0), `_NUMBER` (1), `_TIME` (2, seconds shown as `M:SS`, such as `4:07`, the format of the game's clock). The list is not owned |
| `SetOrder(high_score_order)`, `Order()` (list, added 15 Dec 2026) and `SetScoreFormat(high_score_detail, label)` (view, added 15 Dec 2026) | A list of times: `B_HIGH_SCORE_LOWER_FIRST` (1) puts the lowest score first and makes `PlaceFor()` and `Add()` follow it; the default is `B_HIGH_SCORE_HIGHER_FIRST` (0). The order is not saved in the file: set it before the list is shown or added to. `SetScoreFormat(B_HIGH_SCORE_DETAIL_TIME, "TIME")` shows the score column as a time with that head; `NULL` keeps "SCORE". First user: Sudoku's best times |
| `PlaceFor(score, detail)` and `B_HIGH_SCORE_FASTEST_FEWEST` (2) (list, added 16 Dec 2026) | A list of times with a second number beside them: the fastest time first, and of two equal times the one with the lower `detail` (fewer moves). `PlaceFor(score, detail)` gives the place of such a row; `Add()` places a row the same way, and `PlaceFor(score)` stays as it was (an equal time goes below). In the other orders the detail does not count. First users: Memory and Patience |
| `StartNameEntry(index, name)`, `IsEnteringName()`, `CancelNameEntry()`, `FinishNameEntry()` | The row `index` is gold on a soft gold band and blinks; typing adds to the name, Backspace erases, Enter saves what was typed and Escape saves `name`. `FinishNameEntry()` (added 15 Dec 2026 for Patience, at the end) ends the entry as Enter does, keeping what was typed: a window that closes calls it so a typed name is not lost. The view saves the list, then sends `B_HIGH_SCORE_NAME_ENTERED` (`'hsne'`, `"index"` and `"name"`) to the target |
| Keys and messages | Outside name entry: Escape or a click sends `B_HIGH_SCORE_CLOSE_REQUESTED` (`'hscl'`), Enter `B_HIGH_SCORE_NEW_GAME_REQUESTED` (`'hsng'`). The texts under the list are translated (catalog `x-vnd.R5OS-libr5game`) |
| `BPixelFont(pixelSize)`, `SetPixelSize()`, `PixelSize()`, `SetShadow(color, offset)`, `ShadowColor()`, `ShadowOffset()` | A 5 x 7 pixel font, R5's own: A to Z, 0 to 9 and `. , : x = + - _ / ' ( ) < > ? ! % # *` and the space; lowercase letters are drawn as capitals, except `x`, which stays small (for "4x4"). `B_PIXEL_GLYPH_WIDTH` 5, `_HEIGHT` 7, `_ADVANCE` 6. A whole pixel size keeps the squares sharp |
| `StringWidth(string)`, `Height()`, `static GetGlyph(character, rows[7])`, `static HasGlyph(character)` | Measures; a character the font does not have is drawn as `?` |
| `DrawString(view, string, where, color)`, `GetSquares(string, where, squares, maxCount)` | Draws with the shadow, top left at `where`, leaving the view's state as it was; or gives the squares (last pixel inclusive, without the shadow) for a program that draws them itself, as Doubles does with Vulkan |
| `BPartyEffect()`, `SetColors(colors, count)`, `SetGravity(pixelsPerSecond2)`, `SetSeed(seed)` | Fireworks and confetti as small squares. The default colours are the R5 wave (R5 blue, sky blue, seafoam, gold, the tab yellow, white); gravity 160 |
| `AddBurst(origin, count, delay, speed)`, `AddConfetti(area, count, delay, spread)`, `MakeEmpty()`, `Start(now)`, `IsRunning(now)`, `Duration()` | A burst flies out from `origin` and falls; confetti falls through `area`, turning. Delays count from `Start()` |
| `GetPieces(now, party_piece*, maxCount)`, `Draw(view, now)` | The pieces at `now` (`center`, `size`, `angle` in degrees, `color` with the alpha that shows), or drawn into a view. The program calls one of them every frame |
| `BRumblePlayer(BGameController*)`, `InitCheck()`, `Play(rumble_pattern, strength)`, `Play(steps, count)`, `Stop()`, `IsPlaying()` | Plays a pattern on a controller from a thread of its own, in place of one that plays: `B_RUMBLE_TICK` (1, the light motor, 40 ms, 0.25 to 0.6 by strength), `B_RUMBLE_BUMP` (2, the heavy motor 0.35, 60 ms), `B_RUMBLE_HIT` (3, both motors, 120 ms), `B_RUMBLE_WAVE` (4, both motors swell and fade over 0.8 s), `B_RUMBLE_DOUBLE_PULSE` (5, two slow low pulses). `B_NOT_SUPPORTED` when the controller cannot rumble. The controller is not owned: delete the player before closing the controller |
| `static GetPattern(pattern, strength, rumble_step*, maxCount)` | The steps of a pattern (`strong`, `weak`, `duration`), at most `B_RUMBLE_MAX_STEPS` (32), for a program that plays them itself or joins two patterns |

`scripts/apply-game.py` copies the five new sources and headers with the others.

Added 15 Dec 2026 for Patience (`docs/design/PATIENCE.md`, choice 4), at the end, in `<WaveEffect.h>`: the card wave. What was checked first: `BPartyEffect` throws squares of its own; it cannot move a program's own pieces (a card with its face), so the wave is a class of its own next to it. Like `BPartyEffect` it computes and the program draws.

| Class or call | What it does |
|---|---|
| `BWaveEffect()`, `SetArea(area)`, `SetTiming(interval, flight)` | The area the pieces fly over (normally the view), the time between two pieces that leave (default 55 ms) and the flight of one piece (default 1.5 s) |
| `AddPiece(center)`, `CountPieces()`, `MakeEmpty()`, `Start(now)`, `IsRunning(now)`, `Duration()` | The pieces leave in the order they are added, every other one to the other side; times count from `Start()` |
| `GetPiece(index, now, wave_piece*)` | Where a piece is at `now`: `center`, `angle` in degrees, `alpha` (it fades over the last 15 % of its flight) and `flying` (false while it still waits in its place). The path: eased in, across 90 % of the area's width, a sine of two and a half waves 18 % of its height high, sinking 55 % of its height, turning 200 degrees. `B_BAD_INDEX` for a piece that does not exist |

Private data pointer and `_reserved[4]`, like the other classes. `scripts/apply-game.py` copies `WaveEffect.cpp` and the header.

Added 16 Dec 2026 for Memory, at the end, in `<GameTime.h>`: the clock text of a game. What was checked first: Patience, Sudoku and `BHighScoreView` each had their own copy that turned seconds into "4:07"; they now use this one.

| Call | What it does |
|---|---|
| `void format_game_time(int64_t seconds, char* buffer, size_t size)` | Seconds as "4:07", or "1:02:07" from an hour on; a negative time is "0:00". The text is cut to fit `size` and always ends with a 0 byte; nothing is written when `size` is 0. The clock of Patience, Sudoku and Memory, and the time column of `BHighScoreView` (`B_HIGH_SCORE_DETAIL_TIME`), so a best time reads the same in the list and under the clock. The header needs only the C++ standard library, so a host test builds it as it is |

`scripts/apply-game.py` copies `GameTime.cpp` and the header.

## Power Kit

`libr5power.so`, header `<PowerRoster.h>` (`headers/os/app`), source `distro/power/lib`, MIT, in both images. The contract is `docs/POWER.md`; the R5Book page is `docs/r5book/power-kit.html`. Added 22 Nov 2026 (POWER.md step 2).

| Call | What it does |
|---|---|
| `BPowerRoster()` | Finds the batteries under `/dev/power` (ACPI `_BST`, `_BIX`/`_BIF`) |
| `CountBatteries()`, `GetBatteryInfo(index, power_battery_info*)` | The batteries, read again on every call: `state` (`B_POWER_BATTERY_DISCHARGING`, `_CHARGING`, `_CRITICAL`, `_NOT_CHARGING`), `percent`, `time_left` in seconds (to empty or to full), `health` (full charge in percent of the design capacity), `capacity`, `full_capacity`, `design_capacity`, `in_mah`, and since 30 Dec 2026 `rate` (how fast it empties or fills now, in mW, or in mA with `in_mah`; in a field that was reserved). -1 is "not reported" |
| `IsOnAC()` | The ACPI AC adapter (`/dev/power/acpi_ac/0`); without one, true unless a battery discharges |
| `Profile()`, `CanChangeProfile()` | `B_POWER_PROFILE_SAVER`, `_BALANCED`, `_PERFORMANCE`, from the kernel (`_kern_r5_get_power_info()`); false when the processor offers no speed control |
| `CanSleep(power_sleep_state*)` | Whether the computer sleeps by itself and Settings offers Sleep (the driver settings file `sleep` with `automatic true` and a sleep state that is on; `docs/POWER.md`, section 6), and the state the firmware offers: `B_POWER_SLEEP_S0IX`, `_S3`, `_NONE` |
| `GetSettings(BMessage*)`, `SetSettings(const BMessage&)` | The machine's power settings from the power service. Setting is an admin request (`r5_admin_send()`); the service checks the sender and writes `B_SYSTEM_SETTINGS_DIRECTORY/power` itself. `B_NO_INIT` without the service (Safe mode). The field names are in the private `<PowerProtocol.h>` |
| `static StartWatching(BMessenger)`, `static StopWatching(BMessenger)` | `kMsgPowerChanged` (`'r5pw'`) with int32 `"change"`: `B_POWER_BATTERY_CHANGED`, `B_POWER_AC_CHANGED` (bool `"on ac"`), `B_POWER_PROFILE_CHANGED` (int32 `"profile"`), `B_POWER_SETTINGS_CHANGED`, `B_POWER_HOLDS_CHANGED` (added 15 Dec 2026), `B_POWER_SLEEP_REFUSED` (added 25 Dec 2026; string `"reason"`, in English; to the programs of the person on screen, once somebody is there) and `B_POWER_SLEEP_OFF` (added 25 Dec 2026; once per person: the last wake failed). Deskbar shows the last two as notifications, so another program does not have to. Since 24 Dec 2026 `B_POWER_WILL_SLEEP` and `B_POWER_DID_WAKE` are sent (`docs/POWER.md`, section 6): a program is ready for the sleep when its `MessageReceived()` returns, or when it deletes a message it kept with `DetachCurrentMessage()`. All programs together get 5 seconds, and none can refuse. `B_POWER_DID_WAKE` follows every `B_POWER_WILL_SLEEP`, with int32 `"status"` (`B_OK` after a sleep) and, when the computer stayed awake, string `"reason"`. One looper per team reads the batteries and AC every two seconds (PowerStatus's former thread) and passes on what the service sends; the last `StopWatching()` quits it, and so does unloading the library |
| `BPowerKit::BPowerHold(flags, reason)`, `~BPowerHold()`, `InitCheck()`, `Flags()` | Added 15 Dec 2026, at the end of `<PowerRoster.h>`; the flags and the C calls are in `<PowerHold.h>`, which C code includes on its own (`docs/design/KEEP-SCREEN-ON.md`, issue #5531). A program keeps the screen on (`B_HOLD_DISPLAY_ON`: no screen saver, no display off) or the computer awake (`B_HOLD_SYSTEM_AWAKE`: no sleep because nobody uses it; since 25 Dec 2026 a display hold does that, too) for as long as the object lives, like a `BAutolock`. `reason` is one short line the person sees on the Power page (cut at 128 bytes, control characters become spaces). `InitCheck()`: `B_OK`, `B_NO_INIT` without the power service (Safe mode), `B_BAD_VALUE`, `B_BUSY` past 8 holds per team, 16 per account or 64 in all. The destructor is virtual and the class has reserved slots. Any program may hold: the request goes to the power service's admin port (`r5_admin_send()`), where the kernel names the team and the account. A display hold counts only for the account on screen (from Login's session file), so not on Sign in, the lock screen or while switching, and a hand lock still locks. A hold for the computer counts for every account and also there (since 25 Dec 2026). The service drops the holds of a team that quit, crashed or ran `exec()` on its next tick (at most 5 s); team numbers are not reused soon, so a new program never takes over a hold. When the power service restarts, every hold is gone and `InitCheck()` still says `B_OK`: the program does not take its hold again by itself (the service is restarted only after a crash). The service tells input_server which accounts hold (`IS_R5_SET_SCREEN_SAVER_HOLD`, only from the power service, with a serial so an older list never replaces a newer one; it is sent every tick while a hold exists, and input_server forgets a list older than 15 s), and the screen saver filter counts a hold of the person on screen as input. When a hold ends, the screen saver and display-off times start again from that moment. A hold does not turn a display that is already off on again, and does not stop a screen saver that already runs; only input does (owner, 15 Dec 2026). Users: MediaPlayer (while a video plays), Godot (`screen_set_keep_on()`, from the project setting `display/window/energy_saving/keep_screen_on`, on by default, #5542), SDL 3 (`SDL_DisableScreenSaver()`, loading the library at run time; like SDL on other systems it disables the screen saver while its video is open unless the program sets `SDL_HINT_VIDEO_ALLOW_SCREENSAVER` to 1, so a game also delays the automatic lock while it runs, also in the background), the command `powerhold` |
| `r5_power_hold(flags, reason, &token)`, `r5_power_release(token)` | Added 15 Dec 2026, at the end. The C calls under `BPowerHold`, for C code and ports. Only the team that took a hold releases it (`B_NOT_ALLOWED` otherwise). Since 23 Dec 2026 (issue #5596) neither call waits for the looper of the power service, and each waits at most 50 ms for an answer. Without an answer in that time the result is `B_OK` and the token is valid: the request is in the queue of the service, which handles requests in order, so the hold starts a moment later and a release always comes after its hold. Only then a limit (`B_BUSY`) goes unnoticed. Every error means that nothing is held |
| `GetHolds(BMessage*)` | Added 15 Dec 2026, at the end of `BPowerRoster`. The holds of the caller's own account (uid 0: every account), one BMessage `"hold"` each: string `"name"` (the program's file name), string `"reason"`, int32 `"flags"`, `"team"`, `"uid"`. The Power page shows them as "Kept on by:" and "Kept awake by:" |
| `Sleep(uint32 wakeAfter = 0, BString* reason = NULL)`, `AllowSleep()` | Added 24 Dec 2026, at the end of `BPowerRoster`. Admin requests, like `SetSettings()`. `Sleep()` puts the computer to sleep (S3) and returns before it sleeps: `B_OK` when it is under way, and `B_POWER_DID_WAKE` says how it ended. With any other result the computer stays awake and `reason` says why, in English. `wakeAfter` lets the clock wake it after that many seconds. Sleep is off unless the driver settings file `sleep` says `s3 true`, and `CanSleep()` stays false without the line `automatic true`: this is for testing. Since 25 Dec 2026 the person on screen may call `Sleep()` without `wakeAfter` when `CanSleep()` is true, without the administrator prompt; a refusal also comes as a notification. `AllowSleep()` turns sleep on again after a wake that failed. Users: Deskbar, the Power page, the command `r5sleep` |
| `WakeFailed()` | Added 25 Dec 2026, at the end of `BPowerRoster`. True from the start after a wake that failed until `AllowSleep()`. Needs no rights. Users: the Power page, Deskbar |
| `WakeSources()` | Added 25 Dec 2026, at the end of `BPowerRoster`. What this computer can let wake it and can leave out, as `power_wake_source` flags: `B_POWER_WAKE_LID`, `B_POWER_WAKE_KEYBOARD`, `B_POWER_WAKE_POINTER` (a mouse, a touchpad or a pointing stick). 0 when the firmware offers no sleep. Whether each one may is in the settings (`GetSettings()`). Needs no rights. User: the Power page |
| `r5_get_chassis_type(uint8* type)` | Added 15 Dec 2026, a quiet C call in its own C header `<R5Chassis.h>` (`headers/os/app`), which `<PowerRoster.h>` includes. What kind of computer this is, as the firmware's SMBIOS System Enclosure says (SMBIOS 3.x, 7.4.1): the type number, with names for the common ones in `enum chassis_type` (`B_CHASSIS_DESKTOP`, `_LAPTOP`, `_NOTEBOOK`, `_TABLET`, `_CONVERTIBLE`, `_DETACHABLE`, ...); a type without a name is passed on as the firmware gives it. `B_OK` also when the firmware reports Other (`B_CHASSIS_OTHER`, 0x01) or Unknown (`B_CHASSIS_UNKNOWN`, 0x02). `B_NOT_SUPPORTED` when the firmware has no System Enclosure, and on a processor without the smbios module (it is built for x86 only); `B_BAD_VALUE` for NULL. Needs no service and no rights, and works in Safe mode. Users: bluetooth_server, for the Class of Device it writes at every controller setup (desktop, server, laptop, handheld and tablet types get Computer with that minor class, as Linux with BlueZ does; any other chassis, a convertible included, stays Miscellaneous) |

The class has a private data pointer and `_reserved[8]`; new calls go at the end. PowerStatus links the library and reads through the private `BPrivate::BatteryReader` (`<PowerBattery.h>`, `headers/private/power`); its Deskbar item loads the library with it. The Power page in Settings and the power service link it too.

The kernel side is private: `_kern_r5_set_power_profile()` (uid 0 only; the power service) and `_kern_r5_get_power_info()` in `<syscalls.h>`, and `_kern_r5_get_chassis_type()` (at the end of the syscall table; it reads the smbios module's `chassis_type()` once), with `<r5_power_profile.h>`, and version 2 of the cpufreq module interface (`cpufreq_module_info_v2` in `<cpufreq.h>`, a name ending in `/v2`). The existing `cpufreq_module_info` did not change.

### Sensors and GPU activity: `<SensorRoster.h>`

Added 13 Dec 2026 (`docs/design/GPU-SENSORS.md`, #4716), in the same library, header `<SensorRoster.h>` (`headers/os/app`). Every call is at the end; nothing that shipped changed. Reading needs no service and no rights, and works in Safe mode. A program that reads the sensors never opens a GPU render node, so a reading costs no GPU address space and does not count against the open limit.

| Call | What it does |
|---|---|
| `r5_get_next_sensor_info(int32* cookie, r5_sensor_info*)` | One sensor per call, as `get_next_team_info()`: GPUs first (`/dev/sensors/gpu/<driver>/<n>`), then the processor (`amd_thermal`, `pch_thermal`), then ACPI zones and `/dev/sensor`. `B_BAD_VALUE` when there are no more. A sensor that does not answer is skipped, and so is a temperature below -40 °C or above 150 °C (an ACPI zone without a reading reports 429496729 °C). Each call lists the sensors again; a program that reads many uses the class |
| `r5_sensor_info` | `device`, `label` (fixed English: "GPU", "GPU hot spot", "GPU memory", "GPU clock", "GPU memory clock", "GPU load", "CPU", or the ACPI zone's name), `source` (`B_SENSOR_SOURCE_GPU`, `_CPU`, `_ZONE`), `kind` (`B_SENSOR_TEMPERATURE`, `_TEMPERATURE_HOT_SPOT`, `_TEMPERATURE_MEMORY` in milli-°C; `B_SENSOR_CLOCK`, `_MEMORY_CLOCK` in kHz; `B_SENSOR_LOAD` in per mille), `index` (which GPU, CPU or zone), `throttle` (GPU only: `B_SENSOR_THROTTLE_THERMAL`, `_POWER`, `_CURRENT`, `_OTHER`), `value`, `time` |
| `r5_get_gpu_activity(int32 gpu, r5_gpu_activity_info*)` | One GPU: `flags` (`B_GPU_ACCELERATED` when the GPU draws the desktop: it renders and passed its checks, or its driver's settings name `gpu_compositor true`, the rule app_server uses; since 14 Dec 2026, before only the passed checks), PCI `vendor` and `device`, the card's `name`, `node`, dedicated memory (`vram_total`, `vram_used`) and shared memory (`shared_total`, `shared_used`, the GART) in bytes, and up to `B_GPU_MAX_ENGINES` engines: `engine` (`B_GPU_ENGINE_3D`, `_COMPUTE`, `_COPY`, `_VIDEO_DECODE`, `_VIDEO_ENCODE`), `flags` (`B_GPU_ENGINE_MEASURED`: `busy_ns` is R5's own count of its jobs; `B_GPU_ENGINE_FIRMWARE`: `percent_x100` is the firmware's figure), `busy_ns` (rises only; load is its rise between two readings), `percent_x100` (-1 when there is none). Since 29 Dec 2026 `driver` at the end: the maker's driver that draws (`i915`, `amdgpu`), empty when it is R5's own |
| `r5_is_gpu_accelerated()` | `true` when a GPU renders the desktop. Since 30 Dec 2026 it asks app_server, which also knows when it went on with the processor during a session. In a program without a `BApplication` it is what the driver promises: `B_GPU_ACCELERATED` of GPU 0, or, for a driver without a sensor node, the same rule on its render node. A program that shows "hardware accelerated" calls this instead of reading the GPU capabilities itself |
| `r5_gpu_maker_name(uint32 vendor)` | "Intel" or "AMD" for the PCI vendor of a graphics card, `NULL` for any other (29 Dec 2026). With `driver` above, Settings › Display and Device Manager say "Intel driver (i915)" |
| `r5_get_next_gpu_client_info(int32 gpu, int32* cookie, r5_gpu_client_info*)` | One team that has the GPU open per call: `team`, `uid`, `files` (open render-node files), `busy_ns[engine - 1]` (the team's own jobs, rising), `vram_bytes` and `shared_bytes` (buffers the team made; a shared buffer counts for its maker) |
| `BSensorRoster()`, `InitCheck()` | Takes the list of sensors and GPUs once and keeps their nodes open, so a graph reads each value without searching again |
| `CountSensors()`, `GetSensorInfo(index, r5_sensor_info*)` | The sensors of that list, read again on every call |
| Order of the GPUs | Since 30 Dec 2026 that of `r5_gpu_node.h`: GPU 0 is the one that app_server and programs use. Before, it was the order of the names of the drivers, so with two cards the wrong one could be first |
| `CountGPUs()`, `GetGPUActivity(gpu, r5_gpu_activity_info*)`, `GetNextGPUClient(gpu, int32* cookie, r5_gpu_client_info*)` | The same as the C calls, on the kept nodes |
| `static StartWatching(BMessenger)`, `static StopWatching(BMessenger)` | `kMsgSensorChanged` (`'r5sn'`) with int32 `"change"`: `B_SENSOR_THROTTLE_CHANGED` (int32 `"index"`, the GPU, and uint32 `"throttle"`) or `B_SENSOR_LIST_CHANGED`. The power service reads once a second while someone watches. There is no message for a new temperature: a graph reads the value. `B_NO_INIT` without the service (Safe mode) |

The C calls take the struct's size (the macros pass `sizeof`), so a struct can grow at the end. The numbers of the kinds, engines and throttle flags are the kernel's (`r5_gpu.h`) and never change. The class has a private data pointer and `_reserved[8]`. Users: ActivityMonitor (one temperature line per sensor and the GPU lines), ProcessController (a GPU bar per team), Settings › Information (the GPU temperature in the graphics line).

The kernel side is private: three calls on the GPU interface (`R5_GPU_GET_SENSORS`, `R5_GPU_GET_ACTIVITY`, `R5_GPU_GET_CLIENTS`, `docs/GPU-ARCHITECTURE.md`), answered by the read-only sensor node `/dev/sensors/gpu/<driver>/<n>`. The processor and ACPI temperatures come from the text Haiku's thermal drivers return on `read()`.

## Graphics Kit

`libr5graphics.so`, header `<GraphicsKit.h>` (`headers/os/interface`), source `distro/graphics/lib`, MIT, in both images. Added 28 Dec 2026. The design, and the list of what a program may count on, are in `docs/design/GRAPHICS-KIT.md`; the R5Book page is `docs/r5book/graphics-kit.html`. Everything is in the namespace `BGraphicsKit`.

`BGPUDevice` is an object on the stack, like `BScreen`. All objects that exist at the same time stand for one `VkDevice`, except those that ask for a queue that it does not have.

| Call | What it does |
|---|---|
| `BGPUDevice()`, `InitCheck()` | `B_OK`, `B_GPU_DEVICE_LOST`, or why there is no Vulkan (`B_NOT_SUPPORTED` without `libvulkan.so` or a driver with Vulkan 1.3). A lost device stays lost for this object; a new object gets a new device |
| `BGPUDevice(gpu_queue_type)` | The same device when it has a queue for this. Otherwise another one that has it, also a GPU that does not render in windows (`gpu_present false`). `B_NOT_SUPPORTED` without one. Added 30 Dec 2026 |
| `IsForViews()` | Whether the views of this program render on this device, so that they can show an image of it as it is. Added 30 Dec 2026 |
| `Name()`, `IsSoftware()` | The device's name, and whether it is Lavapipe |
| `Instance()`, `PhysicalDevice()`, `Device()`, `GetProcAddress(name)` | Plain Vulkan. A program that uses `GetProcAddress()` does not link `libvulkan.so` |
| `Features()`, `HasExtension(name)`, `Extensions(int32*)`, `InstanceExtensions(int32*)` | What the kit turned on: every feature the driver has except `robustBufferAccess` and `bufferDeviceAddressCaptureReplay`, and a fixed list of extensions |
| `Queue(gpu_queue_type)` | `B_GPU_QUEUE_GRAPHICS`, `_COMPUTE`, `_COPY` or `_VIDEO_DECODE`; `NULL` when the device has none. `gpu_queue` only grows at the end, and a program does not make or copy one |
| `LockQueue(type)`, `UnlockQueue(type)`, `LockAllQueues()`, `UnlockAllQueues()` | Around every submit, present and wait on a queue. `false`, and nothing locked, for a type that is not there. One lock for each `VkQueue`; a thread may lock it again |
| `SetLost()` | The program saw `VK_ERROR_DEVICE_LOST` |

`BVulkanView` is a `BView` with a drawing thread. A program derives from it and writes `Render()`.

| Call | What it does |
|---|---|
| `BVulkanView(frame, name, resizingMode, flags, options)`, `BVulkanView(name, flags, options)` | Options: `B_VULKAN_SRGB`, `B_VULKAN_TRANSPARENT` |
| `InitCheck()` | `B_NO_INIT` until there is a device, then `B_OK` or why the view cannot draw |
| `RequestFrame()`, `RequestFrameAt(when)` | Ask for a frame, from any thread. Several requests give one frame |
| `SetPresentMode(mode)`, `PresentMode()` | FIFO unless asked. Before there is a device the mode is remembered; one that is not there becomes FIFO |
| `IsTransparent()` | Whether the window shows through |
| `DeviceConnected()`, `DeviceLost()`, `DeviceDisconnected()`, `SwapchainChanged(vulkan_swapchain)`, `Render(vulkan_frame)` | Hooks, in the drawing thread, without the window locked. They must not wait for the window. None runs after `DetachedFromWindow()`. A hook that returns `B_GPU_DEVICE_LOST` starts every view of the program again on a new device; any other error ends this view |
| `ErrorCallback(status_t)` | Hook, in the window's thread: the view cannot draw any more |
| `Device()` | Protected; the device, in the hooks of the drawing thread |
| `AddWait(semaphore, value, stages)`, `AddSignal(semaphore, value, stages)` | Protected, only in `Render()`: semaphores for this frame. `B_NOT_ALLOWED` elsewhere |

A class that overrides `AttachedToWindow()`, `DetachedFromWindow()`, `FrameResized()`, `MessageReceived()`, `Show()` or `Hide()` calls the version of `BVulkanView` as well. Both classes have a private data pointer and reserved room; `BVulkanView` has eight reserved virtual functions. User: VulkanTeapot.

`BVideoPicture` is one picture of a video. When the graphics card decoded it, it stays there. Copies of the object stand for the same picture, and the decoder gets the memory back with the last one.

| Call | What it does |
|---|---|
| `InitCheck()` | `B_OK` when there is a picture, else `B_NO_INIT` |
| `ReadFrom(track, header)` | The next picture of a `BMediaTrack`, as `ReadFrames()`; the two can be mixed. `B_NOT_SUPPORTED` when the decoder can only do `ReadFrames()` |
| `SetTo(bitmap)` | A copy of a `BBitmap`, for cover art or a video that is one already |
| `Unset()` | Lets the picture go |
| `Width()`, `Height()`, `Aspect()`, `IsOnGPU()` | Its size in pixels, its shape on the screen, and where it is |

`ReadFrom()` asks the decoder through `BMediaTrack::Perform()` with the selector `B_DECODER_READ_PICTURE` (`<DecoderPicture.h>`, private). A decoder of another add-on answers `B_NOT_SUPPORTED`. `libmedia` has no new symbol.

`BVideoView` is a `BVulkanView` that shows pictures. The graphics card makes the colors and the size, with the matrix and range that the FFmpeg add-on found (`VideoColors.h`). All calls work from any thread.

| Call | What it does |
|---|---|
| `BVideoView(frame, name, resizingMode, flags)`, `BVideoView(name, flags)` | The second one is for a layout |
| `SetPicture(picture)` | Shows it until the next one. An empty one makes the view black. After a lost device the program gives a new picture |
| `SetVideoFrame(rect)`, `VideoFrame()` | Where the video goes in the view. With `BRect()` it is as large as fits |
| `SetSmooth(bool)`, `IsSmooth()` | Whether pixels go over into each other at another size. On at the start |
| `SetOverlay(bitmap, where)` | A copy of a `B_RGBA32` or `B_RGB32` bitmap over the video, such as a subtitle; `NULL` takes it away |

User: MediaPlayer, off by default (`docs/FFMPEG.md`, "Showing it without a copy").

## Network settings add-ons

Added 24 Dec 2026 (#5911). `libr5networksettings.so` holds the classes of Haiku's `<NetworkSettingsAddOn.h>` (`BNetworkSettingsAddOn`, `BNetworkSettingsItem`, `BNetworkInterfaceListItem`, namespace `BNetworkKit`) and the views its add-ons share: `ServiceView`, `ServiceListItem`, `InterfaceAddressView` and `IPAddressControl`. The code is Haiku's (`src/preferences/network`, MIT); R5 adds no call. The Jamfile is in `distro/network/settings`. It links `libbe` and `libbnetapi.so`. Both images.

In Haiku these classes are in the Network program, and an add-on in `add-ons/Network Settings` finds them there, because that program loads it. In R5 the Discovery page of Settings loads it, and that page is an add-on too. The runtime loader does not look in an add-on, or in a library only that add-on brought in, for the symbols of the next add-on. So the add-on links the library itself:

```
Addon FTPService :
	FTPServiceAddOn.cpp
	: be bnetapi shared libr5networksettings.so [ TargetLibstdc++ ] localestub
	;
```

An add-on that was built for Haiku expects the classes in the program and does not name the library. The Discovery page opens the library with `RTLD_GLOBAL` before it loads the add-ons, so such an add-on finds them too.

`gNetworkWindow` (Haiku's private `NetworkWindow.h`) is in the library once. The program that shows the add-ons sets it to the view or window that wants to know about a changed item.

## Online accounts

Added 9 Dec 2026 (API approved by the owner that day; `docs/design/MAIL.md`, "Online Accounts Kit"). `libr5online.so`, header `<OnlineAccounts.h>` (installed in `headers/os/net`), namespace `BOnlineKit`, source `distro/online`, MIT. Both images. One sign-in per online account for Settings, `mail_daemon` and later the Cloud Kit. The R5Book page is `docs/r5book/online-kit.html`.

| Call | What it does |
|---|---|
| `BOnlineAccount` | One account: `ID()`, `Provider()` (`B_ONLINE_PROVIDER_MICROSOFT`, `_GOOGLE`, `_OTHER`), `Address()`, `DisplayName()`, `SignIn()` (`B_ONLINE_SIGN_IN_BROWSER` or `_PASSWORD`), `SignedInSince()`, `UsesService()` / `SetUsesService()` (`B_ONLINE_SERVICE_MAIL`), `Settings()` for the server settings of a password account. A `BArchivable`; `InitCheck()`. |
| `BOnlineAccountRoster::Default()` | The list: `CountAccounts()`, `GetAccountAt()`, `GetAccount(id)`, `AddAccount(account, password)` for a password account, `UpdateAccount()`, `RemoveAccount(id)` (removes the keys too, never the mail files), `StartWatching(BMessenger)` (the target gets `B_NODE_MONITOR`, `B_STAT_CHANGED`, when the list changes in any program). Every save replaces the list as a whole; one looper per team watches its folder and sends that message, and the last `StopWatching()` or unloading the library quits it. |
| `BSignInRequest(provider, accountID = NULL)` | The sign-in in the browser, in the shape of `BAlert`: `Go(BMessage* answer)` waits, `Go(BInvoker*)` returns at once. The caller owns the request in both cases; it never deletes itself. The destructor cancels a sign-in that is still going and waits for its thread, so no message comes after it, and `Cancel()` is safe at any time. `Go(BInvoker*)` takes the invoker in every case: when it fails (`InitCheck()`, `B_BUSY` while a sign-in is going), the invoker is deleted and no message comes. The answer has `"status"` and `"account id"`. With an account id it signs that account in again; when the address the user chose at the provider is not that account's (compared without case), the answer is `B_NOT_ALLOWED` and nothing is stored. Another address is a new account, a request without an account id. `InitCheck()` is `B_NOT_SUPPORTED` while R5's app is not registered with the provider. |
| `r5_online_get_access_token(accountID, service, BString* token)` | A token for the service that stays valid for at least a minute, refreshed first when needed. `B_NOT_ALLOWED` when the user has to sign in again. For the `imap`, `smtp` and `graph` add-ons, right before they sign in. |
| `r5_online_get_password(accountID, service, BString* password)` | Added 10 Dec 2026. The password of an account that signs in with one, for the service; `B_NOT_ALLOWED` when the account is not used for it, `B_NOT_SUPPORTED` for a browser account. The `IMAP`, `POP3` and `SMTP` add-ons call it when their settings name the account in the field `"online account"` (Settings › Online accounts makes such mail accounts), so the password is never in the mail account's file. The caller wipes the password. `BOnlineAccountRoster::SetPassword(id, password)` (also added 10 Dec 2026) stores a new one. |
| `BServerSignInRequest(provider, server, accountID = NULL)` | Added 29 Dec 2026. The sign-in at a server that the person chose, for `B_ONLINE_PROVIDER_MASTODON` and the service `B_ONLINE_SERVICE_SOCIAL`. The same `Go()`, `Cancel()`, answer and ownership as `BSignInRequest`. `SetApplication(name, website)` is what the server shows as the program. `ShowCode()` opens the server's page again for a browser that cannot come back to this computer; the page shows a code and `SetCode(code)` goes on with it. With an account id the account signs in again at its own server. Signing in to an account that is there already keeps that account, and its token of before ends at the server. The statuses are in the header. |
| `r5_online_server_name(text, BString* server)` | Added 29 Dec 2026. The name of a server out of `mastodon.example`, `https://mastodon.example/@name` or `@name@mastodon.example`. `B_BAD_VALUE` when it cannot be one. No server is asked. |
| `r5_online_get_server_token(accountID, service, BString* address, BString* token)` | Added 29 Dec 2026. The token of an account at such a server, with the one address (`https://mastodon.example`) it may go to. Never send it along with a redirect. |
| `r5_online_sign_out(accountID, bool* _revoked = NULL)` | Added 29 Dec 2026. `RemoveAccount()` for every kind of account, and for a server the person chose also the end of the token there. Waits for the network, 15 seconds at most. |

How it works: OAuth 2.0 authorization code (RFC 6749) with PKCE `S256` (RFC 7636) and an answer on `127.0.0.1` on a port the system picks (RFC 8252, 7.3). The provider's page opens in the user's browser (`BUrl::OpenWithPreferredApplication()`); the answer page says only "You can close this tab." The account address comes from the OpenID Connect ID token. The list is `~/config/settings/r5-online/accounts` (folder 0700, file 0600, no secrets), replaced as a whole on every save (`r5_admin_replace_file()`). The refresh token, the access token with its end time, and a password are `BPasswordKey`s in the key store, keyring `Online accounts`, identifier the account id, secondary identifier `refresh`, `access` or `password`. Secrets are wiped from memory after use (`BSecureBuffer::WipeMemory()`): the token fields of every provider answer on every return path, the keys read from the key store, and the form with a code or refresh token, which the HTTP request reads from a `BSecureBuffer` of the kit's own that is wiped after the request's thread ended.

A server the person chose (29 Dec 2026, `distro/online/ServerSignIn.cpp`): the kit registers the program at the server for every sign-in (`POST /api/v1/apps`), because the port on `127.0.0.1` is another one each time and not every server accepts another port than the one it was told. The scopes are `read write`. Mastodon's token does not end and has no refresh token. The server's name, the client id, the client secret and the token are one key in the key store (secondary identifier `server`), so the account list, which other programs can write, does not decide where a token goes. Always HTTPS; only a server on `127.0.0.1` or `localhost` is reached without, for tests. No redirect is followed, except that the registration, which holds no secret, may point once to the same path on another HTTPS server (accounts at `example.org`, the server at `social.example.org`). An answer is 64 KB at most, or 512 KB for the account and the server's own description, and 30 seconds. Ids, secrets and tokens are visible ASCII only. A name in the account's address other than the server's own is believed only when the server's name ends in it.

Test: `scripts/test-online.sh` runs the kit on Linux against a made-up server on `127.0.0.1` with good, broken and hostile answers (`scripts/net-host/README.md`). It uses the real `BHttpRequest` and `BJson`, but no TLS.

HTTP choice (the implementation round of `MAIL.md`): netservices (`BHttpRequest`, the static `libnetservices.a`), as HaikuDepot and WebPositive use it and as the media add-on `http_streamer` links it into a shared object; not netservices2, which no shipped Haiku program uses yet, and not libcurl, which R5 has no build feature for. SHA-256 for PKCE comes from OpenSSL's libcrypto, which `BSecureSocket` already loads.

Not yet: the client ids are empty until R5's app is registered with Microsoft and Google (the owner's step, `MAIL.md`, "Providers"). Google's desktop clients also need their (not secret) client secret in the table in `OnlineAccount.cpp`. The Settings page `settings_online` came on 10 Dec 2026; the add-ons' XOAUTH2 and OAUTHBEARER and the Graph add-on come next.

## Security Kit

`libr5security.so`, header `<R5Security.h>` (`headers/os/app`), namespace `BSecurityKit`, source `distro/security`, MIT, in both images. The R5Book chapter is `docs/r5book/security-kit.html`. Added 24 Nov 2026 (`generated/GUEST-SHARED-DESIGN.md`, Step 1).

Cryptographic primitives come from unmodified Monocypher 4.0.2 (`distro/security/monocypher/monocypher.c` and `monocypher.h`, `BSD-2-Clause OR CC0-1.0`, taken under `CC0-1.0`; version and SHA-256 recorded in `distro/security/monocypher/SOURCE.md`). R5 adds no cryptographic primitives of its own.

| Class | What it does |
|---|---|
| `BSecureBuffer` | Non-copyable byte buffer for secrets. `Allocate(size)`, `SetTo(data, size)`, `Wipe()`, `Clear()`, `Data()`, `Size()`, `IsEmpty()`, constant-time `Equals(other)`, and static `WipeMemory(data, size)`. Static `WipeMessageField(message, name)` (added 7 Dec 2026) wipes every value of one field of a `BMessage` in place, whatever its type, then removes the field: `RemoveName()` alone frees a password without wiping it. The installer, `sudo_server`, Login, `AccountAdmin`, `keystore_server` and libr5admin's request copies use it; each had its own `FindData()` and `WipeMemory()` before. Always wipes memory with Monocypher's `crypto_wipe()` before freeing or overwriting. Since 24 Nov 2026 each buffer has whole pages of its own, kept out of swap with `mlock()` (best effort: a buffer still works when that fails). Has `_reserved[4]` for ABI stability |
| `BRandom` | Cryptographically strong random bytes from `/dev/urandom` (`O_CLOEXEC`, handles `EINTR` and short reads; wipes output and fails on error without falling back to `rand()`). `Fill(void*, size_t)`, `Fill(BSecureBuffer&)`, `Fill(BSecureBuffer&, size_t)` |
| `BPasswordHash` | Argon2id password hashing and key derivation (`CRYPTO_ARGON2_ID`). Default parameters: `kDefaultMemoryKiB = 65536` (64 MiB), `kDefaultPasses = 3`, `kDefaultLanes = 1`. `DeriveKey()` (with optional secret key and associated data), `Hash()` (standard PHC `$argon2id$v=19$m=...,t=...,p=...$<salt>$<hash>`), `Verify()` (strict PHC parser + constant-time compare), `NeedsRehash()` |
| `BSealedData` | Authenticated encryption with 32-byte keys and random 24-byte nonces (XChaCha20-Poly1305, `crypto_aead_lock`/`unlock`). Wire format `R5SD`: 4-byte magic `"R5SD"`, version `1`, cipher `1`, 2 reserved zero bytes, 24-byte nonce, 16-byte MAC, ciphertext (`kOverhead = 48`). The 8-byte header is always authenticated alongside caller-supplied AAD. `Seal()`, `Open()`, `SealToFile()` (atomic temp file, mode `0600`, `fsync`, `rename`), `OpenFromFile()`. Any modification to header, nonce, MAC, AAD, or ciphertext is refused (`B_NOT_ALLOWED` / `B_BAD_DATA`) and `outPlaintext` is cleared |

Storage for application secrets stays Haiku's `BKeyStore` (`<KeyStore.h>`, `keystore_server`); the Security Kit is the cryptographic engine underneath it. Programs that link only `libbe` are unchanged.

| C call | What it does |
|---|---|
| `r5_security_crypt(key, setting, buffer, bufferSize)` | Added 24 Nov 2026 (accounts step 5). The `crypt()` back end for an Argon2id PHC setting. libroot's `crypt()` loads `/system/lib/libr5security.so` with `dlopen()` and calls it for a setting that starts with `$argon2id$`. It returns `buffer` holding `setting` when `key` matches, `"*"` when it does not, or `NULL` with `errno` `EINVAL` (setting not readable) or `ERANGE` (buffer too small). So `su`, `login` and `sshd`, which compare `crypt(key, stored)` with the stored hash, accept the hashes R5 writes. A program calls `BPasswordHash::Verify()` instead |

| `r5_security_ed25519_verify(publicKey, data, size, signature)` | Added 8 Dec 2026 (the update service), at the end. `B_OK` when `signature` (64 bytes) is an Ed25519 signature (RFC 8032) of the `size` bytes at `data` by `publicKey` (32 bytes); `B_NOT_ALLOWED` when it is not; `B_BAD_VALUE` for `NULL`. The update service checks the channel's list with it before it reads a byte of it. Monocypher's optional `monocypher-ed25519.c` (4.0.2, unchanged, CC0-1.0) does the work. What was checked first: no R5 or Haiku call checked a signed file; Monocypher's own `crypto_eddsa_*` is EdDSA with BLAKE2b, not Ed25519, so OpenSSL could not check what it signs |
| `r5_security_ed25519_key_pair(secretKey, publicKey)` | Added 8 Dec 2026, at the end. A new key pair from `BRandom`. The secret key is 64 bytes: the 32-byte seed followed by the public key, as OpenSSL's raw private key is the seed. The caller wipes it (`BSecureBuffer::WipeMemory()`) |
| `r5_security_ed25519_sign(secretKey, data, size, signature)` | Added 8 Dec 2026, at the end. Signs the `size` bytes at `data`; `signature` gets 64 bytes. The update service signs the logs of the test channel with this computer's own log key |

Unit tests (`distro/security/tests/security_test.cpp`) verify the RFC 9106 Section 5.3 Argon2id vector, the draft-irtf-cfrg-xchacha-03 Section A.3.1 AEAD vector, single-bit tampering across every byte of a sealed blob and sealed file, wrong key/AAD refusal, malformed PHC rejection, memory wiping, and (since 8 Dec 2026) the RFC 8032 Section 7.1 TEST 2 Ed25519 vector, a flipped bit in every byte of its signature, another message, another key and a round trip with a new key pair.

## GPU render node

Which GPU a program uses, for every vendor (13 Dec 2026). The rule and the calls are in `docs/GPU-ARCHITECTURE.md`, "Finding the render node": `radeon_hd` first, then the first other driver under `/dev/gpu` with a node 0. R5 code includes the header-only `<r5_gpu_node.h>` (`UsePrivateHeaders r5gpu`; MIT) and calls `r5_gpu_render_node()` or `r5_gpu_settings_driver()`; an application that loads the R5 DRM library calls `r5_drm_render_node()` (`r5_translate.h`, exported by `libdrm.so.2`). The settings file of the GPU switches is the returned driver's. Do not open `/dev/gpu/radeon_hd/0` by name or read `radeon_hd`'s settings for a GPU switch: that is AMD only. What was checked first: no R5 library had a call for it, and Haiku has no render node; each program had its own copy of the rule.

## Futex

`r5_futex_wait()` and `r5_futex_wake()` (header `<R5Futex.h>`, added 12 Dec 2026) wait on a memory word and wake the threads that wait on it. They are not in a library here: they are system calls, so their wrappers are in libroot next to `acquire_sem_etc()` and `_kern_mutex_lock()`, and every program, Mesa too, has them without linking anything. The calls follow `acquire_sem_etc()`: `status_t`, a `bigtime_t` timeout with `B_RELATIVE_TIMEOUT` or `B_ABSOLUTE_TIMEOUT`. What was checked first: Haiku's address waits (`_kern_mutex_*`) have mutex and semaphore semantics on the word, so they cannot wait for "still this value"; no R5 library had a wait. The contract, the error values and how it works are in `docs/KERNEL.md`, "Futex"; the R5Book has it under Haiku additions.
