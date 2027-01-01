# R5Book

The R5Book is the developer guide to what R5 Operating System adds to Haiku. Most of it describes the LibR5 libraries. There are also guides for writing Settings pages and apps, and a reference of the calls R5 added to Haiku's own kits. The pages follow the layout of the Be Book and the look of the R5 website.

Open `index.html` directly in a browser. The book is static HTML with one stylesheet (`r5book.css`) and plain JavaScript (`r5book.js`), so there is no build step and no framework. The only request that leaves the folder is for the web fonts.

## Pages

### Start here
| Page | Covers | Source of truth |
|---|---|---|
| `index.html` | What LibR5 is, kit map, linking table, rules | `docs/LIBR5.md`, `AGENTS.md` |

### Kits (alphabetical)
| Page | Covers | Source of truth |
|---|---|---|
| `admin-kit.html` | `libr5admin.so`: verified-sender admin requests (`r5_admin_send`), `BAdminRequest`, firmware boot entries, live medium and recovery, seat devices | `distro/admin/R5Admin.h`, `docs/LIBR5.md` |
| `archive-kit.html` | `libr5archive.so`: `BArchive`, `BArchiveEntry`, `BArchiveWriter`, `BArchiveRoster`, `r5_archive_mount()`, format add-ons | `distro/archive/R5Archive.h`, `docs/LIBR5.md` |
| `appearance-kit.html` | `libr5ui.so`: overview, linking, and redirect map for `#B*` anchors | `distro/ui/*.h`, `docs/LIBR5.md`, `docs/APPEARANCE-KIT.md` |
| `appearance-cards.html` | `libr5ui.so`: `BActionCard`, `BCard`, `BCardStrip`, `BCardStripItem` | `distro/ui/*.h`, `docs/APPEARANCE-KIT.md` |
| `appearance-controls.html` | `libr5ui.so`: `BAccentButton`, `BAxisBar`, `BIconView`, `BPasswordControl`, `BScreenArrangement`, `BTiltLevel` | `distro/ui/*.h`, `docs/APPEARANCE-KIT.md` |
| `appearance-lists.html` | `libr5ui.so`: `BSourceListView`, `BSourceListItem`, `BSummaryListView`, `BSummaryListItem`, `BSummaryTitleView`, `BChromeView`, `BChromeMenuBar`, `BToolSeparator`, `set_chrome_glass()` | `distro/ui/SourceListView.h`, `SummaryListView.h`, `ChromeView.h`, `docs/LIBR5.md` |
| `appearance-settings.html` | `libr5ui.so`: `BAdminLockBar`, `BPageHeader`, `BSidebar`, `BSidebarItem`, `BUserCard`, `BUserListItem` | `distro/ui/*.h`, `docs/APPEARANCE-KIT.md` |
| `appearance-effects.html` | `libr5ui.so`: `r5_screen_draw()`, `r5_avatar_draw()`, and `WindowEffects.h` | `distro/ui/R5UI.h`, `distro/ui/WindowEffects.h` |
| `bluetooth-kit.html` | `libr5bt.so`: `BluetoothView`, `BluetoothController`, `BluetoothState`, switch, `RemoteDevice`, HID, LE, audio | `distro/bluetooth/lib/R5Bluetooth.h`, `docs/LIBR5.md`, `docs/BLUETOOTH.md` |
| `document-kit.html` | `libr5doc.so`: the Document Kit | `distro/doc`, `docs/LIBR5.md` |
| `game-kit.html` | `libr5game.so`: `BGameController`, `BGameControllerView`, `PictureBitmap()`, rumble, triggers, motion; in `BGameKit` `BHighScoreList`, `BHighScoreView`, `BPixelFont`, `BPartyEffect`, `BWaveEffect`, `BRumblePlayer`, `format_game_time()` | `distro/game/lib/*.h`, `docs/LIBR5.md`, `docs/GAME-CONTROLLERS.md` |
| `graphics-kit.html` | `libr5graphics.so`: `BVulkanView`, `BGPUDevice`, the hooks, queues, what is always there, a lost device | `distro/graphics/lib/*.h`, `docs/LIBR5.md`, `docs/design/GRAPHICS-KIT.md` |
| `icons-kit.html` | `libr5icons.so`: predefined icons, icon bitmaps, icon buttons, line glyphs | `distro/icons/R5Icons.h`, `docs/ICONS.md` |
| `appearance-themes.html` | `libr5ui.so`: theming for developers, R5 Modern controls, dark mode, live switching, `Themes.h` | `distro/ui/Themes.h`, `docs/design/THEMING.md`, `docs/LOOK.md` |
| `making-themes.html` | `libr5ui.so`: making a theme, from a theme file to a control look and a decorator | `distro/ui/Themes.h`, `docs/design/THEMING.md`, `docs/LOOK.md` |
| `midi2-kit.html` | `libmidi2.so`: MIDI 2.0 UMP, Property Exchange, Profiles, discovery | `distro/media/headers/os/midi2`, `docs/MIDI2.md` |
| `online-kit.html` | `libr5online.so`: `BOnlineAccount`, `BOnlineAccountRoster`, `BSignInRequest`, `r5_online_get_password()`, `r5_online_get_access_token()`, what is in the key store | `distro/online/OnlineAccounts.h`, `docs/LIBR5.md` |
| `power-kit.html` | `libr5power.so`: `BPowerRoster`, the watch messages, brightness through `BScreen`, no battery, Safe mode | `distro/power/lib/PowerRoster.h`, `docs/LIBR5.md`, `docs/POWER.md` |
| `security-kit.html` | `libr5security.so`: `BSecureBuffer`, `BRandom`, `BPasswordHash`, `BSealedData`, Ed25519 signatures | `distro/security/R5Security.h`, `docs/LIBR5.md` |
| `spelling-kit.html` | `libr5spell.so`: the Spelling Kit | `distro/spelling`, `docs/LIBR5.md` |
| `storage-kit.html` | `libr5storage.so`: `r5_find_documents_directory()`, `BSystemCheck`, `r5_is_windows_volume()`, `r5_get_esp_system_folders()`, `r5_is_external_disk()` | `distro/storage/R5Storage.h`, `docs/LIBR5.md` |
| `update-kit.html` | `libr5update.so`: the update service's status, check now, the boot counter | `distro/update/lib/R5Update.h`, `docs/LIBR5.md` |
| `wifi-kit.html` | `libr5wifi.so`: `WiFiView`, `WiFiController`, `WiFiState`, glyphs, `BNetworkRoster`, link details | `distro/wifi/lib/*.h`, `docs/LIBR5.md` |

### Drivers
| Page | Covers | Source of truth |
|---|---|---|
| `user-buffers.html` | Pointers from programs in `read()`, `write()`, `ioctl()` and generic syscalls: `is_user_address_range()`, `user_memcpy()`, what the kernel checks, copies and locks | `haiku/headers/private/kernel/kernel.h`, `docs/KERNEL.md` |
| `dma-for-drivers.html` | `generic/dma/v1`: `dma_module_info`, `map_buffer()`, `map_physical()`, DMAResource and bus_dma, the `iommu` setting | `distro/kernel/headers/os/drivers/DMA.h`, `docs/KERNEL.md` |

### Guides (reading order)
| Page | Covers | Source of truth |
|---|---|---|
| `settings-modules.html` | Settings add-ons: `SettingsModule`, `SettingsContext`, entry points; `r5_settings_open_page()` | `distro/settings/SettingsModule.h`, `distro/settings/ModuleAPI.md`, `distro/ui/R5UI.h` |
| `accounts.html` | Accounts, sessions, lock and log out; Sign in example with screenshots in `img/` | `docs/MULTIUSER.md`, `distro/login` |
| `porting-multi-user.html` | Porting a Haiku or BeOS program to multi-user R5: home layout, rights, private settings, per-account file types, add-ons, root services, what breaks, checklist | `docs/MULTIUSER.md`, `docs/LIBR5.md`, `distro/admin`, `distro/rest/src/system/libroot/os/find_directory.cpp` |
| `security.html` | Security architecture: the seven layers, admin requests, `sudo`, desktops, limits (inline SVG diagrams) | `docs/MULTIUSER.md`, `docs/LIBR5.md`, `distro/admin`, `distro/sudo`, `distro/users` |
| `vulkan.html` | Vulkan in a `BView`: `VK_RFIVE_view_surface` | `distro/vulkan/include/vulkan/vulkan_r5.h`, `docs/VULKAN-WSI.md` |
| `web-content-view.html` | `BWebContentView`: the page view between Aomi's window and its web engine | `distro/apps/aomi/WebContentView.h` |
| `servo-view.html` | `BServoView`: a Servo web page in any program's view | `BServoView.h` and `r5_servo_abi.h` in the `r5servo` package |
| `translations.html` | `B_TRANSLATE`, `DoCatalogs`, the catalog files and Weblate | `docs/TRANSLATIONS.md`, `scripts/catalogs.py` |
| `guidelines.html` | How an R5 window is put together | `docs/STYLE.md`, `docs/SETTINGS.md`, `AGENTS.md` |

### Reference
| Page | Covers | Source of truth |
|---|---|---|
| `haiku-additions.html` | Public calls R5 added to Haiku classes and modules, plus decorator hooks, the EFI module for drivers and the port rights | `SPDX-Snippet` parts of public headers in `distro/`; `distro/kernel/headers/os/drivers/EFI.h` |
| `debug-flags.html` | Every debug, trace, test and tuning switch R5 reads from settings files and environment variables, with defaults | `get_driver_*` and line reads under `distro/` (radeon_hd, kernel, efi, cs35l41, mt7922wifi, h2generic, usb_audio, WiFi_debug) |
| `class-index.html` | Alphabetical index of every class, function, struct, and enum in R5Book | Generated from `R5_SEARCH_INDEX` in `r5book.js` |

## Pictures

`img/` holds the screenshots taken on R5: Sign in and the lock screen, the Wi-Fi and Bluetooth pages, and the administrator prompt. Each one carries the label "Screenshot". Every other picture draws the controls as an HTML mockup in the R5 system colors at the 12 point system font, and carries the label "Mockup". Where a Haiku HVIF icon cannot be drawn in HTML, the label is "Stand-ins". The glyph pictures use the same geometry as `glyph_paint()` in `R5Icons.cpp`.

## How to add or update an entry

A change that adds or changes a public call in `libr5admin.so`, `libr5ui.so`, `libr5bt.so`, `libr5game.so`, `libr5graphics.so`, `libr5icons.so`, `libr5online.so`, `libr5power.so`, `libr5security.so`, `libr5storage.so`, `libr5update.so`, `libmidi2.so`, `libr5wifi.so`, `vulkan_r5.h`, `SettingsModule.h`, or a public Haiku header in `distro/` updates the matching R5Book page in the same change.

### 1. Choose where it goes
- For an existing kit or guide, add the entry to its page: alphabetically on a kit page, in reading order in a guide. An Appearance Kit (`libr5ui.so`) entry goes in the subpage it belongs to, such as `appearance-cards.html` or `appearance-themes.html`.
- A new kit gets its own `<kit-name>.html`. Add it alphabetically under Kits in `r5book.js` and `index.html`, and add its library to the table under `#linking` in `index.html`.
- A new guide gets its own `<guide-name>.html`, added in reading order under Guides in `r5book.js` and `index.html`.

### 2. Follow the entry checklist
Every page and entry has these parts:
- A new HTML file starts with the MIT SPDX header (`SPDX-FileCopyrightText: 2026 R5OS Contributors`, `SPDX-License-Identifier: MIT`). Write your own prose; never copy text from the Be Book or the Haiku Book.
- A breadcrumb sits above `.page-hero` (`R5Book › Kits/Guides/Reference › Page`).
- The "What is in this page" list (`<nav class="on-this-page">`) at the top gets a link to the new entry's `#anchor` and a one-line summary.
- Each entry is a `<section class="entry" id="...">` that starts with `<div class="entry-header"><h2>...</h2><span class="kind">class|function|struct</span></div>`. Existing `id=` anchors never change, so links from elsewhere keep working.
- A facts table (`<table class="facts">`) gives `Declared in`, `Library`, `Derived from` for a class, and `First user`.
- The text says what a class or call is for before it explains how it works, in plain words and short paragraphs.
- When a class is easy to confuse with another control, a `.use-grid` says what to use it for and what not.
- A visual control gets a picture (`<figure class="stage">`), labeled `Screenshot` or `Mockup`.
- Member functions use `.member` with a `.sig` and a short description, followed by a short code example (`<pre class="code">`).
- A `.see-also` block links to related classes, guides or headers.
- The book holds no test reports. It says what a call does, and a "Limits" note says what it does not do. How and where something was tried goes in `CHANGELOG.md` and on GitHub.

### 3. Update navigation and search
- Add the new `#anchor` to `groups` in `r5book.js`, so it shows in the left sidebar.
- Add the class, function or struct to `window.R5_SEARCH_INDEX` in `r5book.js`. The search box in the top bar and `class-index.html` both read that array.
- A new HTML file also gets a row in the Pages table of this `README.md`.

### 4. Verify before committing
- Open `docs/r5book/index.html` from the file system (`file://`) in a browser.
- Look at the page in light and dark mode, in a wide window and in a narrow one (900 px or less).
- Make sure every internal `href` and `#anchor` points at an existing file and `id=`, and that a docs-only change touched no header or code.
