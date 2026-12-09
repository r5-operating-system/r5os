<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Reuse Audit — All of `distro/` (December 2026)

Component-by-component reuse audit of R5 code under `distro/` against R5 libraries (`libr5ui.so`, `libr5icons.so`, `libr5admin.so`, `libr5security.so`, `libr5archive.so`, `libr5spell.so`, `libr5doc.so`, `libr5wifi.so`, `libr5bt.so`), other R5 code in `distro/`, and the Haiku kits/headers/apps in `/home/nickr/r5os/haiku`. All line numbers reflect `origin/main` (`6ad037b049`) as of 9 Dec 2026.

**Earlier reports consulted (not recounted as new findings):**
- `docs/reviews/REUSE-AUDIT-2026-W49.md` (`W49`)
- `docs/reviews/REUSE-AUDIT-WRITAN.md` (`WRITAN`)
- `docs/reviews/REUSE-PATTERNS-2026-12.md` (`PATTERNS`)

Several W49 and PATTERNS items have already been fixed on `origin/main` (including `r5_translator_write_bitmap()`, `r5_media_length_string()`, `r5_thumbnail_cache_directory()`, `r5_admin_active_session()`, `r5_admin_signed_in_sessions()`, `r5_admin_replace_file()`, `r5_admin_in_admin_group()`, `ConflictAlert` using `BStripeView` + `BIconView`, `InformationModule::format_bytes()`, `NotificationView` close cross, `ThemeCards` using `BChoiceCard`, `AccountAdmin` using `r5_admin_replace_file()` + `r5_admin_valid_login_name()`, `Note.cpp` using `r5ui_wrap_text()`, and `amd_cppc_acpi.cpp` using `ACPI_TABLE_PCCT`). Earlier findings that remain on `origin/main` are listed under each group as `already reported (report, id)`.

**Out of scope:** imported third-party code (`third_party`, Mesa upstream, Skia upstream, NTFS-3G, `libarchive`, Monocypher, Servo, SDL, vkQuake2, ESC/P-R, `pdfium`, `wpa_supplicant`, `libsmb2`, `libharu`, `pdfwriter`, dictionaries), unchanged Haiku copies, tests, and generated files.

## Summary

| Group | New actionable findings (`replace` / `partly` / `new shared call`) | `keep` | Directories checked | Not reached |
|---|---|---|---|---|
| **Group A — Desktop and programs** | **12** (8 `replace`, 1 `partly`, 3 `new shared call`) | 0 | 12 / 12 | 0 |
| **Group B — Services and libraries** | **6** (3 `replace`, 1 `partly`, 2 `new shared call`) | 2 | 20 / 20 | 0 |
| **Group C — Kernel, drawing and boot** | **5** (5 `replace`, 0 `partly`, 0 `new shared call`) | 1 | 7 / 7 | 0 |
| **Total** | **23** (16 `replace`, 2 `partly`, 5 `new shared call`) | **3** | **39 / 39** | **0** |

---

## Group A — Desktop and Programs

Directories audited (12 / 12): `distro/settings`, `distro/ui`, `distro/login`, `distro/desktop`, `distro/apps`, `distro/notifications`, `distro/display`, `distro/doc`, `distro/spelling`, `distro/mail`, `distro/translators`, `distro/icons`.

### New findings

| Component | R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|---|
| `distro/settings` | `distro/settings/DisplayModule.cpp:173-235` — defines `FilledBox` (`BBox` subclass) and `BoxTitle` (`BStringView` subclass) for filled settings boxes | `distro/settings/NetworkPage.h:31-45` — identical `FilledBox` and `BoxTitle` classes shared by Connections, Printers, and other Settings pages | **new shared call in `libr5ui.so`** — duplicated verbatim across two Settings files; share one `FilledBox`/`BoxTitle` (in `NetworkPage.h` or `libr5ui.so`) instead of maintaining two copies. |
| `distro/settings` | `distro/settings/DiscoveryModule.cpp:203-260` — `DiscoveryRenameWindow` implements a one-field Rename dialog with validation (`// Information's Rename window.`) | `distro/settings/RenameWindow.h:27-44` — `RenameWindow`, already extracted from `InformationModule.cpp` in #4737 for reuse by Information and Printers | **replace** — use `RenameWindow` directly with `name_ok` as the `rename_check` callback and delete `DiscoveryRenameWindow`. |
| `distro/settings` | `distro/settings/AccountDialogs.cpp:620-730` — `TypeChoice` hand-draws two side-by-side selectable rounded cards with bold title and summary | `distro/ui/ChoiceCard.h:44-90` (`BAppearanceKit::BChoiceCard`, added 7–9 Dec 2026) | **replace** — previously `partly` in `PATTERNS` (Pattern 4) when no choice card existed; `BChoiceCard` now provides this exact control in `libr5ui.so`. |
| `distro/settings` | `distro/settings/DiscoveryModule.cpp:157-196` — `read_discoverable()` hand-parses `r5-mdns` settings with `fopen`/`fgets`/`sscanf`, and `apply_discoverable()` overwrites non-atomically with `BFile(B_ERASE_FILE)` | Haiku `headers/os/drivers/driver_settings.h:26,37` (`load_driver_settings()`, `get_driver_boolean_parameter()`) and `distro/ui/R5UI.h:133` (`r5_replace_file()`) | **replace** — parse with `load_driver_settings()` and write atomically with `r5_replace_file()` (Settings add-ons already link `libr5ui.so`). |
| `distro/login` | `distro/login/LoginApp.cpp:1842-1863` — `gpu_selftest_requested()` opens `~/config/settings/kernel/drivers/radeon_hd` with `fopen()`/`fgets()` and checks `strncmp(line, "gpu_selftest true", 17)` | Haiku `headers/os/drivers/driver_settings.h:26,37` (`load_driver_settings("radeon_hd")`, `get_driver_boolean_parameter()`) | **replace** — use `load_driver_settings("radeon_hd")` so comments, whitespace, and system-vs-user precedence match the driver. |
| `distro/translators` | `distro/translators/docx/DOCXReader.cpp:3280-3312` and `distro/translators/odt/ODTReader.cpp:2655-2687` — both duplicate hand-rolled `utc_time()` (Gregorian days-since-epoch math) and `parse_time()` ISO-8601 date parsing | Haiku `headers/compatibility/bsd/time.h:21` (`timegm()`) and shared translator directory `distro/translators/r5document/` | **replace** — use `timegm()` instead of hand-rolled calendar math and share one `parse_iso_time()` helper in `distro/translators/r5document/`. |
| `distro/translators` | `distro/translators/docx/DOCXWriter.cpp:769-779` — `utf8_next()` hand-rolls a UTF-8 decoder (a 6th copy alongside the 5 in `WRITAN` §10) | Haiku `headers/os/locale/UnicodeChar.h:353-354` (`BUnicodeChar::FromUTF8()`) | **replace** — use `BUnicodeChar::FromUTF8()` instead of another bit-mask UTF-8 decoder. |
| `distro/settings` | `distro/settings/SettingsWindow.cpp:179-211` — `SearchGlass` hand-draws a magnifying glass using `StrokeEllipse()` and `StrokeLine()` | `distro/icons/R5Icons.h:144,177` (`R5_GLYPH_SEARCH`, `r5_glyph_draw()`) | **replace** — Settings already links `libr5icons.so`; draw `R5_GLYPH_SEARCH` instead of custom strokes. |
| `distro/apps` | `distro/apps/cpuinfo/CpuReport.cpp:36-46` — `format_cache_size()` hand-rolls `"%llu MB"`, `"%llu KB"`, `"%llu B"` byte formatting | Haiku `headers/private/shared/StringForSize.h:14` (`BPrivate::string_for_size()`) | **replace** — use `string_for_size()` for consistent, locale-aware size formatting across R5 apps. |
| `distro/settings`, `distro/apps` | `distro/settings/InformationModule.cpp:169-190` (`cpu_brand()`) and `distro/apps/cpuinfo/CpuReport.cpp:157-172` — both independently query CPUID `0x80000002..0x80000004` to build and trim the 48-byte CPU brand string | Haiku `headers/private/shared/cpu_type.h:49` (`get_cpu_type()`, which maps model IDs rather than raw CPUID brand); duplicated twice in R5 | **new shared call in `libr5admin.so`** — share one `r5_cpu_brand_string()` helper so Settings and CPUInfo do not maintain two CPUID brand readers. |
| `distro/settings`, `distro/apps` | `distro/settings/WallpaperModule.cpp:143-148` (`ImageFilter`) and `distro/apps/writan/FileFilters.cpp:124-141` (`ImageRefFilter`) — two separate `BRefFilter` subclasses allowing folders and `image/*` MIME types | No shared image `BRefFilter` in Haiku `headers/os/storage/FilePanel.h` or `distro/ui/R5UI.h` | **new shared call in `libr5ui.so`** — one shared image `BRefFilter` avoids repeating folder/symlink + `image/*` filtering in every app that opens pictures. |
| `distro/settings`, `distro/login` | `distro/settings/AccountsModule.cpp:310-356` (`AccountPicture`) and `distro/login/SignInLook.h:78-105` (`AvatarView`) — both wrap `r5_avatar_draw()` in a fixed-size `BView` | `distro/ui/R5UI.h:67` (`r5_avatar_draw()`) | **partly** — both already delegate drawing to `r5_avatar_draw()`, while `AccountPicture` also draws cropped user photos; consider one `BAvatarView` in `libr5ui.so` if a third caller needs it. |

### Already reported (still on `origin/main`)
- **W49:** `distro/desktop/src/kits/tracker/Thumbnails.cpp:362-397` (partly); `distro/notifications/NotificationView.cpp:854-874` (`_TimeText()`, partly); `distro/notifications/AppGroupView.cpp:571-579` (partly).
- **WRITAN:** `distro/doc/EquationMathML.cpp:58-83` & `EquationOMML.cpp:615-655` (§2); `distro/doc/EquationTree.cpp:992-1076` & Writan UTF-8 codecs (§3, §10); `distro/apps/writan/CharacterView.{h,cpp}` / `UnicodeBlocks.{h,cpp}` / `UnicodeBlockView.{h,cpp}` (§3); `distro/apps/writan/WritanWindow.cpp:213-283` (`write_preview()`, §4) and `:441-462` (`find_pdf_printer()`, §5); `distro/apps/writan/Preferences.cpp:47-53,336-347` (§6); `distro/apps/writan/FontFiles.cpp:96-160` (§6); `distro/apps/writan/SavePanel.cpp:142-301` (§7); `distro/spelling/SpellChecker.cpp:220-244` (§8) & `AffixDictionary.cpp:172-283` (§9); `distro/translators/r5document/ZipName.h:16-37` & `ZipRead.h:81-101` (§1).
- **PATTERNS:** Pattern 1 (`VirtualMemoryModule.cpp:58,743`, `DriverAdmin.cpp:30-31,135`, `LoginApp.cpp` paths, `SessionLog.h:31`, `TrayApp.cpp:25-26`, `DriverControl.cpp:22,42,62,115`, `BarApp.cpp:1132`, `DeskbarMenu.cpp:517`, `Desktop.cpp:196-206`, `R5Wallpaper.h:26`, `DriverSettings.cpp:28-29`); Pattern 3 (`BarApp.cpp:364`, `AomiSupport.cpp:173`, `DisplayScreens.cpp:340-355`, `PowerModule.cpp:128-138`, `InformationModule.cpp:461-467`, `LockWindow.cpp:322`, `LoginView.cpp:875`, `PropertiesWindow.cpp:89-99,443`, `CpuReport.cpp:73-76`, `NotificationView.cpp:568,949`, `AccountDialogs.cpp:498-535`, and the per-file `be_plain_font->Size() / 12.0f` or `/ 13.0f` scale helpers across `distro/ui/`, `distro/settings/`, `distro/login/`, `distro/notifications/`, and `distro/apps/`); Pattern 4 (`AccountsModule.cpp:171-275`, `AccountDialogs.cpp:437-610`, `InformationModule.cpp:541,726-770,1023-1105`, `NetworkPage.h:81-91`, `LoginView.cpp:71-125`, `CPUInfoWindow.cpp:139-160`, `ServoContentView.cpp:1485-1540`).

### Checked and clean in Group A
- **`distro/icons`**: `R5Icons.cpp`, `R5Thumbnails.cpp`, `PDFTranslator.cpp`, `VideoFrameTranslator.cpp`, and `Thumbnailer.cpp` now share `r5_translator_write_bitmap()`, `r5_media_length_string()`, and `r5_thumbnail_cache_directory()` cleanly.
- **`distro/display`**: `libr5display` (`r5_display.c`, `R5Display.h`) and AMD DC kernel compatibility shims (`distro/display/amd/`) are plain-C display-engine glue with no Haiku equivalent (and kernel/display-core layers cannot link userland kits).
- **`distro/mail`**: Only two small Haiku bugfix overlays (`POP3.cpp` closed-server flush guard, `mail_util.cpp` obsolete `UT` timezone); no duplication.
- **`distro/apps/midimonitor`, `terminal`, `text_search`, `webpositive`, `vulkanteapot`, `quickpreview`**: `MidiMonitor.cpp` uses `BMidiLocalConsumer`/`BMidiRoster` directly; `terminal`, `text_search`, and `webpositive` carry small surgical Haiku patches; `vulkanteapot` is the M4 Vulkan PoC; `quickpreview` now uses `r5_replace_file()`, `r5_media_length_string()`, `string_for_size()`, and `BDateTimeFormat`.
- **`distro/desktop` (Tracker, Deskbar, decorators, control looks)**: `ConflictAlert.cpp` now uses `BStripeView` and `BIconView`; `InstallerItems.cpp`, `ArchiveFolders.cpp`, and `RenameMany.cpp` properly reuse `LanguageKeymap.cpp`, `BArchiveRoster`, `string_for_size()`, and `BStringFormat`.
- **`distro/ui`**: `CardDrawing.cpp` already consolidates `r5ui_wrap_text()`, `r5ui_draw_tag()`, and `r5ui_stroke_dashed_round()` across `BCard`, `BActionCard`, `BChoiceCard`, and `BNote`.

---

## Group B — Services and Libraries

Directories audited (20 / 20): `distro/admin`, `distro/users`, `distro/user-paths`, `distro/sudo`, `distro/keystore`, `distro/security`, `distro/network`, `distro/wifi`, `distro/bluetooth`, `distro/zeroconf`, `distro/smb`, `distro/airplay`, `distro/print`, `distro/media`, `distro/power`, `distro/cpu`, `distro/package`, `distro/game`, `distro/debugger`, `distro/rest`.

### New findings

| Component | R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|---|
| `distro/network` | `distro/network/WiFiWindow.cpp:125-266` — `NetworkStatus` compiles its own 266-line `WiFiWindow` (`BListView` + `BButton` + passphrase dialog) for choosing and joining Wi-Fi networks | `distro/wifi/lib/R5WiFiView.h:30` (`WiFiView` in `libr5wifi.so`) and `distro/wifi/app/WiFiWindow.cpp:21` (the `WiFi` app) | **replace** — remove the duplicate `WiFiWindow` in `distro/network/` and embed `libr5wifi.so`'s `WiFiView` or launch `WiFi` / `r5_settings_open_page("wifi")`. |
| `distro/package`, `distro/rest` | `distro/package/src/servers/package/CommitTransactionHandler.cpp:1` (63,193 B) and `distro/rest/src/servers/package/CommitTransactionHandler.cpp:1` (63,090 B) — two diverging overlay copies of the same Haiku file (differing by 12 lines) | Haiku `src/servers/package/CommitTransactionHandler.cpp:1` (single target file in overlay) | **replace** — keep one canonical overlay copy and delete the duplicate so `apply-overlay.sh` order cannot silently drop changes. |
| `distro/zeroconf` | `distro/zeroconf/MdnsService.cpp:918-938` — `read_discoverable()` hand-parses `r5-mdns` settings with `fopen()`/`fgets()`/`sscanf()` (identical to `DiscoveryModule.cpp:157-176`) | Haiku `headers/os/drivers/driver_settings.h:26,37` (`load_driver_settings()`, `get_driver_boolean_parameter()`) | **replace** — parse with `load_driver_settings()` instead of maintaining two hand-rolled `r5-mdns` parsers. |
| `distro/rest` | `distro/rest/src/apps/installer/InstallViews.h:121-139`, `InstallViews.cpp:1005-1065` — `InstallLink` implements a clickable underlined/accent text link control | `distro/settings/NetworkPage.h:81-91` (`LinkControl`) and `distro/settings/InformationModule.cpp:1023-1105` (`FooterLine`) — 4th copy across R5 | **new shared call in `libr5ui.so`** — consolidate all four behind `BAppearanceKit::BLinkControl` (expanding `PATTERNS` Pattern 4). |
| `distro/rest` | `distro/rest/src/apps/installer/InstallViews.cpp:68,91` — per-file `be_plain_font->Size() / 12.0f` metric scaling helper | Same pattern as 27+ files in `PATTERNS` Pattern 3; no shared call in `distro/ui/R5UI.h` yet | **new shared call in `libr5ui.so`** — migrate to the shared UI scale helper (`r5_ui_scale()` / `r5_ui_px()`) once added. |
| `distro/users` | `distro/users/AccountAdmin.cpp:74-90,203,1321` — `group_has_member("admin", ...)` scans `gr_mem` via non-thread-safe `getgrnam()` | `distro/admin/R5Admin.h:233` (`r5_admin_in_admin_group()`, added 7 Dec 2026 using `getgrnam_r()`) | **partly** — use `r5_admin_in_admin_group()` for `"admin"` checks and switch `group_has_member()` (needed for `"wheel"`/`"users"`) to `getgrnam_r()`. |
| `distro/user-paths` | `distro/user-paths/storage/mime/database_support.cpp:176-205` — opens `/boot/system/settings/r5-desktop-session` with `O_NOFOLLOW` + `fstat` root-owner check | `distro/admin/R5Admin.h:209` (`r5_admin_active_session()`) | **keep** — compiled into `libbe`, which cannot link `libr5admin.so` (cyclic dependency); already hardened to match `r5_admin_active_session()`. |
| `distro/security` | `distro/security/PasswordHash.cpp:48-125` — `base64_encode_nopad()` / `base64_decode_nopad()` for Argon2id PHC strings | Haiku `headers/os/mail/mail_encoding.h:45-46` (`encode_base64()`, `decode_base64()`) | **keep** — `libmail.so` is an inappropriate dependency for `libr5security.so` and uses padded/wrapped MIME base64 rather than unpadded PHC base64. |

### Already reported (still on `origin/main`)
- **W49:** `distro/network/DHCPv6Client.cpp:140-149` (partly); `distro/sudo/SudoServer.cpp:427-470` (keep).
- **PATTERNS:** Pattern 1 (`BluetoothServer.cpp:1334,1337`, `NetServer.cpp:1442`, `ArchiveMounts.cpp:34`, `ServerApp.cpp:53,69`, `SudoProtocol.h:23-24`, `SudoServer.cpp:45,48,146,558`, `ActivateRepositoryConfigJob.cpp:97,170`, `RemoveRepositoryJob.cpp:78`, `R5Admin.cpp` settings paths, `AccountAdmin.cpp` system paths, `r5_pstate_log.cpp:25-27,80-81`, `CodyCamLog.h:36`); Pattern 2 (`media/src/add-ons/kernel/drivers/audio/usb/Device.cpp:595-600`, `UsbAudioFormat.h:46-92,176-214`, `usb_midi.cpp:629-633`); Pattern 3 (`BluetoothServer.cpp:1102`, `LEManager.cpp:1469`, `LocalDeviceImpl.cpp:185`, `AudioSettings.cpp:98-114`, `power_policy.cpp:339-353`, `NetServer.cpp:861-920`, `SealedData.cpp:301` — now replaceable with `r5_admin_replace_file()`; `WiFiConnectWindow.cpp:101-103`, `BluetoothView.cpp:71`, `GameControllerView.cpp:704,713`, `AppAccessRequestWindow.cpp:211-221`, `PrintJob.cpp:406-413`); Pattern 4 (`WiFiConnectWindow.cpp:48-115`).

### Checked and clean in Group B
- **`distro/admin`**: `R5Admin.cpp` / `R5Admin.h` is the canonical shared library now hosting `r5_admin_active_session()`, `r5_admin_signed_in_sessions()`, `r5_admin_replace_file()`, `r5_admin_in_admin_group()`, `r5_admin_valid_login_name()`, `r5_is_live_medium()`, and `r5_is_recovery_system()`.
- **`distro/sudo`**: `SudoServer.cpp`, `BootTry.cpp`, `EfiBootEntry.cpp` now reuse `r5_admin_in_admin_group()`, `r5_admin_valid_login_name()`, and `BSecurityKit::BRandom`/`BSecureBuffer`.
- **`distro/keystore`**: `KeyStoreCrypto.cpp` properly builds on `BSecurityKit` (`libr5security.so`) and `AppAccessRequestWindow.cpp` uses `r5_admin_new_input_filter()`.
- **`distro/smb`**: `AutoMounter.cpp` now delegates session lookups to `r5_admin_active_session()` and `r5_admin_signed_in_sessions()`; `smbfs` and `userlandfs` hooks are genuinely new filesystem glue.
- **`distro/airplay`**: `AirPlayCrypto.cpp` properly reuses OpenSSL (`<openssl/evp.h>`, `<openssl/rsa.h>`); AirPlay RTSP/RAOP server and sender have no Haiku equivalent.
- **`distro/print`**: `airprint/` (`AirPrintDriver`) cleanly subclasses Haiku's `GraphicsDriver` for PWG/Apple Raster output; no duplication with `IppTls.cpp`.
- **`distro/power`, `distro/cpu`, `distro/game`, `distro/bluetooth`, `distro/wifi`, `distro/media`, `distro/debugger`**: `distro/debugger` is a targeted 2-file Haiku fix; `distro/game` reuses `BTiltLevel` and `BAxisBar` from `libr5ui.so`; `distro/rest/src/apps/installer/` and `recovery/` properly reuse `string_for_size()`, `BPrivate::BCopyEngine`, `BChoiceCard`, `r5_is_live_medium()`, and `r5_is_recovery_system()`; `DebugServer.cpp` now calls `r5_admin_active_session()`.

---

## Group C — Kernel, Drawing and Boot

Directories audited (7 / 7): `distro/kernel`, `distro/boot`, `distro/app_server`, `distro/graphics`, `distro/vulkan`, `distro/mesa` (R5 glue only), `distro/skia` (R5 glue only).

### New findings

| Component | R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|---|
| `distro/app_server` | `distro/app_server/GPUCopy.cpp:149-170` — hand-parses `~/config/settings/kernel/drivers/radeon_hd` with `fopen()`/`fgets()`/`strncmp()` | Haiku `headers/os/drivers/driver_settings.h:26,37` (`load_driver_settings("radeon_hd")`, already used in `distro/app_server/skia/SkiaOffscreen.cpp:225`) | **replace** — use `load_driver_settings("radeon_hd")` like `SkiaOffscreen.cpp:225` so comments and system-vs-user precedence work consistently. |
| `distro/app_server` | `distro/app_server/R5OutputHWInterface.cpp:38-60` — `r5_settings_line()` hand-parses `~/config/settings/kernel/drivers/radeon_hd` with `fopen()`/`fgets()`/`strncmp()` | Haiku `headers/os/drivers/driver_settings.h:26,34,37` (`load_driver_settings()`, `get_driver_parameter()`, `get_driver_boolean_parameter()`) | **replace** — replace `r5_settings_line()` with `load_driver_settings("radeon_hd")`. |
| `distro/mesa` | `distro/mesa/wsi/wsi_common_haiku.cpp:291-325` — `r5_read_settings()` hand-parses `~/config/settings/kernel/drivers/radeon_hd` with `fopen()`/`fgets()`/`sscanf()` | Haiku `headers/os/drivers/driver_settings.h:26,37` (`load_driver_settings("radeon_hd")`, `get_driver_boolean_parameter()`) | **replace** — userspace WSI glue links `libroot` and can call `load_driver_settings("radeon_hd")` directly. |
| `distro/graphics` | `distro/graphics/src/bin/r5-gpu-selftest/r5-gpu-selftest.cpp:682-705` — `isolation_requested()` hand-parses `~/config/settings/kernel/drivers/radeon_hd` with `fopen()`/`fgets()`/`sscanf()` | Haiku `headers/os/drivers/driver_settings.h:26,37` (`load_driver_settings("radeon_hd")`, `get_driver_boolean_parameter()`) | **replace** — use `load_driver_settings("radeon_hd")` instead of a 6th hand-rolled parser for the same file. |
| `distro/mesa` | `distro/mesa/compat/include/sys/sysmacros.h:1-29` and `distro/mesa/haiku-extra/sys/sysmacros.h:1-22` — two identical copies of `major()`/`minor()`/`makedev()` inline helpers | Duplicated inside `distro/mesa/` | **replace** — keep one `sys/sysmacros.h` compat header and reference it from both Mesa build paths. |
| `distro/graphics` | `distro/graphics/headers/private/r5gpu/r5_sha256.h:28-140` — standalone FIPS 180-4 SHA-256 implementation for GPU firmware verification at boot | Haiku `headers/private/libroot/SHA256.h:17` (`class SHA256`, userland `libshared`/`libroot`) | **keep** — kernel driver code (`radeon_hd`) cannot link userland kits, and the Haiku kernel has no built-in SHA-256 module. |

### Already reported (still on `origin/main`)
- **W49:** `distro/app_server/skia/SkiaRasterBlend.cpp:1-748` (keep); `distro/kernel/src/system/kernel/arch/x86/r5_direct_map.cpp:51-125` (keep).
- **PATTERNS:** Pattern 1 (`libdrm-r5/r5_translate.c:83,85`, `r5-gl-test.cpp:76-77`, `DrawCompare.cpp:181,183`, plus kernel `keep` entries); Pattern 2 (`distro/kernel/src/system/kernel/cpu.cpp:436-449`, `rtsx_5228.h:100` / `rtsx_5228.cpp:52,61,99,103,107`, plus `radeon_hd.cpp:147` keep); Pattern 3 (`R5OutputHWInterface.cpp:761-784`, `SkiaGpu.cpp:609-616`, `libdrm-r5/r5_translate.c:83-96`, `r5-effects-test.cpp:557,575`).

### Checked and clean in Group C
- **`distro/kernel`**: `amd_vi.cpp` properly uses ACPICA `ACPI_TABLE_IVRS` and `ACPI_IVRS_*` structs (`actbl2.h:1120`); `amd_cppc_acpi.cpp` now uses `ACPI_TABLE_PCCT`; `r5_oom`, `r5_efi_vars`, `r5_shutdown`, `exfat`, `dma`, `gpio`, and `efi` modules are genuinely new kernel infrastructure (and kernel code cannot use userland kits).
- **`distro/boot`**: Four targeted Haiku boot-loader overlays (`arch_cpu.cpp`, `bios_ia32/cpu.cpp`, `smp.cpp`, `video_splash.cpp`); no duplication.
- **`distro/vulkan`**: Thin R5 window wrapper (`vkcube_r5.cpp`, 111 lines) and Vulkan ICD/surface headers (`vk_icd.h`, `vulkan_r5.h`); clean.
- **`distro/skia`**: Build/packaging scripts and one GCC 13 patch (`gcc13-to-array.patch`); R5's Skia backend lives in `distro/app_server/skia/` where `SkiaOffscreen.cpp:225` already uses `load_driver_settings("radeon_hd")`.
