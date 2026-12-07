<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Reuse Audit — Pull Requests Merged 30 Nov to 7 Dec 2026 (W49)

Audit of pull requests merged to `origin/main` between 30 Nov and 7 Dec 2026 against existing R5 libraries (`libr5ui.so`, `libr5icons.so`, `libr5admin.so`, `libr5security.so`, `distro/users/`), existing R5 code, and the Haiku kits/apps in `/home/nickr/r5os/haiku`. All line numbers reflect `origin/main` as of 7 Dec 2026.

Out of scope (per brief): Writan (Quill) and the Document Kit (including the Writan `SavePanel` portion of #4978), imported third-party code (including #4985 libarchive packaging and PDFium build scripts in #4967), and docs-only PRs.

## Summary

- **Group A (desktop and programs):** 14 findings (5 `replace`, 3 `new shared call`, 5 `partly`, 1 `keep`)
- **Group B (system services):** 5 findings (1 `replace`, 2 `new shared call`, 1 `partly`, 1 `keep`)
- **Group C (kernel, app_server and drawing):** 3 findings (1 `new shared call`, 1 `keep`, 1 `keep`)
- **Total:** 22 findings across 41 audited PRs (excluding out-of-scope Writan/third-party portions)

---

## Group A — Desktop and Programs

PRs audited: #4717, #4723, #4735, #4737, #4738, #4777, #4784, #4798, #4916, #4915, #4921, #4934, #4967, #4971, #4983, #4986, #4989, #4978 (default button), #4985 (third-party libarchive packaging, out of scope).

| PR | R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|---|
| #4915, #4967 | `distro/icons/videoframe/VideoFrameTranslator.cpp:76-97`, `distro/translators/r5document/EmbeddedPicture.h:89-105`, `distro/icons/pdf/PDFTranslator.cpp:340-361` — three byte-for-byte copies of a `BBitmapStream` 16 KiB copy loop (`write_bitmap()`) writing a `BBitmap` to a translator `BPositionIO*` | No helper in Haiku `src/add-ons/translators/shared/`; duplicated three times inside R5 translators | **new shared call in `libr5icons.so`** — add one `r5_translator_write_bitmap(BBitmap*, BPositionIO*)` (or shared header) instead of copy-pasting the 22-line loop into every thumbnail translator. |
| #4915 | `distro/desktop/src/kits/tracker/ConflictAlert.cpp:48-93` — `ConflictStripeView` hand-rolls `BAlert`'s left shaded stripe and `dialog-warning` icon | Haiku `headers/private/shared/StripeView.h:22` (`BPrivate::BStripeView`, `src/kits/shared/StripeView.cpp`) | **replace** — `BPrivate::BStripeView` already draws the exact `BAlert` icon stripe with font-scaled metrics. |
| #4915 | `distro/desktop/src/kits/tracker/ConflictAlert.cpp:97-129` — `ConflictPictureView` wraps a `BBitmap*`, fixes its explicit size, and draws it at `(0, 0)` with `B_OP_ALPHA` / `B_ALPHA_OVERLAY` | `distro/ui/R5IconView.h:39` (`BAppearanceKit::BIconView`, `libr5ui.so`) | **replace** — `BIconView` already exists in `libr5ui.so` for showing one 1:1 bitmap at its own pixel size. |
| #4723, #4737 | `distro/settings/InformationModule.cpp:156-168` — `format_bytes()` hand-rolls `"%.0f GB"` / `"%.1f GB"` / `"%.0f MB"` byte formatting (file touched in #4723 and #4737; helper predates W49 but remains on `main`) | Haiku `headers/private/shared/StringForSize.h:14` (`BPrivate::string_for_size()`) | **replace** — use `string_for_size()` so sizes follow Haiku's locale-aware formatting like Tracker (`ConflictAlert.cpp:147`) and QuickPreview (`PreviewWindow.cpp:937`). |
| #4723, #4737 | `distro/settings/InformationModule.cpp:437-477` — `running_value()` hand-rolls days/hours/minutes uptime strings with manual plural substitution (file touched in #4723 and #4737) | Haiku `headers/os/locale/DurationFormat.h:25` (`BDurationFormat`) | **replace** — `BDurationFormat` formats `bigtime_t` durations with ICU locale rules instead of hand-assembled `%days%, %hours%` strings. |
| #4717 | `distro/notifications/NotificationView.cpp:1073-1076` and `distro/notifications/AppGroupView.cpp:186-187,604-605` — hand-drawn `×` close cross via two `StrokeLine()` calls | `distro/icons/R5Icons.h:116,166` (`r5_glyph_draw(this, R5_GLYPH_CROSS, ...)`) | **replace** — `libr5icons.so` (which `notification_server` already links) provides `R5_GLYPH_CROSS` for one-colour close/stop crosses. |
| #4915, #4921 | `distro/icons/thumbnailer/Thumbnailer.cpp:130-143` (`format_length()`) and `distro/apps/quickpreview/PreviewWindow.cpp:108-119` (`length_string()`) — two copies of `H:MM:SS` / `M:SS` media duration formatting from `bigtime_t` (with slightly different rounding) | No `M:SS` media-clock formatter in Haiku `headers/os/locale/DurationFormat.h:25` (which produces prose like `"2 minutes, 14 seconds"`); duplicated twice in R5 | **new shared call in `libr5ui.so`** — consolidate into one shared media-duration helper so video thumbnails and QuickPreview agree on rounding and formatting. |
| #4915 | `distro/icons/R5Thumbnails.cpp:80-92` (`cache_directory()`, mode `0755`) and `distro/icons/thumbnailer/Thumbnailer.cpp:118-127` (`state_file()`, mode `0700`) — both independently resolve `B_USER_CACHE_DIRECTORY` + `"thumbnails"` and create it with different permissions | `distro/icons/R5Thumbnails.cpp:81` already owns the thumbnail cache directory layout | **new shared call in `libr5icons.so`** — expose or share one cache-directory resolver so `libr5icons` and `Thumbnailer` cannot drift in path or mode (`0755` vs `0700`). |
| #4971 | `distro/archive/R5Archive.cpp:1110-1135` (`BArchiveRoster::SetSettings()`) — hand-rolls atomic `.new` file write, `Sync()`, `rename()`, `unlink()` | `distro/ui/R5UI.h:131` / `distro/ui/R5UI.cpp:374` (`r5_replace_file()`, added in #4738) | **partly** — `libr5archive.so` intentionally does not link `libr5ui.so` (`distro/archive/Jamfile:13`), which exposes a layering gap: `r5_replace_file()` lives in a UI library even though non-UI kits need it. |
| #4798 | `distro/users/AccountAdmin.cpp:3447-3479` (`kMsgAdminWriteMachineFile`) — hand-rolls `.tmp` `open(O_NOFOLLOW)`, write loop, `fsync()`, `fchown()`, `fchmod()`, `rename()` | `distro/admin/R5Admin.h:107-114` (`r5_admin_open_nofollow()`, `r5_admin_set_owner()`) and `distro/ui/R5UI.h:131` (`r5_replace_file()`) | **partly** — `r5_replace_file()` does not enforce `O_NOFOLLOW`/`0644`/uid 0, but this uid 0 write path should use `r5_admin_open_nofollow()` + `r5_admin_set_owner()` (or a shared root-safe replace call in `libr5admin.so`). |
| #4921, #4934 | `distro/apps/quickpreview/PreviewWindow.cpp:520-528` — writes `QuickPreview settings` directly with `BFile(B_ERASE_FILE)` + `Flatten()` (non-atomic) | `distro/ui/R5UI.h:131` (`r5_replace_file()`) — `QuickPreview` already links `libr5ui.so` for `BAccentButton` | **partly** — flattening into `BMallocIO` and calling `r5_replace_file()` avoids truncated settings files on crash using a library already linked. |
| #4915, #4986 | `distro/desktop/src/kits/tracker/Thumbnails.cpp:362-397` — reads `Media:Thumbnail` attr, decodes WebP via `BTranslationUtils::GetBitmap()`, scales with `r5_bitmap_icon_scaled()`, and checks `r5_bitmap_has_visible_pixel()` | `distro/icons/R5Thumbnails.cpp:308-350` (`r5_file_thumbnail_bitmap()`) | **partly** — already reuses `r5_bitmap_icon_scaled()` and `r5_bitmap_has_visible_pixel()`, but duplicates the attribute-read/decode pipeline so Tracker can reuse its open `BNode*` and `sUndecodable` map; could share a `BNode*`-taking helper in `libr5icons.so`. |
| #4717 | `distro/notifications/NotificationView.cpp:854-874` (`_TimeText()`) and `distro/notifications/AppGroupView.cpp:571-579` — `_TimeText()` hand-rolls `"now"` / `"%minutes% min"` / `"%hours% h"`; `AppGroupView` draws `fGlyph` via scaled `DrawBitmap(fGlyph, fGlyph->Bounds(), glyph)` at fractional `glyphSide` | Haiku `headers/os/locale/RelativeDateTimeFormat.h:24` (`BRelativeDateTimeFormat`) and `distro/ui/R5UI.h:124` (`r5_draw_bitmap_1to1()`) | **partly** — compact `"2 min"` without "ago" is shorter than `BRelativeDateTimeFormat`, so `_TimeText()` is borderline; `AppGroupView` should round `glyphSide` and use `r5_draw_bitmap_1to1()` per `docs/LIBR5.md:71`. |
| #4737 | `distro/settings/RenameWindow.cpp:25-89` (extracted from `InformationModule.cpp` for Printers) and `distro/settings/PrintersWindows.cpp:780-818` (`TestPageWindow`) | Haiku `headers/private/shared/PromptWindow.h:18` (`PromptWindow`) and `src/preferences/printers/PrintersWindow.cpp:56` (`TestPageWindow`) | **keep** — Haiku's `PromptWindow` has no initial text or pre-submit validation callback (`rename_check`), and Haiku's `TestPageWindow` is file-private and bound to the default printer. |

**Genuinely new and fine in Group A:**
- **#4738 (Users and Accounts cleanup):** Deleted the duplicate standalone `Users` app and extracted `BTextField`, `BNote`, `FieldFrame`, and `r5_replace_file()` into `libr5ui.so` — a net reduction of ~1,900 lines of duplication.
- **#4735 & #4737 (Printers):** `IppTls.cpp` properly subclasses Haiku's `BSecureSocket`; `PrintersPage.cpp` reuses `BCardStrip`, `BStatusBar`, Haiku's `JobListView`, `TestPageView`, and `FilledBox`.
- **#4777 (Wallpaper):** Extracts `BColorDots` and `BColorPicker` into `libr5ui.so`, extends `BScreenArrangement` and `BCardStrip`, and reuses Haiku's `BPrivate::BColorPreview`.
- **#4784 & #4798 (Administrator prompt):** `ElevationWindow.cpp` builds on `BCard`, `BAccentButton`, and `BPasswordControl`; #4798 deduplicated password verification (`r5_admin_verify_password()`) and the hardware input filter (`r5_admin_new_input_filter()`) into `libr5admin.so`.
- **#4916 (Connections):** Uses `r5_replace_file()`, `FilledBox`, and `inet_pton()` (deliberately stricter than `BNetworkAddress`, which accepts shorthand `"10.1"`).
- **#4723 (About R5):** Reuses `BCard` (`AboutHeaderCard`, `AboutTextPage.h`), `r5_mime_icon_bitmap()`, and adds `r5_draw_bitmap_1to1()` to `libr5ui.so`.
- **#4915, #4934, #4983, #4986, #4989 (Tracker):** Extends Haiku's own `FSUtils.cpp`, `PoseView.cpp`, `PoseList.cpp`, `NavMenu.cpp`, and `IconCache.cpp` in place rather than reimplementing Tracker or `BCopyEngine`; `ConflictAlert.cpp:147-149` and `PreviewWindow.cpp:937-946` properly use `string_for_size()` and `BDateTimeFormat`.
- **#4978 (Default button):** `Button.cpp:294` queries `be_control_look->GetFrameInsets()` cleanly instead of hardcoding 6 px.

---

## Group B — System Services

PRs audited: #4780, #4947, #4952, #4982, #4895, #4909, #4922, #4908, #4772, #4773.

| PR | R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|---|
| #4947, #4780, #4982 | `distro/smb/src/servers/mount/AutoMounter.cpp:90-164` (`r5_shown_person()`, `r5_signed_in_people()`), `distro/rest/src/servers/debug/DebugServer.cpp:58-90` (`r5_active_desktop_uid()`), and `distro/login/R5Desktop.cpp:34` — each hand-parses `/boot/system/settings/r5-desktop-session` and `r5-desktop-sessions` (along with `Registrar.cpp:719`, `TRoster.cpp:859`, `AudioSettings.cpp:20`, and `database_support.cpp:162` — 7 copies total, with inconsistent `lstat`/mode/`uid >= 1000` checks) | `distro/users/AccountAdmin.cpp:63,1961,2015,2280` (`signed_in_name()`, `list_signed_in_sessions()`) — already implemented in `distro/users/` but not exported in a shared library | **new shared call in `libr5admin.so`** — export `r5_admin_active_session()` and `r5_admin_signed_in_sessions()` in `libr5admin.so` (which `mount_server`, `Login`, `r5-desktop`, `bluetooth_audio`, and `sudo_server` already link) and delete all 7 ad-hoc parsers. |
| #4780 | `distro/sudo/SudoServer.cpp:58-76` (`user_in_admin_group()`) — looks up group `"admin"` via `getgrnam_r()` and scans `gr_mem` | `distro/admin/R5Admin.cpp:316-336` (`r5_admin_sender_allowed()`, `distro/admin/R5Admin.h:74`) and `distro/users/AccountAdmin.h:89` (`is_admin_user()`) | **replace** — `sudo_server` already links `libr5admin.so`; add/reuse a group-membership check in `libr5admin.so` (making `R5Admin.cpp:324` thread-safe with `getgrnam_r()` too) instead of duplicating the `"admin"` group scan. |
| #4909 | `distro/network/SLAACClient.cpp:133-151` — hand-rolls atomic `.new` file write (`open(0600)`, `write_privacy_key()`, `fsync()`, `close()`, `rename()`, `unlink()`) for the RFC 7217 key | `distro/ui/R5UI.h:131` (`r5_replace_file()`) — same atomic-replace pattern as `R5Archive.cpp:1110-1135` and `AccountAdmin.cpp:3447-3479` | **new shared call in `libr5admin.so`** — `net_server` cannot link `libr5ui.so` and needs mode `0600`; move/add a mode-aware atomic file replace helper in a non-UI shared library (`libr5admin.so` or core helper) for `net_server`, `libr5archive`, and `Login`. |
| #4909, #4922 | `distro/network/DHCPv6Client.cpp:140-149` (`random_transaction_id()`) — wraps `getentropy()` with a fallback to `system_time() ^ find_thread() ^ getpid()` | `distro/security/R5Security.h` (`BSecurityKit::BRandom::Fill()`, used by `SudoServer.cpp:729`) and POSIX `getentropy()` (used directly in `SLAACClient.cpp:137`, `AutoconfigLooper.cpp:94`, `DHCPClient.cpp:722`) | **partly** — `getentropy()` is already Haiku's CSPRNG syscall (no need to pull in `libr5security.so` for a 24-bit XID), so `DHCPv6Client.cpp` is mostly fine; only the weak time/pid fallback is unnecessary if `getentropy()` fails. |
| #4780 | `distro/sudo/SudoServer.cpp:427-470` (`copy_shadow_if_missing()`) — manual `open`/`read`/`write` copy loop for `/system/settings/etc/shadow` | Haiku `headers/private/storage/CopyEngine.h:24` (`BPrivate::BCopyEngine`) | **keep** — security-critical `O_NOFOLLOW | O_EXCL` mode `0600` copy with `BSecurityKit::BSecureBuffer::WipeMemory()` on the stack buffer; `BCopyEngine` does not provide `O_NOFOLLOW`/`O_EXCL` guarantees or buffer wiping. |

**Genuinely new and fine in Group B:**
- **#4895 (Address without DHCP):** *Removed* 195 lines of hand-rolled userspace ARP probing in `AutoconfigLooper.cpp` and moved RFC 3927 probing into Haiku's kernel `arp` module (`arp_control.h`, `arp.cpp`).
- **#4909 & #4922 (IPv6 SLAAC & DHCPv6):** `SLAACClient.cpp` reuses Haiku's `<SHA256.h>`, `BNetworkAddress`, `BNetworkInterface`, `BNetworkRoute`, and `getentropy()`.
- **#4908 (Network card ioctl safety):** Surgical `IS_USER_ADDRESS` / `user_memcpy` fixes in existing Haiku ethernet drivers.
- **#4952 & #4982 (Sign in & Deskbar home folder):** Small targeted fixes (`app_server_desktop_info` polling in `LoginApp.cpp`; 17-line `chdir(home)` in `R5Desktop.cpp`).
- **#4772 & #4773 (Multi-monitor main screen & pointer):** `R5ScreenAt.h` (`r5_screen_frame_at()`) is a 15-line shared private helper inside `libbe` reused by `Menu.cpp` and `ToolTipManager.cpp` because Haiku's `BScreen` has no point-to-screen lookup.

---

## Group C — Kernel, `app_server` and Drawing

PRs audited: #4891, #4944, #4951, #4911, #4906, #4862, #4910, #4943, #4939, #4963, #4981, #4893.

| PR | R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|---|
| #4944 | `distro/desktop/src/servers/registrar/Registrar.cpp:718-745` and `distro/desktop/src/servers/registrar/TRoster.cpp:859-875` — hand-parse `/boot/system/settings/r5-desktop-sessions` and `r5-desktop-session` inline (note `TRoster.cpp:859` omits the `lstat` root-owner check that `Registrar.cpp:720` and `AutoMounter.cpp:118` perform) | `distro/users/AccountAdmin.cpp:63,1961,2015,2280` (`signed_in_name()`, `list_signed_in_sessions()`); same duplication as Group B (`AutoMounter.cpp`, `DebugServer.cpp`, `R5Desktop.cpp`) | **new shared call in `libr5admin.so`** — replace both inline parsers with shared `r5_admin_active_session()` / `r5_admin_signed_in_sessions()` calls so `registrar` gets consistent root-owner validation too. |
| #4939 | `distro/app_server/skia/SkiaRasterBlend.cpp:1-748` — C++ raster implementation of BeOS drawing modes (`B_OP_INVERT`, `B_OP_BLEND`, `B_OP_ADD`, `B_OP_SUBTRACT`, `B_OP_MIN`, `B_OP_MAX`) and gradients | `distro/app_server/skia/SkiaShaders.h:36` (`kR5BlendSkSL`, `kR5GradientSkSL`) and Haiku `src/servers/app/drawing/Painter/` (AGG `Painter` blend modes) | **keep** — intentional CPU fast path documented in `SkiaRasterBlend.h:5-13`: Skia's SkSL CPU interpreter took ~75 ms/frame on full-window gradients, and `SkiaPainter` operates directly on Skia `kBGRA_8888` surfaces rather than AGG buffers. |
| #4906 | `distro/kernel/src/system/kernel/arch/x86/r5_direct_map.cpp:51-125` — custom open-addressed flat hash table (`sRefs`, `kSlotEmpty`/`kSlotLive`/`kSlotTomb`) for tracking write-combined direct-map page refs | Haiku `headers/private/util/OpenHashTable.h:86` (`BOpenHashTable`) | **keep** — deliberate pre-reserved flat table (`sRefReserved`) so PAT split/restore transitions never allocate memory while holding `sDirectLock` or during TLB shootdowns. |

**Genuinely new and fine in Group C:**
- **#4891 (Read-ahead):** Extends Haiku's existing `file_cache.cpp` `PrecacheIO` path cleanly rather than building a separate cache.
- **#4944 & #4951 (Out of memory):** Kernel OOM killer in `vm.cpp`/`vm_page.cpp` and `NotificationServer.cpp:60-80` (which properly reuses `BLocaleRoster::GetLocalizedFileName()` and `r5_file_icon_bitmap()`).
- **#4911 (Kernel returns & interrupts):** Architecture-level `sysret`, MSI routing, and NVMe interrupt fixes in existing kernel files.
- **#4862 & #4910 (`app_server` safety & quit crash):** Targeted bounds/lifecycle fixes in Haiku's `Message.cpp`, `ServerApp.cpp`, `ServerWindow.cpp`, translators, and kernel IPC.
- **#4943 (Less waiting on display server):** Client-side `ViewStateSnapshot` stack in `View.cpp` and font metrics caching in `Font.cpp` using Haiku's existing `ServerReadOnlyMemory`.
- **#4963 & #4981 (Skia CPU stability & flicker):** Lifecycle and buffer-damage fixes in `SkiaDrawingEngine`, `WindowBuffer`, and `Compositor`.
- **#4893 (Tracker batched dirents):** Extends Haiku's existing `EntryIterator.cpp:278-320` to pass `want = fCacheSize - fNumEntries` to `BDirectory::GetNextDirents()`.
