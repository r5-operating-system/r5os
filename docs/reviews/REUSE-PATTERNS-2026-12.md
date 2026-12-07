<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Reuse Audit — Cross-Stack Patterns (December 2026)

Cross-stack pattern audit of all R5 code under `distro/` against R5 libraries (`libr5ui.so`, `libr5icons.so`, `libr5admin.so`, `libr5security.so`, `libr5archive.so`, `distro/users/`) and the Haiku kits and headers in `/home/nickr/r5os/haiku`. All line numbers reflect `origin/main` as of 7 Dec 2026.

Out of scope (per brief): Writan (`distro/apps/writan/`), the Document Kit (`distro/doc/`, `distro/translators/r5document/`), imported third-party code (`mesa`, `skia`, `libarchive`, `servo`, `sdl2`, `sdl3`, `vkquake2`, `third_party`, `pdfium`, `wpa_supplicant`, `libsmb2`, `libharu`, `pdfwriter`, dictionaries), the `haiku/` tree itself, untouched parts of copied Haiku files, and the 22 findings already reported in PR #5006 (`docs/reviews/REUSE-AUDIT-2026-W49.md`, including the 7 inline `r5-desktop-session` parsers, `ConflictStripeView`, `ConflictPictureView`, `InformationModule::format_bytes()`, `InformationModule::running_value()`, `NotificationView` close cross and `_TimeText()`, `Thumbnailer`/`PreviewWindow` duration helpers, `R5Thumbnails`/`Thumbnailer` cache dir, `R5Archive.cpp`/`AccountAdmin.cpp:3447`/`SLAACClient.cpp`/`PreviewWindow.cpp` file writes, and `VideoFrameTranslator`/`PDFTranslator` bitmap copy loops).

---

## Pattern 1 — Fixed system paths

Literal `/boot/system/...`, `/boot/home/...`, and `/system/...` paths in R5 code. Entries in the kernel, `libroot`, or early boot before the registrar are marked `keep` (not a finding); uid-0 security-boundary checks are distinguished from ordinary userspace lookups that can call `find_directory()` (`headers/os/storage/FindDirectory.h:173,207`) or `BPathFinder` (`headers/os/storage/PathFinder.h:22,49`).

### Kernel

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/kernel/src/system/kernel/shutdown.cpp:26` — `kShutdownTrailPath = "/boot/system/var/log/r5-shutdown-trail"` | `headers/os/storage/FindDirectory.h:39` (`B_SYSTEM_LOG_DIRECTORY`) — userspace only | **keep** — kernel code; `find_directory()` does not exist in the kernel. |
| `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/r5_gpu_core.cpp:3307-3308,3329-3330` — checks caller image path against `"/system/servers/app_server"`, `"/boot/system/servers/app_server"`, `"/system/bin/r5-gpu-selftest"`, `"/boot/system/bin/r5-gpu-selftest"` | `headers/os/storage/FindDirectory.h:23,25` — userspace only | **keep** — kernel driver; `find_directory()` does not exist in the kernel. |
| `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/gfx9_k12.cpp:342` — loads firmware from `"/boot/system/non-packaged/data/firmware/amdgpu/%s"` | `headers/os/storage/FindDirectory.h:50` (`B_SYSTEM_NONPACKAGED_DATA_DIRECTORY`) — userspace only | **keep** — kernel driver; `find_directory()` does not exist in the kernel. |
| `distro/rest/src/system/libroot/os/driver_settings.cpp:794` — opens `"/boot/system/settings/kernel/drivers/virtual_memory"` | `headers/os/storage/FindDirectory.h:38` (`B_SYSTEM_SETTINGS_DIRECTORY`) | **keep** — inside `libroot`'s driver-settings loader, also used during early boot before registrar. |
| `distro/rest/src/system/libroot/os/find_directory.cpp:290` — returns `"/boot/system/settings/printers"` for `B_USER_PRINTERS_DIRECTORY` | `headers/os/storage/FindDirectory.h:173` | **keep** — this is the implementation of `find_directory()` itself. |
| `distro/kernel/src/system/libroot/posix/crypt/crypt.cpp:37` — `dlopen("/system/lib/libr5security.so")` for Argon2id | `headers/os/storage/FindDirectory.h:22` (`B_SYSTEM_LIB_DIRECTORY`) | **keep** — inside `libroot`; fixed absolute path intentionally prevents `LIBRARY_PATH` hijacking during password verification. |

### Servers

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/bluetooth/server/BluetoothServer.cpp:1334,1337` — calls `load_driver_settings("/boot/home/config/settings/kernel/drivers/h2generic")` and `"/boot/system/settings/kernel/drivers/h2generic"` | `headers/os/storage/FindDirectory.h:38,66,207` (`B_SYSTEM_SETTINGS_DIRECTORY`, `B_USER_SETTINGS_DIRECTORY`) | **replace** — resolve the system settings base with `find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &path)` instead of hardcoding `/boot/system/settings`. |
| `distro/rest/src/servers/net/NetServer.cpp:1442` — `get_ref_for_path("/boot/system/bin/wpa_supplicant", &ref)` | `headers/os/storage/FindDirectory.h:25,207` (`B_SYSTEM_BIN_DIRECTORY`) and `headers/os/storage/PathFinder.h:53` (`BPathFinder::FindPath`) | **replace** — `net_server` runs after boot and can locate `wpa_supplicant` via `find_directory(B_SYSTEM_BIN_DIRECTORY, &path)` or `BPathFinder`. |
| `distro/login/DriverAdmin.cpp:30-31,135` — hardcodes `"/boot/system/add-ons/kernel/"` and `"/boot/system/settings/packages"` | `headers/os/storage/FindDirectory.h:19,38,207` (`B_SYSTEM_ADDONS_DIRECTORY`, `B_SYSTEM_SETTINGS_DIRECTORY`) | **replace** — build both paths from `find_directory()`, which resolves static system paths in `libroot` without registrar. |
| `distro/smb/src/servers/mount/ArchiveMounts.cpp:34` — `kMountBase = "/boot/system/var/r5-archives"` | `headers/os/storage/FindDirectory.h:42,207` (`B_SYSTEM_VAR_DIRECTORY`) | **replace** — resolve `/boot/system/var` with `find_directory(B_SYSTEM_VAR_DIRECTORY, &path)` and append `"r5-archives"`. |
| `distro/login/LoginApp.cpp:1033-1034,1482,1565,1671,1813,1821,1838,1874,1887,1910,2168,2700-2701,2718` — 15 hardcoded `/system/apps/...`, `/system/bin/...`, `/system/non-packaged/bin/...`, `/boot/system/servers/...`, `/boot/system/packages/...` strings | `headers/os/storage/FindDirectory.h:23-25,33,49,207` (`B_SYSTEM_APPS_DIRECTORY`, `B_SYSTEM_BIN_DIRECTORY`, `B_SYSTEM_NONPACKAGED_BIN_DIRECTORY`, `B_SYSTEM_PACKAGES_DIRECTORY`, `B_SYSTEM_SERVERS_DIRECTORY`) | **partly** — uid-0 binary-origin checks (`:1671`, `:2168`, `:2700-2701`) must stay strict, but launching session tools and reading packages can resolve base dirs via `find_directory()`. |
| `distro/login/SessionLog.h:31` — opens `"/tmp/r5-session.log"` and `"/boot/system/var/log/r5-session.log"` | `headers/os/storage/FindDirectory.h:39,41,173` (`B_SYSTEM_LOG_DIRECTORY`, `B_SYSTEM_TEMP_DIRECTORY`) | **partly** — called during early boot by `Login`, but `find_directory()` for `B_SYSTEM_LOG_DIRECTORY`/`B_SYSTEM_TEMP_DIRECTORY` is a static `libroot` lookup that works before registrar. |
| `distro/desktop/src/servers/app/Desktop.cpp:196-206,219` — verifies server image paths against `"/boot/system/servers/print_server"`, `debug_server`, `bluetooth_server`, `registrar`, `mount_server`, `launch_daemon` | `headers/os/storage/FindDirectory.h:23,173` (`B_SYSTEM_SERVERS_DIRECTORY`) | **partly** — `app_server` starts before registrar for security checks, though `find_directory(B_SYSTEM_SERVERS_DIRECTORY, ...)` works in `libroot` without registrar. |
| `distro/rest/src/servers/app/ServerApp.cpp:53,69` — checks `"/boot/home"` and opens `"/boot/system/settings/r5-machine-unlock"` | `headers/os/storage/FindDirectory.h:38,173` (`B_SYSTEM_SETTINGS_DIRECTORY`) and `distro/admin/R5Admin.cpp:333` | **partly** — uid-0 trust-boundary check in `app_server`, but it also duplicates `R5Admin.cpp:333`'s grant-file path and parser. |
| `distro/sudo/SudoProtocol.h:23-24`, `distro/sudo/SudoServer.cpp:45,48,146,558` — hardcodes `"/boot/system/var/run"`, `"/boot/system/var/run/r5-sudo.sock"`, `"/boot/system/var/root"`, `"/boot/system/var"`, `kCleanPath` | `headers/os/storage/FindDirectory.h:42,173` (`B_SYSTEM_VAR_DIRECTORY`) | **partly** — `kRootHome` and `kCleanPath` are uid-0 security policy; socket dir `/boot/system/var/run` can derive from `B_SYSTEM_VAR_DIRECTORY`. |
| `distro/rest/src/servers/launch/LaunchDaemon.cpp:2150-2154` — sets root's home to `"/boot/system/var/root"` and creates `"/boot/system/var"` | `headers/os/storage/FindDirectory.h:42` (`B_SYSTEM_VAR_DIRECTORY`) | **keep** — early boot in `launch_daemon` before registrar, establishing uid 0's home directory. |

### Kits and libraries

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/graphics/libdrm-r5/r5_translate.c:83,85` — `fopen("/boot/home/config/settings/kernel/drivers/radeon_hd", "r")` and `"/boot/system/settings/kernel/drivers/radeon_hd"` | `headers/os/storage/FindDirectory.h:38,66,173` (`B_USER_SETTINGS_DIRECTORY`, `B_SYSTEM_SETTINGS_DIRECTORY`) and `headers/os/drivers/driver_settings.h` (`load_driver_settings`) | **replace** — userspace library; breaks for multi-user homes outside `/boot/home` and should use `find_directory()` or `load_driver_settings("radeon_hd")`. |
| `distro/rest/src/kits/package/ActivateRepositoryConfigJob.cpp:97,170` and `distro/rest/src/kits/package/RemoveRepositoryJob.cpp:78` — `strncmp(..., "/boot/system/settings/package-repositories/", 43)` | `headers/os/storage/FindDirectory.h:38,207` (`B_SYSTEM_SETTINGS_DIRECTORY`) | **replace** — build the prefix from `find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &path)` instead of hardcoding a 43-byte literal. |
| `distro/admin/R5Admin.cpp:333,352,374,536,710` — literal `"/boot/system/settings/r5-machine-unlock"`, `r5-guest-uid`, `r5-live-medium`, `"/boot/home/users/guest"` | `headers/os/storage/FindDirectory.h:38,173` (`B_SYSTEM_SETTINGS_DIRECTORY`) | **partly** — `/boot/home/users/guest` is the documented guest contract (`R5Admin.h:77`), while the `/boot/system/settings/...` files can use `B_SYSTEM_SETTINGS_DIRECTORY`. |
| `distro/users/AccountAdmin.cpp:59-68,337,601,837-864,883,1156,1479-1480,1682,1961,2347,2371-2382,2678-2683,2701,2712,2851,3407`, `distro/users/AccountAdmin.h:25`, `distro/users/HomeLock.cpp:30` — ~40 literal `/boot/system/...` and `/boot/home/...` paths | `headers/os/storage/FindDirectory.h:23,31,38,42-43,173` and `distro/desktop/headers/private/interface/R5Wallpaper.h:26` (`R5_WALLPAPER_DEFAULT_PATH`) | **partly** — uid-0 multi-user management intentionally pins `/boot/home` and `/boot/home/users/`, but `/boot/system/settings/...`, `/boot/system/data/mime_db`, `/boot/system/cache/package-repositories`, `/boot/system/servers/keystore_server`, and the duplicated wallpaper path (`:601`) can use `find_directory()` and `R5_WALLPAPER_DEFAULT_PATH`. |
| `distro/ui/DriverSettings.cpp:28-29` — `kSystemSettingsDirectory = "/boot/system/settings"`, `kKernelSettingsDirectory = "/boot/home/config/settings"` | `headers/os/storage/FindDirectory.h:38,173` (`B_SYSTEM_SETTINGS_DIRECTORY`) | **partly** — `kKernelSettingsDirectory` is intentionally pinned to the boot volume for kernel driver settings (lines 24-27), while `kSystemSettingsDirectory` can use `B_SYSTEM_SETTINGS_DIRECTORY`. |
| `distro/desktop/headers/private/interface/R5Wallpaper.h:26` — `#define R5_WALLPAPER_DEFAULT_PATH "/boot/system/data/artwork/r5-wallpaper.jpg"` | `headers/os/storage/PathFinder.h:53` (`BPathFinder::FindPath(B_FIND_PATH_DATA_DIRECTORY, ...)`) | **partly** — shared constant, but resolving `"artwork/r5-wallpaper.jpg"` through `BPathFinder` at runtime avoids a fixed `/boot/system` prefix. |

### Desktop and Tracker

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/desktop/src/apps/deskbar/BarApp.cpp:1132` — `get_ref_for_path("/boot/home/Shared", &ref)` | `distro/users/AccountAdmin.h:25` (`kSharedFolderPath`) | **partly** — duplicates the literal `"/boot/home/Shared"` from `AccountAdmin.h:25` instead of sharing one constant or `find_directory()` helper. |
| `distro/desktop/src/apps/deskbar/DeskbarMenu.cpp:473-474,489,492` — checks `"/boot/home"` prefix and opens `"/boot/system/settings/r5-guest-enabled"` | `headers/os/storage/FindDirectory.h:38,173` (`B_SYSTEM_SETTINGS_DIRECTORY`) and `distro/users/AccountAdmin.cpp:64` | **partly** — `r5-guest-enabled` can use `B_SYSTEM_SETTINGS_DIRECTORY` (or a shared query in `libr5admin.so` alongside `r5_admin_is_system_guest()`). |

### Settings

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/settings/VirtualMemoryModule.cpp:58,743` — hardcodes `"/boot/system/settings/kernel/drivers/virtual_memory"` and `access("/boot/system/settings/kernel/drivers", W_OK)` | `headers/os/storage/FindDirectory.h:38,207` (`B_SYSTEM_SETTINGS_DIRECTORY`) | **replace** — build both paths from `find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &path)`. |
| `distro/settings/AccountDialogs.cpp:968,1121` — displays `"/boot/home/users/"` as the right-edge home hint when creating an account | `distro/users/AccountAdmin.cpp:62` (`kUsersRoot = "/boot/home/users"`) | **keep** — UI preview matching `AccountAdmin`'s fixed multi-user home root. |

### Other programs

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/apps/devicemanager/DriverControl.cpp:22,42,62,115` — hardcodes `"/boot/system/settings/packages"` and `"/boot/system"` | `headers/os/storage/FindDirectory.h:38,207` (`B_SYSTEM_SETTINGS_DIRECTORY`, `B_SYSTEM_DIRECTORY`) | **replace** — use `find_directory()` for both the settings file and the system root check. |
| `distro/login/TrayApp.cpp:25-26` — hardcodes `"/system/apps/ProcessController"` and `"/system/apps/NetworkStatus"` | `headers/os/storage/FindDirectory.h:24,207` (`B_SYSTEM_APPS_DIRECTORY`) or `headers/os/storage/PathFinder.h:53` | **replace** — resolve through `find_directory(B_SYSTEM_APPS_DIRECTORY, &path)` or `BPathFinder`. |
| `distro/cpu/r5_pstate_log.cpp:25-27,80-81` — hardcodes `"/boot/home/r5-cpu.txt"`, `r5-hardware.txt`, `r5-syslog.txt`, and `"/boot/system/var/log/syslog"` | `headers/os/storage/FindDirectory.h:39,60,173` (`B_USER_DIRECTORY`, `B_SYSTEM_LOG_DIRECTORY`) | **replace** — userspace diagnostic tool; breaks for multi-user accounts whose home is not `/boot/home`. |
| `distro/graphics/src/bin/r5-gl-test/r5-gl-test.cpp:76-77` — hardcodes `"/boot/home/config/settings/kernel/drivers/radeon_hd"` and `"/boot/system/settings/kernel/drivers/radeon_hd"` | `headers/os/storage/FindDirectory.h:38,66,173` and `load_driver_settings("radeon_hd")` | **replace** — use `load_driver_settings("radeon_hd")` or `find_directory()`. |
| `distro/rest/src/apps/codycam/CodyCamLog.h:36` — `open("/boot/home/codycam.log", ...)` | `headers/os/storage/FindDirectory.h:60,207` (`B_USER_DIRECTORY`) | **replace** — fails for non-`/boot/home` multi-user accounts; resolve with `find_directory(B_USER_DIRECTORY, &path)`. |
| `distro/app_server/skia/DrawCompare.cpp:181,183` — writes PAM dumps to `"/boot/home/draw-compare/%s.pam"` | `headers/os/storage/FindDirectory.h:41,60,173` (`B_USER_DIRECTORY`, `B_SYSTEM_TEMP_DIRECTORY`) | **replace** — test helper; resolve output dir via `find_directory()`. |

**Pattern 1 total:** 30 places (11 `replace`, 11 `partly`, 8 `keep` — 6 of which are kernel/`libroot` and 1 early boot before registrar).

---

## Pattern 2 — Binary formats read at byte offsets

Hand-written byte offsets and bit masks for binary formats that already have structs or constants in Haiku or ACPICA. Checked across ACPI tables (`actbl*.h`), PCI config space (`PCI.h`), USB and HID descriptors (`USB_spec.h`, `USB_audio.h`, `USB_midi.h`), GPT/MBR (`efi_gpt.h`), EFI/ELF, and image/font/file headers. No R5 code in scope was found hand-parsing GPT/MBR, EFI/ELF, or image/font headers outside existing Haiku code and translators (`VideoFrameTranslator.cpp:66` only does a 4-byte RIFF/AVI magic sniff in `Identify()`).

### Kernel

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/kernel/src/add-ons/kernel/power/cpufreq/amd_pstates/amd_cppc_acpi.cpp:306,333-335,358-394` — parses ACPI PCCT header (`table + 4`, `offset = 48`) and subspace entries (`entry + 8`, `+16`, `entry[24..27]`, `+28`, `+36`, `+44`, `+52`) at raw byte offsets (already tracked in #5004) | ACPICA `src/add-ons/kernel/bus_managers/acpi/acpica/include/actbl2.h:2960,2998,3018` (`ACPI_TABLE_PCCT`, `ACPI_PCCT_SUBSPACE`, `ACPI_PCCT_HW_REDUCED`) and `actbl.h:139` (`ACPI_GENERIC_ADDRESS`) | **replace** — ACPICA already defines the PCCT table, subspace headers, and GAS struct. |
| `distro/kernel/src/system/kernel/cpu.cpp:436-449` — parses ACPI FADT (`"FACP"`) length at `table + 4`, flags at `table + 112` (`kFADTFlagsOffset`), and `kLowPowerS0Idle = 1u << 21` | ACPICA `src/add-ons/kernel/bus_managers/acpi/acpica/include/actbl.h:68,298,317,357` (`ACPI_SIG_FADT`, `ACPI_TABLE_FADT::Flags`, `ACPI_FADT_LOW_POWER_S0`) | **replace** — `ACPI_TABLE_FADT` and `ACPI_FADT_LOW_POWER_S0` already exist in ACPICA `actbl.h`. |
| `distro/kernel/src/add-ons/kernel/busses/mmc/rtsx/rtsx_5228.h:100`, `rtsx_5228.cpp:52,61,99,103,107` — defines `RTS5228_EXT_CAP_L1SS = 0x001e` and reads PCIe config registers at `pcie_cap + 0x10`, `pcie_cap + 0x28`, `l1ss + 0x08` | Haiku `headers/os/drivers/PCI.h:824,864` (`PCI_cap_id_pcie`, `PCI_extcap_id_l1pm = 0x001e`) | **partly** — replace `RTS5228_EXT_CAP_L1SS` with `PCI_extcap_id_l1pm`; `PCI.h` does not yet define the PCIe/L1PM register offset constants (`0x10`, `0x28`, `0x08`). |
| `distro/media/src/add-ons/kernel/drivers/audio/usb/Device.cpp:595-600` — extracts USB string descriptor language ID as `tmp[2] | (tmp[3] << 8)` | Haiku `headers/os/drivers/USB_spec.h:156-160` (`usb_string_descriptor`) | **replace** — use `usb_string_descriptor` instead of raw byte indexing. |
| `distro/media/src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.cpp:629-633` — checks USB MIDI streaming header version via `gd->data[0] == USB_MS_HEADER_DESCRIPTOR` and `(gd->data[1] | ((uint16)gd->data[2] << 8)) >= 0x0200` | Haiku `headers/os/drivers/usb/USB_midi.h:24,30-35` (`usb_midi_interface_header_descriptor`) | **replace** — cast/read through `usb_midi_interface_header_descriptor` instead of raw `gd->data[]` offsets. |
| `distro/media/src/add-ons/kernel/drivers/audio/usb/UsbAudioFormat.h:46-92,176-214` — parses UAC 1.0/2.0 AC header (`bytes[1] != 0x24 || bytes[2] != 0x01`, `bytes[3..4]`), AS general (`bytes[3]`, `bytes[5..10]`), and Format Type I (`bytes[1..7]`) by hand | Haiku `headers/os/drivers/usb/USB_audio.h:34,41,79,265,292,319,473` (`USB_AUDIO_CS_INTERFACE`, `USB_AUDIO_AC_HEADER`, `usb_audiocontrol_header_descriptor`, `USB_AUDIO_AS_GENERAL`, `usb_audio_streaming_interface_descriptor`, `usb_audio_format_type_descriptor`) | **partly** — intentionally kept free of Haiku USB headers so the host unit test `usb_audiotest` compiles (line 7), but the driver duplicates constants and layouts already in `USB_audio.h`. |
| `distro/media/src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.cpp:653-662` — parses USB MIDI 2.0 Group Terminal Block (`0x26`) header at `buffer[0..4]` | Haiku `headers/os/drivers/usb/USB_midi.h:1-130` (USB MIDI 1.0 only) | **keep** — `USB_midi.h` has no USB MIDI 2.0 Group Terminal Block structs yet. |
| `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/radeon_hd.cpp:147,158,187-188,202` — checks PCI Option ROM `0x55 0xaa` signature via raw byte indexing | Haiku `headers/os/drivers/PCI.h` (no PCI Option ROM struct) | **keep** — no PCI Option ROM header struct exists in `PCI.h`. |

**Pattern 2 total:** 8 places (4 `replace`, 2 `partly`, 2 `keep`; all in `kernel`).

---

## Pattern 3 — Small helpers written again in each file

Repeated per-file helpers across R5 code for font scaling, text wrapping, colour mixing, size/time/date/plural formatting, driver-settings parsing, atomic temp-file-and-rename writes, and icon loading. Excludes items already reported in PR #5006.

### Servers

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/app_server/R5OutputHWInterface.cpp:761-784` and `distro/app_server/skia/SkiaGpu.cpp:609-616` — hand-roll `snprintf("%s.new")` + write + `rename()` | `distro/ui/R5UI.h:131` (`r5_replace_file()`, UI library — cannot be linked by `app_server`) | **new shared call** — same atomic-replace pattern as 10+ other non-UI services; needs a core non-UI atomic file-replace helper. |
| `distro/bluetooth/server/BluetoothServer.cpp:1102-1118`, `distro/bluetooth/server/LEManager.cpp:1469-1511`, `distro/bluetooth/server/LocalDeviceImpl.cpp:185-198` — three copies of `.new` temp file + `rename()` inside `bluetooth_server` | `distro/ui/R5UI.h:131` (`r5_replace_file()`, UI library; `bluetooth_server` links `libr5admin.so`) | **new shared call** — consolidate all three behind a shared non-UI atomic file-replace call in `libr5admin.so`. |
| `distro/media/bluetooth_audio/AudioSettings.cpp:106-114`, `distro/power/server/power_policy.cpp:339-353`, `distro/rest/src/servers/net/NetServer.cpp:861-920` — hand-roll `.new` temp file + `rename()` in three more system services | `distro/ui/R5UI.h:131` (`r5_replace_file()`, UI library) | **new shared call** — same non-UI atomic-replace helper in `libr5admin.so`. |
| `distro/login/LockWindow.cpp:321` and `distro/login/LoginView.cpp:872` — hand-roll `strftime(buffer, sizeof(buffer), "%H:%M", &local)` for the lock/sign-in clock | Haiku `headers/os/locale/TimeFormat.h:19` (`BTimeFormat`) | **replace** — `BTimeFormat` formats local time according to the user's locale and 12/24-hour preference. |
| `distro/login/SignInLook.h:31` (`px()`) and `distro/notifications/NotificationStyle.cpp:99` (`look.unit = be_plain_font->Size() / 12.0f`) — per-file font scale helpers | No shared scale helper in `distro/ui/R5UI.h` | **new shared call** — add a shared UI scale helper to `libr5ui.so`. |
| `distro/notifications/NotificationView.cpp:568,949` — manual word-wrapping loops using `StringWidth()` | No shared word-wrap helper in `distro/ui/R5UI.h` (duplicated in `ui/Note.cpp:46`, `ui/ActionCard.cpp:59`, `settings/AccountDialogs.cpp:498`) | **new shared call** — share one word-wrapping helper in `libr5ui.so`. |
| `distro/keystore/AppAccessRequestWindow.cpp:211-221` — manually creates a `BBitmap` and calls `BNodeInfo::GetTrackerIcon(&appInfo.ref, &icon, icon_size(iconSize))` | `distro/icons/R5Icons.h:76` (`r5_file_icon_bitmap()`) | **partly** — `keystore_server` does not link `libr5icons.so`; acceptable if avoiding a library dependency, otherwise `r5_file_icon_bitmap()` does this in one call. |

### Kits and libraries

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/ui/AccentButton.cpp:47`, `ActionCard.cpp:47`, `CardStrip.cpp:702`, `FieldFrame.cpp:23`, `Note.cpp:26`, `PageHeader.cpp:129,278-323`, `PasswordControl.cpp:39`, `SettingsWindow.cpp:87`, `Sidebar.cpp:179,201`, `SidebarItem.cpp:202,237`, `TextField.cpp:30`, `UserCard.cpp:67` — **12 files** in `distro/ui/` each define their own `unit()` / `_Unit()` / `be_plain_font->Size() / 12.0f` or `/ 13.0f` | No shared scale helper in `distro/ui/R5UI.h` | **new shared call** — add one internal/public scale helper in `libr5ui.so` and eliminate the 12-vs-13 divisor drift. |
| `distro/bluetooth/lib/BluetoothView.cpp:71` (`Size() / 12.0f`) and `distro/game/lib/GameControllerView.cpp:704,713` (`Size() / 13.0f`) — per-file font scale helpers | No shared scale helper in `distro/ui/R5UI.h` (both link `libr5ui.so`) | **new shared call** — use the shared scale helper in `libr5ui.so`. |
| `distro/ui/Note.cpp:46-95` (`wrap_lines()`) and `distro/ui/ActionCard.cpp:59-98` (`wrap_two()`) — two independent word-wrapping implementations inside `libr5ui.so` | No shared word-wrap helper in `distro/ui/` | **new shared call** — consolidate into one shared text-wrapping helper in `libr5ui.so`. |
| `distro/wifi/lib/WiFiConnectWindow.cpp:101-103` — hand-mixes muted subtitle colour as `(text.red * 2 + panel.red) / 3` per channel | Haiku `headers/os/interface/GraphicsDefs.h:115` (`mix_color(panel, text, 170)`) | **replace** — `mix_color()` is already in `libbe` and used across `libr5ui`. |
| `distro/graphics/libdrm-r5/r5_translate.c:83-96` — opens `radeon_hd` settings with `fopen()` and hand-parses lines with `fgets()` + `strstr(line, "true")` | Haiku `headers/os/drivers/driver_settings.h` (`load_driver_settings()`, `get_driver_boolean_parameter()`) | **replace** — `libroot`'s `load_driver_settings("radeon_hd")` already parses Haiku driver settings files properly (comments, quoting, user-over-system precedence). |
| `distro/security/SealedData.cpp:301`, `distro/users/AccountAdmin.cpp:979` (and 5 other sites besides `:3447`), `distro/desktop/src/kits/interface/PrintJob.cpp:406-413` — hand-roll temp file + `rename()` in non-UI libraries | `distro/ui/R5UI.h:131` (`r5_replace_file()`, UI library) | **partly** — `PrintJob.cpp` is inside `libbe` (cannot link `libr5admin.so`), while `AccountAdmin.cpp` and `SealedData.cpp` (mode `0600`) would benefit from a mode-aware non-UI atomic replace call. |

### Desktop and Tracker

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/desktop/src/apps/deskbar/BarApp.cpp:311` — hand-rolls `tempPath << ".new"` + write + rename for Deskbar settings | `distro/ui/R5UI.h:131` (`r5_replace_file()`; Deskbar already links `libr5ui.so`) | **replace** — Deskbar can call `r5_replace_file()` directly. |
| `distro/desktop/src/apps/softwareupdater/SoftwareUpdaterWindow.cpp:570` — manually allocates `BBitmap` + `BNodeInfo::GetTrackerIcon()` | `distro/icons/R5Icons.h:76` (`r5_file_icon_bitmap()`) | **keep** — Haiku upstream code in `SoftwareUpdaterWindow.cpp` (does not link `libr5icons.so`). |

### Settings

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/settings/DisplayScreens.cpp:340-355` — hand-rolls `.new` temp file + `rename()` when saving display layout | `distro/ui/R5UI.h:131` (`r5_replace_file()`; Settings add-ons already link `libr5ui.so`) | **replace** — replace with `r5_replace_file()`. |
| `distro/settings/PowerModule.cpp:128-138` — `duration()` hand-rolls untranslated `"%d h %d min"` / `"%d min"` (right below a `BStringFormat` helper on line 120) | Haiku `headers/os/locale/DurationFormat.h:25` (`BDurationFormat`) | **replace** — `BDurationFormat` provides locale-aware duration strings. |
| `distro/settings/InformationModule.cpp:481-502` — `running_since()` hand-rolls `strftime("%H:%M")` and `strftime("%d %b %Y")` | Haiku `headers/os/locale/DateTimeFormat.h:31` (`BDateTimeFormat`) and `headers/os/locale/TimeFormat.h:19` (`BTimeFormat`) | **replace** — use `BTimeFormat`/`BDateTimeFormat` so boot time follows the user's locale. |
| `distro/settings/AboutModule.cpp:63`, `AccountDialogs.cpp:76`, `HomeView.cpp:82,110,138`, `InformationModule.cpp:78`, `NotificationsModule.cpp:865`, `SettingsWindow.cpp:199` — **6 files** in `distro/settings/` repeat `be_plain_font->Size() / 12.0f` or `/ 13.0f` | No shared scale helper in `distro/ui/R5UI.h` | **new shared call** — use the shared scale helper in `libr5ui.so`. |
| `distro/settings/AccountDialogs.cpp:498-535` — `AccountWrapLabel::_Lines()` hand-rolls word wrapping with `font.StringWidth()` | No shared word-wrap helper in `distro/ui/R5UI.h` (or Haiku `BTextView` — see Pattern 4) | **replace** — use read-only `BTextView` or a shared word-wrap helper in `libr5ui.so`. |

### Other programs

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/apps/aomi/AomiSupport.cpp:172-186` — hand-rolls `.new` temp file + `BFile::Flatten` + `rename()` for Aomi preferences | `distro/ui/R5UI.h:131` (`r5_replace_file()`; Aomi already links `libr5ui.so`) | **replace** — flatten to `BMallocIO` and call `r5_replace_file()`. |
| `distro/apps/devicemanager/PropertiesWindow.cpp:89-99` — `size_text()` hand-rolls `"%lld bytes"` / `"%.1f KiB"` / `"%.1f MiB"` | Haiku `headers/private/shared/StringForSize.h:14` (`BPrivate::string_for_size()`) | **replace** — `string_for_size()` handles locale-aware units up to TiB (as `AomiDownloads.cpp:787` already does). |
| `distro/apps/devicemanager/PropertiesWindow.cpp:448` and `distro/apps/devicemanager/Report.cpp:117` — hand-roll `strftime("%Y-%m-%d %H:%M", localtime(&...))` | Haiku `headers/os/locale/DateTimeFormat.h:31` (`BDateTimeFormat`) | **partly** — `PropertiesWindow.cpp:448` is UI and should use `BDateTimeFormat`; `Report.cpp:117` is a plain-text diagnostic export where ISO `YYYY-MM-DD HH:MM` is reasonable. |
| `distro/apps/cpuinfo/CpuReport.cpp:73-76` — hand-rolls English plurals `"%u core%s / %u thread%s"` with `cores == 1 ? "" : "s"` | Haiku `headers/os/locale/StringFormat.h:25` (`BStringFormat`) | **replace** — `BStringFormat` handles ICU plural rules cleanly (even in English-only reports, avoids ad-hoc ternary plurals). |
| `distro/apps/aomi/AomiDownloads.cpp:779`, `apps/aomi/ServoContentView.cpp:1492`, `apps/cpuinfo/CPUInfoWindow.cpp:262`, `apps/devicemanager/PropertiesWindow.cpp:116`, `apps/quickpreview/PreviewWindow.cpp:652,895,904`, `graphics/src/bin/r5-effects-test/r5-effects-test.cpp:557,575` — **6 files** repeat `be_plain_font->Size() / 12.0f` or `/ 13.0f` | No shared scale helper in `distro/ui/R5UI.h` | **new shared call** — use the shared scale helper in `libr5ui.so`. |

**Pattern 3 total:** 24 grouped entries covering **52 individual files/sites** (10 `replace`, 3 `partly`, 10 `new shared call`, 1 `keep`).

---

## Pattern 4 — Hand-built dialogs and controls

Self-drawn cards, headers, list items, links, pills, text views, and progress bars where a Haiku Interface Kit class (`BAlert`, `BStatusBar`, `BTextView`, `BStripeView`) or an Appearance Kit class (`docs/APPEARANCE-KIT.md`) fits. Excludes `ConflictStripeView` and `ConflictPictureView` (already in PR #5006).

### Servers

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/notifications/NotificationView.cpp:1106-1127` — hand-draws a rounded progress bar (`fBarRect`, track + fill via `FillRoundRect()`) | Haiku `headers/os/interface/StatusBar.h:13` (`BStatusBar`) | **keep** — `NotificationView` composites everything with animated per-notification `alpha` onto a single glass surface; a child `BStatusBar` would not share the fade alpha cleanly. |
| `distro/login/LoginView.cpp:70-125` — `BadgeView` hand-draws a rounded pill badge (`FillRoundRect()`) for `@login` | No pill/badge class in `distro/ui/` (duplicated in `AccountsModule.cpp:229-255` and `ActionCard.cpp:577`) | **new shared call** — add a shared badge/pill helper or view to `libr5ui.so`. |
| `distro/login/SignInLook.h:78-105` — `AvatarView` wraps `r5_avatar_draw()` in a fixed-size `BView` | `distro/ui/R5UI.h:67` (`r5_avatar_draw()`) and `distro/ui/R5IconView.h:39` (`BIconView`) | **keep** — already delegates all drawing to `r5_avatar_draw()`; `BIconView` shows a raw bitmap without the highlighted avatar ring/silhouette. |

### Kits and libraries

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/wifi/lib/WiFiConnectWindow.cpp:48-115` — `ConnectHeader` hand-draws a dialog header (icon/glyph + bold title + muted subtitle on glass) | `distro/ui/PageHeader.h:38` (`BAppearanceKit::BPageHeader`) | **partly** — `BPageHeader` puts the icon on the right inside a `BCard`, whereas `ConnectHeader` puts a live `r5_level_glyph_draw()` on the left on glass; could share layout/colours or keep with `mix_color()` (Pattern 3). |

### Settings

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/settings/AccountsModule.cpp:171-275` — `AccountItem` subclasses `BAppearanceKit::BUserListItem` and then completely overrides `DrawItem()` to re-draw the background, avatar, role pill, bold name, and subtitle by hand | `distro/ui/UserListItem.h:36` (`BAppearanceKit::BUserListItem`) | **replace** — extend `BUserListItem` (e.g. disabled veil / role pill option) instead of bypassing its `DrawItem()` completely. |
| `distro/settings/AccountDialogs.cpp:437-610` — `AccountWrapLabel` hand-builds a multi-line word-wrapping label `BView` with `_Lines()` and `GetHeightForWidth()` | Haiku `headers/os/interface/TextView.h:46` (`BTextView`, non-editable, `SetWordWrap(true)`) | **replace** — Haiku's read-only `BTextView` (used by `BAlert` and `BAboutPanel`) already handles word wrap, height-for-width, and fonts. |
| `distro/settings/ThemeModule.cpp:262-300` — `ThemeCards` hand-draws a row of selectable preview cards with a dashed "Save as theme…" end card | `distro/ui/CardStrip.h:47` (`BAppearanceKit::BCardStrip`, which added `SetEndAction()` specifically modeled on Theme's end card per `docs/LIBR5.md:439`) | **partly** — `ThemeCards` wraps into a 5-column grid rather than a single scrolling strip; either adopt `BCardStrip` or add wrap mode to `BCardStrip` so card chrome and end-card drawing are not duplicated. |
| `distro/settings/InformationModule.cpp:541,726-770` — `InfoTile` subclasses `BCard` but overrides `Draw()` to manually paint `FillRoundRect()`/`StrokeRoundRect()` with the same corner radius and border as `BCard::Draw()` | `distro/ui/Card.h:40` (`BAppearanceKit::BCard`) | **partly** — duplicates `BCard::Draw()`'s border and radius just for a lighter tile fill; `BCard` could either be called via `BCard::Draw()` or accept a fill tint. |
| `distro/settings/AccountDialogs.cpp:646-730` — `TypeChoice` hand-draws two side-by-side selectable rounded cards with bold title + subtitle | `distro/ui/CardStrip.h:47` (`BCardStrip`) and `distro/ui/SegmentedControl.h:47` (`BSegmentedControl`) | **partly** — neither `BSegmentedControl` (single line) nor `BCardStrip` (picture slot) matches a two-line text-only choice pair; keep unless a second dialog needs two-line option cards. |
| `distro/settings/NetworkPage.h:81-91` (`LinkControl`) and `distro/settings/InformationModule.cpp:1052-1105` (`FooterLine` link, plus `Rename…` link) — hand-drawn clickable underlined/accent text links | No link control in `distro/ui/` or Haiku `headers/os/interface/` | **new shared call** — consolidate the Settings link controls into one shared `BAppearanceKit::BLinkControl` (or `BLinkView`) in `libr5ui.so`. |

### Other programs

| R5 code (file:line, what it does) | what already exists (file:line or header) | verdict |
|---|---|---|
| `distro/apps/cpuinfo/CPUInfoWindow.cpp:139-160` — `GlassSectionCard` subclasses `BCard` to hand-draw a semi-transparent rounded glass card (`face.alpha = 110`, `border.alpha = 170`, `FillRoundRect`/`StrokeRoundRect`), matching About R5's `SysInfoView` | `distro/ui/Card.h:34-40` (`BAppearanceKit::BCard`) and `distro/ui/WindowEffects.h` (`set_window_glass()`) | **new shared call** — add a `B_CARD_GLASS` style to `BCard` in `libr5ui.so` instead of overriding `Draw()` in each glass window. |
| `distro/apps/aomi/ServoContentView.cpp:1485-1540` — hand-draws an error card (`FillRoundRect` + `StrokeRoundRect` + bold title + body lines) directly in `Draw()` | `distro/ui/Card.h:40` (`BAppearanceKit::BCard`) and `distro/ui/Note.h:37` (`BAppearanceKit::BNote`) | **partly** — `ServoContentView` is a canvas view that swaps between the web surface and an error screen, so a child card or `BNote` shown on error would avoid hand-drawing card chrome and fixed-line wrapping. |

**Pattern 4 total:** 12 places (2 `replace`, 5 `partly`, 3 `new shared call`, 2 `keep`).

---

## Shared calls that are missing

Helpers written in three or more places across R5 code that have no shared implementation yet:

1. **Font-scaled UI metric helper** — **`libr5ui.so`** (`<R5UI.h>`)
   - Written in **27+ R5 files** (12 inside `distro/ui/` alone, 6 in `distro/settings/`, 6 in `distro/apps/`, plus `login`, `notifications`, `bluetooth/lib`, `game/lib`).
   - Also suffers from an active divisor split (`be_plain_font->Size() / 12.0f` vs `/ 13.0f`). One shared call (e.g. `r5_ui_scale()` / `r5_ui_px(float)`) fixes both duplication and inconsistent scaling.

2. **Non-UI atomic file replace (`temp` + `fsync` + `rename`, with optional mode/owner)** — **`libr5admin.so`** (or a small core non-UI helper library)
   - Written in **12+ places** outside `libr5ui.so` (`R5OutputHWInterface.cpp`, `SkiaGpu.cpp`, `BluetoothServer.cpp`, `LEManager.cpp`, `LocalDeviceImpl.cpp`, `AudioSettings.cpp`, `power_policy.cpp`, `NetServer.cpp`, `SealedData.cpp`, `AccountAdmin.cpp`, plus PR #5006's `R5Archive.cpp` and `SLAACClient.cpp`).
   - `r5_replace_file()` (`distro/ui/R5UI.h:131`) lives in `libr5ui.so` and has no mode/`O_NOFOLLOW` parameter, so system services and non-UI kits cannot link or use it.

3. **Word-wrapping line breaker** — **`libr5ui.so`** (`<R5UI.h>`)
   - Written in **4 places**: `distro/ui/Note.cpp:46` (`wrap_lines()`), `distro/ui/ActionCard.cpp:59` (`wrap_two()`), `distro/settings/AccountDialogs.cpp:498` (`AccountWrapLabel::_Lines()`), and `distro/notifications/NotificationView.cpp:568,949`.

4. **Rounded pill / status badge drawing** — **`libr5ui.so`** (`<R5UI.h>` or `<BadgeView.h>`)
   - Written in **3 places**: `distro/login/LoginView.cpp:70-125` (`BadgeView`), `distro/settings/AccountsModule.cpp:229-255` (role pill), and `distro/ui/ActionCard.cpp:577` (tag pills).

5. **Clickable text link control** — **`libr5ui.so`** (`BAppearanceKit::BLinkControl`)
   - Written in **3+ places** across Settings: `distro/settings/NetworkPage.h:81` (`LinkControl`), `distro/settings/InformationModule.cpp:1052` (`FooterLine`), and the `Rename…` link in `InformationModule.cpp`.

6. **Glass card style (`B_CARD_GLASS`)** — **`libr5ui.so`** (`<Card.h>`)
   - Hand-drawn in `distro/apps/cpuinfo/CPUInfoWindow.cpp:139-160` (`GlassSectionCard`), About R5 (`SysInfoView`), and `distro/wifi/lib/WiFiConnectWindow.cpp:48` (`ConnectHeader`). Adding `B_CARD_GLASS` to `BAppearanceKit::card_style` avoids subclassing `BCard` just to override `Draw()`.
