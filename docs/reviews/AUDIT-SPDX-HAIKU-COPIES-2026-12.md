<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Full SPDX Audit of Haiku Copies in `distro/` (December 2026)

- **Audited revision:** `origin/main` @ `6ad037b049b5d7f9d08181e11a1babc41a07211f`
- **Primary upstream Haiku tree (`haiku/`):** `cac14b157339` (fallback where closer: initial import `e07b3da53f`, `upstream/master` `c8998989a8b1`)
- **Scope:** Every Haiku copy in `distro/` discovered by merging all three methods: (1) Haiku/Be/OpenBeOS/contributor copyright headers and `SPDX-SnippetBegin`/`End` markers, (2) direct/path/filename/content matching against `haiku/` and Jamfile `SubDir HAIKU_TOP`, and (3) copy mappings in `scripts/apply-*.py` and `scripts/apply-overlay.sh`.
- **Policy reference:** `AGENTS.md` ("Licensing", "Overlays and native source") and `scripts/check-pr-policy.py` (`snippet_cover()`, `added_lines()`, `code_line_flags()`).
- **Mode:** Review only. No source files were modified.

## Totals per verdict

| Verdict | Count |
|---|---:|
| `clean` | 489 |
| `needs marking` | 555 |
| `needs header fix` | 29 |
| `original not found` | 66 |
| `not reached` | 0 |
| **Total audited Haiku copies & candidates** | **1139** |

Breakdown of non-clean findings:
- **`needs marking` (555 files):**
  - 391 files have R5 code hunks outside any `SPDX-SnippetBegin`/`SPDX-SnippetEnd` block.
  - 15 files have broken snippet markers (nested `Begin`, stray `End`, or missing `SPDX-SnippetCopyrightText`/`SPDX-License-Identifier`).
  - 262 files have unchanged original Haiku code lines sitting inside an R5 snippet (163 of those have 0 unmarked hunks and 0 broken markers, i.e., *only* Haiku-inside-snippet issues).
- **`needs header fix` (29 files):**
  - 19 files are **new 2026 R5 files** that mistakenly carry a `Copyright 2026, Haiku, Inc.` header instead of an R5 MIT header.
  - 10 files are **Haiku copies** whose original header was missing, altered, or overwritten (e.g., copyright year bumped to 2026 or authors dropped).
- **`original not found` (66 files):**
  - 54 files are under `distro/print/pdfwriter/` (imported from the HaikuArchives/OpenBeOS PDF Writer add-on, which is not in this repository's `haiku/` tree).
  - 12 other files carry Haiku/Be/contributor notices or snippets without a matching file in `haiku/`.
- **Excluded non-Haiku files:** 692 verified non-Haiku text files (R5-native files, third-party code such as `libsmb2`, `escpr`, `libharu`, `rtsx`, `mt7922wifi`, `vk_icd.h`, ArtCraft/WordCraft snippets in `writan`/`doc`, patches, and intentional GPL artwork/VirtualBox), plus 355 files under `distro/third_party/` and `distro/fonts/` and 201 binary files.

## Key findings highlights

### 1. Broken snippet markers

- `distro/bluetooth/server/BluetoothServer.cpp`: L615: SPDX-SnippetBegin inside the block that starts on line 612; L728: SPDX-SnippetEnd without a SPDX-SnippetBegin before it; L790: SPDX-SnippetBegin inside the block that starts on line 767; L1152: SPDX-SnippetEnd without a SPDX-SnippetBegin before it
- `distro/bluetooth/server/LocalDeviceImpl.cpp`: L415: SPDX-SnippetBegin inside the block that starts on line 380; L455: SPDX-SnippetEnd without a SPDX-SnippetBegin before it
- `distro/desktop/src/servers/app/Desktop.cpp`: L1146: SPDX-SnippetBegin inside the block that starts on line 1026; L1260: SPDX-SnippetEnd without a SPDX-SnippetBegin before it
- `distro/kernel/src/add-ons/kernel/busses/usb/ehci.cpp`: L9: snippet 9-14 missing SPDX-SnippetCopyrightText / SPDX-FileCopyrightText
- `distro/kernel/src/add-ons/kernel/busses/usb/ohci.cpp`: L11: snippet 11-17 missing SPDX-SnippetCopyrightText / SPDX-FileCopyrightText
- `distro/kernel/src/add-ons/kernel/busses/usb/uhci.cpp`: L10: snippet 10-14 missing SPDX-SnippetCopyrightText / SPDX-FileCopyrightText
- `distro/kernel/src/add-ons/kernel/file_systems/exfat/Volume.cpp`: L619: SPDX-SnippetBegin inside the block that starts on line 567; L848: SPDX-SnippetEnd without a SPDX-SnippetBegin before it
- `distro/login/LoginView.cpp`: L749: SPDX-SnippetBegin inside the block that starts on line 11; L851: SPDX-SnippetEnd without a SPDX-SnippetBegin before it
- `distro/notifications/NotificationWindow.cpp`: L438: SPDX-SnippetBegin inside the block that starts on line 397; L524: SPDX-SnippetEnd without a SPDX-SnippetBegin before it
- `distro/rest/data/launch/user`: L100: SPDX-SnippetBegin inside the block that starts on line 93; L112: SPDX-SnippetEnd without a SPDX-SnippetBegin before it
- `distro/rest/src/apps/networkstatus/NetworkStatusView.cpp`: L67: SPDX-SnippetBegin inside the block that starts on line 60; L75: SPDX-SnippetEnd without a SPDX-SnippetBegin before it
- `distro/rest/src/servers/app/ServerApp.cpp`: L150: SPDX-SnippetBegin inside the block that starts on line 146; L193: SPDX-SnippetEnd without a SPDX-SnippetBegin before it
- `distro/rest/src/servers/input/InputServer.cpp`: L82: SPDX-SnippetBegin inside the block that starts on line 76; L100: SPDX-SnippetEnd without a SPDX-SnippetBegin before it
- `distro/rest/src/servers/net/DHCPClient.cpp`: L158: snippet 158-167 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L210: snippet 210-220 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L226: snippet 226-248 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L269: snippet 269-287 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L292: snippet 292-298 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L322: snippet 322-328 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L333: snippet 333-339 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L344: snippet 344-350 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L363: snippet 363-369 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L377: snippet 377-383 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L422: snippet 422-432 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L439: snippet 439-445 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L463: snippet 463-468 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L485: snippet 485-490 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L501: snippet 501-523 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L587: snippet 587-602 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L615: snippet 615-621 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L748: snippet 748-754 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1000: snippet 1000-1019 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1055: snippet 1055-1060 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1083: snippet 1083-1099 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1113: snippet 1113-1119 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1131: snippet 1131-1166 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1174: snippet 1174-1189 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1234: snippet 1234-1239 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1258: snippet 1258-1270 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1277: snippet 1277-1282 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1288: snippet 1288-1296 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1311: snippet 1311-1323 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1329: snippet 1329-1334 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1340: snippet 1340-1351 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1357: snippet 1357-1363 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1369: snippet 1369-1375 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1382: snippet 1382-1394 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1399: snippet 1399-1408 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1414: snippet 1414-1425 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1435: snippet 1435-1473 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1529: snippet 1529-1534 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1545: snippet 1545-1550 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.)
- `distro/rest/src/servers/net/DHCPClient.h`: L22: snippet 22-27 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L63: snippet 63-73 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.)

### 2. New R5 files wrongly carrying a Haiku header

These 19 files were written in 2026 for R5 (no upstream Haiku original exists), yet carry `Copyright 2026, Haiku, Inc.` (and several also wrap their own R5 code in R5 snippets). Replace the header with `SPDX-FileCopyrightText: 2026 R5 Operating System Contributors` + `SPDX-License-Identifier: MIT` and remove redundant R5 snippets:

- `distro/desktop/src/kits/tracker/NetworkSharesSettings.cpp` (also remove 5 redundant R5 snippets)
- `distro/desktop/src/kits/tracker/NetworkSharesSettings.h` (also remove 3 redundant R5 snippets)
- `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/InputReadyLine.cpp`
- `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/InputReadyLine.h`
- `distro/kernel/src/tests/system/libroot/posix/string/memcpy_test.cpp`
- `distro/network/wlan/mt7922wifi/glue.c`
- `distro/power/server/power_policy.cpp` (also remove 11 redundant R5 snippets)
- `distro/power/server/power_policy.h` (also remove 2 redundant R5 snippets)
- `distro/smb/src/add-ons/kernel/file_systems/smbfs/Connection.cpp`
- `distro/smb/src/add-ons/kernel/file_systems/smbfs/Connection.h`
- `distro/smb/src/add-ons/kernel/file_systems/smbfs/StatCache.cpp`
- `distro/smb/src/add-ons/kernel/file_systems/smbfs/StatCache.h`
- `distro/smb/src/add-ons/kernel/file_systems/smbfs/smbfs.cpp` (also remove 4 redundant R5 snippets)
- `distro/smb/src/libs/libsmb2/config.h`
- `distro/smb/src/servers/mount/NetworkShares.cpp` (also remove 3 redundant R5 snippets)
- `distro/smb/src/servers/mount/NetworkShares.h`
- `distro/wifi/app/WiFi.cpp`
- `distro/wifi/app/WiFiWindow.cpp`
- `distro/wifi/app/WiFiWindow.h`

### 3. Haiku copies with missing or altered headers

- `distro/app_server/skia/SkiaPainter.cpp` (original: `haiku/src/servers/app/drawing/Painter/Painter.cpp` @ `cac14b1573`): header `changed` — original copyright altered/lost: Copyright 2009, Christian Packmann.; Copyright 2008, Andrej Spielmann <andrej.spielmann@seh.ox.ac.uk>.; Copyright 2005-2014, Stephan Aßmus <superstippi@gmx.de>.
- `distro/app_server/skia/SkiaPainter.h` (original: `haiku/src/servers/app/drawing/Painter/Painter.h` @ `cac14b1573`): header `missing` — original copyright missing (replaced/removed): Copyright 2005-2007, Stephan Aßmus <superstippi@gmx.de>.; Copyright 2008, Andrej Spielmann <andrej.spielmann@seh.ox.ac.uk>.; Copyright 2015, Julian Harnath <julian.harnath@rwth-aachen.de>
- `distro/bluetooth/app/Jamfile` (original: `haiku/src/preferences/bluetooth/Jamfile` @ `cac14b1573`): header `changed` — original had no copyright header; copy added R5-only file copyright header
- `distro/media/src/add-ons/media/media-add-ons/mixer/Interpolate.cpp` (original: `haiku/src/add-ons/media/media-add-ons/mixer/Interpolate.cpp` @ `cac14b1573`): header `changed` — original copyright altered/lost: Copyright 2010-2014 Haiku, inc.
- `distro/print/pdfwriter/BlockingWindow.h` (original: `haiku/headers/libs/print/libprint/BlockingWindow.h` @ `cac14b1573`): header `changed` — original copyright altered/lost: Copyright (c) 2002 Haiku.
- `distro/print/pdfwriter/MarginView.h` (original: `haiku/headers/libs/print/libprint/MarginView.h` @ `cac14b1573`): header `changed` — original copyright altered/lost: Copyright (c) 2002 Haiku.
- `distro/print/pdfwriter/PageSetupWindow.cpp` (original: `haiku/src/add-ons/print/drivers/preview/PageSetupWindow.cpp` @ `cac14b1573`): header `changed` — original copyright altered/lost: Copyright 2003-2009, Haiku, Inc. All rights reserved.
- `distro/print/pdfwriter/PictureIterator.cpp` (original: `haiku/src/kits/print/PictureIterator.cpp` @ `cac14b1573`): header `changed` — original copyright altered/lost: Copyright (c) 2001, 2002 Haiku.
- `distro/print/pdfwriter/PictureIterator.h` (original: `haiku/headers/private/print/PictureIterator.h` @ `cac14b1573`): header `changed` — original copyright altered/lost: Copyright (c) 2001, 2002 Haiku.
- `distro/print/pdfwriter/PrintUtils.h` (original: `haiku/headers/libs/print/libprint/PrintUtils.h` @ `cac14b1573`): header `changed` — original copyright altered/lost: Copyright (c) 2001 - 2008 Haiku.

### 4. GPL and non-MIT notes

- **Intentional GPL (not counted as findings):** `distro/vbox-guest/` (VirtualBox Guest Additions, GPL-3.0-only), `distro/artwork/` (R5 brand/artwork, GPL-3.0-or-later), and GPL-3.0-or-later icon artwork snippets in `distro/rest/src/apps/aboutsystem/AboutSystem.rdef`, `distro/apps/aomi/Aomi.rdef`, and `distro/apps/writan/Writan.rdef`.
- **GPL Haiku copies (39 files in table):** Primarily `distro/rest/src/add-ons/kernel/file_systems/ntfs/` (NTFS-3G, GPL-2.0-or-later, kept as GPL-2.0-or-later; R5 snippets in `lowntfs.c`, `lowntfs.h`, `mkntfs.c` are MIT, which is compatible with GPL-2.0-or-later) and `distro/rest/src/add-ons/translators/sgi/SGIImage.h` (GPL, MIT snippet). No GPL code was found pasted into an MIT file.

## Table of every Haiku copy in `distro/`

| Path in `distro/` | Original path | Rev | R5 hunks | Unmarked hunks | Header | Verdict |
|---|---|---|---:|---:|---|---|
| `distro/app_server/AccelerantHWInterface.cpp` | `haiku/src/servers/app/drawing/interface/local/AccelerantHWInterface.cpp` | `cac14b1573` | 21 | 5 | ok | `needs marking` |
| `distro/app_server/AccelerantHWInterface.h` | `haiku/src/servers/app/drawing/interface/local/AccelerantHWInterface.h` | `cac14b1573` | 4 | 1 | ok | `needs marking` |
| `distro/app_server/AppServer.cpp` | `haiku/src/servers/app/AppServer.cpp` | `cac14b1573` | 19 | 6 | ok | `needs marking` |
| `distro/app_server/OffscreenWindow.cpp` | `haiku/src/servers/app/OffscreenWindow.cpp` | `cac14b1573` | 3 | 1 | ok | `needs marking` |
| `distro/app_server/ServerBitmap.cpp` | `haiku/src/servers/app/ServerBitmap.cpp` | `cac14b1573` | 6 | 5 | ok | `needs marking` |
| `distro/app_server/ServerBitmap.h` | `haiku/src/servers/app/ServerBitmap.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/app_server/ServerConfig.h` | `haiku/src/servers/app/ServerConfig.h` | `cac14b1573` | 5 | 4 | ok | `needs marking` |
| `distro/app_server/ServerFont.h` | `haiku/src/servers/app/ServerFont.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/app_server/agg-Jamfile` | `haiku/src/libs/agg/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/app_server/app_server-Jamfile` | `haiku/src/servers/app/Jamfile` | `cac14b1573` | 3 | 1 | ok | `needs marking` |
| `distro/app_server/drawing/AlphaMask.cpp` | `haiku/src/servers/app/drawing/AlphaMask.cpp` | `cac14b1573` | 14 | 1 | ok | `needs marking` |
| `distro/app_server/drawing/AlphaMask.h` | `haiku/src/servers/app/drawing/AlphaMask.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/app_server/drawing/DrawingEngine.h` | `haiku/src/servers/app/drawing/DrawingEngine.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/app_server/drawing/HWInterface.cpp` | `haiku/src/servers/app/drawing/HWInterface.cpp` | `cac14b1573` | 8 | 0 | ok | `clean` |
| `distro/app_server/drawing/HWInterface.h` | `haiku/src/servers/app/drawing/HWInterface.h` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/app_server/drawing/Jamfile` | `haiku/src/servers/app/drawing/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/app_server/drawing/Painter/Jamfile` | `haiku/src/servers/app/drawing/Painter/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/app_server/drawing/Painter/Painter.cpp` | `haiku/src/servers/app/drawing/Painter/Painter.cpp` | `cac14b1573` | 11 | 0 | ok | `clean` |
| `distro/app_server/drawing/Painter/bitmap_painter/DrawBitmapBilinear.h` | `haiku/src/servers/app/drawing/Painter/bitmap_painter/DrawBitmapBilinear.h` | `cac14b1573` | 6 | 6 | ok | `needs marking` |
| `distro/app_server/drawing/drawing_support.h` | `haiku/src/servers/app/drawing/drawing_support.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/app_server/font/FontCache.cpp` | `haiku/src/servers/app/font/FontCache.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/app_server/font/FontCacheEntry.cpp` | `haiku/src/servers/app/font/FontCacheEntry.cpp` | `cac14b1573` | 10 | 1 | ok | `needs marking` |
| `distro/app_server/font/FontStyle.cpp` | `haiku/src/servers/app/font/FontStyle.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/app_server/font/FontStyle.h` | `haiku/src/servers/app/font/FontStyle.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/app_server/local-Jamfile` | `haiku/src/servers/app/drawing/interface/local/Jamfile` | `cac14b1573` | 4 | 3 | ok | `needs marking` |
| `distro/app_server/skia/SkiaPainter.cpp` | `haiku/src/servers/app/drawing/Painter/Painter.cpp` | `cac14b1573` | 157 | 122 | changed | `needs header fix` |
| `distro/app_server/skia/SkiaPainter.h` | `haiku/src/servers/app/drawing/Painter/Painter.h` | `cac14b1573` | 31 | 27 | missing | `needs header fix` |
| `distro/apps/devicemanager/DeviceModel.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/apps/terminal/src/apps/terminal/TermView.cpp` | `haiku/src/apps/terminal/TermView.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/apps/text_search/src/apps/text_search/Grepper.cpp` | `haiku/src/apps/text_search/Grepper.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/apps/vulkanteapot/VulkanTeapot.rdef` | `haiku/src/apps/glteapot/GLTeapot.rdef` | `cac14b1573` | 6 | 5 | ok | `needs marking` |
| `distro/apps/webpositive/src/apps/webpositive/BrowserWindow.cpp` | `haiku/src/apps/webpositive/BrowserWindow.cpp` | `cac14b1573` | 3 | 2 | ok | `needs marking` |
| `distro/archive/src/add-ons/tracker/zipomatic/Jamfile` | `haiku/src/add-ons/tracker/zipomatic/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/archive/src/add-ons/tracker/zipomatic/ZipOMatic.cpp` | `haiku/src/add-ons/tracker/zipomatic/ZipOMatic.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/archive/src/add-ons/tracker/zipomatic/ZipOMaticMisc.h` | `haiku/src/add-ons/tracker/zipomatic/ZipOMaticMisc.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/archive/src/add-ons/tracker/zipomatic/ZipOMaticWindow.cpp` | `haiku/src/add-ons/tracker/zipomatic/ZipOMaticWindow.cpp` | `cac14b1573` | 21 | 0 | ok | `needs marking` |
| `distro/archive/src/add-ons/tracker/zipomatic/ZipOMaticWindow.h` | `haiku/src/add-ons/tracker/zipomatic/ZipOMaticWindow.h` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/archive/src/add-ons/tracker/zipomatic/ZipperThread.cpp` | `haiku/src/add-ons/tracker/zipomatic/ZipperThread.cpp` | `cac14b1573` | 32 | 0 | ok | `needs marking` |
| `distro/archive/src/add-ons/tracker/zipomatic/ZipperThread.h` | `haiku/src/add-ons/tracker/zipomatic/ZipperThread.h` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/bluetooth/app/Jamfile` | `haiku/src/preferences/bluetooth/Jamfile` | `cac14b1573` | 3 | 2 | changed | `needs header fix` |
| `distro/bluetooth/headers/os/bluetooth/RemoteDevice.h` | `haiku/headers/os/bluetooth/RemoteDevice.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/bluetooth/headers/private/bluetooth/bluetoothserver_p.h` | `haiku/headers/private/bluetooth/bluetoothserver_p.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/bluetooth/headers/private/bluetooth/btCoreData.h` | `haiku/headers/private/bluetooth/btCoreData.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/bluetooth/kit/RemoteDevice.cpp` | `haiku/src/kits/bluetooth/RemoteDevice.cpp` | `cac14b1573` | 10 | 0 | ok | `needs marking` |
| `distro/bluetooth/server/BluetoothServer.cpp` | `haiku/src/servers/bluetooth/BluetoothServer.cpp` | `cac14b1573` | 49 | 10 | ok | `needs marking` |
| `distro/bluetooth/server/BluetoothServer.h` | `haiku/src/servers/bluetooth/BluetoothServer.h` | `cac14b1573` | 8 | 1 | ok | `needs marking` |
| `distro/bluetooth/server/Debug.h` | `haiku/src/servers/bluetooth/Debug.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/DeskbarReplicant.cpp` | `haiku/src/servers/bluetooth/DeskbarReplicant.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/DeskbarReplicant.h` | `haiku/src/servers/bluetooth/DeskbarReplicant.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/DeviceManager.cpp` | `haiku/src/servers/bluetooth/DeviceManager.cpp` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/bluetooth/server/DeviceManager.h` | `haiku/src/servers/bluetooth/DeviceManager.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/HCIControllerAccessor.cpp` | `haiku/src/servers/bluetooth/HCIControllerAccessor.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/HCIControllerAccessor.h` | `haiku/src/servers/bluetooth/HCIControllerAccessor.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/HCIDelegate.h` | `haiku/src/servers/bluetooth/HCIDelegate.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/HCITransportAccessor.cpp` | `haiku/src/servers/bluetooth/HCITransportAccessor.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/HCITransportAccessor.h` | `haiku/src/servers/bluetooth/HCITransportAccessor.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/Jamfile` | `haiku/src/servers/bluetooth/Jamfile` | `cac14b1573` | 6 | 5 | ok | `needs marking` |
| `distro/bluetooth/server/LocalDeviceHandler.cpp` | `haiku/src/servers/bluetooth/LocalDeviceHandler.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/LocalDeviceHandler.h` | `haiku/src/servers/bluetooth/LocalDeviceHandler.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/bluetooth/server/LocalDeviceImpl.cpp` | `haiku/src/servers/bluetooth/LocalDeviceImpl.cpp` | `cac14b1573` | 82 | 5 | ok | `needs marking` |
| `distro/bluetooth/server/LocalDeviceImpl.h` | `haiku/src/servers/bluetooth/LocalDeviceImpl.h` | `cac14b1573` | 7 | 0 | ok | `clean` |
| `distro/bluetooth/server/SDPClient.cpp` | `haiku/src/servers/bluetooth/SDPClient.cpp` | `cac14b1573` | 23 | 2 | ok | `needs marking` |
| `distro/bluetooth/server/SDPClient.h` | `haiku/src/servers/bluetooth/SDPClient.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/bluetooth/server/SDPServer.cpp` | `haiku/src/servers/bluetooth/SDPServer.cpp` | `cac14b1573` | 8 | 1 | ok | `needs marking` |
| `distro/bluetooth/server/SDPServer.h` | `haiku/src/servers/bluetooth/SDPServer.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/bluetooth/server/bluetooth_server.rdef` | `haiku/src/servers/bluetooth/bluetooth_server.rdef` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/boot/arch/x86/arch_cpu.cpp` | `haiku/build/jam/ArchitectureRules` | `cac14b1573` | 17 | 10 | ok | `needs marking` |
| `distro/boot/bios_ia32/cpu.cpp` | `haiku/build/jam/ArchitectureRules` | `cac14b1573` | 11 | 10 | ok | `needs marking` |
| `distro/boot/bios_ia32/smp.cpp` | `haiku/src/system/boot/platform/bios_ia32/smp.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/boot/platform/generic/video_splash.cpp` | `haiku/src/system/boot/platform/generic/video_splash.cpp` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/debugger/GraphicalUserInterface.cpp` | `haiku/src/apps/debugger/user_interface/gui/GraphicalUserInterface.cpp` | `cac14b1573` | 4 | 3 | ok | `needs marking` |
| `distro/debugger/TeamDebugger.cpp` | `haiku/src/kits/debugger/controllers/TeamDebugger.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/desktop/build/jam/packages/Haiku` | `haiku/build/jam/packages/Haiku` | `cac14b1573` | 22 | 16 | ok | `needs marking` |
| `distro/desktop/build/jam/packages/HaikuExtras` | `haiku/build/jam/packages/HaikuExtras` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/headers/private/interface/MenuPrivate.h` | `haiku/headers/private/interface/MenuPrivate.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/add-ons/control_look/BeControlLook/BeControlLook.cpp` | `haiku/src/add-ons/control_look/BeControlLook/BeControlLook.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/add-ons/control_look/FlatControlLook/FlatControlLook.cpp` | `haiku/src/add-ons/control_look/FlatControlLook/FlatControlLook.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/add-ons/control_look/Jamfile` | `haiku/src/add-ons/control_look/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/add-ons/decorators/Jamfile` | `haiku/src/add-ons/decorators/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/BarApp.cpp` | `haiku/src/apps/deskbar/BarApp.cpp` | `upstream/c8998989a8` | 61 | 3 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/BarApp.h` | `haiku/src/apps/deskbar/BarApp.h` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/BarMenuBar.cpp` | `haiku/src/apps/deskbar/BarMenuBar.cpp` | `cac14b1573` | 8 | 2 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/BarMenuBar.h` | `haiku/src/apps/deskbar/BarMenuBar.h` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/BarMenuTitle.cpp` | `haiku/src/apps/deskbar/BarMenuTitle.cpp` | `cac14b1573` | 5 | 1 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/BarMenuTitle.h` | `haiku/src/apps/deskbar/BarMenuTitle.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/BarSettings.h` | `haiku/src/apps/deskbar/BarSettings.h` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/BarView.cpp` | `haiku/src/apps/deskbar/BarView.cpp` | `upstream/c8998989a8` | 18 | 1 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/BarView.h` | `haiku/src/apps/deskbar/BarView.h` | `cac14b1573` | 6 | 1 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/BarWindow.cpp` | `haiku/src/apps/deskbar/BarWindow.cpp` | `cac14b1573` | 14 | 2 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/BarWindow.h` | `haiku/src/apps/deskbar/BarWindow.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/DeskbarMenu.cpp` | `haiku/src/apps/deskbar/DeskbarMenu.cpp` | `cac14b1573` | 24 | 1 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/DeskbarMenu.h` | `haiku/src/apps/deskbar/DeskbarMenu.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/ExpandoMenuBar.cpp` | `haiku/src/apps/deskbar/ExpandoMenuBar.cpp` | `cac14b1573` | 35 | 4 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/ExpandoMenuBar.h` | `haiku/src/apps/deskbar/ExpandoMenuBar.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/InlineScrollView.cpp` | `haiku/src/apps/deskbar/InlineScrollView.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/Jamfile` | `haiku/src/apps/deskbar/Jamfile` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/ShowHideMenuItem.cpp` | `haiku/src/apps/deskbar/ShowHideMenuItem.cpp` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/StatusView.cpp` | `haiku/src/apps/deskbar/StatusView.cpp` | `cac14b1573` | 36 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/StatusView.h` | `haiku/src/apps/deskbar/StatusView.h` | `cac14b1573` | 7 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/TeamMenu.cpp` | `haiku/src/apps/deskbar/TeamMenu.cpp` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/TeamMenuItem.cpp` | `haiku/src/apps/deskbar/TeamMenuItem.cpp` | `cac14b1573` | 11 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/TeamMenuItem.h` | `haiku/src/apps/deskbar/TeamMenuItem.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/TimeView.cpp` | `haiku/src/apps/deskbar/TimeView.cpp` | `cac14b1573` | 15 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/TimeView.h` | `haiku/src/apps/deskbar/TimeView.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/apps/deskbar/WindowMenu.cpp` | `haiku/src/apps/deskbar/WindowMenu.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/deskbar/WindowMenuItem.cpp` | `haiku/src/apps/deskbar/WindowMenuItem.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/powerstatus/ACPIDriverInterface.cpp` | `haiku/src/apps/powerstatus/ACPIDriverInterface.cpp` | `cac14b1573` | 8 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/powerstatus/ACPIDriverInterface.h` | `haiku/src/apps/powerstatus/ACPIDriverInterface.h` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/powerstatus/Jamfile` | `haiku/src/apps/powerstatus/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/apps/powerstatus/PowerStatusView.cpp` | `haiku/src/apps/powerstatus/PowerStatusView.cpp` | `cac14b1573` | 6 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/powerstatus/PowerStatusView.h` | `haiku/src/apps/powerstatus/PowerStatusView.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/apps/processcontroller/Jamfile` | `haiku/src/apps/processcontroller/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/apps/processcontroller/ProcessController.cpp` | `haiku/src/apps/processcontroller/ProcessController.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/desktop/src/apps/processcontroller/ProcessController.h` | `haiku/src/apps/processcontroller/ProcessController.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/apps/screenshot/Screenshot.cpp` | `haiku/src/apps/screenshot/Screenshot.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/apps/screenshot/ScreenshotWindow.cpp` | `haiku/src/apps/screenshot/ScreenshotWindow.cpp` | `cac14b1573` | 14 | 6 | ok | `needs marking` |
| `distro/desktop/src/apps/screenshot/ScreenshotWindow.h` | `haiku/src/apps/screenshot/ScreenshotWindow.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/apps/softwareupdater/SoftwareUpdaterWindow.cpp` | `haiku/src/apps/softwareupdater/SoftwareUpdaterWindow.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/bin/desklink/Jamfile` | `haiku/src/bin/desklink/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/bin/desklink/MediaReplicant.cpp` | `haiku/src/bin/desklink/MediaReplicant.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/desktop/src/bin/desklink/MixerControl.cpp` | `haiku/src/bin/desklink/MixerControl.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/build/libbe/interface/Jamfile` | `haiku/src/build/libbe/interface/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/Jamfile` | `haiku/src/kits/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/app/Application.cpp` | `haiku/src/kits/app/Application.cpp` | `cac14b1573` | 3 | 1 | ok | `needs marking` |
| `distro/desktop/src/kits/app/Jamfile` | `haiku/src/kits/app/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/app/Message.cpp` | `haiku/src/kits/app/Message.cpp` | `cac14b1573` | 26 | 15 | ok | `needs marking` |
| `distro/desktop/src/kits/app/Messenger.cpp` | `haiku/src/kits/app/Messenger.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/Alert.cpp` | `haiku/src/kits/interface/Alert.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/Box.cpp` | `haiku/src/kits/interface/Box.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/Button.cpp` | `haiku/src/kits/interface/Button.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/ColorConversion.cpp` | `haiku/src/kits/interface/ColorConversion.cpp` | `cac14b1573` | 3 | 2 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/DecorInfo.cpp` | `haiku/src/kits/interface/DecorInfo.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/HaikuControlLook.cpp` | `haiku/src/kits/interface/HaikuControlLook.cpp` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/InterfaceDefs.cpp` | `haiku/src/kits/interface/InterfaceDefs.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/Jamfile` | `haiku/src/kits/interface/Jamfile` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/ListView.cpp` | `haiku/src/kits/interface/ListView.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/Menu.cpp` | `haiku/src/kits/interface/Menu.cpp` | `cac14b1573` | 21 | 1 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/MenuBar.cpp` | `haiku/src/kits/interface/MenuBar.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/MenuItem.cpp` | `haiku/src/kits/interface/MenuItem.cpp` | `cac14b1573` | 12 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/MenuPrivate.cpp` | `haiku/src/kits/interface/MenuPrivate.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/OptionPopUp.cpp` | `haiku/src/kits/interface/OptionPopUp.cpp` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/PopUpMenu.cpp` | `haiku/src/kits/interface/PopUpMenu.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/PrintJob.cpp` | `haiku/src/kits/interface/PrintJob.cpp` | `cac14b1573` | 10 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/ScrollBar.cpp` | `haiku/src/kits/interface/ScrollBar.cpp` | `cac14b1573` | 12 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/ScrollView.cpp` | `haiku/src/kits/interface/ScrollView.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/interface/SeparatorItem.cpp` | `haiku/src/kits/interface/SeparatorItem.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/SeparatorView.cpp` | `haiku/src/kits/interface/SeparatorView.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/Slider.cpp` | `haiku/src/kits/interface/Slider.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/TabView.cpp` | `haiku/src/kits/interface/TabView.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/TextInput.cpp` | `haiku/src/kits/interface/TextInput.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/TextInput.h` | `haiku/src/kits/interface/TextInput.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/TextView.cpp` | `haiku/src/kits/interface/TextView.cpp` | `cac14b1573` | 17 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/ToolTipManager.cpp` | `haiku/src/kits/interface/ToolTipManager.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/Window.cpp` | `haiku/src/kits/interface/Window.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/textview_support/TextGapBuffer.cpp` | `haiku/src/kits/interface/textview_support/TextGapBuffer.cpp` | `cac14b1573` | 16 | 0 | ok | `clean` |
| `distro/desktop/src/kits/interface/textview_support/TextGapBuffer.h` | `haiku/src/kits/interface/textview_support/TextGapBuffer.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/locale/DateTimeFormat.cpp` | `haiku/src/kits/locale/DateTimeFormat.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/kits/locale/FormattingConventions.cpp` | `haiku/src/kits/locale/FormattingConventions.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/desktop/src/kits/locale/Jamfile` | `haiku/src/kits/locale/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/locale/LocaleRoster.cpp` | `haiku/src/kits/locale/LocaleRoster.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/kits/locale/LocaleRosterData.cpp` | `haiku/src/kits/locale/LocaleRosterData.cpp` | `cac14b1573` | 8 | 0 | ok | `clean` |
| `distro/desktop/src/kits/storage/Jamfile` | `haiku/src/kits/storage/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/storage/mime/Jamfile` | `haiku/src/kits/storage/mime/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/support/Jamfile` | `haiku/src/kits/support/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/BackgroundImage.cpp` | `haiku/src/kits/tracker/BackgroundImage.cpp` | `cac14b1573` | 13 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/BackgroundImage.h` | `haiku/src/kits/tracker/BackgroundImage.h` | `cac14b1573` | 4 | 1 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/ContainerWindow.cpp` | `haiku/src/kits/tracker/ContainerWindow.cpp` | `cac14b1573` | 38 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/ContainerWindow.h` | `haiku/src/kits/tracker/ContainerWindow.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/CountView.cpp` | `haiku/src/kits/tracker/CountView.cpp` | `cac14b1573` | 13 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/CountView.h` | `haiku/src/kits/tracker/CountView.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/DeskWindow.cpp` | `haiku/src/kits/tracker/DeskWindow.cpp` | `cac14b1573` | 19 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/DeskWindow.h` | `haiku/src/kits/tracker/DeskWindow.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/DesktopPoseView.cpp` | `haiku/src/kits/tracker/DesktopPoseView.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/EntryIterator.cpp` | `haiku/src/kits/tracker/EntryIterator.cpp` | `cac14b1573` | 10 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/EntryIterator.h` | `haiku/src/kits/tracker/EntryIterator.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/FSUndoRedo.cpp` | `haiku/src/kits/tracker/FSUndoRedo.cpp` | `cac14b1573` | 23 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/FSUndoRedo.h` | `haiku/src/kits/tracker/FSUndoRedo.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/FSUtils.cpp` | `haiku/src/kits/tracker/FSUtils.cpp` | `cac14b1573` | 134 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/FilePanelPriv.cpp` | `haiku/src/kits/tracker/FilePanelPriv.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/FindPanel.cpp` | `haiku/src/kits/tracker/FindPanel.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/IconCache.cpp` | `haiku/src/kits/tracker/IconCache.cpp` | `cac14b1573` | 18 | 2 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/IconCache.h` | `haiku/src/kits/tracker/IconCache.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/Jamfile` | `haiku/src/kits/tracker/Jamfile` | `cac14b1573` | 8 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/Model.cpp` | `haiku/src/kits/tracker/Model.cpp` | `cac14b1573` | 6 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/Model.h` | `haiku/src/kits/tracker/Model.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/MountMenu.cpp` | `haiku/src/kits/tracker/MountMenu.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/NavMenu.cpp` | `haiku/src/kits/tracker/NavMenu.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/Navigator.cpp` | `haiku/src/kits/tracker/Navigator.cpp` | `cac14b1573` | 16 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/Navigator.h` | `haiku/src/kits/tracker/Navigator.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/NetworkSharesSettings.cpp` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/desktop/src/kits/tracker/NetworkSharesSettings.h` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/desktop/src/kits/tracker/OpenWithWindow.cpp` | `haiku/src/kits/tracker/OpenWithWindow.cpp` | `cac14b1573` | 11 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/Pose.cpp` | `haiku/src/kits/tracker/Pose.cpp` | `cac14b1573` | 7 | 1 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/Pose.h` | `haiku/src/kits/tracker/Pose.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/PoseList.cpp` | `haiku/src/kits/tracker/PoseList.cpp` | `cac14b1573` | 10 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/PoseList.h` | `haiku/src/kits/tracker/PoseList.h` | `cac14b1573` | 9 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/PoseView.cpp` | `haiku/src/kits/tracker/PoseView.cpp` | `cac14b1573` | 151 | 1 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/PoseView.h` | `haiku/src/kits/tracker/PoseView.h` | `cac14b1573` | 16 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/SettingsViews.cpp` | `haiku/src/kits/tracker/SettingsViews.cpp` | `cac14b1573` | 15 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/SettingsViews.h` | `haiku/src/kits/tracker/SettingsViews.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/StatusWindow.cpp` | `haiku/src/kits/tracker/StatusWindow.cpp` | `cac14b1573` | 17 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/StatusWindow.h` | `haiku/src/kits/tracker/StatusWindow.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/TextWidget.cpp` | `haiku/src/kits/tracker/TextWidget.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/TextWidget.h` | `haiku/src/kits/tracker/TextWidget.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/Thumbnails.cpp` | `haiku/src/kits/tracker/Thumbnails.cpp` | `cac14b1573` | 30 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/TitleView.cpp` | `haiku/src/kits/tracker/TitleView.cpp` | `cac14b1573` | 11 | 1 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/Tracker.cpp` | `haiku/src/kits/tracker/Tracker.cpp` | `cac14b1573` | 21 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/TrackerDefaults.h` | `haiku/src/kits/tracker/TrackerDefaults.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/TrackerSettings.cpp` | `haiku/src/kits/tracker/TrackerSettings.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/TrackerSettings.h` | `haiku/src/kits/tracker/TrackerSettings.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/TrackerSettingsWindow.cpp` | `haiku/src/kits/tracker/TrackerSettingsWindow.cpp` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/TrackerSettingsWindow.h` | `haiku/src/kits/tracker/TrackerSettingsWindow.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/Utilities.cpp` | `haiku/src/kits/tracker/Utilities.cpp` | `cac14b1573` | 14 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/ViewState.cpp` | `haiku/src/kits/tracker/ViewState.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/ViewState.h` | `haiku/src/kits/tracker/ViewState.h` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/WidgetAttributeText.cpp` | `haiku/src/kits/tracker/WidgetAttributeText.cpp` | `cac14b1573` | 13 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/WidgetAttributeText.h` | `haiku/src/kits/tracker/WidgetAttributeText.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/infowindow/GeneralInfoView.cpp` | `haiku/src/kits/tracker/infowindow/GeneralInfoView.cpp` | `cac14b1573` | 6 | 0 | ok | `needs marking` |
| `distro/desktop/src/kits/tracker/infowindow/HeaderView.cpp` | `haiku/src/kits/tracker/infowindow/HeaderView.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/kits/tracker/infowindow/InfoWindow.cpp` | `haiku/src/kits/tracker/infowindow/InfoWindow.cpp` | `cac14b1573` | 9 | 0 | ok | `needs marking` |
| `distro/desktop/src/preferences/appearance/AppearanceWindow.cpp` | `haiku/src/preferences/appearance/AppearanceWindow.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/preferences/appearance/AppearanceWindow.h` | `haiku/src/preferences/appearance/AppearanceWindow.h` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/preferences/appearance/Jamfile` | `haiku/src/preferences/appearance/Jamfile` | `cac14b1573` | 3 | 2 | ok | `needs marking` |
| `distro/desktop/src/preferences/appearance/LookAndFeelSettingsView.cpp` | `haiku/src/preferences/appearance/LookAndFeelSettingsView.cpp` | `cac14b1573` | 18 | 2 | ok | `needs marking` |
| `distro/desktop/src/preferences/appearance/LookAndFeelSettingsView.h` | `haiku/src/preferences/appearance/LookAndFeelSettingsView.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/preferences/backgrounds/BackgroundsView.cpp` | `haiku/src/preferences/backgrounds/BackgroundsView.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/preferences/backgrounds/BackgroundsView.h` | `haiku/src/preferences/backgrounds/BackgroundsView.h` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/preferences/input/InputMouse.cpp` | `haiku/src/preferences/input/InputMouse.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/preferences/input/SettingsView.cpp` | `haiku/src/preferences/input/SettingsView.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/preferences/input/SettingsView.h` | `haiku/src/preferences/input/SettingsView.h` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/servers/app/AppServer.h` | `haiku/src/servers/app/AppServer.h` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/desktop/src/servers/app/Desktop.cpp` | `haiku/src/servers/app/Desktop.cpp` | `cac14b1573` | 76 | 7 | ok | `needs marking` |
| `distro/desktop/src/servers/app/Desktop.h` | `haiku/src/servers/app/Desktop.h` | `cac14b1573` | 12 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/DesktopSettings.cpp` | `haiku/src/servers/app/DesktopSettings.cpp` | `cac14b1573` | 22 | 2 | ok | `needs marking` |
| `distro/desktop/src/servers/app/DesktopSettings.h` | `haiku/src/servers/app/DesktopSettings.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/DesktopSettingsPrivate.h` | `haiku/src/servers/app/DesktopSettingsPrivate.h` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/desktop/src/servers/app/EventDispatcher.cpp` | `haiku/src/servers/app/EventDispatcher.cpp` | `cac14b1573` | 13 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/EventDispatcher.h` | `haiku/src/servers/app/EventDispatcher.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/EventStream.cpp` | `haiku/src/servers/app/EventStream.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/desktop/src/servers/app/EventStream.h` | `haiku/src/servers/app/EventStream.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/InputManager.cpp` | `haiku/src/servers/app/InputManager.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/InputManager.h` | `haiku/src/servers/app/InputManager.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/MessageLooper.cpp` | `haiku/src/servers/app/MessageLooper.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/MessageLooper.h` | `haiku/src/servers/app/MessageLooper.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/ScreenManager.cpp` | `haiku/src/servers/app/ScreenManager.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/ServerWindow.cpp` | `haiku/src/servers/app/ServerWindow.cpp` | `cac14b1573` | 30 | 0 | ok | `needs marking` |
| `distro/desktop/src/servers/app/View.cpp` | `haiku/src/servers/app/View.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/View.h` | `haiku/src/servers/app/View.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/VirtualScreen.cpp` | `haiku/src/servers/app/VirtualScreen.cpp` | `cac14b1573` | 11 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/VirtualScreen.h` | `haiku/src/servers/app/VirtualScreen.h` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/Window.cpp` | `haiku/src/servers/app/Window.cpp` | `cac14b1573` | 45 | 2 | ok | `needs marking` |
| `distro/desktop/src/servers/app/Window.h` | `haiku/src/servers/app/Window.h` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/decorator/DecorManager.cpp` | `haiku/src/servers/app/decorator/DecorManager.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/decorator/Decorator.cpp` | `haiku/src/servers/app/decorator/Decorator.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/decorator/Decorator.h` | `haiku/src/servers/app/decorator/Decorator.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/servers/app/decorator/DefaultDecorator.cpp` | `haiku/src/servers/app/decorator/DefaultDecorator.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/desktop/src/servers/app/decorator/DefaultWindowBehaviour.cpp` | `haiku/src/servers/app/decorator/DefaultWindowBehaviour.cpp` | `cac14b1573` | 19 | 0 | ok | `needs marking` |
| `distro/desktop/src/servers/app/decorator/DefaultWindowBehaviour.h` | `haiku/src/servers/app/decorator/DefaultWindowBehaviour.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/servers/registrar/AppInfoList.cpp` | `haiku/src/servers/registrar/AppInfoList.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/servers/registrar/AppInfoList.h` | `haiku/src/servers/registrar/AppInfoList.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/servers/registrar/AuthenticationManager.cpp` | `haiku/src/servers/registrar/AuthenticationManager.cpp` | `cac14b1573` | 4 | 1 | ok | `needs marking` |
| `distro/desktop/src/servers/registrar/ClipboardHandler.cpp` | `haiku/src/servers/registrar/ClipboardHandler.cpp` | `cac14b1573` | 15 | 7 | ok | `needs marking` |
| `distro/desktop/src/servers/registrar/ClipboardHandler.h` | `haiku/src/servers/registrar/ClipboardHandler.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/servers/registrar/EventMaskWatcher.cpp` | `haiku/src/servers/registrar/EventMaskWatcher.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/desktop/src/servers/registrar/EventMaskWatcher.h` | `haiku/src/servers/registrar/EventMaskWatcher.h` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/desktop/src/servers/registrar/Jamfile` | `haiku/src/servers/registrar/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/servers/registrar/Registrar.cpp` | `haiku/src/servers/registrar/Registrar.cpp` | `cac14b1573` | 16 | 1 | ok | `needs marking` |
| `distro/desktop/src/servers/registrar/Registrar.h` | `haiku/src/servers/registrar/Registrar.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/desktop/src/servers/registrar/RosterAppInfo.cpp` | `haiku/src/servers/registrar/RosterAppInfo.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/desktop/src/servers/registrar/RosterAppInfo.h` | `haiku/src/servers/registrar/RosterAppInfo.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/desktop/src/servers/registrar/TRoster.cpp` | `haiku/src/servers/registrar/TRoster.cpp` | `cac14b1573` | 62 | 0 | ok | `needs marking` |
| `distro/desktop/src/servers/registrar/TRoster.h` | `haiku/src/servers/registrar/TRoster.h` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/game/headers/private/device/joystick_driver.h` | `haiku/headers/private/device/joystick_driver.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/game/kit/Joystick.cpp` | `haiku/src/kits/device/Joystick.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/graphics/headers/private/graphics/radeon_hd/radeon_hd.h` | `haiku/headers/private/graphics/radeon_hd/radeon_hd.h` | `cac14b1573` | 8 | 5 | ok | `needs marking` |
| `distro/graphics/src/add-ons/accelerants/radeon_hd/Jamfile` | `haiku/src/add-ons/accelerants/radeon_hd/Jamfile` | `cac14b1573` | 5 | 4 | ok | `needs marking` |
| `distro/graphics/src/add-ons/accelerants/radeon_hd/accelerant.cpp` | `haiku/src/add-ons/accelerants/radeon_hd/accelerant.cpp` | `cac14b1573` | 7 | 0 | ok | `clean` |
| `distro/graphics/src/add-ons/accelerants/radeon_hd/bios.cpp` | `haiku/src/add-ons/accelerants/radeon_hd/bios.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/graphics/src/add-ons/accelerants/radeon_hd/connector.cpp` | `haiku/src/add-ons/accelerants/radeon_hd/connector.cpp` | `cac14b1573` | 6 | 1 | ok | `needs marking` |
| `distro/graphics/src/add-ons/accelerants/radeon_hd/display.cpp` | `haiku/src/add-ons/accelerants/radeon_hd/display.cpp` | `cac14b1573` | 9 | 1 | ok | `needs marking` |
| `distro/graphics/src/add-ons/accelerants/radeon_hd/gpu.cpp` | `haiku/src/add-ons/accelerants/radeon_hd/gpu.cpp` | `cac14b1573` | 11 | 7 | ok | `needs marking` |
| `distro/graphics/src/add-ons/accelerants/radeon_hd/hooks.cpp` | `haiku/src/add-ons/accelerants/radeon_hd/hooks.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/graphics/src/add-ons/accelerants/radeon_hd/mode.cpp` | `haiku/src/add-ons/accelerants/radeon_hd/mode.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/graphics/src/add-ons/accelerants/radeon_hd/pll.cpp` | `haiku/src/add-ons/accelerants/radeon_hd/pll.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/Jamfile` | `haiku/src/add-ons/kernel/drivers/graphics/radeon_hd/Jamfile` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/device.cpp` | `haiku/src/add-ons/kernel/drivers/graphics/radeon_hd/device.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/driver.cpp` | `haiku/src/add-ons/kernel/drivers/graphics/radeon_hd/driver.cpp` | `cac14b1573` | 24 | 8 | ok | `needs marking` |
| `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/radeon_hd.cpp` | `haiku/src/add-ons/kernel/drivers/graphics/radeon_hd/radeon_hd.cpp` | `cac14b1573` | 24 | 8 | ok | `needs marking` |
| `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/radeon_hd_private.h` | `haiku/src/add-ons/kernel/drivers/graphics/radeon_hd/radeon_hd_private.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/sensors.cpp` | `haiku/src/add-ons/kernel/drivers/graphics/radeon_hd/sensors.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/jam/ArchitectureRules` | `haiku/build/jam/ArchitectureRules` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/build/config_headers/kernel_debug_config.h` | `haiku/build/config_headers/kernel_debug_config.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/build/jam/images/FloppyBootImage` | `haiku/build/jam/images/FloppyBootImage` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/headers/os/drivers/cpufreq.h` | `haiku/headers/os/drivers/cpufreq.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/arch/user_memory.h` | `haiku/headers/private/kernel/arch/user_memory.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/arch/vm.h` | `haiku/headers/private/kernel/arch/vm.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/arch/x86/arch_altcodepatch.h` | `haiku/headers/private/kernel/arch/x86/arch_altcodepatch.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/arch/x86/msi.h` | `haiku/headers/private/kernel/arch/x86/msi.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/boot/platform/generic/text_menu.h` | `haiku/headers/private/kernel/boot/platform/generic/text_menu.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/cpu.h` | `haiku/headers/private/kernel/cpu.h` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/kernel/headers/private/kernel/fs/devfs.h` | `haiku/headers/private/kernel/fs/devfs.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/ksignal.h` | `haiku/headers/private/kernel/ksignal.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/port.h` | `haiku/headers/private/kernel/port.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/thread_types.h` | `haiku/headers/private/kernel/thread_types.h` | `cac14b1573` | 9 | 3 | ok | `needs marking` |
| `distro/kernel/headers/private/kernel/vm/VMAddressSpace.h` | `haiku/headers/private/kernel/vm/VMAddressSpace.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/vm/VMTranslationMap.h` | `haiku/headers/private/kernel/vm/VMTranslationMap.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/headers/private/kernel/vm/vm.h` | `haiku/headers/private/kernel/vm/vm.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/headers/private/runtime_loader/runtime_loader.h` | `haiku/headers/private/runtime_loader/runtime_loader.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/headers/private/system/arch/x86_64/arch_real_time_data.h` | `haiku/headers/private/system/arch/x86_64/arch_real_time_data.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/headers/private/system/safemode_defs.h` | `haiku/headers/private/system/safemode_defs.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/headers/private/system/syscalls.h` | `haiku/headers/private/system/syscalls.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/bluetooth/btCoreData/BTCoreData.cpp` | `haiku/src/add-ons/kernel/bluetooth/btCoreData/BTCoreData.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/bluetooth/btCoreData/ConnectionInterface.cpp` | `haiku/src/add-ons/kernel/bluetooth/btCoreData/ConnectionInterface.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bluetooth/hci/bluetooth.cpp` | `haiku/src/add-ons/kernel/bluetooth/hci/bluetooth.cpp` | `cac14b1573` | 31 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/mmc/mmc_bus.cpp` | `haiku/src/add-ons/kernel/bus_managers/mmc/mmc_bus.cpp` | `cac14b1573` | 15 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/mmc/mmc_bus.h` | `haiku/src/add-ons/kernel/bus_managers/mmc/mmc_bus.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/bus_managers/pci/pci.cpp` | `haiku/src/add-ons/kernel/bus_managers/pci/pci.cpp` | `cac14b1573` | 11 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_dev.cpp` | `haiku/src/add-ons/kernel/bus_managers/ps2/ps2_dev.cpp` | `cac14b1573` | 8 | 8 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_dev.h` | `haiku/src/add-ons/kernel/bus_managers/ps2/ps2_dev.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_service.cpp` | `haiku/src/add-ons/kernel/bus_managers/ps2/ps2_service.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_service.h` | `haiku/src/add-ons/kernel/bus_managers/ps2/ps2_service.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_standard_mouse.cpp` | `haiku/src/add-ons/kernel/bus_managers/ps2/ps2_standard_mouse.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.cpp` | `haiku/src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.cpp` | `cac14b1573` | 22 | 21 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.h` | `haiku/src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_trackpoint.cpp` | `haiku/src/add-ons/kernel/bus_managers/ps2/ps2_trackpoint.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/usb/BusManager.cpp` | `haiku/src/add-ons/kernel/bus_managers/usb/BusManager.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/usb/Device.cpp` | `haiku/src/add-ons/kernel/bus_managers/usb/Device.cpp` | `cac14b1573` | 5 | 5 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/usb/Hub.cpp` | `haiku/src/add-ons/kernel/bus_managers/usb/Hub.cpp` | `cac14b1573` | 17 | 17 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/usb/Object.cpp` | `haiku/src/add-ons/kernel/bus_managers/usb/Object.cpp` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/usb/PhysicalMemoryAllocator.h` | `haiku/src/add-ons/kernel/bus_managers/usb/PhysicalMemoryAllocator.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/bus_managers/usb/Stack.cpp` | `haiku/src/add-ons/kernel/bus_managers/usb/Stack.cpp` | `cac14b1573` | 3 | 2 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/bus_managers/usb/usb.cpp` | `haiku/src/add-ons/kernel/bus_managers/usb/usb.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/bus_managers/usb/usb_private.h` | `haiku/src/add-ons/kernel/bus_managers/usb/usb_private.h` | `cac14b1573` | 7 | 6 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/pci/ecam/ECAMPCIControllerACPI.cpp` | `haiku/src/add-ons/kernel/busses/pci/ecam/ECAMPCIControllerACPI.cpp` | `cac14b1573` | 3 | 2 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/pci/x86/X86PCIController.cpp` | `haiku/src/add-ons/kernel/busses/pci/x86/X86PCIController.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/busses/pci/x86/X86PCIController.h` | `haiku/src/add-ons/kernel/busses/pci/x86/X86PCIController.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/busses/pci/x86/kernel_interface.cpp` | `haiku/src/add-ons/kernel/busses/pci/x86/kernel_interface.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/busses/scsi/ahci/ahci.c` | `haiku/src/add-ons/kernel/busses/scsi/ahci/ahci.c` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/scsi/ahci/ahci_port.cpp` | `haiku/src/add-ons/kernel/busses/scsi/ahci/ahci_port.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/busses/usb/ehci.cpp` | `haiku/src/add-ons/kernel/busses/usb/ehci.cpp` | `cac14b1573` | 39 | 35 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/usb/ehci.h` | `haiku/src/add-ons/kernel/busses/usb/ehci.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/usb/ehci_hardware.h` | `haiku/src/add-ons/kernel/busses/usb/ehci_hardware.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/usb/ohci.cpp` | `haiku/src/add-ons/kernel/busses/usb/ohci.cpp` | `cac14b1573` | 30 | 20 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/usb/ohci.h` | `haiku/src/add-ons/kernel/busses/usb/ohci.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/usb/uhci.cpp` | `haiku/src/add-ons/kernel/busses/usb/uhci.cpp` | `cac14b1573` | 47 | 40 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/usb/uhci.h` | `haiku/src/add-ons/kernel/busses/usb/uhci.h` | `cac14b1573` | 7 | 7 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/usb/xhci.cpp` | `haiku/src/add-ons/kernel/busses/usb/xhci.cpp` | `upstream/c8998989a8` | 69 | 34 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/usb/xhci.h` | `haiku/src/add-ons/kernel/busses/usb/xhci.h` | `cac14b1573` | 15 | 10 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/busses/usb/xhci_hardware.h` | `haiku/src/add-ons/kernel/busses/usb/xhci_hardware.h` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/Jamfile` | `haiku/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/Jamfile` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2generic.cpp` | `haiku/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2generic.cpp` | `cac14b1573` | 32 | 9 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2transactions.cpp` | `haiku/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2transactions.cpp` | `cac14b1573` | 8 | 6 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/bus/usb/usb_raw.cpp` | `haiku/src/add-ons/kernel/drivers/bus/usb/usb_raw.cpp` | `cac14b1573` | 13 | 8 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/bus/usb/usb_raw.h` | `haiku/src/add-ons/kernel/drivers/bus/usb/usb_raw.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/drivers/disk/mmc/mmc_disk.cpp` | `haiku/src/add-ons/kernel/drivers/disk/mmc/mmc_disk.cpp` | `cac14b1573` | 8 | 2 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/disk/nvme/compat/libnvme_haiku.cpp` | `haiku/src/add-ons/kernel/drivers/disk/nvme/compat/libnvme_haiku.cpp` | `cac14b1573` | 14 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/disk/nvme/compat/nvme_mem.h` | `haiku/src/add-ons/kernel/drivers/disk/nvme/compat/nvme_mem.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/drivers/disk/nvme/libnvme/nvme_ctrlr.c` | `haiku/src/add-ons/kernel/drivers/disk/nvme/libnvme/nvme_ctrlr.c` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/drivers/disk/nvme/nvme_disk.cpp` | `haiku/src/add-ons/kernel/drivers/disk/nvme/nvme_disk.cpp` | `cac14b1573` | 31 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk.cpp` | `haiku/src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk.cpp` | `cac14b1573` | 14 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/hid_shared/HIDReportItem.h` | `haiku/src/add-ons/kernel/drivers/input/hid_shared/HIDReportItem.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/drivers/input/hid_shared/JoystickProtocolHandler.cpp` | `haiku/src/add-ons/kernel/drivers/input/hid_shared/JoystickProtocolHandler.cpp` | `cac14b1573` | 8 | 2 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/hid_shared/JoystickProtocolHandler.h` | `haiku/src/add-ons/kernel/drivers/input/hid_shared/JoystickProtocolHandler.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/drivers/input/hyperv/hid/HIDDevice.h` | `haiku/src/add-ons/kernel/drivers/input/hyperv/hid/HIDDevice.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/Driver.cpp` | `haiku/src/add-ons/kernel/drivers/input/i2c_elan/Driver.cpp` | `cac14b1573` | 5 | 5 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.cpp` | `haiku/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.cpp` | `cac14b1573` | 47 | 46 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.h` | `haiku/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.h` | `cac14b1573` | 12 | 12 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/Jamfile` | `haiku/src/add-ons/kernel/drivers/input/i2c_elan/Jamfile` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/Driver.cpp` | `haiku/src/add-ons/kernel/drivers/input/i2c_hid/Driver.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.cpp` | `haiku/src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.cpp` | `cac14b1573` | 12 | 8 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.h` | `haiku/src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.h` | `cac14b1573` | 6 | 3 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/InputReadyLine.cpp` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/InputReadyLine.h` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/Jamfile` | `haiku/src/add-ons/kernel/drivers/input/i2c_hid/Jamfile` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/ProtocolHandler.cpp` | `haiku/src/add-ons/kernel/drivers/input/hid_shared/ProtocolHandler.cpp` | `cac14b1573` | 4 | 2 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/input/usb_hid/HIDDevice.cpp` | `haiku/src/add-ons/kernel/drivers/input/usb_hid/HIDDevice.cpp` | `cac14b1573` | 10 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/drivers/input/usb_hid/HIDDevice.h` | `haiku/src/add-ons/kernel/drivers/input/usb_hid/HIDDevice.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/drivers/input/usb_hid/QuirkyDevices.cpp` | `haiku/src/add-ons/kernel/drivers/input/usb_hid/QuirkyDevices.cpp` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/network/ether/etherpci/etherpci.c` | `haiku/src/add-ons/kernel/drivers/network/ether/etherpci/etherpci.c` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_davicom/DavicomDevice.cpp` | `haiku/src/add-ons/kernel/drivers/network/ether/usb_davicom/DavicomDevice.cpp` | `cac14b1573` | 13 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_ecm/ECMDevice.cpp` | `haiku/src/add-ons/kernel/drivers/network/ether/usb_ecm/ECMDevice.cpp` | `cac14b1573` | 9 | 2 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_ncm/NCMDevice.cpp` | `haiku/src/add-ons/kernel/drivers/network/ether/usb_ncm/NCMDevice.cpp` | `cac14b1573` | 8 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_rndis/RNDISDevice.cpp` | `haiku/src/add-ons/kernel/drivers/network/ether/usb_rndis/RNDISDevice.cpp` | `cac14b1573` | 8 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/network/ether/virtio/virtio_net.cpp` | `haiku/src/add-ons/kernel/drivers/network/ether/virtio/virtio_net.cpp` | `cac14b1573` | 13 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/network/ether/wb840/device.c` | `haiku/src/add-ons/kernel/drivers/network/ether/wb840/device.c` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/power/acpi_ac/acpi_ac.cpp` | `haiku/src/add-ons/kernel/drivers/power/acpi_ac/acpi_ac.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/drivers/pty/driver.cpp` | `haiku/src/add-ons/kernel/drivers/pty/driver.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/bfs/BPlusTree.cpp` | `haiku/src/add-ons/kernel/file_systems/bfs/BPlusTree.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/bfs/Inode.cpp` | `haiku/src/add-ons/kernel/file_systems/bfs/Inode.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/bfs/Volume.cpp` | `haiku/src/add-ons/kernel/file_systems/bfs/Volume.cpp` | `cac14b1573` | 6 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/bfs/kernel_interface.cpp` | `haiku/src/add-ons/kernel/file_systems/bfs/kernel_interface.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/CachedBlock.h` | `haiku/src/add-ons/kernel/file_systems/exfat/CachedBlock.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/DataStream.cpp` | `haiku/src/add-ons/kernel/file_systems/exfat/DataStream.cpp` | `cac14b1573` | 5 | 4 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/DataStream.h` | `haiku/src/add-ons/kernel/file_systems/exfat/DataStream.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/DirectoryIterator.cpp` | `haiku/src/add-ons/kernel/file_systems/exfat/DirectoryIterator.cpp` | `cac14b1573` | 23 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/DirectoryIterator.h` | `haiku/src/add-ons/kernel/file_systems/exfat/DirectoryIterator.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/Inode.cpp` | `haiku/src/add-ons/kernel/file_systems/exfat/Inode.cpp` | `cac14b1573` | 25 | 8 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/Inode.h` | `haiku/src/add-ons/kernel/file_systems/exfat/Inode.h` | `cac14b1573` | 9 | 5 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/Jamfile` | `haiku/src/add-ons/kernel/file_systems/exfat/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/Utility.cpp` | `haiku/src/add-ons/kernel/file_systems/exfat/Utility.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/Utility.h` | `haiku/src/add-ons/kernel/file_systems/exfat/Utility.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/Volume.cpp` | `haiku/src/add-ons/kernel/file_systems/exfat/Volume.cpp` | `cac14b1573` | 24 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/Volume.h` | `haiku/src/add-ons/kernel/file_systems/exfat/Volume.h` | `cac14b1573` | 6 | 4 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/exfat.h` | `haiku/src/add-ons/kernel/file_systems/exfat/exfat.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/kernel_interface.cpp` | `haiku/src/add-ons/kernel/file_systems/exfat/kernel_interface.cpp` | `cac14b1573` | 35 | 12 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/system_dependencies.h` | `haiku/src/add-ons/kernel/file_systems/exfat/system_dependencies.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/direntry.h` | `haiku/src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/direntry.h` | `upstream/c8998989a8` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_conv.c` | `haiku/src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_conv.c` | `upstream/c8998989a8` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_lookup.c` | `haiku/src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_lookup.c` | `cac14b1573` | 8 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/debug.h` | `haiku/src/add-ons/kernel/file_systems/fat/debug.h` | `upstream/c8998989a8` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/encodings.cpp` | `haiku/src/add-ons/kernel/file_systems/fat/encodings.cpp` | `upstream/c8998989a8` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/encodings.h` | `haiku/src/add-ons/kernel/file_systems/fat/encodings.h` | `upstream/c8998989a8` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/encodings_bsd.cpp` | `haiku/src/add-ons/kernel/file_systems/fat/encodings_bsd.cpp` | `upstream/c8998989a8` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/kernel_interface.cpp` | `haiku/src/add-ons/kernel/file_systems/fat/kernel_interface.cpp` | `upstream/c8998989a8` | 23 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/mkdos.cpp` | `haiku/src/add-ons/kernel/file_systems/fat/mkdos.cpp` | `upstream/c8998989a8` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/support.cpp` | `haiku/src/add-ons/kernel/file_systems/fat/support.cpp` | `upstream/c8998989a8` | 4 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/file_systems/fat/support.h` | `haiku/src/add-ons/kernel/file_systems/fat/support.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/Jamfile` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.cpp` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.cpp` | `cac14b1573` | 36 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.h` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpointManager.cpp` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpointManager.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpointManager.h` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpointManager.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap.cpp` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap.cpp` | `cac14b1573` | 21 | 1 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_command.cpp` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_command.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_command.h` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_command.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_internal.h` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_internal.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_signal.cpp` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_signal.cpp` | `cac14b1573` | 48 | 8 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_signal.h` | `haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_signal.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/network/stack/utility.cpp` | `haiku/src/add-ons/kernel/network/stack/utility.cpp` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/partitioning_systems/gpt/gpt_known_guids.h` | `haiku/src/add-ons/kernel/partitioning_systems/gpt/gpt_known_guids.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/power/cpufreq/amd_pstates/Jamfile` | `haiku/src/add-ons/kernel/power/cpufreq/amd_pstates/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/power/cpufreq/amd_pstates/amd_pstates.cpp` | `haiku/src/add-ons/kernel/power/cpufreq/amd_pstates/amd_pstates.cpp` | `cac14b1573` | 16 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/power/cpufreq/intel_pstates/Jamfile` | `haiku/src/add-ons/kernel/power/cpufreq/intel_pstates/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/power/cpufreq/intel_pstates/intel_pstates.cpp` | `haiku/src/add-ons/kernel/power/cpufreq/intel_pstates/intel_pstates.cpp` | `cac14b1573` | 13 | 0 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/power/cpuidle/x86_acpi_cstates/acpi_cpuidle.cpp` | `haiku/src/add-ons/kernel/power/cpuidle/x86_acpi_cstates/acpi_cpuidle.cpp` | `cac14b1573` | 31 | 24 | ok | `needs marking` |
| `distro/kernel/src/add-ons/kernel/power/cpuidle/x86_acpi_cstates/x86_mwait.h` | `haiku/src/add-ons/kernel/power/cpuidle/x86_acpi_cstates/x86_mwait.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/add-ons/kernel/power/cpuidle/x86_cstates/x86_cstates.cpp` | `haiku/src/add-ons/kernel/power/cpuidle/x86_cstates/x86_cstates.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/kernel/src/bin/Jamfile` | `haiku/src/bin/Jamfile` | `cac14b1573` | 4 | 3 | ok | `needs marking` |
| `distro/kernel/src/bin/urlwrapper.cpp` | `haiku/src/bin/urlwrapper.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/kits/package/hpkg/PackageFileHeapAccessorBase.cpp` | `haiku/src/kits/package/hpkg/PackageFileHeapAccessorBase.cpp` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_network/bus.cpp` | `haiku/src/libs/compat/freebsd_network/bus.cpp` | `cac14b1573` | 10 | 7 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_network/bus_dma.cpp` | `haiku/src/libs/compat/freebsd_network/bus_dma.cpp` | `cac14b1573` | 14 | 0 | ok | `clean` |
| `distro/kernel/src/libs/compat/freebsd_network/compat/net/if_media.h` | `haiku/src/libs/compat/freebsd_network/compat/net/if_media.h` | `cac14b1573` | 5 | 5 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_network/condvar.cpp` | `haiku/src/libs/compat/freebsd_network/condvar.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_network/device.c` | `haiku/src/libs/compat/freebsd_network/device.c` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/libs/compat/freebsd_network/device_hooks.c` | `haiku/src/libs/compat/freebsd_network/device_hooks.c` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_network/fbsd_if_media.c` | `haiku/src/libs/compat/freebsd_network/fbsd_if_media.c` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_network/if.c` | `haiku/src/libs/compat/freebsd_network/if.c` | `cac14b1573` | 5 | 5 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_network/taskqueue.c` | `haiku/src/libs/compat/freebsd_network/taskqueue.c` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_network/usb.cpp` | `haiku/src/libs/compat/freebsd_network/usb.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/Jamfile` | `haiku/src/libs/compat/freebsd_wlan/net80211/Jamfile` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/_ieee80211.h` | `haiku/src/libs/compat/freebsd_wlan/net80211/_ieee80211.h` | `cac14b1573` | 5 | 2 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_haiku.cpp` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_haiku.cpp` | `cac14b1573` | 7 | 5 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_hostap.c` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_hostap.c` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_ht.c` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_ht.c` | `cac14b1573` | 11 | 4 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_input.c` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_input.c` | `cac14b1573` | 6 | 1 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_input.h` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_input.h` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.c` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.c` | `cac14b1573` | 19 | 10 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.h` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_node.c` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_node.c` | `cac14b1573` | 7 | 3 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_node.h` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_node.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_output.c` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_output.c` | `cac14b1573` | 8 | 7 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_scan_sw.c` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_scan_sw.c` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_sta.c` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_sta.c` | `cac14b1573` | 22 | 10 | ok | `needs marking` |
| `distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_vht.c` | `haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_vht.c` | `cac14b1573` | 3 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/boot/Jamfile` | `haiku/src/system/boot/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/boot/loader/main.cpp` | `haiku/src/system/boot/loader/main.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/loader/menu.cpp` | `haiku/src/system/boot/loader/menu.cpp` | `cac14b1573` | 20 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/boot/loader/vfs.cpp` | `haiku/src/system/boot/loader/vfs.cpp` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/boot/platform/bios_ia32/keyboard.cpp` | `haiku/src/system/boot/platform/bios_ia32/keyboard.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/boot/platform/bios_ia32/menu.cpp` | `haiku/src/system/boot/platform/bios_ia32/menu.cpp` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/boot/platform/efi/Jamfile` | `haiku/src/system/boot/platform/efi/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/efi/arch/x86_64/arch_mmu.cpp` | `haiku/src/system/boot/platform/efi/arch/x86_64/arch_mmu.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/efi/arch/x86_64/arch_start.cpp` | `haiku/src/system/boot/platform/efi/arch/x86_64/arch_start.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/efi/console.cpp` | `haiku/src/system/boot/platform/efi/console.cpp` | `cac14b1573` | 8 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/boot/platform/efi/cpu.cpp` | `haiku/src/system/boot/platform/efi/cpu.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/efi/debug.cpp` | `haiku/src/system/boot/platform/efi/debug.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/boot/platform/efi/devices.cpp` | `haiku/src/system/boot/platform/efi/devices.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/efi/efi_platform.h` | `haiku/src/system/boot/platform/efi/efi_platform.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/efi/menu.cpp` | `haiku/src/system/boot/platform/efi/menu.cpp` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/boot/platform/efi/mmu.cpp` | `haiku/src/system/boot/platform/efi/mmu.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/efi/network.cpp` | `haiku/src/system/boot/platform/efi/network.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/efi/start.cpp` | `haiku/src/system/boot/platform/efi/start.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/efi/video.cpp` | `haiku/src/system/boot/platform/efi/video.cpp` | `cac14b1573` | 15 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/efi/video.h` | `haiku/src/system/boot/platform/efi/video.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/system/boot/platform/generic/text_menu.cpp` | `haiku/src/system/boot/platform/generic/text_menu.cpp` | `cac14b1573` | 29 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/64/arch.S` | `haiku/src/system/kernel/arch/x86/64/arch.S` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/arch/x86/64/interrupts.S` | `haiku/src/system/kernel/arch/x86/64/interrupts.S` | `cac14b1573` | 17 | 2 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/64/stubs.S` | `haiku/src/system/kernel/arch/x86/64/stubs.S` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/arch/x86/64/thread.cpp` | `haiku/src/system/kernel/arch/x86/64/thread.cpp` | `cac14b1573` | 6 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/apic.cpp` | `haiku/src/system/kernel/arch/x86/apic.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/arch_cpu.cpp` | `haiku/src/system/kernel/arch/x86/arch_cpu.cpp` | `cac14b1573` | 45 | 8 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/arch_int.cpp` | `haiku/src/system/kernel/arch/x86/arch_int.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/arch/x86/arch_platform.cpp` | `haiku/src/system/kernel/arch/x86/arch_platform.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/arch/x86/arch_real_time_clock.cpp` | `haiku/src/system/kernel/arch/x86/arch_real_time_clock.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/arch/x86/arch_timer.cpp` | `haiku/src/system/kernel/arch/x86/arch_timer.cpp` | `cac14b1573` | 20 | 6 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/arch_vm.cpp` | `haiku/src/system/kernel/arch/x86/arch_vm.cpp` | `cac14b1573` | 11 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/asm_offsets.cpp` | `haiku/src/system/kernel/arch/x86/asm_offsets.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/arch/x86/ioapic.cpp` | `haiku/src/system/kernel/arch/x86/ioapic.cpp` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/msi.cpp` | `haiku/src/system/kernel/arch/x86/msi.cpp` | `cac14b1573` | 11 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/paging/64bit/X86PagingMethod64Bit.cpp` | `haiku/src/system/kernel/arch/x86/paging/64bit/X86PagingMethod64Bit.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/arch/x86/paging/64bit/X86PagingMethod64Bit.h` | `haiku/src/system/kernel/arch/x86/paging/64bit/X86PagingMethod64Bit.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/arch/x86/paging/64bit/X86VMTranslationMap64Bit.cpp` | `haiku/src/system/kernel/arch/x86/paging/64bit/X86VMTranslationMap64Bit.cpp` | `cac14b1573` | 20 | 3 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/paging/64bit/X86VMTranslationMap64Bit.h` | `haiku/src/system/kernel/arch/x86/paging/64bit/X86VMTranslationMap64Bit.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/arch/x86/paging/64bit/paging.h` | `haiku/src/system/kernel/arch/x86/paging/64bit/paging.h` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/arch/x86/timers/x86_apic.cpp` | `haiku/src/system/kernel/arch/x86/timers/x86_apic.cpp` | `cac14b1573` | 9 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/cache/block_cache.cpp` | `haiku/src/system/kernel/cache/block_cache.cpp` | `cac14b1573` | 17 | 7 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/cache/file_cache.cpp` | `haiku/src/system/kernel/cache/file_cache.cpp` | `cac14b1573` | 23 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/cpu.cpp` | `haiku/src/system/kernel/cpu.cpp` | `cac14b1573` | 12 | 5 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/debug/debug.cpp` | `haiku/src/system/kernel/debug/debug.cpp` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/debug/user_debugger.cpp` | `haiku/src/system/kernel/debug/user_debugger.cpp` | `cac14b1573` | 6 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/device_manager/IORequest.cpp` | `haiku/src/system/kernel/device_manager/IORequest.cpp` | `cac14b1573` | 6 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/device_manager/IORequest.h` | `haiku/src/system/kernel/device_manager/IORequest.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/device_manager/devfs.cpp` | `haiku/src/system/kernel/device_manager/devfs.cpp` | `cac14b1573` | 13 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/device_manager/device_manager.cpp` | `haiku/src/system/kernel/device_manager/device_manager.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/device_manager/dma_resources.cpp` | `haiku/src/system/kernel/device_manager/dma_resources.cpp` | `cac14b1573` | 17 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/device_manager/dma_resources.h` | `haiku/src/system/kernel/device_manager/dma_resources.h` | `cac14b1573` | 7 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/disk_device_manager/ddm_userland_interface.cpp` | `haiku/src/system/kernel/disk_device_manager/ddm_userland_interface.cpp` | `cac14b1573` | 17 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/fs/vfs.cpp` | `haiku/src/system/kernel/fs/vfs.cpp` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/fs/vfs_boot.cpp` | `haiku/src/system/kernel/fs/vfs_boot.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/lib/Jamfile` | `haiku/src/system/kernel/lib/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/main.cpp` | `haiku/src/system/kernel/main.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/port.cpp` | `haiku/src/system/kernel/port.cpp` | `cac14b1573` | 31 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/scheduler/low_latency.cpp` | `haiku/src/system/kernel/scheduler/low_latency.cpp` | `cac14b1573` | 10 | 8 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/scheduler/power_saving.cpp` | `haiku/src/system/kernel/scheduler/power_saving.cpp` | `cac14b1573` | 14 | 14 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/scheduler/scheduler.cpp` | `haiku/src/system/kernel/scheduler/scheduler.cpp` | `cac14b1573` | 11 | 4 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/scheduler/scheduler_cpu.cpp` | `haiku/src/system/kernel/scheduler/scheduler_cpu.cpp` | `cac14b1573` | 7 | 4 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/scheduler/scheduler_cpu.h` | `haiku/src/system/kernel/scheduler/scheduler_cpu.h` | `cac14b1573` | 6 | 5 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/scheduler/scheduler_thread.cpp` | `haiku/src/system/kernel/scheduler/scheduler_thread.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/scheduler/scheduler_thread.h` | `haiku/src/system/kernel/scheduler/scheduler_thread.h` | `cac14b1573` | 8 | 5 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/shutdown.cpp` | `haiku/src/system/kernel/shutdown.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/signal.cpp` | `haiku/src/system/kernel/signal.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/system_info.cpp` | `haiku/src/system/kernel/system_info.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/system/kernel/team.cpp` | `haiku/src/system/kernel/team.cpp` | `cac14b1573` | 8 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/thread.cpp` | `haiku/src/system/kernel/thread.cpp` | `cac14b1573` | 18 | 4 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/vm/vm.cpp` | `haiku/src/system/kernel/vm/vm.cpp` | `cac14b1573` | 70 | 7 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/vm/vm_page.cpp` | `haiku/src/system/kernel/vm/vm_page.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/kernel/vm/vm_page_writer.cpp` | `haiku/src/system/kernel/vm/vm_page_writer.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/libroot/os/arch/x86_64/system_time.cpp` | `haiku/src/system/libroot/os/arch/x86_64/system_time.cpp` | `cac14b1573` | 17 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/os/arch/x86_64/time.cpp` | `haiku/src/system/libroot/os/arch/x86_64/time.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/kernel/src/system/libroot/os/locks/mutex.cpp` | `haiku/src/system/libroot/os/locks/mutex.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/os/thread.c` | `haiku/src/system/libroot/os/thread.c` | `cac14b1573` | 4 | 2 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/crypt/crypt.cpp` | `haiku/src/system/libroot/posix/crypt/crypt.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/libroot/posix/malloc/openbsd/malloc.c` | `haiku/src/system/libroot/posix/malloc/openbsd/malloc.c` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/malloc/openbsd/wrapper.c` | `haiku/src/system/libroot/posix/malloc/openbsd/wrapper.c` | `cac14b1573` | 7 | 3 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/musl/math/x86_64/Jamfile` | `haiku/src/system/libroot/posix/musl/math/x86_64/Jamfile` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/musl/math/x86_64/fma.c` | `haiku/src/system/libroot/posix/musl/math/x86_64/fma.c` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/musl/math/x86_64/fmaf.c` | `haiku/src/system/libroot/posix/musl/math/x86_64/fmaf.c` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/musl/string/Jamfile` | `haiku/src/system/libroot/posix/musl/string/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/musl/string/memchr.c` | `haiku/src/system/libroot/posix/musl/string/memchr.c` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/musl/string/memmove.c` | `haiku/src/system/libroot/posix/musl/string/memmove.c` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/musl/string/strchr.c` | `haiku/src/system/libroot/posix/musl/string/strchr.c` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/musl/string/strchrnul.c` | `haiku/src/system/libroot/posix/musl/string/strchrnul.c` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/musl/string/strlen.c` | `haiku/src/system/libroot/posix/musl/string/strlen.c` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/pthread/pthread.cpp` | `haiku/src/system/libroot/posix/pthread/pthread.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/kernel/src/system/libroot/posix/pthread/pthread_mutex.cpp` | `haiku/src/system/libroot/posix/pthread/pthread_mutex.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/pthread/pthread_rwlock.cpp` | `haiku/src/system/libroot/posix/pthread/pthread_rwlock.cpp` | `cac14b1573` | 18 | 16 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/string/Jamfile` | `haiku/src/system/libroot/posix/string/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/string/arch/x86_64/memcpy.cpp` | `haiku/src/system/libroot/posix/string/arch/x86_64/memcpy.cpp` | `cac14b1573` | 8 | 4 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/string/arch/x86_64/memset.cpp` | `haiku/src/system/libroot/posix/string/arch/x86_64/memset.cpp` | `cac14b1573` | 6 | 2 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/string/memcmp.c` | `haiku/src/system/libroot/posix/string/memcmp.c` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/string/strcmp.c` | `haiku/src/system/libroot/posix/string/strcmp.c` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/syslog.cpp` | `haiku/src/system/libroot/posix/syslog.cpp` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/time/clock_support.cpp` | `haiku/src/system/libroot/posix/time/clock_support.cpp` | `cac14b1573` | 6 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/libroot/posix/time/timer_support.cpp` | `haiku/src/system/libroot/posix/time/timer_support.cpp` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/kernel/src/system/runtime_loader/arch/x86_64/arch_relocate.cpp` | `haiku/src/system/runtime_loader/arch/x86_64/arch_relocate.cpp` | `cac14b1573` | 5 | 2 | ok | `needs marking` |
| `distro/kernel/src/system/runtime_loader/elf_load_image.cpp` | `haiku/src/system/runtime_loader/elf_load_image.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/system/runtime_loader/export.cpp` | `haiku/src/system/runtime_loader/export.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/kernel/src/tests/add-ons/kernel/file_systems/fat/Jamfile` | `haiku/src/tests/add-ons/kernel/file_systems/fat/Jamfile` | `upstream/c8998989a8` | 0 | 0 | ok | `clean` |
| `distro/kernel/src/tests/add-ons/kernel/file_systems/fat/fat_label.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/kernel/src/tests/system/libroot/posix/string/Jamfile` | `haiku/src/tests/system/libroot/posix/string/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/kernel/src/tests/system/libroot/posix/string/memcpy_test.cpp` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/keystore/AppAccessRequestWindow.cpp` | `haiku/src/servers/keystore/AppAccessRequestWindow.cpp` | `cac14b1573` | 6 | 0 | ok | `needs marking` |
| `distro/keystore/AppAccessRequestWindow.h` | `haiku/src/servers/keystore/AppAccessRequestWindow.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/keystore/Jamfile` | `haiku/src/servers/keystore/Jamfile` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/keystore/KeyRequestWindow.cpp` | `haiku/src/servers/keystore/KeyRequestWindow.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/keystore/KeyRequestWindow.h` | `haiku/src/servers/keystore/KeyRequestWindow.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/keystore/KeyStoreServer.cpp` | `haiku/src/servers/keystore/KeyStoreServer.cpp` | `cac14b1573` | 22 | 0 | ok | `needs marking` |
| `distro/keystore/KeyStoreServer.h` | `haiku/src/servers/keystore/KeyStoreServer.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/keystore/Keyring.cpp` | `haiku/src/servers/keystore/Keyring.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/keystore/Keyring.h` | `haiku/src/servers/keystore/Keyring.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/keystore/keystore_server.rdef` | `haiku/src/servers/keystore/keystore_server.rdef` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/login/DesktopWindow.cpp` | `haiku/src/apps/login/DesktopWindow.cpp` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/login/DesktopWindow.h` | `haiku/src/apps/login/DesktopWindow.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/login/Jamfile` | `haiku/src/apps/login/Jamfile` | `cac14b1573` | 9 | 9 | ok | `needs marking` |
| `distro/login/Login.rdef` | `haiku/src/apps/login/Login.rdef` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/login/LoginApp.cpp` | `haiku/src/apps/login/LoginApp.cpp` | `cac14b1573` | 38 | 28 | ok | `needs marking` |
| `distro/login/LoginApp.h` | `haiku/src/apps/login/LoginApp.h` | `cac14b1573` | 7 | 5 | ok | `needs marking` |
| `distro/login/LoginView.cpp` | `haiku/src/apps/login/LoginView.cpp` | `cac14b1573` | 48 | 14 | ok | `needs marking` |
| `distro/login/LoginView.h` | `haiku/src/apps/login/LoginView.h` | `cac14b1573` | 6 | 1 | ok | `needs marking` |
| `distro/login/LoginWindow.cpp` | `haiku/src/apps/login/LoginWindow.cpp` | `cac14b1573` | 7 | 5 | ok | `needs marking` |
| `distro/login/LoginWindow.h` | `haiku/src/apps/login/LoginWindow.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/login/main.cpp` | `haiku/src/apps/login/main.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/mail/src/add-ons/mail_daemon/inbound_protocols/pop3/POP3.cpp` | `haiku/src/add-ons/mail_daemon/inbound_protocols/pop3/POP3.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/mail/src/kits/mail/mail_util.cpp` | `haiku/src/kits/mail/mail_util.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/media/headers/os/device/USBKit.h` | `haiku/headers/os/device/USBKit.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/media/headers/os/drivers/midi_driver.h` | `haiku/headers/os/drivers/midi_driver.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/media/headers/os/drivers/usb/USB_audio.h` | `haiku/headers/os/drivers/usb/USB_audio.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/media/headers/os/midi2/Midi2Defs.h` | `haiku/headers/os/midi2/Midi2Defs.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/media/headers/os/midi2/MidiProducer.h` | `haiku/headers/os/midi2/MidiProducer.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/hda/driver.h` | `haiku/src/add-ons/kernel/drivers/audio/hda/driver.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/media/src/add-ons/kernel/drivers/audio/hda/hda_codec.cpp` | `haiku/src/add-ons/kernel/drivers/audio/hda/hda_codec.cpp` | `cac14b1573` | 15 | 4 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/hda/hda_codec_defs.h` | `haiku/src/add-ons/kernel/drivers/audio/hda/hda_codec_defs.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/hda/hda_controller.cpp` | `haiku/src/add-ons/kernel/drivers/audio/hda/hda_controller.cpp` | `cac14b1573` | 28 | 1 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/hda/hda_multi_audio.cpp` | `haiku/src/add-ons/kernel/drivers/audio/hda/hda_multi_audio.cpp` | `cac14b1573` | 12 | 4 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.cpp` | `haiku/src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.cpp` | `cac14b1573` | 10 | 7 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.h` | `haiku/src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.h` | `cac14b1573` | 10 | 5 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/usb/AudioStreamingInterface.cpp` | `haiku/src/add-ons/kernel/drivers/audio/usb/AudioStreamingInterface.cpp` | `cac14b1573` | 16 | 15 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/usb/AudioStreamingInterface.h` | `haiku/src/add-ons/kernel/drivers/audio/usb/AudioStreamingInterface.h` | `cac14b1573` | 5 | 4 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/usb/Device.cpp` | `haiku/src/add-ons/kernel/drivers/audio/usb/Device.cpp` | `cac14b1573` | 38 | 22 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/usb/Device.h` | `haiku/src/add-ons/kernel/drivers/audio/usb/Device.h` | `cac14b1573` | 5 | 4 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/usb/Stream.cpp` | `haiku/src/add-ons/kernel/drivers/audio/usb/Stream.cpp` | `cac14b1573` | 55 | 36 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/audio/usb/Stream.h` | `haiku/src/add-ons/kernel/drivers/audio/usb/Stream.h` | `cac14b1573` | 8 | 7 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.cpp` | `haiku/src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.cpp` | `cac14b1573` | 40 | 20 | ok | `needs marking` |
| `distro/media/src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.h` | `haiku/src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.h` | `cac14b1573` | 6 | 3 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/mixer/AudioMixer.cpp` | `haiku/src/add-ons/media/media-add-ons/mixer/AudioMixer.cpp` | `cac14b1573` | 15 | 15 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/mixer/Interpolate.cpp` | `haiku/src/add-ons/media/media-add-ons/mixer/Interpolate.cpp` | `cac14b1573` | 12 | 10 | changed | `needs header fix` |
| `distro/media/src/add-ons/media/media-add-ons/mixer/Interpolate.h` | `haiku/src/add-ons/media/media-add-ons/mixer/Interpolate.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/mixer/MixerCore.cpp` | `haiku/src/add-ons/media/media-add-ons/mixer/MixerCore.cpp` | `cac14b1573` | 15 | 15 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/mixer/MixerCore.h` | `haiku/src/add-ons/media/media-add-ons/mixer/MixerCore.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/mixer/MixerInput.cpp` | `haiku/src/add-ons/media/media-add-ons/mixer/MixerInput.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/mixer/MixerInput.h` | `haiku/src/add-ons/media/media-add-ons/mixer/MixerInput.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.cpp` | `haiku/src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.cpp` | `cac14b1573` | 19 | 19 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.h` | `haiku/src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.h` | `cac14b1573` | 5 | 5 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioDevice.cpp` | `haiku/src/add-ons/media/media-add-ons/multi_audio/MultiAudioDevice.cpp` | `cac14b1573` | 6 | 5 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioDevice.h` | `haiku/src/add-ons/media/media-add-ons/multi_audio/MultiAudioDevice.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioNode.cpp` | `haiku/src/add-ons/media/media-add-ons/multi_audio/MultiAudioNode.cpp` | `cac14b1573` | 19 | 19 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/multi_audio/Resampler.cpp` | `haiku/src/add-ons/media/media-add-ons/multi_audio/Resampler.cpp` | `cac14b1573` | 15 | 15 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/AddOn.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/AddOn.cpp` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/AddOn.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/AddOn.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamBufferedFilterInterface.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamBufferedFilterInterface.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamBufferedFilterInterface.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamBufferedFilterInterface.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamBufferingDeframer.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamBufferingDeframer.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamBufferingDeframer.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamBufferingDeframer.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamColorSpaceTransform.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamColorSpaceTransform.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamColorSpaceTransform.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamColorSpaceTransform.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamDebug.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamDebug.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamDeframer.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamDeframer.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamDeframer.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamDeframer.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamDevice.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamDevice.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamDevice.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamDevice.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamFilterInterface.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamFilterInterface.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamFilterInterface.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamFilterInterface.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamRoster.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamRoster.cpp` | `cac14b1573` | 6 | 6 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamRoster.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamRoster.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamSensor.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamSensor.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamSensor.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamSensor.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamStreamingDeframer.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamStreamingDeframer.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamStreamingDeframer.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/CamStreamingDeframer.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/Jamfile` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/Jamfile` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/Producer.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/Producer.cpp` | `cac14b1573` | 20 | 18 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/Producer.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/Producer.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/README.txt` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/README.txt` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/addons/NW80xCamDevice.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/addons/NW80xCamDevice.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/addons/NW80xCamDevice.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/addons/NW80xCamDevice.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/addons/quickcam/QuickCamDevice.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/addons/quickcam/QuickCamDevice.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/addons/quickcam/QuickCamDevice.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/addons/quickcam/QuickCamDevice.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/addons/sonix/SonixCamDevice.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/addons/sonix/SonixCamDevice.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/addons/sonix/SonixCamDevice.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/addons/sonix/SonixCamDevice.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCCamDevice.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCCamDevice.cpp` | `cac14b1573` | 67 | 61 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCCamDevice.h` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCCamDevice.h` | `cac14b1573` | 15 | 14 | ok | `needs marking` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/cstransforms/Bayer.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/cstransforms/Bayer.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/sensors/hdcs1000.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/sensors/hdcs1000.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/sensors/hv7131e1.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/sensors/hv7131e1.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/sensors/pas106b.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/sensors/pas106b.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/sensors/pb0100.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/sensors/pb0100.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/sensors/tas5110c1b.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/sensors/tas5110c1b.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/sensors/tas5130d1b.cpp` | `haiku/src/add-ons/media/media-add-ons/usb_webcam/sensors/tas5130d1b.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/media/src/kits/device/USBEndpoint.cpp` | `haiku/src/kits/device/USBEndpoint.cpp` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/media/src/kits/interface/MenuField.cpp` | `haiku/src/kits/interface/MenuField.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/media/src/kits/media/DefaultMediaTheme.cpp` | `haiku/src/kits/media/DefaultMediaTheme.cpp` | `cac14b1573` | 8 | 8 | ok | `needs marking` |
| `distro/media/src/kits/media/MediaAddOn.cpp` | `haiku/src/kits/media/MediaAddOn.cpp` | `cac14b1573` | 15 | 15 | ok | `needs marking` |
| `distro/media/src/kits/media/MediaFormats.cpp` | `haiku/src/kits/media/MediaFormats.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/media/src/kits/media/MediaNode.cpp` | `haiku/src/kits/media/MediaNode.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/media/src/kits/media/TimeSource.cpp` | `haiku/src/kits/media/TimeSource.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/media/src/kits/midi2/Jamfile` | `haiku/src/kits/midi2/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/media/src/kits/midi2/MidiLocalConsumer.cpp` | `haiku/src/kits/midi2/MidiLocalConsumer.cpp` | `cac14b1573` | 6 | 3 | ok | `needs marking` |
| `distro/media/src/kits/midi2/MidiLocalProducer.cpp` | `haiku/src/kits/midi2/MidiLocalProducer.cpp` | `cac14b1573` | 3 | 1 | ok | `needs marking` |
| `distro/media/src/preferences/media/Jamfile` | `haiku/src/preferences/media/Jamfile` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/media/src/preferences/media/MediaViews.cpp` | `haiku/src/preferences/media/MediaViews.cpp` | `cac14b1573` | 26 | 19 | ok | `needs marking` |
| `distro/media/src/preferences/media/MediaViews.h` | `haiku/src/preferences/media/MediaViews.h` | `cac14b1573` | 12 | 9 | ok | `needs marking` |
| `distro/media/src/preferences/media/MediaWindow.cpp` | `haiku/src/preferences/media/MediaWindow.cpp` | `cac14b1573` | 11 | 9 | ok | `needs marking` |
| `distro/media/src/preferences/media/MediaWindow.h` | `haiku/src/preferences/media/MediaWindow.h` | `cac14b1573` | 3 | 2 | ok | `needs marking` |
| `distro/media/src/servers/media/DefaultManager.cpp` | `haiku/src/servers/media/DefaultManager.cpp` | `cac14b1573` | 83 | 24 | ok | `needs marking` |
| `distro/media/src/servers/media/DefaultManager.h` | `haiku/src/servers/media/DefaultManager.h` | `cac14b1573` | 6 | 2 | ok | `needs marking` |
| `distro/media/src/servers/media/NotificationManager.cpp` | `haiku/src/servers/media/NotificationManager.cpp` | `cac14b1573` | 11 | 3 | ok | `needs marking` |
| `distro/media/src/servers/media/media_server.cpp` | `haiku/src/servers/media/media_server.cpp` | `cac14b1573` | 111 | 81 | ok | `needs marking` |
| `distro/media/src/servers/media_addon/Jamfile` | `haiku/src/servers/media_addon/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/media/src/servers/media_addon/MediaAddonServer.cpp` | `haiku/src/servers/media_addon/MediaAddonServer.cpp` | `cac14b1573` | 28 | 11 | ok | `needs marking` |
| `distro/media/src/servers/media_addon/MediaFilePlayer.cpp` | `haiku/src/servers/media_addon/MediaFilePlayer.cpp` | `cac14b1573` | 14 | 8 | ok | `needs marking` |
| `distro/media/src/servers/media_addon/MediaFilePlayer.h` | `haiku/src/servers/media_addon/MediaFilePlayer.h` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/media/src/servers/midi/PortDrivers.cpp` | `haiku/src/servers/midi/PortDrivers.cpp` | `cac14b1573` | 5 | 2 | ok | `needs marking` |
| `distro/mime_db/application/vnd.oasis.opendocument.text` | — | — | — | — | unknown | `original not found` |
| `distro/mime_db/application/vnd.openxmlformats-officedocument.wordprocessingml.document` | — | — | — | — | unknown | `original not found` |
| `distro/mime_db/application/x-7z-compressed` | `haiku/src/data/mime_db/application/x-7z-compressed` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/mime_db/application/x-tar` | `haiku/src/data/mime_db/application/x-tar` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/mime_db/text/plain` | — | — | — | — | unknown | `original not found` |
| `distro/mime_db/text/rtf` | — | — | — | — | unknown | `original not found` |
| `distro/network/headers/private/netservices/NetworkRequest.h` | `haiku/headers/private/netservices/NetworkRequest.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/network/netapi/NetworkDevice.cpp` | `haiku/src/kits/network/libnetapi/NetworkDevice.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/network/netapi/NetworkDevice.h` | `haiku/headers/os/net/NetworkDevice.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/network/netapi/NetworkRoster.cpp` | `haiku/src/kits/network/libnetapi/NetworkRoster.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/network/netapi/NetworkRoster.h` | `haiku/headers/os/net/NetworkRoster.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/network/src/kits/network/libnetservices/HttpRequest.cpp` | `haiku/src/kits/network/libnetservices/HttpRequest.cpp` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/network/src/kits/network/libnetservices/NetworkRequest.cpp` | `haiku/src/kits/network/libnetservices/NetworkRequest.cpp` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/network/wlan/mt7922wifi/Jamfile` | `haiku/src/add-ons/kernel/drivers/network/wlan/Jamfile` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/network/wlan/mt7922wifi/glue.c` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/notifications/AppGroupView.cpp` | `haiku/src/servers/notification/AppGroupView.cpp` | `cac14b1573` | 20 | 0 | ok | `needs marking` |
| `distro/notifications/AppGroupView.h` | `haiku/src/servers/notification/AppGroupView.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/notifications/Jamfile` | `haiku/src/servers/notification/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/notifications/NotificationServer.cpp` | `haiku/src/servers/notification/NotificationServer.cpp` | `cac14b1573` | 5 | 1 | ok | `needs marking` |
| `distro/notifications/NotificationView.cpp` | `haiku/src/servers/notification/NotificationView.cpp` | `cac14b1573` | 14 | 0 | ok | `clean` |
| `distro/notifications/NotificationView.h` | `haiku/src/servers/notification/NotificationView.h` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/notifications/NotificationWindow.cpp` | `haiku/src/servers/notification/NotificationWindow.cpp` | `cac14b1573` | 38 | 11 | ok | `needs marking` |
| `distro/notifications/NotificationWindow.h` | `haiku/src/servers/notification/NotificationWindow.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/notifications/Notifications.h` | `haiku/headers/private/notification/Notifications.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/notifications/NotificationsView.cpp` | `haiku/src/preferences/notifications/NotificationsView.cpp` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/notifications/PrefletWin.cpp` | `haiku/src/preferences/notifications/PrefletWin.cpp` | `cac14b1573` | 6 | 5 | ok | `needs marking` |
| `distro/package/src/servers/package/CommitTransactionHandler.cpp` | `haiku/src/servers/package/CommitTransactionHandler.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/power/lib/PowerBattery.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/power/lib/PowerBattery.h` | — | — | — | — | unknown | `original not found` |
| `distro/power/server/ac_monitor.cpp` | `haiku/src/servers/power/ac_monitor.cpp` | `cac14b1573` | 5 | 5 | ok | `needs marking` |
| `distro/power/server/ac_monitor.h` | `haiku/src/servers/power/ac_monitor.h` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/power/server/lid_monitor.cpp` | `haiku/src/servers/power/lid_monitor.cpp` | `cac14b1573` | 5 | 5 | ok | `needs marking` |
| `distro/power/server/lid_monitor.h` | `haiku/src/servers/power/lid_monitor.h` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/power/server/power_button_monitor.cpp` | `haiku/src/servers/power/power_button_monitor.cpp` | `cac14b1573` | 5 | 3 | ok | `needs marking` |
| `distro/power/server/power_button_monitor.h` | `haiku/src/servers/power/power_button_monitor.h` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/power/server/power_daemon.cpp` | `haiku/src/servers/power/power_daemon.cpp` | `cac14b1573` | 15 | 9 | ok | `needs marking` |
| `distro/power/server/power_daemon.rdef` | `haiku/src/servers/power/power_daemon.rdef` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/power/server/power_monitor.h` | `haiku/src/servers/power/power_monitor.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/power/server/power_policy.cpp` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/power/server/power_policy.h` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/print/pdfwriter/AboutText.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/AdvancedSettingsWindow.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/AdvancedSettingsWindow.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Bezier.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Bezier.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/BlockingWindow.h` | `haiku/headers/libs/print/libprint/BlockingWindow.h` | `cac14b1573` | 1 | 0 | changed | `needs header fix` |
| `distro/print/pdfwriter/Cache.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Cache.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/DocInfoWindow.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/DocInfoWindow.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/DrawShape.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/DrawShape.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Driver.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Driver.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Fonts.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Fonts.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/FontsWindow.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/FontsWindow.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Image.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Image.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/ImageCache.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/ImageCache.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/JobSetupWindow.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/JobSetupWindow.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/LinePathBuilder.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/LinePathBuilder.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Link.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Link.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/MarginView.h` | `haiku/headers/libs/print/libprint/MarginView.h` | `cac14b1573` | 1 | 0 | changed | `needs header fix` |
| `distro/print/pdfwriter/Mask.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Mask.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/MessagePrinter.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/MessagePrinter.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PDFLinePathBuilder.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PDFLinePathBuilder.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PDFSystem.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PDFText.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PDFWriter.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PDFWriter.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PageSetupWindow.cpp` | `haiku/src/add-ons/print/drivers/preview/PageSetupWindow.cpp` | `cac14b1573` | 33 | 30 | changed | `needs header fix` |
| `distro/print/pdfwriter/PageSetupWindow.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PictureIterator.cpp` | `haiku/src/kits/print/PictureIterator.cpp` | `cac14b1573` | 2 | 0 | changed | `needs header fix` |
| `distro/print/pdfwriter/PictureIterator.h` | `haiku/headers/private/print/PictureIterator.h` | `cac14b1573` | 2 | 0 | changed | `needs header fix` |
| `distro/print/pdfwriter/PrintUtils.h` | `haiku/headers/libs/print/libprint/PrintUtils.h` | `cac14b1573` | 1 | 0 | changed | `needs header fix` |
| `distro/print/pdfwriter/PrinterDriver.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PrinterDriver.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PrinterPrefs.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PrinterPrefs.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PrinterSettings.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/PrinterSettings.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/RegExp.cpp` | `haiku/src/kits/tracker/RegExp.cpp` | `cac14b1573` | 74 | 57 | ok | `needs marking` |
| `distro/print/pdfwriter/RegExp.h` | `haiku/src/kits/tracker/RegExp.h` | `cac14b1573` | 7 | 7 | ok | `needs marking` |
| `distro/print/pdfwriter/Report.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Report.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Scanner.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/Scanner.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/StatusWindow.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/StatusWindow.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/SubPath.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/SubPath.h` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/XReferences.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/print/pdfwriter/XReferences.h` | — | — | — | — | unknown | `original not found` |
| `distro/rest/build/jam/BuildFeatures` | `haiku/build/jam/BuildFeatures` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/build/jam/OptionalPackages` | `haiku/build/jam/OptionalPackages` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/build/jam/images/definitions/common-tail` | `haiku/build/jam/images/definitions/common-tail` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/data/etc/profile` | `haiku/data/etc/profile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/data/launch/user` | `haiku/data/launch/user` | `cac14b1573` | 6 | 2 | ok | `needs marking` |
| `distro/rest/data/system/boot/SetupEnvironment` | `haiku/data/system/boot/SetupEnvironment` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/rest/headers/build/os/app/Message.h` | `haiku/headers/build/os/app/Message.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/headers/libs/print/libprint/Exports.h` | `haiku/headers/libs/print/libprint/Exports.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/headers/libs/print/libprint/PrinterDriver.h` | `haiku/headers/libs/print/libprint/PrinterDriver.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/headers/os/app/Looper.h` | `haiku/headers/os/app/Looper.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/headers/os/app/Message.h` | `haiku/headers/os/app/Message.h` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/rest/headers/os/interface/Input.h` | `haiku/headers/os/interface/Input.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/headers/os/interface/MenuBar.h` | `haiku/headers/os/interface/MenuBar.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/headers/os/interface/Window.h` | `haiku/headers/os/interface/Window.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/headers/os/locale/FormattingConventions.h` | `haiku/headers/os/locale/FormattingConventions.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/headers/os/locale/LocaleRoster.h` | `haiku/headers/os/locale/LocaleRoster.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/headers/posix/net/if.h` | `haiku/headers/posix/net/if.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/headers/private/app/MessageAdapter.h` | `haiku/headers/private/app/MessageAdapter.h` | `upstream/c8998989a8` | 0 | 0 | ok | `clean` |
| `distro/rest/headers/private/app/MessageUtils.h` | `haiku/headers/private/app/MessageUtils.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/headers/private/app/ServerProtocol.h` | `haiku/headers/private/app/ServerProtocol.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/headers/private/app/ServerReadOnlyMemory.h` | `haiku/headers/private/app/ServerReadOnlyMemory.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/headers/private/input/InputServerTypes.h` | `haiku/headers/private/input/InputServerTypes.h` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/rest/headers/private/interface/ViewPrivate.h` | `haiku/headers/private/interface/ViewPrivate.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/headers/private/locale/LocaleRosterData.h` | `haiku/headers/private/locale/LocaleRosterData.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/headers/private/net/arp_control.h` | `haiku/headers/private/net/arp_control.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/headers/private/net/net_datalink.h` | `haiku/headers/private/net/net_datalink.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/headers/private/system/tls.h` | `haiku/headers/private/system/tls.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/input_server/devices/mouse/MouseInputDevice.cpp` | `haiku/src/add-ons/input_server/devices/mouse/MouseInputDevice.cpp` | `cac14b1573` | 16 | 8 | ok | `needs marking` |
| `distro/rest/src/add-ons/input_server/devices/mouse/movement_maker.cpp` | `haiku/src/add-ons/input_server/devices/mouse/movement_maker.cpp` | `cac14b1573` | 15 | 5 | ok | `needs marking` |
| `distro/rest/src/add-ons/input_server/devices/mouse/movement_maker.h` | `haiku/src/add-ons/input_server/devices/mouse/movement_maker.h` | `cac14b1573` | 7 | 2 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/btrfs/BTree.cpp` | `haiku/src/add-ons/kernel/file_systems/btrfs/BTree.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/file_systems/btrfs/Inode.cpp` | `haiku/src/add-ons/kernel/file_systems/btrfs/Inode.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/file_systems/btrfs/Volume.cpp` | `haiku/src/add-ons/kernel/file_systems/btrfs/Volume.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ext2/Attribute.cpp` | `haiku/src/add-ons/kernel/file_systems/ext2/Attribute.cpp` | `cac14b1573` | 13 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ext2/DirectoryIterator.cpp` | `haiku/src/add-ons/kernel/file_systems/ext2/DirectoryIterator.cpp` | `cac14b1573` | 14 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ext2/Inode.cpp` | `haiku/src/add-ons/kernel/file_systems/ext2/Inode.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/file_systems/ext2/Volume.cpp` | `haiku/src/add-ons/kernel/file_systems/ext2/Volume.cpp` | `cac14b1573` | 17 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ext2/ext2.h` | `haiku/src/add-ons/kernel/file_systems/ext2/ext2.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/file_systems/iso9660/iso9660.cpp` | `haiku/src/add-ons/kernel/file_systems/iso9660/iso9660.cpp` | `cac14b1573` | 16 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/iso9660/iso9660_identify.cpp` | `haiku/src/add-ons/kernel/file_systems/iso9660/iso9660_identify.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/file_systems/iso9660/iso9660_identify.h` | `haiku/src/add-ons/kernel/file_systems/iso9660/iso9660_identify.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/file_systems/iso9660/kernel_interface.cpp` | `haiku/src/add-ons/kernel/file_systems/iso9660/kernel_interface.cpp` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/kernel_interface.cpp` | `haiku/src/add-ons/kernel/file_systems/ntfs/kernel_interface.cpp` | `cac14b1573` | 10 | 1 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/acls.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/acls.c` | `cac14b1573` | 31 | 28 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/acls.h` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/acls.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/attrib.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/attrib.c` | `cac14b1573` | 63 | 63 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/attrlist.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/attrlist.c` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/attrlist.h` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/attrlist.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/bitmap.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/bitmap.c` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/bootsect.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/bootsect.c` | `cac14b1573` | 5 | 3 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/compress.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/compress.c` | `cac14b1573` | 40 | 38 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/config.h` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/config.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/debug.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/debug.c` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/debug.h` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/debug.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/dir.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/dir.c` | `cac14b1573` | 14 | 14 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/ea.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/ea.c` | `cac14b1573` | 14 | 14 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/index.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/index.c` | `cac14b1573` | 19 | 17 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/index.h` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/index.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/inode.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/inode.c` | `cac14b1573` | 8 | 8 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/ioctl.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/ioctl.c` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/layout.h` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/layout.h` | `cac14b1573` | 13 | 12 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/lcnalloc.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/lcnalloc.c` | `cac14b1573` | 5 | 5 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/lcnalloc.h` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/lcnalloc.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/logfile.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/logfile.c` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/logging.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/logging.c` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/logging.h` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/logging.h` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/mft.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/mft.c` | `cac14b1573` | 18 | 18 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/mst.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/mst.c` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/object_id.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/object_id.c` | `cac14b1573` | 7 | 7 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/reparse.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/reparse.c` | `cac14b1573` | 15 | 14 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/runlist.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/runlist.c` | `cac14b1573` | 15 | 13 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/security.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/security.c` | `cac14b1573` | 43 | 41 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/unistr.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/unistr.c` | `cac14b1573` | 21 | 21 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/volume.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/volume.c` | `cac14b1573` | 9 | 9 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/win32_io.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/win32_io.c` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/xattrs.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/xattrs.c` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/lowntfs.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/lowntfs.c` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/lowntfs.h` | `haiku/src/add-ons/kernel/file_systems/ntfs/lowntfs.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/utils/mkntfs.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/utils/mkntfs.c` | `cac14b1573` | 29 | 26 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/ntfs/utils/utils.c` | `haiku/src/add-ons/kernel/file_systems/ntfs/utils/utils.c` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/udf/Icb.cpp` | `haiku/src/add-ons/kernel/file_systems/udf/Icb.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/file_systems/udf/kernel_interface.cpp` | `haiku/src/add-ons/kernel/file_systems/udf/kernel_interface.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/file_systems/xfs/Volume.cpp` | `haiku/src/add-ons/kernel/file_systems/xfs/Volume.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/network/datalink_protocols/arp/arp.cpp` | `haiku/src/add-ons/kernel/network/datalink_protocols/arp/arp.cpp` | `cac14b1573` | 8 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/network/datalink_protocols/ipv6_datagram/ipv6_datagram.cpp` | `haiku/src/add-ons/kernel/network/datalink_protocols/ipv6_datagram/ipv6_datagram.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/network/protocols/icmp6/icmp6.cpp` | `haiku/src/add-ons/kernel/network/protocols/icmp6/icmp6.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/network/protocols/ipv4/ipv4.cpp` | `haiku/src/add-ons/kernel/network/protocols/ipv4/ipv4.cpp` | `cac14b1573` | 14 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/network/protocols/ipv6/ipv6.cpp` | `haiku/src/add-ons/kernel/network/protocols/ipv6/ipv6.cpp` | `cac14b1573` | 25 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/network/protocols/ipv6/ipv6_address.cpp` | `haiku/src/add-ons/kernel/network/protocols/ipv6/ipv6_address.cpp` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/network/protocols/tcp/TCPEndpoint.cpp` | `haiku/src/add-ons/kernel/network/protocols/tcp/TCPEndpoint.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/network/protocols/tcp/tcp.cpp` | `haiku/src/add-ons/kernel/network/protocols/tcp/tcp.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/network/protocols/udp/udp.cpp` | `haiku/src/add-ons/kernel/network/protocols/udp/udp.cpp` | `cac14b1573` | 11 | 4 | ok | `needs marking` |
| `distro/rest/src/add-ons/kernel/network/stack/datalink.cpp` | `haiku/src/add-ons/kernel/network/stack/datalink.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/network/stack/interfaces.cpp` | `haiku/src/add-ons/kernel/network/stack/interfaces.cpp` | `cac14b1573` | 7 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/network/stack/net_buffer.cpp` | `haiku/src/add-ons/kernel/network/stack/net_buffer.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/kernel/network/stack/routes.cpp` | `haiku/src/add-ons/kernel/network/stack/routes.cpp` | `cac14b1573` | 15 | 1 | ok | `needs marking` |
| `distro/rest/src/add-ons/print/transports/ipp/HttpURLConnection.cpp` | `haiku/src/add-ons/print/transports/ipp/HttpURLConnection.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/print/transports/ipp/Ipp.cpp` | `haiku/src/add-ons/print/transports/ipp/Ipp.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/print/transports/ipp/IppContent.cpp` | `haiku/src/add-ons/print/transports/ipp/IppContent.cpp` | `cac14b1573` | 15 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/print/transports/ipp/IppContent.h` | `haiku/src/add-ons/print/transports/ipp/IppContent.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/print/transports/ipp/IppTransport.cpp` | `haiku/src/add-ons/print/transports/ipp/IppTransport.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/print/transports/ipp/Jamfile` | `haiku/src/add-ons/print/transports/ipp/Jamfile` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/print/transports/shared/Socket.cpp` | `haiku/src/add-ons/print/transports/shared/Socket.cpp` | `cac14b1573` | 8 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/print/transports/shared/Socket.h` | `haiku/src/add-ons/print/transports/shared/Socket.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/avif/Jamfile` | `haiku/src/add-ons/translators/avif/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/bmp/BMPTranslator.cpp` | `haiku/src/add-ons/translators/bmp/BMPTranslator.cpp` | `cac14b1573` | 9 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/gif/GIFLoad.cpp` | `haiku/src/add-ons/translators/gif/GIFLoad.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/icns/Jamfile` | `haiku/src/add-ons/translators/icns/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/jpeg/Jamfile` | `haiku/src/add-ons/translators/jpeg/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/jpeg2000/Jamfile` | `haiku/src/add-ons/translators/jpeg2000/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/pcx/PCX.cpp` | `haiku/src/add-ons/translators/pcx/PCX.cpp` | `cac14b1573` | 8 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/png/Jamfile` | `haiku/src/add-ons/translators/png/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/psd/PSDLoader.cpp` | `haiku/src/add-ons/translators/psd/PSDLoader.cpp` | `cac14b1573` | 30 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/raw/RAW.cpp` | `haiku/src/add-ons/translators/raw/RAW.cpp` | `cac14b1573` | 9 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/raw/RAW.h` | `haiku/src/add-ons/translators/raw/RAW.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/sgi/SGIImage.cpp` | `haiku/src/add-ons/translators/sgi/SGIImage.cpp` | `cac14b1573` | 20 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/sgi/SGIImage.h` | `haiku/src/add-ons/translators/sgi/SGIImage.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/tga/TGATranslator.cpp` | `haiku/src/add-ons/translators/tga/TGATranslator.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/tiff/Jamfile` | `haiku/src/add-ons/translators/tiff/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/webp/Jamfile` | `haiku/src/add-ons/translators/webp/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/webp/WebPTranslator.cpp` | `haiku/src/add-ons/translators/webp/WebPTranslator.cpp` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/rest/src/add-ons/translators/wonderbrush/Jamfile` | `haiku/src/add-ons/translators/wonderbrush/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/add-ons/translators/wonderbrush/Layer.cpp` | `haiku/src/add-ons/translators/wonderbrush/Layer.cpp` | `cac14b1573` | 15 | 0 | ok | `clean` |
| `distro/rest/src/apps/aboutsystem/AboutContent.cpp` | `haiku/src/apps/aboutsystem/AboutSystem.cpp` | `upstream/c8998989a8` | 34 | 28 | ok | `needs marking` |
| `distro/rest/src/apps/aboutsystem/AboutSystem.rdef` | `haiku/src/apps/aboutsystem/AboutSystem.rdef` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/aboutsystem/Jamfile` | `haiku/src/apps/aboutsystem/Jamfile` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/bootmanager/BootManagerController.cpp` | `haiku/src/apps/bootmanager/BootManagerController.cpp` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/charactermap/CharacterWindow.cpp` | `haiku/src/apps/charactermap/CharacterWindow.cpp` | `cac14b1573` | 4 | 2 | ok | `needs marking` |
| `distro/rest/src/apps/codycam/CodyCam.cpp` | `haiku/src/apps/codycam/CodyCam.cpp` | `cac14b1573` | 6 | 6 | ok | `needs marking` |
| `distro/rest/src/apps/codycam/VideoConsumer.cpp` | `haiku/src/apps/codycam/VideoConsumer.cpp` | `cac14b1573` | 3 | 2 | ok | `needs marking` |
| `distro/rest/src/apps/deskbar/icons.rdef` | `haiku/src/apps/deskbar/icons.rdef` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/drivesetup/CreateParametersPanel.cpp` | `haiku/src/apps/drivesetup/CreateParametersPanel.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/drivesetup/Jamfile` | `haiku/src/apps/drivesetup/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/apps/drivesetup/MainWindow.cpp` | `haiku/src/apps/drivesetup/MainWindow.cpp` | `cac14b1573` | 8 | 0 | ok | `clean` |
| `distro/rest/src/apps/drivesetup/PartitionList.cpp` | `haiku/src/apps/drivesetup/PartitionList.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/rest/src/apps/drivesetup/PartitionList.h` | `haiku/src/apps/drivesetup/PartitionList.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/apps/drivesetup/Support.cpp` | `haiku/src/apps/drivesetup/Support.cpp` | `cac14b1573` | 1 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/expander/ExpanderThread.cpp` | `haiku/src/apps/expander/ExpanderThread.cpp` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/rest/src/apps/firstbootprompt/BootPrompt.cpp` | `haiku/src/apps/firstbootprompt/BootPrompt.cpp` | `cac14b1573` | 9 | 0 | ok | `clean` |
| `distro/rest/src/apps/firstbootprompt/BootPrompt.h` | `haiku/src/apps/firstbootprompt/BootPrompt.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/apps/firstbootprompt/BootPrompt.rdef` | `haiku/src/apps/firstbootprompt/BootPrompt.rdef` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/apps/firstbootprompt/BootPromptWindow.cpp` | `haiku/src/apps/firstbootprompt/BootPromptWindow.cpp` | `cac14b1573` | 20 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/firstbootprompt/BootPromptWindow.h` | `haiku/src/apps/firstbootprompt/BootPromptWindow.h` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/firstbootprompt/Jamfile` | `haiku/src/apps/firstbootprompt/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/apps/firstbootprompt/LanguageKeymap.cpp` | — | — | — | — | unknown | `original not found` |
| `distro/rest/src/apps/firstbootprompt/LanguageKeymap.h` | — | — | — | — | unknown | `original not found` |
| `distro/rest/src/apps/installer/Installer.rdef` | `haiku/src/apps/installer/Installer.rdef` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/apps/installer/InstallerApp.cpp` | `haiku/src/apps/installer/InstallerApp.cpp` | `cac14b1573` | 11 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/installer/InstallerApp.h` | `haiku/src/apps/installer/InstallerApp.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/apps/installer/InstallerDefs.h` | `haiku/src/apps/installer/InstallerDefs.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/apps/installer/Jamfile` | `haiku/src/apps/installer/Jamfile` | `cac14b1573` | 9 | 8 | ok | `needs marking` |
| `distro/rest/src/apps/installer/ProgressReporter.cpp` | `haiku/src/apps/installer/ProgressReporter.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/apps/installer/WorkerThread.cpp` | `haiku/src/apps/installer/WorkerThread.cpp` | `cac14b1573` | 45 | 2 | ok | `needs marking` |
| `distro/rest/src/apps/installer/WorkerThread.h` | `haiku/src/apps/installer/WorkerThread.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/apps/mediaplayer/Controller.cpp` | `haiku/src/apps/mediaplayer/Controller.cpp` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/mediaplayer/supplier/ProxyAudioSupplier.cpp` | `haiku/src/apps/mediaplayer/supplier/ProxyAudioSupplier.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/apps/networkstatus/Jamfile` | `haiku/src/apps/networkstatus/Jamfile` | `cac14b1573` | 3 | 2 | ok | `needs marking` |
| `distro/rest/src/apps/networkstatus/NetworkStatusView.cpp` | `haiku/src/apps/networkstatus/NetworkStatusView.cpp` | `cac14b1573` | 23 | 4 | ok | `needs marking` |
| `distro/rest/src/apps/networkstatus/NetworkStatusView.h` | `haiku/src/apps/networkstatus/NetworkStatusView.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/apps/recovery/RecoveryHomeIcon.rdef` | — | — | — | — | unknown | `original not found` |
| `distro/rest/src/apps/showimage/ShowImageWindow.cpp` | `haiku/src/apps/showimage/ShowImageWindow.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/apps/terminal/TermConst.cpp` | `haiku/src/apps/terminal/TermConst.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/apps/terminal/TermConst.h` | `haiku/src/apps/terminal/TermConst.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/apps/terminal/TermViewStates.cpp` | `haiku/src/apps/terminal/TermViewStates.cpp` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/rest/src/apps/terminal/TermViewStates.h` | `haiku/src/apps/terminal/TermViewStates.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/bin/autologin.cpp` | `haiku/src/bin/autologin.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/bin/mountvolume.cpp` | `haiku/src/bin/mountvolume.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/bin/multiuser/multiuser_utils.cpp` | `haiku/src/bin/multiuser/multiuser_utils.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/bin/network/ping/ping6.c` | `haiku/src/bin/network/ping/ping6.c` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/bin/open.cpp` | `haiku/src/bin/open.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/build/libbe/app/Message.cpp` | `haiku/src/build/libbe/app/Message.cpp` | `cac14b1573` | 12 | 12 | ok | `needs marking` |
| `distro/rest/src/data/directory_attrs/home-desktop.rdef` | `haiku/src/data/directory_attrs/home-desktop.rdef` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/kits/app/LinkReceiver.cpp` | `haiku/src/kits/app/LinkReceiver.cpp` | `cac14b1573` | 5 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/app/Looper.cpp` | `haiku/src/kits/app/Looper.cpp` | `cac14b1573` | 9 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/app/MessageAdapter.cpp` | `haiku/src/kits/app/MessageAdapter.cpp` | `cac14b1573` | 40 | 7 | ok | `needs marking` |
| `distro/rest/src/kits/interface/Bitmap.cpp` | `haiku/src/kits/interface/Bitmap.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/kits/interface/ColumnTypes.cpp` | `haiku/src/kits/interface/ColumnTypes.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/kits/interface/Font.cpp` | `haiku/src/kits/interface/Font.cpp` | `cac14b1573` | 10 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/interface/Shape.cpp` | `haiku/src/kits/interface/Shape.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/rest/src/kits/interface/View.cpp` | `haiku/src/kits/interface/View.cpp` | `cac14b1573` | 15 | 0 | ok | `clean` |
| `distro/rest/src/kits/network/libnetapi/Certificate.cpp` | `haiku/src/kits/network/libnetapi/Certificate.cpp` | `cac14b1573` | 10 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/network/libnetapi/Jamfile` | `haiku/src/kits/network/libnetapi/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/kits/network/libnetapi/NetworkSettings.cpp` | `haiku/src/kits/network/libnetapi/NetworkSettings.cpp` | `cac14b1573` | 14 | 4 | ok | `needs marking` |
| `distro/rest/src/kits/network/libnetapi/ProxySecureSocket.cpp` | `haiku/src/kits/network/libnetapi/ProxySecureSocket.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/network/libnetapi/SecureSocket.cpp` | `haiku/src/kits/network/libnetapi/SecureSocket.cpp` | `cac14b1573` | 10 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/network/libnetservices/NetworkCookie.cpp` | `haiku/src/kits/network/libnetservices/NetworkCookie.cpp` | `cac14b1573` | 11 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/network/libnetservices/NetworkCookieJar.cpp` | `haiku/src/kits/network/libnetservices/NetworkCookieJar.cpp` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/network/libnetservices2/HttpParser.cpp` | `haiku/src/kits/network/libnetservices2/HttpParser.cpp` | `cac14b1573` | 17 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/network/libnetservices2/HttpParser.h` | `haiku/src/kits/network/libnetservices2/HttpParser.h` | `cac14b1573` | 4 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/network/libnetservices2/HttpSession.cpp` | `haiku/src/kits/network/libnetservices2/HttpSession.cpp` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/rest/src/kits/package/ActivateRepositoryConfigJob.cpp` | `haiku/src/kits/package/ActivateRepositoryConfigJob.cpp` | `cac14b1573` | 4 | 2 | ok | `needs marking` |
| `distro/rest/src/kits/package/DaemonClient.cpp` | `haiku/src/kits/package/DaemonClient.cpp` | `cac14b1573` | 6 | 1 | ok | `needs marking` |
| `distro/rest/src/kits/package/Jamfile` | `haiku/src/kits/package/Jamfile` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/rest/src/kits/package/RemoveRepositoryJob.cpp` | `haiku/src/kits/package/RemoveRepositoryJob.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/kits/package/hpkg/ReaderImplBase.cpp` | `haiku/src/kits/package/hpkg/ReaderImplBase.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/kits/package/hpkg/v1/ReaderImplBaseV1.cpp` | `haiku/src/kits/package/hpkg/v1/ReaderImplBaseV1.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/kits/package/manager/PackageManager.cpp` | `haiku/src/kits/package/manager/PackageManager.cpp` | `cac14b1573` | 4 | 1 | ok | `needs marking` |
| `distro/rest/src/kits/shared/StringForRate.cpp` | `haiku/src/kits/shared/StringForRate.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/kits/shared/StringForSize.cpp` | `haiku/src/kits/shared/StringForSize.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/kits/storage/AppFileInfo.cpp` | `haiku/src/kits/storage/AppFileInfo.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/libs/print/libprint/PrinterDriver.cpp` | `haiku/src/libs/print/libprint/PrinterDriver.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/preferences/network/InterfaceAddressView.cpp` | `haiku/src/preferences/network/InterfaceAddressView.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/preferences/network/Jamfile` | `haiku/src/preferences/network/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/preferences/network/NetworkWindow.cpp` | `haiku/src/preferences/network/NetworkWindow.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/preferences/printers/AddPrinterDialog.cpp` | `haiku/src/preferences/printers/AddPrinterDialog.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/rest/src/preferences/printers/Jamfile` | `haiku/src/preferences/printers/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/preferences/printers/JobListView.cpp` | `haiku/src/preferences/printers/JobListView.cpp` | `cac14b1573` | 12 | 0 | ok | `needs marking` |
| `distro/rest/src/preferences/printers/JobListView.h` | `haiku/src/preferences/printers/JobListView.h` | `cac14b1573` | 7 | 0 | ok | `clean` |
| `distro/rest/src/preferences/printers/PrinterListView.cpp` | `haiku/src/preferences/printers/PrinterListView.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/rest/src/preferences/printers/PrintersWindow.cpp` | `haiku/src/preferences/printers/PrintersWindow.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/preferences/printers/TestPageView.cpp` | `haiku/src/preferences/printers/TestPageView.cpp` | `cac14b1573` | 7 | 0 | ok | `clean` |
| `distro/rest/src/preferences/printers/TestPageView.h` | `haiku/src/preferences/printers/TestPageView.h` | `cac14b1573` | 3 | 1 | ok | `needs marking` |
| `distro/rest/src/preferences/repositories/Jamfile` | `haiku/src/preferences/repositories/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/preferences/repositories/RepositoriesSettings.cpp` | `haiku/src/preferences/repositories/RepositoriesSettings.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/preferences/repositories/RepositoriesWindow.cpp` | `haiku/src/preferences/repositories/RepositoriesWindow.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/preferences/screen/Jamfile` | `haiku/src/preferences/screen/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/preferences/screen/ScreenWindow.cpp` | `haiku/src/preferences/screen/ScreenWindow.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/preferences/time/BaseView.cpp` | `haiku/src/preferences/time/BaseView.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/preferences/time/DateTimeView.cpp` | `haiku/src/preferences/time/DateTimeView.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/preferences/time/Jamfile` | `haiku/src/preferences/time/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/preferences/time/TimeWindow.cpp` | `haiku/src/preferences/time/TimeWindow.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/preferences/time/ZoneView.cpp` | `haiku/src/preferences/time/ZoneView.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/preferences/time/ntp.cpp` | `haiku/src/preferences/time/ntp.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/preferences/virtualmemory/Jamfile` | `haiku/src/preferences/virtualmemory/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/preferences/virtualmemory/Settings.cpp` | `haiku/src/preferences/virtualmemory/Settings.cpp` | `cac14b1573` | 3 | 1 | ok | `needs marking` |
| `distro/rest/src/preferences/virtualmemory/SettingsWindow.cpp` | `haiku/src/preferences/virtualmemory/SettingsWindow.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/servers/app/BitmapManager.cpp` | `haiku/src/servers/app/BitmapManager.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/servers/app/ServerApp.cpp` | `haiku/src/servers/app/ServerApp.cpp` | `cac14b1573` | 61 | 8 | ok | `needs marking` |
| `distro/rest/src/servers/app/ServerPicture.cpp` | `haiku/src/servers/app/ServerPicture.cpp` | `cac14b1573` | 32 | 0 | ok | `clean` |
| `distro/rest/src/servers/app/font/FontManager.cpp` | `haiku/src/servers/app/font/FontManager.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/servers/app/stackandtile/StackAndTile.cpp` | `haiku/src/servers/app/stackandtile/StackAndTile.cpp` | `cac14b1573` | 3 | 0 | ok | `needs marking` |
| `distro/rest/src/servers/debug/DebugServer.cpp` | `haiku/src/servers/debug/DebugServer.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/servers/debug/Jamfile` | `haiku/src/servers/debug/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/servers/input/AddOnManager.cpp` | `haiku/src/servers/input/AddOnManager.cpp` | `cac14b1573` | 5 | 3 | ok | `needs marking` |
| `distro/rest/src/servers/input/InputServer.cpp` | `haiku/src/servers/input/InputServer.cpp` | `cac14b1573` | 47 | 9 | ok | `needs marking` |
| `distro/rest/src/servers/input/InputServer.h` | `haiku/src/servers/input/InputServer.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/servers/input/Jamfile` | `haiku/src/servers/input/Jamfile` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/servers/launch/LaunchDaemon.cpp` | `haiku/src/servers/launch/LaunchDaemon.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/rest/src/servers/mail/DeskbarView.cpp` | `haiku/src/servers/mail/DeskbarView.cpp` | `cac14b1573` | 9 | 0 | ok | `needs marking` |
| `distro/rest/src/servers/mail/DeskbarView.h` | `haiku/src/servers/mail/DeskbarView.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/servers/mail/Jamfile` | `haiku/src/servers/mail/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/servers/net/AutoconfigLooper.cpp` | `haiku/src/servers/net/AutoconfigLooper.cpp` | `cac14b1573` | 19 | 0 | ok | `clean` |
| `distro/rest/src/servers/net/AutoconfigLooper.h` | `haiku/src/servers/net/AutoconfigLooper.h` | `cac14b1573` | 7 | 0 | ok | `clean` |
| `distro/rest/src/servers/net/DHCPClient.cpp` | `haiku/src/servers/net/DHCPClient.cpp` | `cac14b1573` | 78 | 1 | ok | `needs marking` |
| `distro/rest/src/servers/net/DHCPClient.h` | `haiku/src/servers/net/DHCPClient.h` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/rest/src/servers/net/Jamfile` | `haiku/src/servers/net/Jamfile` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/rest/src/servers/net/NetServer.cpp` | `haiku/src/servers/net/NetServer.cpp` | `cac14b1573` | 42 | 2 | ok | `needs marking` |
| `distro/rest/src/servers/package/CommitTransactionHandler.cpp` | `haiku/src/servers/package/CommitTransactionHandler.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/servers/package/Jamfile` | `haiku/src/servers/package/Jamfile` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/rest/src/servers/package/PackageDaemon.cpp` | `haiku/src/servers/package/PackageDaemon.cpp` | `cac14b1573` | 7 | 1 | ok | `needs marking` |
| `distro/rest/src/servers/package/PackageDaemon.h` | `haiku/src/servers/package/PackageDaemon.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/servers/package/Root.cpp` | `haiku/src/servers/package/Root.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/servers/package/Root.h` | `haiku/src/servers/package/Root.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/servers/package/Volume.cpp` | `haiku/src/servers/package/Volume.cpp` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/rest/src/servers/package/Volume.h` | `haiku/src/servers/package/Volume.h` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/rest/src/servers/print/ConfigWindow.cpp` | `haiku/src/servers/print/ConfigWindow.cpp` | `cac14b1573` | 10 | 6 | ok | `needs marking` |
| `distro/rest/src/servers/print/ConfigWindow.h` | `haiku/src/servers/print/ConfigWindow.h` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/servers/print/Jamfile` | `haiku/src/servers/print/Jamfile` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/servers/print/PrintServerApp.R5.cpp` | `haiku/src/servers/print/PrintServerApp.R5.cpp` | `cac14b1573` | 8 | 0 | ok | `needs marking` |
| `distro/rest/src/servers/print/PrintServerApp.Scripting.cpp` | `haiku/src/servers/print/PrintServerApp.Scripting.cpp` | `cac14b1573` | 6 | 0 | ok | `needs marking` |
| `distro/rest/src/servers/print/PrintServerApp.cpp` | `haiku/src/servers/print/PrintServerApp.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/rest/src/servers/print/PrintServerApp.h` | `haiku/src/servers/print/PrintServerApp.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/servers/print/Printer.cpp` | `haiku/src/servers/print/Printer.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/rest/src/system/kernel/fs/fd.cpp` | `haiku/src/system/kernel/fs/fd.cpp` | `cac14b1573` | 2 | 0 | ok | `needs marking` |
| `distro/rest/src/system/kernel/fs/socket.cpp` | `haiku/src/system/kernel/fs/socket.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/system/kernel/messaging/KMessage.cpp` | `haiku/src/system/kernel/messaging/KMessage.cpp` | `cac14b1573` | 7 | 0 | ok | `needs marking` |
| `distro/rest/src/system/libnetwork/netresolv/net/getaddrinfo.c` | `haiku/src/system/libnetwork/netresolv/net/getaddrinfo.c` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/system/libnetwork/netresolv/net/gethnamaddr.c` | `haiku/src/system/libnetwork/netresolv/net/gethnamaddr.c` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/system/libnetwork/netresolv/resolv/res_state.c` | `haiku/src/system/libnetwork/netresolv/resolv/res_state.c` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/rest/src/system/libroot/os/driver_settings.cpp` | `haiku/src/system/libroot/os/driver_settings.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/system/libroot/os/find_directory.cpp` | `haiku/src/system/libroot/os/find_directory.cpp` | `cac14b1573` | 5 | 0 | ok | `clean` |
| `distro/rest/src/system/libroot/os/find_paths.cpp` | `haiku/src/system/libroot/os/find_paths.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/rest/src/system/libroot/posix/stdlib/exit.cpp` | `haiku/src/system/libroot/posix/stdlib/exit.cpp` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/system/runtime_loader/elf.cpp` | `haiku/src/system/runtime_loader/elf.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/system/runtime_loader/elf_symbol_lookup.cpp` | `haiku/src/system/runtime_loader/elf_symbol_lookup.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/system/runtime_loader/elf_tls.cpp` | `haiku/src/system/runtime_loader/elf_tls.cpp` | `cac14b1573` | 18 | 4 | ok | `needs marking` |
| `distro/rest/src/system/runtime_loader/elf_tls.h` | `haiku/src/system/runtime_loader/elf_tls.h` | `cac14b1573` | 10 | 4 | ok | `needs marking` |
| `distro/rest/src/system/runtime_loader/runtime_loader.cpp` | `haiku/src/system/runtime_loader/runtime_loader.cpp` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/tests/kits/net/netservices2/HttpProtocolTest.cpp` | `haiku/src/tests/kits/net/netservices2/HttpProtocolTest.cpp` | `cac14b1573` | 7 | 0 | ok | `clean` |
| `distro/rest/src/tests/kits/net/netservices2/HttpProtocolTest.h` | `haiku/src/tests/kits/net/netservices2/HttpProtocolTest.h` | `cac14b1573` | 3 | 0 | ok | `clean` |
| `distro/rest/src/tests/kits/net/netservices2/Jamfile` | `haiku/src/tests/kits/net/netservices2/Jamfile` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/rest/src/tests/kits/net/netservices2/testserver.py` | `haiku/src/tests/kits/net/netservices2/testserver.py` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/rest/src/tests/kits/net/service/CookieTest.cpp` | `haiku/src/tests/kits/net/service/CookieTest.cpp` | `cac14b1573` | 6 | 0 | ok | `clean` |
| `distro/settings/AntialiasingSettingsView.cpp` | `haiku/src/preferences/appearance/AntialiasingSettingsView.cpp` | `cac14b1573` | 5 | 4 | ok | `needs marking` |
| `distro/settings/AntialiasingSettingsView.h` | `haiku/src/preferences/appearance/AntialiasingSettingsView.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/settings/Colors.cpp` | `haiku/src/preferences/appearance/Colors.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/settings/Colors.h` | `haiku/src/preferences/appearance/Colors.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/settings/ColorsView.cpp` | `haiku/src/preferences/appearance/ColorsView.cpp` | `cac14b1573` | 6 | 6 | ok | `needs marking` |
| `distro/settings/ColorsView.h` | `haiku/src/preferences/appearance/ColorsView.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/settings/FakeScrollBar.cpp` | `haiku/src/preferences/appearance/FakeScrollBar.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/settings/FakeScrollBar.h` | `haiku/src/preferences/appearance/FakeScrollBar.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/settings/FontSelectionView.cpp` | `haiku/src/preferences/appearance/FontSelectionView.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/settings/FontSelectionView.h` | `haiku/src/preferences/appearance/FontSelectionView.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/settings/FontView.cpp` | `haiku/src/preferences/appearance/FontView.cpp` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/settings/FontView.h` | `haiku/src/preferences/appearance/FontView.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/settings/LookAndFeelSettingsView.cpp` | `haiku/src/preferences/appearance/LookAndFeelSettingsView.cpp` | `cac14b1573` | 24 | 7 | ok | `needs marking` |
| `distro/settings/LookAndFeelSettingsView.h` | `haiku/src/preferences/appearance/LookAndFeelSettingsView.h` | `cac14b1573` | 4 | 0 | ok | `clean` |
| `distro/smb/headers/private/mount/MountServer.h` | `haiku/headers/private/mount/MountServer.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/smb/src/add-ons/kernel/file_systems/smbfs/Connection.cpp` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/smb/src/add-ons/kernel/file_systems/smbfs/Connection.h` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/smb/src/add-ons/kernel/file_systems/smbfs/StatCache.cpp` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/smb/src/add-ons/kernel/file_systems/smbfs/StatCache.h` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/smb/src/add-ons/kernel/file_systems/smbfs/smbfs.cpp` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/smb/src/add-ons/kernel/file_systems/userlandfs/kernel_add_on/FileSystem.cpp` | `haiku/src/add-ons/kernel/file_systems/userlandfs/kernel_add_on/FileSystem.cpp` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/smb/src/add-ons/kernel/file_systems/userlandfs/server/UserlandFSServer.cpp` | `haiku/src/add-ons/kernel/file_systems/userlandfs/server/UserlandFSServer.cpp` | `cac14b1573` | 5 | 4 | ok | `needs marking` |
| `distro/smb/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEFileSystem.cpp` | `haiku/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEFileSystem.cpp` | `cac14b1573` | 3 | 2 | ok | `needs marking` |
| `distro/smb/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEVolume.cpp` | `haiku/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEVolume.cpp` | `cac14b1573` | 41 | 34 | ok | `needs marking` |
| `distro/smb/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEVolume.h` | `haiku/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEVolume.h` | `cac14b1573` | 2 | 1 | ok | `needs marking` |
| `distro/smb/src/libs/libsmb2/config.h` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/smb/src/servers/mount/AutoMounter.cpp` | `haiku/src/servers/mount/AutoMounter.cpp` | `cac14b1573` | 21 | 9 | ok | `needs marking` |
| `distro/smb/src/servers/mount/AutoMounter.h` | `haiku/src/servers/mount/AutoMounter.h` | `cac14b1573` | 4 | 2 | ok | `needs marking` |
| `distro/smb/src/servers/mount/Jamfile` | `haiku/src/servers/mount/Jamfile` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/smb/src/servers/mount/NetworkShares.cpp` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/smb/src/servers/mount/NetworkShares.h` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/translators/rtf/ConfigView.cpp` | `haiku/src/add-ons/translators/rtf/ConfigView.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/translators/rtf/ConfigView.h` | `haiku/src/add-ons/translators/rtf/ConfigView.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/translators/rtf/Jamfile` | `haiku/src/add-ons/translators/rtf/Jamfile` | `cac14b1573` | 5 | 2 | ok | `needs marking` |
| `distro/translators/rtf/RTF.cpp` | `haiku/src/add-ons/translators/rtf/RTF.cpp` | `cac14b1573` | 26 | 1 | ok | `needs marking` |
| `distro/translators/rtf/RTF.h` | `haiku/src/add-ons/translators/rtf/RTF.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/translators/rtf/RTFTranslator.cpp` | `haiku/src/add-ons/translators/rtf/RTFTranslator.cpp` | `cac14b1573` | 22 | 3 | ok | `needs marking` |
| `distro/translators/rtf/RTFTranslator.h` | `haiku/src/add-ons/translators/rtf/RTFTranslator.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/translators/rtf/RTFTranslator.rdef` | `haiku/src/add-ons/translators/rtf/RTFTranslator.rdef` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/translators/rtf/main.cpp` | `haiku/src/add-ons/translators/rtf/main.cpp` | `cac14b1573` | 2 | 0 | ok | `clean` |
| `distro/translators/stxt/Jamfile` | `haiku/src/add-ons/translators/stxt/Jamfile` | `cac14b1573` | 5 | 1 | ok | `needs marking` |
| `distro/translators/stxt/STXTMain.cpp` | `haiku/src/add-ons/translators/stxt/STXTMain.cpp` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/translators/stxt/STXTTranslator.cpp` | `haiku/src/add-ons/translators/stxt/STXTTranslator.cpp` | `cac14b1573` | 24 | 2 | ok | `needs marking` |
| `distro/translators/stxt/STXTTranslator.h` | `haiku/src/add-ons/translators/stxt/STXTTranslator.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/translators/stxt/STXTTranslator.rdef` | `haiku/src/add-ons/translators/stxt/STXTTranslator.rdef` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/translators/stxt/STXTView.cpp` | `haiku/src/add-ons/translators/stxt/STXTView.cpp` | `cac14b1573` | 1 | 0 | ok | `clean` |
| `distro/translators/stxt/STXTView.h` | `haiku/src/add-ons/translators/stxt/STXTView.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/user-paths/apps/midiplayer/MidiPlayerWindow.cpp` | `haiku/src/apps/midiplayer/MidiPlayerWindow.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/user-paths/apps/midiplayer/MidiPlayerWindow.h` | `haiku/src/apps/midiplayer/MidiPlayerWindow.h` | `cac14b1573` | 0 | 0 | ok | `clean` |
| `distro/user-paths/apps/poorman/PoorManApplication.cpp` | `haiku/src/apps/poorman/PoorManApplication.cpp` | `cac14b1573` | 2 | 2 | ok | `needs marking` |
| `distro/user-paths/apps/poorman/PoorManPreferencesWindow.cpp` | `haiku/src/apps/poorman/PoorManPreferencesWindow.cpp` | `cac14b1573` | 3 | 3 | ok | `needs marking` |
| `distro/user-paths/apps/poorman/PoorManWindow.cpp` | `haiku/src/apps/poorman/PoorManWindow.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/user-paths/apps/poorman/constants.cpp` | `haiku/src/apps/poorman/constants.cpp` | `cac14b1573` | 4 | 4 | ok | `needs marking` |
| `distro/user-paths/apps/poorman/constants.h` | `haiku/src/apps/poorman/constants.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/user-paths/data/mime_db/application/x-vnd.haiku-virtual-directory` | `haiku/src/data/mime_db/application/x-vnd.haiku-virtual-directory` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/user-paths/preferences/joysticks/JoyWin.cpp` | `haiku/src/preferences/joysticks/JoyWin.cpp` | `cac14b1573` | 5 | 5 | ok | `needs marking` |
| `distro/user-paths/storage/mime/DatabaseLocation.h` | `haiku/headers/private/storage/mime/DatabaseLocation.h` | `cac14b1573` | 1 | 1 | ok | `needs marking` |
| `distro/user-paths/storage/mime/database_support.cpp` | `haiku/src/kits/storage/mime/database_support.cpp` | `cac14b1573` | 5 | 5 | ok | `needs marking` |
| `distro/welcome/welcome_en.html` | — | — | — | — | unknown | `original not found` |
| `distro/wifi/app/WiFi.cpp` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/wifi/app/WiFiWindow.cpp` | — | — | 0 | 0 | changed | `needs header fix` |
| `distro/wifi/app/WiFiWindow.h` | — | — | 0 | 0 | changed | `needs header fix` |

## Detailed findings and fix instructions (all non-clean files)

Every file below has verdict `needs header fix`, `needs marking`, or `original not found`. Line numbers are 1-based on `origin/main` (`6ad037b049b5`).

### A. `needs header fix` (29 files)

- **`distro/app_server/skia/SkiaPainter.cpp`**: restore original header from `haiku/src/servers/app/drawing/Painter/Painter.cpp` (original copyright altered/lost: Copyright 2009, Christian Packmann.; Copyright 2008, Andrej Spielmann <andrej.spielmann@seh.ox.ac.uk>.; Copyright 2005-2014, Stephan Aßmus <superstippi@gmx.de>.); wrap 17, 19-24, 26-32, 34-38, 45-50, 52-53, 55-59, 61-62, 71-73, 76-82, 85-89, 92-94, 97-99, 102-109, 111-117, 119-122, 152-165, 171-181, 184-194, 229-242, 245-246, 249-253, 256-260, 263, 266-270, 273-277, 283-289, 293-294, 301-305, 310, 320-330, 338-341, 398-400, 413-426, 432, 435-436, 438-451, 454-458, 461-464, 473-478, 481-483, 485-490, 493, 499-505, 507, 515-527, 529-544, 546, 548-549, 553-564, 569-572, 579-580, 583-588, 595-614, 691-695, 703-704, 711-712, 715-725, 728-730, 733-751, 754-756, 762-768, 771-773, 777-780, 793-801, 807-810, 813-815, 825-827, 831-867, 885-888, 890-903, 914, 916-917, 919, 949-955, 970-976, 982-993, 999-1008, 1011-1049, 1055-1066, 1130-1135, 1142-1143, 1156-1162, 1169, 1181-1187, 1190-1192, 1200-1202, 1205-1207, 1214-1216, 1219-1221, 1228-1231, 1234-1241, 1244-1246, 1249-1250, 1253-1260, 1271-1272, 1288-1289, 1317, 1319-1320, 1322-1323, 1331-1348, 1356-1357, 1361, 1367, 1369-1374, 1376, 1394-1396, 1400, 1406-1415, 1417-1418, 1422-1424, 1428-1430, 1435, 1437, 1442-1443, 1447-1449, 1451, 1453-1457, 1459-1463, 1468, 1470-1471, 1477, 1479-1480, 1485, 1487-1489, 1492-1497, 1501-1505, 1512-1519, 1523-1526, 1530-1534, 1538-1543, 1547-1551, 1553-1561, 1563, 1567-1573, 1577-1587, 1589, 1593-1600, 1604-1611, 1615-1618, 1622-1625, 1629-1637, 1642-1643, 1645-1649, 1657, 1659-1664, 1671-1679, 1681-1682, 1684-1691, 1693-1695, 1744-1750, 1766, 1768-1772, 1774-1795, 1797-1799, 1801-1811, 1813-1822, 1824-1828, 1962-1967, 1975-1978, 2034-2057, 2063-2066, 2073, 2081-2097, 2099-2102, 2107-2109, 2111-2120, 2127-2129, 2138-2161, 2164-2166, 2169-2189, 2195-2207, 2245-2253, 2259-2277, 2279-2280, 2283-2302, 2324-2343, 2351-2352, 2359-2361, 2369-2377, 2380-2392, 2395-2397, 2399-2410, 2413-2424, 2427-2443, 2449-2456, 2460-2461, 2470-2472, 2474-2475, 2483-2485, 2488-2497, 2503-2509, 2515, 2522, 2524-2530, 2532-2541, 2547, 2549-2550, 2553-2554, 2559, 2564, 2568, 2576-2580, 2582-2592, 2598-2599, 2601, 2603-2619, 2625, 2627, 2629-2640, 2646-2648, 2650, 2652, 2660-2662, 2669-2674, 2681-2688, 2696-2703, 2709-2713, 2720-2723, 2731-2741, 2747-2754, 2760, 2769, 2771-2772, 2774, 2776, 2778, 2789-2790, 2792, 2794-2796, 2798-2799, 2805, 2860, 2869-2872, 2874, 2876, 2878, 2883-2888, 2890-2892, 2894-2900, 2905-2910, 2920-2928, 2936-2937, 2939-2995, 2997-3009, 3013, 3031-3033, 3041-3051, 3057, 3059, 3061-3062, 3068, 3070, 3075, 3077, 3083-3084, 3090-3095, 3099-3114, 3120, 3125-3127, 3129-3134, 3136-3138, 3144-3145, 3150-3151, 3153-3161, 3167, 3171-3175, 3177-3185, 3189-3192, 3199, 3205-3211, 3221-3222, 3224-3241, 3243-3249, 3256-3271, 3279, 3294-3296, 3298-3299, 3301-3303, 3306-3349, 3352-3353, 3368-3370, 3379, 3382-3384, 3427-3428, 3432-3437, 3443-3457, 3464-3476, 3482-3485, 3491-3492, 3495-3504, 3506-3508, 3510-3515, 3517-3535, 3546-3569, 3572-3586, 3612-3625, 3628-3631, 3634-3650, 3652-3654, 3657-3666, 3675-3687, 3703-3704, 3720-3721, 3723-3739, 3782, 3790, 3797-3799, 3802-3805, 3807-3809, 3818-3826, 3831-3835, 3859-3862, 3867-3870, 3873-3876, 3909, 3935-3947, 3962-3976, 3987-3994, 4022-4023, 4074, 4110, 4112-4117, 4124 in a snippet; move 1383 out of the snippet, they are Haiku's.
- **`distro/app_server/skia/SkiaPainter.h`**: restore original header from `haiku/src/servers/app/drawing/Painter/Painter.h` (original copyright missing (replaced/removed): Copyright 2005-2007, Stephan Aßmus <superstippi@gmx.de>.; Copyright 2008, Andrej Spielmann <andrej.spielmann@seh.ox.ac.uk>.; Copyright 2015, Julian Harnath <julian.harnath@rwth-aachen.de>); wrap 14-15, 20-22, 24, 26-28, 30-38, 40-41, 51-56, 58, 66, 71-72, 74, 76-78, 85-89, 92, 94-98, 101, 105, 110, 112, 118-123, 128-137, 142-143, 145-148, 150-151, 154, 176-178, 182, 185, 188, 194, 197, 200-202, 213-215, 218-219, 223-225, 232-234, 236-237, 240, 245-249, 253, 257-262, 267-269, 271-279, 286-295, 297-298, 300-303, 305-311, 316-325, 327, 329-341, 344-345, 347-354, 365-366, 370-371, 374-375, 379, 382-383, 388, 390-391, 393, 396-397, 399, 402-403, 409, 412-413, 415-423, 425-428, 431-432, 435-439, 442, 445-446, 448-477, 479, 482-488, 495-500, 504-514, 516-522, 524, 526, 544-548, 554-555, 557-558, 560-587, 612-613, 615-617, 626-648, 650, 654 in a snippet; move 605 out of the snippet, they are Haiku's.
- **`distro/bluetooth/app/Jamfile`**: restore original header from `haiku/src/preferences/bluetooth/Jamfile` (original had no copyright header; copy added R5-only file copyright header); wrap 14-16, 22 in a snippet.
- **`distro/desktop/src/kits/tracker/NetworkSharesSettings.cpp`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header; remove 5 redundant R5 snippets.
- **`distro/desktop/src/kits/tracker/NetworkSharesSettings.h`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header; remove 3 redundant R5 snippets.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/InputReadyLine.cpp`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/InputReadyLine.h`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/kernel/src/tests/system/libroot/posix/string/memcpy_test.cpp`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/media/src/add-ons/media/media-add-ons/mixer/Interpolate.cpp`**: restore original header from `haiku/src/add-ons/media/media-add-ons/mixer/Interpolate.cpp` (original copyright altered/lost: Copyright 2010-2014 Haiku, inc.); wrap 23-32, 35-45, 48-51, 54-67, 79, 83, 87, 99-102, 104-123, 126, 130, 138, 140-141 in a snippet.
- **`distro/network/wlan/mt7922wifi/glue.c`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/power/server/power_policy.cpp`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header; remove 11 redundant R5 snippets.
- **`distro/power/server/power_policy.h`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header; remove 2 redundant R5 snippets.
- **`distro/print/pdfwriter/BlockingWindow.h`**: restore original header from `haiku/headers/libs/print/libprint/BlockingWindow.h` (original copyright altered/lost: Copyright (c) 2002 Haiku.).
- **`distro/print/pdfwriter/MarginView.h`**: restore original header from `haiku/headers/libs/print/libprint/MarginView.h` (original copyright altered/lost: Copyright (c) 2002 Haiku.).
- **`distro/print/pdfwriter/PageSetupWindow.cpp`**: restore original header from `haiku/src/add-ons/print/drivers/preview/PageSetupWindow.cpp` (original copyright altered/lost: Copyright 2003-2009, Haiku, Inc. All rights reserved.); wrap 39, 41-44, 56, 60, 101, 105, 109, 111, 114, 125, 133, 136-137, 145, 154-156, 159-163, 168-169, 171, 179, 202-203, 205-207, 209-214, 216-220, 227-228, 230-232, 234, 236-237, 242-250, 253, 255-256, 269, 271-272, 281-283, 287-288, 315-317, 319-321, 324, 330-335, 338-342, 344-345, 348-350, 352-353, 356-359, 361-363, 365, 367-375, 378-385, 387-391, 393-397, 400-402, 404-406, 408-410, 412-414, 416-417, 419-421, 423-424, 426-429 in a snippet.
- **`distro/print/pdfwriter/PictureIterator.cpp`**: restore original header from `haiku/src/kits/print/PictureIterator.cpp` (original copyright altered/lost: Copyright (c) 2001, 2002 Haiku.).
- **`distro/print/pdfwriter/PictureIterator.h`**: restore original header from `haiku/headers/private/print/PictureIterator.h` (original copyright altered/lost: Copyright (c) 2001, 2002 Haiku.).
- **`distro/print/pdfwriter/PrintUtils.h`**: restore original header from `haiku/headers/libs/print/libprint/PrintUtils.h` (original copyright altered/lost: Copyright (c) 2001 - 2008 Haiku.).
- **`distro/smb/src/add-ons/kernel/file_systems/smbfs/Connection.cpp`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/smb/src/add-ons/kernel/file_systems/smbfs/Connection.h`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/smb/src/add-ons/kernel/file_systems/smbfs/StatCache.cpp`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/smb/src/add-ons/kernel/file_systems/smbfs/StatCache.h`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/smb/src/add-ons/kernel/file_systems/smbfs/smbfs.cpp`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header; remove 4 redundant R5 snippets.
- **`distro/smb/src/libs/libsmb2/config.h`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/smb/src/servers/mount/NetworkShares.cpp`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header; remove 3 redundant R5 snippets.
- **`distro/smb/src/servers/mount/NetworkShares.h`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/wifi/app/WiFi.cpp`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/wifi/app/WiFiWindow.cpp`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.
- **`distro/wifi/app/WiFiWindow.h`**: replace `Copyright 2026, Haiku, Inc.` header with R5 Operating System Contributors MIT header.

### B. `needs marking` (555 files)

- **`distro/app_server/AccelerantHWInterface.cpp`** (`haiku/src/servers/app/drawing/interface/local/AccelerantHWInterface.cpp` @ `cac14b1573`): wrap 727, 1384, 1399-1400, 1558, 1566 in a snippet.
- **`distro/app_server/AccelerantHWInterface.h`** (`haiku/src/servers/app/drawing/interface/local/AccelerantHWInterface.h` @ `cac14b1573`): wrap 27 in a snippet.
- **`distro/app_server/AppServer.cpp`** (`haiku/src/servers/app/AppServer.cpp` @ `cac14b1573`): wrap 15, 18, 25, 224, 306-307, 353-354, 361 in a snippet; move 90-91, 239, 293, 298 out of the snippet, they are Haiku's.
- **`distro/app_server/OffscreenWindow.cpp`** (`haiku/src/servers/app/OffscreenWindow.cpp` @ `cac14b1573`): wrap 49 in a snippet.
- **`distro/app_server/ServerBitmap.cpp`** (`haiku/src/servers/app/ServerBitmap.cpp` @ `cac14b1573`): wrap 88-89, 105-106, 147, 158-163, 174-179 in a snippet.
- **`distro/app_server/ServerConfig.h`** (`haiku/src/servers/app/ServerConfig.h` @ `cac14b1573`): wrap 34, 37, 40, 43 in a snippet.
- **`distro/app_server/agg-Jamfile`** (`haiku/src/libs/agg/Jamfile` @ `cac14b1573`): wrap 7-8 in a snippet.
- **`distro/app_server/app_server-Jamfile`** (`haiku/src/servers/app/Jamfile` @ `cac14b1573`): wrap 120 in a snippet.
- **`distro/app_server/drawing/AlphaMask.cpp`** (`haiku/src/servers/app/drawing/AlphaMask.cpp` @ `cac14b1573`): wrap 495 in a snippet.
- **`distro/app_server/drawing/Painter/bitmap_painter/DrawBitmapBilinear.h`** (`haiku/src/servers/app/drawing/Painter/bitmap_painter/DrawBitmapBilinear.h` @ `cac14b1573`): wrap 15-17, 30-34, 96, 482, 509, 512-516, 709 in a snippet.
- **`distro/app_server/font/FontCacheEntry.cpp`** (`haiku/src/servers/app/font/FontCacheEntry.cpp` @ `cac14b1573`): wrap 31 in a snippet; move 132, 373, 375, 378, 382-383, 385-386, 390-391 out of the snippet, they are Haiku's.
- **`distro/app_server/local-Jamfile`** (`haiku/src/servers/app/drawing/interface/local/Jamfile` @ `cac14b1573`): wrap 13, 23-31, 33-39, 41, 43-64, 69-84 in a snippet.
- **`distro/apps/text_search/src/apps/text_search/Grepper.cpp`** (`haiku/src/apps/text_search/Grepper.cpp` @ `cac14b1573`): wrap 436-439 in a snippet.
- **`distro/apps/vulkanteapot/VulkanTeapot.rdef`** (`haiku/src/apps/glteapot/GLTeapot.rdef` @ `cac14b1573`): wrap 10, 12, 18-21, 25-34, 40-49 in a snippet.
- **`distro/apps/webpositive/src/apps/webpositive/BrowserWindow.cpp`** (`haiku/src/apps/webpositive/BrowserWindow.cpp` @ `cac14b1573`): wrap 1543, 1546-1549 in a snippet.
- **`distro/archive/src/add-ons/tracker/zipomatic/ZipOMaticWindow.cpp`** (`haiku/src/add-ons/tracker/zipomatic/ZipOMaticWindow.cpp` @ `cac14b1573`): move 177-178, 248, 303, 357, 407-409, 414, 434 out of the snippet, they are Haiku's.
- **`distro/archive/src/add-ons/tracker/zipomatic/ZipperThread.cpp`** (`haiku/src/add-ons/tracker/zipomatic/ZipperThread.cpp` @ `cac14b1573`): move 70-72, 78, 82, 138, 140-141, 148, 195-197, 218, 223, 248-249, 261, 307, 355, 357-358 out of the snippet, they are Haiku's.
- **`distro/archive/src/add-ons/tracker/zipomatic/ZipperThread.h`** (`haiku/src/add-ons/tracker/zipomatic/ZipperThread.h` @ `cac14b1573`): move 45, 47, 83 out of the snippet, they are Haiku's.
- **`distro/bluetooth/kit/RemoteDevice.cpp`** (`haiku/src/kits/bluetooth/RemoteDevice.cpp` @ `cac14b1573`): move 331, 336 out of the snippet, they are Haiku's.
- **`distro/bluetooth/server/BluetoothServer.cpp`** (`haiku/src/servers/bluetooth/BluetoothServer.cpp` @ `cac14b1573`): fix broken markers: L615 SPDX-SnippetBegin inside the block that starts on line 612; L728 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; L790 SPDX-SnippetBegin inside the block that starts on line 767; L1152 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; wrap 12, 41, 124, 345-346, 636-637, 641-646, 722-727, 814-818, 823-826, 828-829, 833-841, 843-847, 849-851, 853, 855-858, 860-861, 1045-1052, 1054-1062, 1065-1069, 1072-1077, 1079-1083, 1085-1088, 1091-1097, 1099-1103, 1105-1109, 1111-1116, 1118-1121, 1124-1128, 1130-1137, 1141-1142, 1144-1146, 1148-1151, 1163, 1170, 1173, 1368-1389, 1489-1490 in a snippet; move 99, 187-189, 337, 379, 391-393, 479, 483, 493, 506, 566, 753-755, 757, 1588, 1686, 1688 out of the snippet, they are Haiku's.
- **`distro/bluetooth/server/BluetoothServer.h`** (`haiku/src/servers/bluetooth/BluetoothServer.h` @ `cac14b1573`): wrap 11 in a snippet.
- **`distro/bluetooth/server/DeviceManager.cpp`** (`haiku/src/servers/bluetooth/DeviceManager.cpp` @ `cac14b1573`): move 182 out of the snippet, they are Haiku's.
- **`distro/bluetooth/server/Jamfile`** (`haiku/src/servers/bluetooth/Jamfile` @ `cac14b1573`): wrap 24, 26-28, 31-38, 41-42, 50-51 in a snippet.
- **`distro/bluetooth/server/LocalDeviceImpl.cpp`** (`haiku/src/servers/bluetooth/LocalDeviceImpl.cpp` @ `cac14b1573`): fix broken markers: L415 SPDX-SnippetBegin inside the block that starts on line 380; L455 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; wrap 25, 427-431, 433-437, 439-442, 444-448, 450-454, 717, 1559, 1587 in a snippet; move 180, 217-219, 286, 2265, 2477 out of the snippet, they are Haiku's.
- **`distro/bluetooth/server/SDPClient.cpp`** (`haiku/src/servers/bluetooth/SDPClient.cpp` @ `cac14b1573`): wrap 2, 167 in a snippet; move 193, 200, 203-204, 316, 433 out of the snippet, they are Haiku's.
- **`distro/bluetooth/server/SDPServer.cpp`** (`haiku/src/servers/bluetooth/SDPServer.cpp` @ `cac14b1573`): wrap 30 in a snippet; move 163, 188 out of the snippet, they are Haiku's.
- **`distro/boot/arch/x86/arch_cpu.cpp`** (`haiku/build/jam/ArchitectureRules` @ `cac14b1573`): wrap 11, 13-17, 19-22, 24, 27-28, 30-32, 34-35, 37-38, 40-41, 43-60, 62-71, 74, 77-85, 89, 134-135, 152, 156-157, 159 in a snippet.
- **`distro/boot/bios_ia32/cpu.cpp`** (`haiku/build/jam/ArchitectureRules` @ `cac14b1573`): wrap 8, 10-14, 16-18, 20, 24-28, 31-32, 35-36, 39, 41-43, 46-48, 50, 52, 55, 62-63, 65-66, 79, 84-85, 87 in a snippet.
- **`distro/boot/bios_ia32/smp.cpp`** (`haiku/src/system/boot/platform/bios_ia32/smp.cpp` @ `cac14b1573`): wrap 382-387, 390-392, 395-397, 399-400, 402-404, 407-417, 420-424, 426-427, 429-435, 437-440, 442-449, 451-457, 460, 462-463, 465-466, 468-470, 472-474, 476-478, 482-484, 486-487, 489-490, 499-500, 520-531, 534, 537-540 in a snippet.
- **`distro/boot/platform/generic/video_splash.cpp`** (`haiku/src/system/boot/platform/generic/video_splash.cpp` @ `cac14b1573`): move 131-133, 137, 139-140, 142-144, 148-149 out of the snippet, they are Haiku's.
- **`distro/debugger/GraphicalUserInterface.cpp`** (`haiku/src/apps/debugger/user_interface/gui/GraphicalUserInterface.cpp` @ `cac14b1573`): wrap 10, 173-175, 189-190 in a snippet.
- **`distro/debugger/TeamDebugger.cpp`** (`haiku/src/kits/debugger/controllers/TeamDebugger.cpp` @ `cac14b1573`): wrap 535-536 in a snippet.
- **`distro/desktop/build/jam/packages/Haiku`** (`haiku/build/jam/packages/Haiku` @ `cac14b1573`): wrap 1-5, 54, 98, 100, 102-103, 120-122, 128, 172, 179, 316, 335-337, 339, 350, 376, 380, 407, 525, 606-607 in a snippet.
- **`distro/desktop/src/add-ons/control_look/BeControlLook/BeControlLook.cpp`** (`haiku/src/add-ons/control_look/BeControlLook/BeControlLook.cpp` @ `cac14b1573`): move 2526-2529, 2745-2746 out of the snippet, they are Haiku's.
- **`distro/desktop/src/add-ons/control_look/FlatControlLook/FlatControlLook.cpp`** (`haiku/src/add-ons/control_look/FlatControlLook/FlatControlLook.cpp` @ `cac14b1573`): move 140 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/BarApp.cpp`** (`haiku/src/apps/deskbar/BarApp.cpp` @ `upstream/c8998989a8`): wrap 822, 853, 1127 in a snippet; move 167, 2048 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/BarMenuBar.cpp`** (`haiku/src/apps/deskbar/BarMenuBar.cpp` @ `cac14b1573`): wrap 203, 218 in a snippet; move 51, 61-62, 71, 77, 159, 180, 342-343, 345-353, 356 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/BarMenuBar.h`** (`haiku/src/apps/deskbar/BarMenuBar.h` @ `cac14b1573`): move 76 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/BarMenuTitle.cpp`** (`haiku/src/apps/deskbar/BarMenuTitle.cpp` @ `cac14b1573`): wrap 150 in a snippet.
- **`distro/desktop/src/apps/deskbar/BarSettings.h`** (`haiku/src/apps/deskbar/BarSettings.h` @ `cac14b1573`): move 87-89 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/BarView.cpp`** (`haiku/src/apps/deskbar/BarView.cpp` @ `upstream/c8998989a8`): wrap 281 in a snippet.
- **`distro/desktop/src/apps/deskbar/BarView.h`** (`haiku/src/apps/deskbar/BarView.h` @ `cac14b1573`): wrap 74 in a snippet.
- **`distro/desktop/src/apps/deskbar/BarWindow.cpp`** (`haiku/src/apps/deskbar/BarWindow.cpp` @ `cac14b1573`): wrap 536, 543 in a snippet; move 173 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/DeskbarMenu.cpp`** (`haiku/src/apps/deskbar/DeskbarMenu.cpp` @ `cac14b1573`): wrap 303 in a snippet; move 406, 408-410, 635 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/ExpandoMenuBar.cpp`** (`haiku/src/apps/deskbar/ExpandoMenuBar.cpp` @ `cac14b1573`): wrap 361-362, 415, 425, 1357 in a snippet; move 141, 155, 1303 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/ShowHideMenuItem.cpp`** (`haiku/src/apps/deskbar/ShowHideMenuItem.cpp` @ `cac14b1573`): move 49, 55, 63, 170-173 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/StatusView.cpp`** (`haiku/src/apps/deskbar/StatusView.cpp` @ `cac14b1573`): move 529, 551-556, 853, 959, 962 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/TeamMenu.cpp`** (`haiku/src/apps/deskbar/TeamMenu.cpp` @ `cac14b1573`): move 208 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/TeamMenuItem.cpp`** (`haiku/src/apps/deskbar/TeamMenuItem.cpp` @ `cac14b1573`): move 61, 69, 75-76, 95, 103-104, 197-214, 216, 219, 222, 234, 260, 267-271, 273-275, 277-279, 290, 403, 409, 508, 535-536, 653-654 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/TimeView.cpp`** (`haiku/src/apps/deskbar/TimeView.cpp` @ `cac14b1573`): move 212-213, 270 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/WindowMenu.cpp`** (`haiku/src/apps/deskbar/WindowMenu.cpp` @ `cac14b1573`): move 242 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/deskbar/WindowMenuItem.cpp`** (`haiku/src/apps/deskbar/WindowMenuItem.cpp` @ `cac14b1573`): move 148 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/powerstatus/ACPIDriverInterface.cpp`** (`haiku/src/apps/powerstatus/ACPIDriverInterface.cpp` @ `cac14b1573`): move 28, 33, 38-39, 45-46, 62-64, 70-71 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/powerstatus/ACPIDriverInterface.h`** (`haiku/src/apps/powerstatus/ACPIDriverInterface.h` @ `cac14b1573`): move 29, 31-32, 34, 37-38, 41 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/powerstatus/PowerStatusView.cpp`** (`haiku/src/apps/powerstatus/PowerStatusView.cpp` @ `cac14b1573`): move 134, 1043-1045 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/processcontroller/ProcessController.cpp`** (`haiku/src/apps/processcontroller/ProcessController.cpp` @ `cac14b1573`): move 162 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/screenshot/ScreenshotWindow.cpp`** (`haiku/src/apps/screenshot/ScreenshotWindow.cpp` @ `cac14b1573`): wrap 176, 336, 363, 380, 387, 394 in a snippet; move 199, 373-374 out of the snippet, they are Haiku's.
- **`distro/desktop/src/apps/softwareupdater/SoftwareUpdaterWindow.cpp`** (`haiku/src/apps/softwareupdater/SoftwareUpdaterWindow.cpp` @ `cac14b1573`): move 134, 1149 out of the snippet, they are Haiku's.
- **`distro/desktop/src/bin/desklink/MixerControl.cpp`** (`haiku/src/bin/desklink/MixerControl.cpp` @ `cac14b1573`): move 153-158 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/app/Application.cpp`** (`haiku/src/kits/app/Application.cpp` @ `cac14b1573`): wrap 555, 580 in a snippet.
- **`distro/desktop/src/kits/app/Message.cpp`** (`haiku/src/kits/app/Message.cpp` @ `cac14b1573`): wrap 139, 323-324, 736, 1183, 1192, 1396, 1399-1400, 1403-1406, 1417-1420, 1422, 1486, 1499, 2623-2624, 3200, 3203, 3206, 3227, 3230 in a snippet; move 1212, 1308, 1311, 1314, 1317, 1325-1326, 1342 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/interface/Alert.cpp`** (`haiku/src/kits/interface/Alert.cpp` @ `cac14b1573`): move 157-161, 163-165, 167-169, 171-180, 182, 187-191 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/interface/ColorConversion.cpp`** (`haiku/src/kits/interface/ColorConversion.cpp` @ `cac14b1573`): wrap 26-27, 29-30, 1421-1426 in a snippet.
- **`distro/desktop/src/kits/interface/DecorInfo.cpp`** (`haiku/src/kits/interface/DecorInfo.cpp` @ `cac14b1573`): move 287, 517-519 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/interface/HaikuControlLook.cpp`** (`haiku/src/kits/interface/HaikuControlLook.cpp` @ `cac14b1573`): move 207-208, 616-617, 721-727, 729-733, 738-743, 745-749 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/interface/InterfaceDefs.cpp`** (`haiku/src/kits/interface/InterfaceDefs.cpp` @ `cac14b1573`): move 1098-1099, 1101, 1109-1110 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/interface/Jamfile`** (`haiku/src/kits/interface/Jamfile` @ `cac14b1573`): wrap 41-43 in a snippet.
- **`distro/desktop/src/kits/interface/ListView.cpp`** (`haiku/src/kits/interface/ListView.cpp` @ `cac14b1573`): move 35, 1947-1948, 1954 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/interface/Menu.cpp`** (`haiku/src/kits/interface/Menu.cpp` @ `cac14b1573`): wrap 3096, 3102 in a snippet; move 3239, 3303-3304, 3325-3326 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/interface/OptionPopUp.cpp`** (`haiku/src/kits/interface/OptionPopUp.cpp` @ `cac14b1573`): move 254 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/interface/PrintJob.cpp`** (`haiku/src/kits/interface/PrintJob.cpp` @ `cac14b1573`): move 257, 263-264, 266 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/interface/ScrollView.cpp`** (`haiku/src/kits/interface/ScrollView.cpp` @ `cac14b1573`): move 220-225 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/BackgroundImage.h`** (`haiku/src/kits/tracker/BackgroundImage.h` @ `cac14b1573`): wrap 43 in a snippet.
- **`distro/desktop/src/kits/tracker/ContainerWindow.cpp`** (`haiku/src/kits/tracker/ContainerWindow.cpp` @ `cac14b1573`): move 1692, 1694-1703, 2057-2066, 2555, 2565, 2600, 2914, 4314-4316 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/CountView.cpp`** (`haiku/src/kits/tracker/CountView.cpp` @ `cac14b1573`): move 336-337, 379 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/DeskWindow.cpp`** (`haiku/src/kits/tracker/DeskWindow.cpp` @ `cac14b1573`): move 340, 614, 618 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/DesktopPoseView.cpp`** (`haiku/src/kits/tracker/DesktopPoseView.cpp` @ `cac14b1573`): move 323-330 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/FSUtils.cpp`** (`haiku/src/kits/tracker/FSUtils.cpp` @ `cac14b1573`): move 174, 193-194, 204, 777, 793, 815, 1563, 1565, 1668, 1676, 1819-1822, 1835, 1914, 1946, 1949-1951, 1953, 1955-1958, 2069-2070, 2140-2143, 2149, 2222-2223, 2230, 2258-2260, 2355-2360, 2362-2363, 2384, 2407-2408, 2413-2417, 2420, 2543, 2593, 2642-2643, 2645-2652, 2724, 2731-2732, 2798-2800, 3128, 3243, 3288, 3321, 3409, 3494, 3518-3519, 3529, 3563-3564, 3793, 3860, 3918-3919, 3929, 4418-4419 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/FindPanel.cpp`** (`haiku/src/kits/tracker/FindPanel.cpp` @ `cac14b1573`): move 1585-1586 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/IconCache.cpp`** (`haiku/src/kits/tracker/IconCache.cpp` @ `cac14b1573`): wrap 83, 656-661, 663 in a snippet; move 291, 295, 297, 794, 936, 951-952, 954 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/Model.cpp`** (`haiku/src/kits/tracker/Model.cpp` @ `cac14b1573`): move 675, 677 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/Navigator.cpp`** (`haiku/src/kits/tracker/Navigator.cpp` @ `cac14b1573`): move 481 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/Pose.cpp`** (`haiku/src/kits/tracker/Pose.cpp` @ `cac14b1573`): wrap 876-877 in a snippet; move 578, 667, 669 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/PoseList.cpp`** (`haiku/src/kits/tracker/PoseList.cpp` @ `cac14b1573`): move 137-138 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/PoseList.h`** (`haiku/src/kits/tracker/PoseList.h` @ `cac14b1573`): move 119 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/PoseView.cpp`** (`haiku/src/kits/tracker/PoseView.cpp` @ `cac14b1573`): wrap 6752-6753 in a snippet; move 631, 667, 683-684, 698, 713-714, 1267-1268, 1705, 1707-1711, 1713, 1717-1718, 1720-1722, 1726-1729, 1731, 1741-1742, 1763, 1765-1766, 1821-1822, 1824, 1828, 1923-1924, 2365, 2368-2369, 2395, 3321-3324, 3615, 3681-3682, 3684, 3687, 3689-3690, 3692-3693, 4143-4149, 4298-4299, 4361-4365, 4480, 4494-4495, 5549, 6647, 6765, 7073-7074, 7589, 7593-7594, 7602, 9749-9750, 9962-9964, 10390-10391, 10393, 10400-10401, 10403, 10405, 10966-10969, 11087, 11097-11098, 11315, 11575, 11578-11580, 12026 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/StatusWindow.cpp`** (`haiku/src/kits/tracker/StatusWindow.cpp` @ `cac14b1573`): move 162, 193, 530, 534, 537-538, 577, 1025 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/TextWidget.cpp`** (`haiku/src/kits/tracker/TextWidget.cpp` @ `cac14b1573`): move 598-608, 611-612, 614, 717, 719-726, 728-729 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/Thumbnails.cpp`** (`haiku/src/kits/tracker/Thumbnails.cpp` @ `cac14b1573`): move 183, 431 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/TitleView.cpp`** (`haiku/src/kits/tracker/TitleView.cpp` @ `cac14b1573`): wrap 901 in a snippet; move 82-83, 260, 540, 909 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/TrackerSettingsWindow.cpp`** (`haiku/src/kits/tracker/TrackerSettingsWindow.cpp` @ `cac14b1573`): wrap 43, 126-128 in a snippet.
- **`distro/desktop/src/kits/tracker/TrackerSettingsWindow.h`** (`haiku/src/kits/tracker/TrackerSettingsWindow.h` @ `cac14b1573`): wrap 62 in a snippet.
- **`distro/desktop/src/kits/tracker/Utilities.cpp`** (`haiku/src/kits/tracker/Utilities.cpp` @ `cac14b1573`): move 250-255, 272-275, 277-280, 285, 299, 311, 314-315 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/WidgetAttributeText.cpp`** (`haiku/src/kits/tracker/WidgetAttributeText.cpp` @ `cac14b1573`): move 817 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/infowindow/GeneralInfoView.cpp`** (`haiku/src/kits/tracker/infowindow/GeneralInfoView.cpp` @ `cac14b1573`): move 52, 564-584, 586 out of the snippet, they are Haiku's.
- **`distro/desktop/src/kits/tracker/infowindow/InfoWindow.cpp`** (`haiku/src/kits/tracker/infowindow/InfoWindow.cpp` @ `cac14b1573`): move 558, 595 out of the snippet, they are Haiku's.
- **`distro/desktop/src/preferences/appearance/AppearanceWindow.cpp`** (`haiku/src/preferences/appearance/AppearanceWindow.cpp` @ `cac14b1573`): move 26-27, 35, 87-96, 118-119, 121-133, 136 out of the snippet, they are Haiku's.
- **`distro/desktop/src/preferences/appearance/AppearanceWindow.h`** (`haiku/src/preferences/appearance/AppearanceWindow.h` @ `cac14b1573`): move 40, 58 out of the snippet, they are Haiku's.
- **`distro/desktop/src/preferences/appearance/Jamfile`** (`haiku/src/preferences/appearance/Jamfile` @ `cac14b1573`): wrap 25, 27 in a snippet.
- **`distro/desktop/src/preferences/appearance/LookAndFeelSettingsView.cpp`** (`haiku/src/preferences/appearance/LookAndFeelSettingsView.cpp` @ `cac14b1573`): wrap 531, 560 in a snippet; move 374-378, 398-399, 403-405, 415, 417 out of the snippet, they are Haiku's.
- **`distro/desktop/src/preferences/backgrounds/BackgroundsView.cpp`** (`haiku/src/preferences/backgrounds/BackgroundsView.cpp` @ `cac14b1573`): move 91-92, 321, 449, 457, 971-972, 974-984, 986-991, 995-996, 998, 1001-1002, 1004-1006, 1008-1011, 1013-1014, 1016-1018, 1020-1025, 1028-1030 out of the snippet, they are Haiku's.
- **`distro/desktop/src/preferences/backgrounds/BackgroundsView.h`** (`haiku/src/preferences/backgrounds/BackgroundsView.h` @ `cac14b1573`): move 189-195, 197-198 out of the snippet, they are Haiku's.
- **`distro/desktop/src/preferences/input/InputMouse.cpp`** (`haiku/src/preferences/input/InputMouse.cpp` @ `cac14b1573`): move 22-26, 202, 204-213 out of the snippet, they are Haiku's.
- **`distro/desktop/src/preferences/input/SettingsView.cpp`** (`haiku/src/preferences/input/SettingsView.cpp` @ `cac14b1573`): move 25-26, 34, 92-98, 165-167, 243-249, 251-255 out of the snippet, they are Haiku's.
- **`distro/desktop/src/preferences/input/SettingsView.h`** (`haiku/src/preferences/input/SettingsView.h` @ `cac14b1573`): move 60 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/app/AppServer.h`** (`haiku/src/servers/app/AppServer.h` @ `cac14b1573`): move 74 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/app/Desktop.cpp`** (`haiku/src/servers/app/Desktop.cpp` @ `cac14b1573`): fix broken markers: L1146 SPDX-SnippetBegin inside the block that starts on line 1026; L1260 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; wrap 798, 1019, 1151-1154, 1163-1174, 1182, 1205, 1207-1210, 1212-1214, 1216-1222, 1224-1226, 1240-1241, 1244-1248, 1258-1259, 1527, 1530, 1581, 1591, 2526, 2538 in a snippet; move 48, 306-307, 309-319, 321, 886, 938-939, 1738, 1768, 2704-2705, 3912-3914, 3931, 4852, 4854, 5134, 5140-5142, 5144-5145, 5147-5157 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/app/DesktopSettings.cpp`** (`haiku/src/servers/app/DesktopSettings.cpp` @ `cac14b1573`): wrap 325, 399 in a snippet; move 53, 55 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/app/DesktopSettingsPrivate.h`** (`haiku/src/servers/app/DesktopSettingsPrivate.h` @ `cac14b1573`): move 29 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/app/EventStream.cpp`** (`haiku/src/servers/app/EventStream.cpp` @ `cac14b1573`): move 184-186 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/app/ServerWindow.cpp`** (`haiku/src/servers/app/ServerWindow.cpp` @ `cac14b1573`): move 1114 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/app/Window.cpp`** (`haiku/src/servers/app/Window.cpp` @ `cac14b1573`): wrap 2106, 2113 in a snippet.
- **`distro/desktop/src/servers/app/decorator/DefaultDecorator.cpp`** (`haiku/src/servers/app/decorator/DefaultDecorator.cpp` @ `cac14b1573`): move 144-158 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/app/decorator/DefaultWindowBehaviour.cpp`** (`haiku/src/servers/app/decorator/DefaultWindowBehaviour.cpp` @ `cac14b1573`): move 552, 921-924 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/registrar/AuthenticationManager.cpp`** (`haiku/src/servers/registrar/AuthenticationManager.cpp` @ `cac14b1573`): wrap 582 in a snippet.
- **`distro/desktop/src/servers/registrar/ClipboardHandler.cpp`** (`haiku/src/servers/registrar/ClipboardHandler.cpp` @ `cac14b1573`): wrap 32, 101, 116, 135, 153, 169, 199 in a snippet; move 240, 243-244, 247, 249-250, 252, 256 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/registrar/EventMaskWatcher.cpp`** (`haiku/src/servers/registrar/EventMaskWatcher.cpp` @ `cac14b1573`): move 59, 108 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/registrar/EventMaskWatcher.h`** (`haiku/src/servers/registrar/EventMaskWatcher.h` @ `cac14b1573`): move 43, 47, 60, 63 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/registrar/Registrar.cpp`** (`haiku/src/servers/registrar/Registrar.cpp` @ `cac14b1573`): wrap 746 in a snippet; move 614, 637 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/registrar/TRoster.cpp`** (`haiku/src/servers/registrar/TRoster.cpp` @ `cac14b1573`): move 230, 244-245, 263, 389-390, 392-393, 403, 406, 467-468, 475-476, 486, 493, 496-497, 499, 501, 506-508, 538-540, 548, 599-600, 609, 667-669, 722, 771, 779, 840, 842, 846, 854-856, 884-885, 893, 895, 991, 998, 1066-1067, 1071, 1077, 1079, 1085, 1138, 1494, 1574-1575, 1822, 2135, 2156 out of the snippet, they are Haiku's.
- **`distro/desktop/src/servers/registrar/TRoster.h`** (`haiku/src/servers/registrar/TRoster.h` @ `cac14b1573`): move 114 out of the snippet, they are Haiku's.
- **`distro/graphics/headers/private/graphics/radeon_hd/radeon_hd.h`** (`haiku/headers/private/graphics/radeon_hd/radeon_hd.h` @ `cac14b1573`): wrap 115, 117, 121-125, 131, 191, 199 in a snippet.
- **`distro/graphics/src/add-ons/accelerants/radeon_hd/Jamfile`** (`haiku/src/add-ons/accelerants/radeon_hd/Jamfile` @ `cac14b1573`): wrap 4, 8, 31, 42 in a snippet.
- **`distro/graphics/src/add-ons/accelerants/radeon_hd/connector.cpp`** (`haiku/src/add-ons/accelerants/radeon_hd/connector.cpp` @ `cac14b1573`): wrap 392-394 in a snippet.
- **`distro/graphics/src/add-ons/accelerants/radeon_hd/display.cpp`** (`haiku/src/add-ons/accelerants/radeon_hd/display.cpp` @ `cac14b1573`): wrap 319 in a snippet.
- **`distro/graphics/src/add-ons/accelerants/radeon_hd/gpu.cpp`** (`haiku/src/add-ons/accelerants/radeon_hd/gpu.cpp` @ `cac14b1573`): wrap 21-22, 32-37, 716, 718, 720, 722, 724, 732 in a snippet.
- **`distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/Jamfile`** (`haiku/src/add-ons/kernel/drivers/graphics/radeon_hd/Jamfile` @ `cac14b1573`): wrap 2-4, 9, 17-22 in a snippet.
- **`distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/driver.cpp`** (`haiku/src/add-ons/kernel/drivers/graphics/radeon_hd/driver.cpp` @ `cac14b1573`): wrap 42-43, 69-70, 75-78, 907, 961-964, 966-967, 1013, 1030 in a snippet; move 751, 824-825, 830, 839-841 out of the snippet, they are Haiku's.
- **`distro/graphics/src/add-ons/kernel/drivers/graphics/radeon_hd/radeon_hd.cpp`** (`haiku/src/add-ons/kernel/drivers/graphics/radeon_hd/radeon_hd.cpp` @ `cac14b1573`): wrap 21, 35, 658, 1041, 1044-1048, 1086, 1089, 1125-1126, 1155, 1158-1160, 1166 in a snippet.
- **`distro/kernel/headers/private/kernel/cpu.h`** (`haiku/headers/private/kernel/cpu.h` @ `cac14b1573`): wrap 97 in a snippet.
- **`distro/kernel/headers/private/kernel/thread_types.h`** (`haiku/headers/private/kernel/thread_types.h` @ `cac14b1573`): wrap 21, 261, 341-344 in a snippet; move 334, 897 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/bluetooth/btCoreData/ConnectionInterface.cpp`** (`haiku/src/add-ons/kernel/bluetooth/btCoreData/ConnectionInterface.cpp` @ `cac14b1573`): move 119-121, 149-151 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/bluetooth/hci/bluetooth.cpp`** (`haiku/src/add-ons/kernel/bluetooth/hci/bluetooth.cpp` @ `cac14b1573`): move 182-184, 224, 328, 392, 446, 454, 469, 646, 648 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/bus_managers/mmc/mmc_bus.cpp`** (`haiku/src/add-ons/kernel/bus_managers/mmc/mmc_bus.cpp` @ `cac14b1573`): move 349, 353, 356, 363-366, 376-377, 383, 385 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/bus_managers/pci/pci.cpp`** (`haiku/src/add-ons/kernel/bus_managers/pci/pci.cpp` @ `cac14b1573`): wrap 643, 646 in a snippet; move 2598 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_dev.cpp`** (`haiku/src/add-ons/kernel/bus_managers/ps2/ps2_dev.cpp` @ `cac14b1573`): wrap 47, 51-54, 82, 86-87, 129, 133-134, 138, 140-142, 360-361 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_dev.h`** (`haiku/src/add-ons/kernel/bus_managers/ps2/ps2_dev.h` @ `cac14b1573`): wrap 38 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_service.cpp`** (`haiku/src/add-ons/kernel/bus_managers/ps2/ps2_service.cpp` @ `cac14b1573`): wrap 15, 42, 104-107, 109-110, 112-114, 148, 150-151 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_service.h`** (`haiku/src/add-ons/kernel/bus_managers/ps2/ps2_service.h` @ `cac14b1573`): wrap 28 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_standard_mouse.cpp`** (`haiku/src/add-ons/kernel/bus_managers/ps2/ps2_standard_mouse.cpp` @ `cac14b1573`): wrap 103 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.cpp`** (`haiku/src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.cpp` @ `cac14b1573`): wrap 16, 105-106, 108, 116-122, 125-127, 133-136, 140-144, 148-150, 152-154, 156-157, 159, 165-172, 176-188, 191-203, 209-213, 217-220, 222-233, 427, 561, 564-566, 569-572, 575-577, 581-592, 595-597, 601-603, 606-608, 615-621, 655-656, 661-666, 669-671, 674-675, 677-686, 689-700, 703-712, 715-716, 721-722, 726, 728-730, 732-734, 736-740, 745-749, 753, 755-758, 761-766, 768-769, 771, 773-779, 782-786, 789-790, 793-795, 798-800, 803-806, 808-813, 816-818, 933-937, 1090-1091, 1097, 1099, 1101, 1104-1106, 1108-1109, 1114-1122, 1124-1127, 1129-1133, 1136-1140, 1145-1147, 1149-1150, 1154 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.h`** (`haiku/src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.h` @ `cac14b1573`): wrap 61-63, 68 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_trackpoint.cpp`** (`haiku/src/add-ons/kernel/bus_managers/ps2/ps2_trackpoint.cpp` @ `cac14b1573`): wrap 37 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/usb/BusManager.cpp`** (`haiku/src/add-ons/kernel/bus_managers/usb/BusManager.cpp` @ `cac14b1573`): wrap 322-324, 326-327 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/usb/Device.cpp`** (`haiku/src/add-ons/kernel/bus_managers/usb/Device.cpp` @ `cac14b1573`): wrap 391-394, 726-729, 731-746, 758, 760-761, 764 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/usb/Hub.cpp`** (`haiku/src/add-ons/kernel/bus_managers/usb/Hub.cpp` @ `cac14b1573`): wrap 19, 27-31, 37, 41, 48-49, 60, 64-68, 70-74, 124, 143, 219-227, 300-302, 313-318, 320-324, 326, 328-332, 334-336, 344, 349-350, 352-371, 389-396, 398-399, 401, 413, 481, 484, 489-492, 499-501, 506-510, 512-536, 551-553, 594, 599-611 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/usb/Object.cpp`** (`haiku/src/add-ons/kernel/bus_managers/usb/Object.cpp` @ `cac14b1573`): wrap 55-56, 62 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/usb/Stack.cpp`** (`haiku/src/add-ons/kernel/bus_managers/usb/Stack.cpp` @ `cac14b1573`): wrap 19, 230-233 in a snippet.
- **`distro/kernel/src/add-ons/kernel/bus_managers/usb/usb_private.h`** (`haiku/src/add-ons/kernel/bus_managers/usb/usb_private.h` @ `cac14b1573`): wrap 200-201, 258, 676-678, 683, 707, 712-713, 715-720 in a snippet.
- **`distro/kernel/src/add-ons/kernel/busses/pci/ecam/ECAMPCIControllerACPI.cpp`** (`haiku/src/add-ons/kernel/busses/pci/ecam/ECAMPCIControllerACPI.cpp` @ `cac14b1573`): wrap 65, 74, 76 in a snippet.
- **`distro/kernel/src/add-ons/kernel/busses/scsi/ahci/ahci.c`** (`haiku/src/add-ons/kernel/busses/scsi/ahci/ahci.c` @ `cac14b1573`): wrap 311 in a snippet.
- **`distro/kernel/src/add-ons/kernel/busses/usb/ehci.cpp`** (`haiku/src/add-ons/kernel/busses/usb/ehci.cpp` @ `cac14b1573`): fix broken markers: L9 snippet 9-14 missing SPDX-SnippetCopyrightText / SPDX-FileCopyrightText; wrap 352, 372, 1175-1182, 1215-1229, 1251-1256, 1259, 1277-1279, 1324, 1330-1337, 1339-1357, 1367-1369, 1372-1373, 1376-1377, 1385-1392, 1424, 1428-1429, 1457, 1635, 1662, 1959-1960, 1962-1963, 1966-1970, 1975-1984, 1986-1991, 1994-1998, 2000, 2005, 2007, 2009-2010, 2016, 2018-2020, 2025-2026, 2028-2029, 2031-2035, 2037-2038, 2040, 2246, 2252-2254, 2256-2261, 2396-2400, 2405-2407, 2436, 2440-2441, 2464-2469, 2473-2475, 2479-2480, 2498-2510, 2519-2520, 2522-2523, 2525-2526, 2528, 2530-2536, 2835, 2837-2838, 3350-3358, 3361-3372, 3374-3377, 3379-3381, 3384-3393, 3412-3415, 3418-3419, 3421-3425, 3427-3429, 3432-3437, 3439-3443, 3445, 3467-3468, 3473 in a snippet; move 2990-2994 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/busses/usb/ehci.h`** (`haiku/src/add-ons/kernel/busses/usb/ehci.h` @ `cac14b1573`): wrap 195-197, 250-256 in a snippet.
- **`distro/kernel/src/add-ons/kernel/busses/usb/ehci_hardware.h`** (`haiku/src/add-ons/kernel/busses/usb/ehci_hardware.h` @ `cac14b1573`): wrap 146 in a snippet.
- **`distro/kernel/src/add-ons/kernel/busses/usb/ohci.cpp`** (`haiku/src/add-ons/kernel/busses/usb/ohci.cpp` @ `cac14b1573`): fix broken markers: L11 snippet 11-17 missing SPDX-SnippetCopyrightText / SPDX-FileCopyrightText; wrap 1381, 1388, 1390, 1393, 1411, 1449-1451, 1453-1456, 1458, 1462-1463, 1465-1467, 1469-1471, 1525-1528, 1530, 1608-1609, 1616, 2371, 2425-2428, 2432-2437, 2439-2442, 2464, 2488, 2495, 2511, 2521-2525, 2530-2531, 2533-2534, 2541, 2552, 2555-2557, 2577, 2627-2628, 2635, 2659-2662, 2664-2669 in a snippet.
- **`distro/kernel/src/add-ons/kernel/busses/usb/ohci.h`** (`haiku/src/add-ons/kernel/busses/usb/ohci.h` @ `cac14b1573`): wrap 168-169 in a snippet.
- **`distro/kernel/src/add-ons/kernel/busses/usb/uhci.cpp`** (`haiku/src/add-ons/kernel/busses/usb/uhci.cpp` @ `cac14b1573`): fix broken markers: L10 snippet 10-14 missing SPDX-SnippetCopyrightText / SPDX-FileCopyrightText; wrap 40-44, 528-532, 535, 560-564, 622, 872-873, 1095-1098, 1100-1104, 1107-1112, 1114-1117, 1119-1120, 1130-1137, 1139-1141, 1146-1147, 1149-1152, 1154-1158, 1160-1163, 1169, 1182, 1192-1193, 1195, 1197, 1337, 1356, 1387-1390, 1401-1416, 1418, 1442-1444, 1446, 1460-1463, 1465, 1512-1515, 1519-1530, 1552, 1631, 1655, 1661, 1664-1666, 1675-1676, 1678-1682, 1684-1691, 1693-1701, 1703-1706, 1708, 1710-1720, 1736-1737, 1749-1764, 1773-1774, 1776, 1780-1781, 1791-1796, 1798-1805, 1807-1809, 2091-2092, 2102-2103, 2105-2111, 2114-2116, 2125-2128, 2144-2150, 2152-2153, 2180, 2185, 2193, 2205-2206, 2209-2218, 2220-2226, 2228, 2230-2233, 2235-2237, 2278, 2296-2299, 2304-2308, 2310-2311, 2321-2324, 2330-2334, 2341-2345, 2347-2352, 2354-2358, 2365-2366, 2368-2371, 2373, 2380, 2382, 2579-2581, 2585, 2595-2603, 2614-2618, 2627, 2629-2630 in a snippet.
- **`distro/kernel/src/add-ons/kernel/busses/usb/uhci.h`** (`haiku/src/add-ons/kernel/busses/usb/uhci.h` @ `cac14b1573`): wrap 89, 127, 143-144, 166-167, 221-225, 230, 308, 312-314, 323 in a snippet.
- **`distro/kernel/src/add-ons/kernel/busses/usb/xhci.cpp`** (`haiku/src/add-ons/kernel/busses/usb/xhci.cpp` @ `upstream/c8998989a8`): wrap 20, 352-354, 383-385, 518-523, 591, 1356, 1358, 1363-1364, 1366-1368, 1370, 1542, 1723, 1726-1738, 1740-1742, 1745-1757, 1764-1772, 1774-1781, 1783-1801, 1803-1809, 1812-1817, 1819-1828, 1833-1837, 1839-1844, 1846-1848, 1856-1868, 1870-1876, 1878-1885, 1888, 1896-1901, 1905-1917, 1919-1921, 1923-1930, 1932-1937, 1939-1944, 1994, 2009-2011, 2258-2259, 2271-2275, 2385-2386, 2413, 2606, 2609-2613, 2615-2620, 2671, 2673, 2675-2676, 2706, 2862-2863, 2872, 2880, 3137-3139, 3170, 3172-3191, 3245-3250, 3481-3488, 3491-3494, 3567-3568, 3941-3948, 3954-3955, 3957-3961, 3963-3965, 3967-3985, 3987-3989, 3992-3996, 4000-4001, 4003-4006, 4008-4010, 4012-4028, 4030, 4032-4035, 4037-4040, 4043, 4106-4113, 4135-4143 in a snippet; move 984, 986-989, 1008, 1027-1029, 1031, 1034-1035, 1289, 1549, 2045, 2065, 2107, 2111-2113, 2118-2119, 2122, 2237-2238, 2363-2364, 2377, 2588, 2590, 2592 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/busses/usb/xhci.h`** (`haiku/src/add-ons/kernel/busses/usb/xhci.h` @ `cac14b1573`): wrap 42, 50-51, 92, 96, 106, 142, 179-180, 229-231, 342, 370-372 in a snippet.
- **`distro/kernel/src/add-ons/kernel/busses/usb/xhci_hardware.h`** (`haiku/src/add-ons/kernel/busses/usb/xhci_hardware.h` @ `cac14b1573`): wrap 21-22, 31, 179 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/Jamfile`** (`haiku/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/Jamfile` @ `cac14b1573`): wrap 8-9, 13 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2generic.cpp`** (`haiku/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2generic.cpp` @ `cac14b1573`): wrap 31, 234-248, 547, 554-555, 566-567, 780-786, 876, 933, 1237-1238 in a snippet; move 996-997, 1009, 1036, 1038, 1046 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2transactions.cpp`** (`haiku/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2transactions.cpp` @ `cac14b1573`): wrap 70-71, 74, 78-80, 137-138, 141, 145-147, 178-179, 187 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/bus/usb/usb_raw.cpp`** (`haiku/src/add-ons/kernel/drivers/bus/usb/usb_raw.cpp` @ `cac14b1573`): wrap 40, 75-76, 81, 110, 120, 156, 260-262, 265 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/disk/mmc/mmc_disk.cpp`** (`haiku/src/add-ons/kernel/drivers/disk/mmc/mmc_disk.cpp` @ `cac14b1573`): wrap 638, 784 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/disk/nvme/compat/libnvme_haiku.cpp`** (`haiku/src/add-ons/kernel/drivers/disk/nvme/compat/libnvme_haiku.cpp` @ `cac14b1573`): move 122, 124, 126, 128, 130-131, 137-140, 143, 174, 176 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/disk/nvme/nvme_disk.cpp`** (`haiku/src/add-ons/kernel/drivers/disk/nvme/nvme_disk.cpp` @ `cac14b1573`): wrap 787 in a snippet; move 738-739, 741, 748-749, 777 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk.cpp`** (`haiku/src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk.cpp` @ `cac14b1573`): wrap 687-688 in a snippet; move 1005-1006, 1014, 1990, 1995 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/input/hid_shared/JoystickProtocolHandler.cpp`** (`haiku/src/add-ons/kernel/drivers/input/hid_shared/JoystickProtocolHandler.cpp` @ `cac14b1573`): wrap 239, 246 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/Driver.cpp`** (`haiku/src/add-ons/kernel/drivers/input/i2c_elan/Driver.cpp` @ `cac14b1573`): wrap 21, 99, 303-313, 317-320, 450 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.cpp`** (`haiku/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.cpp` @ `cac14b1573`): wrap 17, 21, 29-31, 33-41, 43-47, 49-50, 52-55, 57-62, 64, 68-73, 77, 79-81, 85, 89, 93-104, 106-109, 111-116, 118-120, 125, 127, 129, 134-136, 139, 146-148, 155-162, 171-172, 194, 202, 211-214, 221-224, 226, 230-234, 236, 238, 242-243, 249-252, 254-258, 260, 263-267, 269-273, 275-280, 282, 287, 289, 291-293, 295-296, 298-299, 301-304, 306-309, 311-313, 316-319, 326, 328-335, 337-338, 341-345, 351-352, 354-355, 358-362, 365, 367-369, 371, 373-377, 379-384, 386-400, 402-405, 407-409, 411, 413, 415-419, 423-425, 427, 429-436, 440-444, 446-452, 455-459, 461-464, 467-472, 474-486, 488-489, 491-495, 497, 500-501, 511-524, 526-527, 530-537, 539-542, 545-547, 549-550, 552-553, 555-557, 560-561, 563, 566-570, 578-585, 587-591, 593-597, 601-604, 606, 608-611, 613-619, 621-631, 637-654, 659-662, 667-677, 679, 684, 686-695, 701-705, 710, 712-714, 719, 721, 726-727, 732-734 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.h`** (`haiku/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.h` @ `cac14b1573`): wrap 13, 15-16, 19, 21-26, 30-33, 52-55, 57-67, 69-74, 84, 86-88, 90, 92-96, 98-101, 103-108, 111-120 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/Jamfile`** (`haiku/src/add-ons/kernel/drivers/input/i2c_elan/Jamfile` @ `cac14b1573`): wrap 8-9, 14, 20 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/Driver.cpp`** (`haiku/src/add-ons/kernel/drivers/input/i2c_hid/Driver.cpp` @ `cac14b1573`): wrap 18, 294, 372-382, 388-390 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.cpp`** (`haiku/src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.cpp` @ `cac14b1573`): wrap 16, 32, 46, 52, 55, 168, 217, 266, 270-274, 289-295 in a snippet; move 241 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.h`** (`haiku/src/add-ons/kernel/drivers/input/i2c_hid/HIDDevice.h` @ `cac14b1573`): wrap 22, 29-30, 106 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/Jamfile`** (`haiku/src/add-ons/kernel/drivers/input/i2c_hid/Jamfile` @ `cac14b1573`): wrap 10-11, 19, 33 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/ProtocolHandler.cpp`** (`haiku/src/add-ons/kernel/drivers/input/hid_shared/ProtocolHandler.cpp` @ `cac14b1573`): wrap 22, 92-93 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/input/usb_hid/QuirkyDevices.cpp`** (`haiku/src/add-ons/kernel/drivers/input/usb_hid/QuirkyDevices.cpp` @ `cac14b1573`): wrap 297 in a snippet.
- **`distro/kernel/src/add-ons/kernel/drivers/network/ether/etherpci/etherpci.c`** (`haiku/src/add-ons/kernel/drivers/network/ether/etherpci/etherpci.c` @ `cac14b1573`): move 1736 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_davicom/DavicomDevice.cpp`** (`haiku/src/add-ons/kernel/drivers/network/ether/usb_davicom/DavicomDevice.cpp` @ `cac14b1573`): move 410, 413, 421, 423, 430, 433, 435, 444-445, 457, 465, 468 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_ecm/ECMDevice.cpp`** (`haiku/src/add-ons/kernel/drivers/network/ether/usb_ecm/ECMDevice.cpp` @ `cac14b1573`): wrap 628-629, 632-635 in a snippet; move 273, 276, 284, 292, 295, 301 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_ncm/NCMDevice.cpp`** (`haiku/src/add-ons/kernel/drivers/network/ether/usb_ncm/NCMDevice.cpp` @ `cac14b1573`): move 456, 459, 467, 475, 478, 485 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_rndis/RNDISDevice.cpp`** (`haiku/src/add-ons/kernel/drivers/network/ether/usb_rndis/RNDISDevice.cpp` @ `cac14b1573`): move 467, 470, 478, 486, 489, 496 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/network/ether/virtio/virtio_net.cpp`** (`haiku/src/add-ons/kernel/drivers/network/ether/virtio/virtio_net.cpp` @ `cac14b1573`): move 910, 912, 917, 919, 946, 948 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/network/ether/wb840/device.c`** (`haiku/src/add-ons/kernel/drivers/network/ether/wb840/device.c` @ `cac14b1573`): move 304, 307, 310 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/drivers/power/acpi_ac/acpi_ac.cpp`** (`haiku/src/add-ons/kernel/drivers/power/acpi_ac/acpi_ac.cpp` @ `cac14b1573`): move 76 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/file_systems/bfs/Volume.cpp`** (`haiku/src/add-ons/kernel/file_systems/bfs/Volume.cpp` @ `cac14b1573`): wrap 307 in a snippet; move 316, 323 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/file_systems/bfs/kernel_interface.cpp`** (`haiku/src/add-ons/kernel/file_systems/bfs/kernel_interface.cpp` @ `cac14b1573`): move 133 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/file_systems/exfat/DataStream.cpp`** (`haiku/src/add-ons/kernel/file_systems/exfat/DataStream.cpp` @ `cac14b1573`): wrap 13, 43, 45-46, 120-121 in a snippet; move 54, 64 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/file_systems/exfat/DataStream.h`** (`haiku/src/add-ons/kernel/file_systems/exfat/DataStream.h` @ `cac14b1573`): wrap 27 in a snippet.
- **`distro/kernel/src/add-ons/kernel/file_systems/exfat/DirectoryIterator.cpp`** (`haiku/src/add-ons/kernel/file_systems/exfat/DirectoryIterator.cpp` @ `cac14b1573`): wrap 246 in a snippet; move 241-242, 281, 289, 308, 314-317, 326, 421, 440 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/file_systems/exfat/Inode.cpp`** (`haiku/src/add-ons/kernel/file_systems/exfat/Inode.cpp` @ `cac14b1573`): wrap 12, 43, 74-79, 87, 143-144, 335, 338, 433-434 in a snippet; move 159-160, 190, 297, 312, 444, 446 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/file_systems/exfat/Inode.h`** (`haiku/src/add-ons/kernel/file_systems/exfat/Inode.h` @ `cac14b1573`): wrap 131-133, 136-138, 141-142, 147, 166-167 in a snippet; move 57 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/file_systems/exfat/Volume.cpp`** (`haiku/src/add-ons/kernel/file_systems/exfat/Volume.cpp` @ `cac14b1573`): fix broken markers: L619 SPDX-SnippetBegin inside the block that starts on line 567; L848 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; wrap 648-655, 657-671, 674, 676-683, 686-694, 697-705, 708-747, 750-773, 776-805, 808-818, 821-826, 829-846 in a snippet; move 87-91, 436, 464, 468-470, 472-474, 481-483, 488-490, 505-507, 515-516 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/file_systems/exfat/Volume.h`** (`haiku/src/add-ons/kernel/file_systems/exfat/Volume.h` @ `cac14b1573`): wrap 18, 116-117, 152-161, 199 in a snippet.
- **`distro/kernel/src/add-ons/kernel/file_systems/exfat/kernel_interface.cpp`** (`haiku/src/add-ons/kernel/file_systems/exfat/kernel_interface.cpp` @ `cac14b1573`): wrap 118, 122, 295-296, 378-379, 457, 670, 672, 686-687, 689, 693-694, 696, 705 in a snippet; move 136-141, 739-742, 744, 748, 750-752, 756-757, 760-761, 763, 765-768, 771-772, 774, 778-779, 781, 785-788, 794-798, 801-805, 808-817 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_lookup.c`** (`haiku/src/add-ons/kernel/file_systems/fat/bsd/fs/msdosfs/msdosfs_lookup.c` @ `cac14b1573`): move 396 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/file_systems/fat/kernel_interface.cpp`** (`haiku/src/add-ons/kernel/file_systems/fat/kernel_interface.cpp` @ `upstream/c8998989a8`): move 682, 684-686, 705, 707-709, 721, 723-725 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/Jamfile`** (`haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/Jamfile` @ `cac14b1573`): wrap 12-13 in a snippet.
- **`distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.cpp`** (`haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.cpp` @ `cac14b1573`): move 225, 297, 424, 619, 986, 989-990 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpointManager.cpp`** (`haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpointManager.cpp` @ `cac14b1573`): move 59, 168-169 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap.cpp`** (`haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap.cpp` @ `cac14b1573`): wrap 218 in a snippet; move 226, 279, 282, 285-286, 288, 290, 292-294, 296, 299-301, 306, 309, 312, 316, 318, 323-324, 327, 330-331, 333-334, 380, 383 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_signal.cpp`** (`haiku/src/add-ons/kernel/network/protocols/bluetooth/l2cap/l2cap_signal.cpp` @ `cac14b1573`): wrap 110-111, 254, 434-435, 521-522, 795, 803-804, 822-823, 885 in a snippet; move 161-163, 185, 209, 242-243, 374-375, 383, 387-389, 541, 718, 722, 728-730, 770-772, 867 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/network/stack/utility.cpp`** (`haiku/src/add-ons/kernel/network/stack/utility.cpp` @ `cac14b1573`): move 128-129, 203-204, 206-208, 211, 213-214, 216-219 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/power/cpufreq/amd_pstates/amd_pstates.cpp`** (`haiku/src/add-ons/kernel/power/cpufreq/amd_pstates/amd_pstates.cpp` @ `cac14b1573`): move 124, 139, 186-189, 268 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/power/cpufreq/intel_pstates/intel_pstates.cpp`** (`haiku/src/add-ons/kernel/power/cpufreq/intel_pstates/intel_pstates.cpp` @ `cac14b1573`): move 265, 268-269, 271-273, 275, 418 out of the snippet, they are Haiku's.
- **`distro/kernel/src/add-ons/kernel/power/cpuidle/x86_acpi_cstates/acpi_cpuidle.cpp`** (`haiku/src/add-ons/kernel/power/cpuidle/x86_acpi_cstates/acpi_cpuidle.cpp` @ `cac14b1573`): wrap 16, 25, 124, 132-134, 137-140, 142-145, 277, 280-282, 297-298, 304-314, 317-321, 325, 329-347, 349-352, 356-357, 360-361, 366-367, 369-373, 515-519, 539, 590, 597-598, 605-613, 654, 657-662, 664, 666, 668-670, 684, 693-697, 699-701, 703-706, 720, 766-770 in a snippet.
- **`distro/kernel/src/add-ons/kernel/power/cpuidle/x86_cstates/x86_cstates.cpp`** (`haiku/src/add-ons/kernel/power/cpuidle/x86_cstates/x86_cstates.cpp` @ `cac14b1573`): move 115 out of the snippet, they are Haiku's.
- **`distro/kernel/src/bin/Jamfile`** (`haiku/src/bin/Jamfile` @ `cac14b1573`): wrap 52-54, 60-62, 64-66, 143 in a snippet; move 150 out of the snippet, they are Haiku's.
- **`distro/kernel/src/kits/package/hpkg/PackageFileHeapAccessorBase.cpp`** (`haiku/src/kits/package/hpkg/PackageFileHeapAccessorBase.cpp` @ `cac14b1573`): move 387-389 out of the snippet, they are Haiku's.
- **`distro/kernel/src/libs/compat/freebsd_network/bus.cpp`** (`haiku/src/libs/compat/freebsd_network/bus.cpp` @ `cac14b1573`): wrap 52, 340-343, 345-349, 351-353, 378, 420, 443, 493, 497-498 in a snippet; move 544-545 out of the snippet, they are Haiku's.
- **`distro/kernel/src/libs/compat/freebsd_network/compat/net/if_media.h`** (`haiku/src/libs/compat/freebsd_network/compat/net/if_media.h` @ `cac14b1573`): wrap 304, 323-324, 370, 629, 694-695 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_network/condvar.cpp`** (`haiku/src/libs/compat/freebsd_network/condvar.cpp` @ `cac14b1573`): wrap 78, 80-82 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_network/device_hooks.c`** (`haiku/src/libs/compat/freebsd_network/device_hooks.c` @ `cac14b1573`): wrap 175-176, 191-192, 194 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_network/fbsd_if_media.c`** (`haiku/src/libs/compat/freebsd_network/fbsd_if_media.c` @ `cac14b1573`): wrap 229, 238-239, 241-249 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_network/if.c`** (`haiku/src/libs/compat/freebsd_network/if.c` @ `cac14b1573`): wrap 227, 788, 793-794, 801-805, 808, 814-821, 823 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_network/taskqueue.c`** (`haiku/src/libs/compat/freebsd_network/taskqueue.c` @ `cac14b1573`): wrap 14, 176-177 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_network/usb.cpp`** (`haiku/src/libs/compat/freebsd_network/usb.cpp` @ `cac14b1573`): wrap 135 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/Jamfile`** (`haiku/src/libs/compat/freebsd_wlan/net80211/Jamfile` @ `cac14b1573`): wrap 35, 61 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/_ieee80211.h`** (`haiku/src/libs/compat/freebsd_wlan/net80211/_ieee80211.h` @ `cac14b1573`): wrap 83, 338-339 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_haiku.cpp`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_haiku.cpp` @ `cac14b1573`): wrap 107-108, 123-124, 132-133, 179, 184 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_hostap.c`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_hostap.c` @ `cac14b1573`): move 1556, 1558 out of the snippet, they are Haiku's.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_ht.c`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_ht.c` @ `cac14b1573`): wrap 1951-1956, 2144-2147, 2251-2253, 2293-2294 in a snippet; move 1699, 1707-1708, 1710, 1753 out of the snippet, they are Haiku's.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_input.c`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_input.c` @ `cac14b1573`): wrap 767-768 in a snippet; move 597-600, 603, 692-693 out of the snippet, they are Haiku's.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_input.h`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_input.h` @ `cac14b1573`): move 52, 54-60 out of the snippet, they are Haiku's.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.c`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.c` @ `cac14b1573`): wrap 237-240, 243-249, 261-267, 269-283, 347, 356, 422-424, 434-436, 2154-2155, 2184, 2186-2188, 2236-2239, 2391-2406, 4039 in a snippet; move 1505 out of the snippet, they are Haiku's.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.h`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_ioctl.h` @ `cac14b1573`): wrap 806-809, 811-813, 815, 817-818 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_node.c`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_node.c` @ `cac14b1573`): wrap 57, 1008, 1875 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_output.c`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_output.c` @ `cac14b1573`): wrap 53, 2298, 2300-2302, 2305, 2315, 2321-2325, 2327-2329, 2331-2333, 2335-2356, 2364, 2459-2460, 2485-2486, 2910 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_scan_sw.c`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_scan_sw.c` @ `cac14b1573`): wrap 442, 450-454 in a snippet.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_sta.c`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_sta.c` @ `cac14b1573`): wrap 65, 399, 435, 821, 833-839, 1602, 2023, 2119-2120, 2135, 2139-2142, 2151-2152 in a snippet; move 1747-1749, 1752 out of the snippet, they are Haiku's.
- **`distro/kernel/src/libs/compat/freebsd_wlan/net80211/ieee80211_vht.c`** (`haiku/src/libs/compat/freebsd_wlan/net80211/ieee80211_vht.c` @ `cac14b1573`): wrap 301-307 in a snippet.
- **`distro/kernel/src/system/boot/Jamfile`** (`haiku/src/system/boot/Jamfile` @ `cac14b1573`): wrap 4 in a snippet.
- **`distro/kernel/src/system/boot/loader/menu.cpp`** (`haiku/src/system/boot/loader/menu.cpp` @ `cac14b1573`): move 977, 1860, 1886, 1918-1922 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/boot/loader/vfs.cpp`** (`haiku/src/system/boot/loader/vfs.cpp` @ `cac14b1573`): move 743-744, 756 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/boot/platform/bios_ia32/keyboard.cpp`** (`haiku/src/system/boot/platform/bios_ia32/keyboard.cpp` @ `cac14b1573`): move 75 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/boot/platform/bios_ia32/menu.cpp`** (`haiku/src/system/boot/platform/bios_ia32/menu.cpp` @ `cac14b1573`): move 49, 54-59 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/boot/platform/efi/console.cpp`** (`haiku/src/system/boot/platform/efi/console.cpp` @ `cac14b1573`): move 213-214, 216-219, 221-224, 362 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/boot/platform/efi/debug.cpp`** (`haiku/src/system/boot/platform/efi/debug.cpp` @ `cac14b1573`): move 154, 156-158 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/boot/platform/efi/menu.cpp`** (`haiku/src/system/boot/platform/efi/menu.cpp` @ `cac14b1573`): move 33, 38-42 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/boot/platform/generic/text_menu.cpp`** (`haiku/src/system/boot/platform/generic/text_menu.cpp` @ `cac14b1573`): move 28, 35-39, 43-45, 47, 149, 219-226, 228-230, 246, 254-256, 271, 273, 275-279 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/arch/x86/64/interrupts.S`** (`haiku/src/system/kernel/arch/x86/64/interrupts.S` @ `cac14b1573`): wrap 5, 7-10, 255 in a snippet; move 78-80, 83-93, 96-98, 101-111, 259-261, 267 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/arch/x86/64/thread.cpp`** (`haiku/src/system/kernel/arch/x86/64/thread.cpp` @ `cac14b1573`): move 79-80, 247-255, 257-264, 267-272, 451 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/arch/x86/apic.cpp`** (`haiku/src/system/kernel/arch/x86/apic.cpp` @ `cac14b1573`): wrap 282-283 in a snippet.
- **`distro/kernel/src/system/kernel/arch/x86/arch_cpu.cpp`** (`haiku/src/system/kernel/arch/x86/arch_cpu.cpp` @ `cac14b1573`): wrap 683-689, 699, 701-705, 707-709, 711-716, 718-721, 724-731, 771, 787, 957-958, 1240, 1658-1663, 1669-1672, 1674-1676 in a snippet; move 110, 112-113, 115-119, 1230, 1323, 1363, 2067, 2069-2076, 2078-2082, 2089-2090, 2092-2093, 2096-2097, 2105, 2261, 2310 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/arch/x86/arch_timer.cpp`** (`haiku/src/system/kernel/arch/x86/arch_timer.cpp` @ `cac14b1573`): wrap 354, 414, 467-469, 477-478, 482-484, 492-493, 504-506, 514-515, 632 in a snippet.
- **`distro/kernel/src/system/kernel/arch/x86/arch_vm.cpp`** (`haiku/src/system/kernel/arch/x86/arch_vm.cpp` @ `cac14b1573`): wrap 34 in a snippet; move 764 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/arch/x86/ioapic.cpp`** (`haiku/src/system/kernel/arch/x86/ioapic.cpp` @ `cac14b1573`): wrap 618-619, 623-627, 629-630, 632-638 in a snippet.
- **`distro/kernel/src/system/kernel/arch/x86/msi.cpp`** (`haiku/src/system/kernel/arch/x86/msi.cpp` @ `cac14b1573`): move 130, 183 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/arch/x86/paging/64bit/X86VMTranslationMap64Bit.cpp`** (`haiku/src/system/kernel/arch/x86/paging/64bit/X86VMTranslationMap64Bit.cpp` @ `cac14b1573`): wrap 33, 600, 776 in a snippet; move 700-701 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/arch/x86/paging/64bit/paging.h`** (`haiku/src/system/kernel/arch/x86/paging/64bit/paging.h` @ `cac14b1573`): move 92 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/arch/x86/timers/x86_apic.cpp`** (`haiku/src/system/kernel/arch/x86/timers/x86_apic.cpp` @ `cac14b1573`): wrap 19 in a snippet; move 128-129, 131-132, 159-160, 163, 167-168, 175-176, 261-264, 266, 273, 284-285, 294 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/cache/block_cache.cpp`** (`haiku/src/system/kernel/cache/block_cache.cpp` @ `cac14b1573`): wrap 1425, 1701, 1861, 2364, 2471, 3340, 3506 in a snippet; move 3839-3840 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/cache/file_cache.cpp`** (`haiku/src/system/kernel/cache/file_cache.cpp` @ `cac14b1573`): move 231-232, 240-241, 243-247, 1303, 1306-1307, 1309-1310, 1337, 1351 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/cpu.cpp`** (`haiku/src/system/kernel/cpu.cpp` @ `cac14b1573`): wrap 39, 92-96, 98-103, 105-107, 109, 111-118, 120-121, 127-128, 140-144, 147-149 in a snippet.
- **`distro/kernel/src/system/kernel/debug/debug.cpp`** (`haiku/src/system/kernel/debug/debug.cpp` @ `cac14b1573`): wrap 1481-1483 in a snippet.
- **`distro/kernel/src/system/kernel/debug/user_debugger.cpp`** (`haiku/src/system/kernel/debug/user_debugger.cpp` @ `cac14b1573`): wrap 1526 in a snippet.
- **`distro/kernel/src/system/kernel/device_manager/IORequest.cpp`** (`haiku/src/system/kernel/device_manager/IORequest.cpp` @ `cac14b1573`): move 998-999 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/device_manager/dma_resources.cpp`** (`haiku/src/system/kernel/device_manager/dma_resources.cpp` @ `cac14b1573`): move 47, 897 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/fs/vfs.cpp`** (`haiku/src/system/kernel/fs/vfs.cpp` @ `cac14b1573`): move 7888 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/lib/Jamfile`** (`haiku/src/system/kernel/lib/Jamfile` @ `cac14b1573`): wrap 4 in a snippet.
- **`distro/kernel/src/system/kernel/port.cpp`** (`haiku/src/system/kernel/port.cpp` @ `cac14b1573`): move 1120-1121, 1170-1171, 1560-1562, 1885-1886, 2116, 2191 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/scheduler/low_latency.cpp`** (`haiku/src/system/kernel/scheduler/low_latency.cpp` @ `cac14b1573`): wrap 52, 55-56, 64-65, 97-98, 113-125, 132-139, 142-145, 147-148, 150-156, 159, 191-205, 212-220, 224-228, 258, 268-269 in a snippet.
- **`distro/kernel/src/system/kernel/scheduler/power_saving.cpp`** (`haiku/src/system/kernel/scheduler/power_saving.cpp` @ `cac14b1573`): wrap 22, 56-71, 80-81, 120-124, 178-180, 185, 194-205, 212-213, 219-223, 229, 247-248, 252, 254-256, 266-267, 269-273, 279-283, 311, 315-316, 326-328 in a snippet.
- **`distro/kernel/src/system/kernel/scheduler/scheduler.cpp`** (`haiku/src/system/kernel/scheduler/scheduler.cpp` @ `cac14b1573`): wrap 453-457, 461-471, 474-483, 510-512, 517-518, 684, 847-865 in a snippet; move 327, 812, 829-830, 832-833, 835, 837 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/scheduler/scheduler_cpu.cpp`** (`haiku/src/system/kernel/scheduler/scheduler_cpu.cpp` @ `cac14b1573`): wrap 13, 28-29, 47-50, 52-53, 87, 95-99, 101-102, 104-113, 115-126, 520 in a snippet; move 372 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/scheduler/scheduler_cpu.h`** (`haiku/src/system/kernel/scheduler/scheduler_cpu.h` @ `cac14b1573`): wrap 138-141, 173, 200-201, 282-283, 285-287, 435-438, 443-446, 448-449 in a snippet.
- **`distro/kernel/src/system/kernel/scheduler/scheduler_thread.cpp`** (`haiku/src/system/kernel/scheduler/scheduler_thread.cpp` @ `cac14b1573`): wrap 38 in a snippet.
- **`distro/kernel/src/system/kernel/scheduler/scheduler_thread.h`** (`haiku/src/system/kernel/scheduler/scheduler_thread.h` @ `cac14b1573`): wrap 58, 64-67, 132, 275, 282, 284 in a snippet; move 257 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/team.cpp`** (`haiku/src/system/kernel/team.cpp` @ `cac14b1573`): move 961 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/thread.cpp`** (`haiku/src/system/kernel/thread.cpp` @ `cac14b1573`): wrap 3254-3255, 3274, 4044-4045, 4048-4051 in a snippet; move 1342, 1344, 2264-2265, 2546-2548, 2580-2582, 2608-2610, 2643, 3251 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/vm/vm.cpp`** (`haiku/src/system/kernel/vm/vm.cpp` @ `cac14b1573`): wrap 2273, 2275-2280, 2838-2841, 3321, 3768-3769, 3827, 5073, 7832 in a snippet; move 1846, 2142-2144, 2146-2149, 2152-2153, 2155, 4154, 4159, 5030, 5087, 5090, 5630, 5635, 5656, 5849, 5851 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/kernel/vm/vm_page.cpp`** (`haiku/src/system/kernel/vm/vm_page.cpp` @ `cac14b1573`): move 2348, 2435 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/libroot/os/arch/x86_64/system_time.cpp`** (`haiku/src/system/libroot/os/arch/x86_64/system_time.cpp` @ `cac14b1573`): move 50-51, 53, 56, 60-61, 63, 66, 70-71, 73, 76, 80-81, 83, 86, 115-116 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/libroot/os/locks/mutex.cpp`** (`haiku/src/system/libroot/os/locks/mutex.cpp` @ `cac14b1573`): wrap 21-22, 57, 59, 100-103, 121, 132 in a snippet.
- **`distro/kernel/src/system/libroot/os/thread.c`** (`haiku/src/system/libroot/os/thread.c` @ `cac14b1573`): wrap 246, 255 in a snippet.
- **`distro/kernel/src/system/libroot/posix/malloc/openbsd/malloc.c`** (`haiku/src/system/libroot/posix/malloc/openbsd/malloc.c` @ `cac14b1573`): move 560 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/libroot/posix/malloc/openbsd/wrapper.c`** (`haiku/src/system/libroot/posix/malloc/openbsd/wrapper.c` @ `cac14b1573`): wrap 185, 192, 235 in a snippet.
- **`distro/kernel/src/system/libroot/posix/musl/math/x86_64/Jamfile`** (`haiku/src/system/libroot/posix/musl/math/x86_64/Jamfile` @ `cac14b1573`): wrap 4, 109 in a snippet.
- **`distro/kernel/src/system/libroot/posix/musl/math/x86_64/fma.c`** (`haiku/src/system/libroot/posix/musl/math/x86_64/fma.c` @ `cac14b1573`): wrap 3, 24, 26 in a snippet.
- **`distro/kernel/src/system/libroot/posix/musl/math/x86_64/fmaf.c`** (`haiku/src/system/libroot/posix/musl/math/x86_64/fmaf.c` @ `cac14b1573`): wrap 3, 24, 26 in a snippet.
- **`distro/kernel/src/system/libroot/posix/musl/string/Jamfile`** (`haiku/src/system/libroot/posix/musl/string/Jamfile` @ `cac14b1573`): wrap 7 in a snippet.
- **`distro/kernel/src/system/libroot/posix/musl/string/memchr.c`** (`haiku/src/system/libroot/posix/musl/string/memchr.c` @ `cac14b1573`): wrap 4, 6, 32, 110 in a snippet.
- **`distro/kernel/src/system/libroot/posix/musl/string/memmove.c`** (`haiku/src/system/libroot/posix/musl/string/memmove.c` @ `cac14b1573`): wrap 5-10, 138, 171-175, 200 in a snippet.
- **`distro/kernel/src/system/libroot/posix/musl/string/strchr.c`** (`haiku/src/system/libroot/posix/musl/string/strchr.c` @ `cac14b1573`): wrap 3 in a snippet.
- **`distro/kernel/src/system/libroot/posix/musl/string/strchrnul.c`** (`haiku/src/system/libroot/posix/musl/string/strchrnul.c` @ `cac14b1573`): wrap 5, 7, 32, 125 in a snippet.
- **`distro/kernel/src/system/libroot/posix/musl/string/strlen.c`** (`haiku/src/system/libroot/posix/musl/string/strlen.c` @ `cac14b1573`): wrap 4, 6, 27, 97 in a snippet.
- **`distro/kernel/src/system/libroot/posix/pthread/pthread_mutex.cpp`** (`haiku/src/system/libroot/posix/pthread/pthread_mutex.cpp` @ `cac14b1573`): wrap 21-22, 24, 58, 117, 122, 136, 150-152 in a snippet.
- **`distro/kernel/src/system/libroot/posix/pthread/pthread_rwlock.cpp`** (`haiku/src/system/libroot/posix/pthread/pthread_rwlock.cpp` @ `cac14b1573`): wrap 126-127, 176-177, 181, 188, 203, 223-224, 232, 234-238, 240, 242-244, 246, 253-254, 271, 288, 292, 316 in a snippet.
- **`distro/kernel/src/system/libroot/posix/string/Jamfile`** (`haiku/src/system/libroot/posix/string/Jamfile` @ `cac14b1573`): wrap 7 in a snippet.
- **`distro/kernel/src/system/libroot/posix/string/arch/x86_64/memcpy.cpp`** (`haiku/src/system/libroot/posix/string/arch/x86_64/memcpy.cpp` @ `cac14b1573`): wrap 21, 27, 117-124, 126-139, 141-145, 147-151, 249, 265-267 in a snippet; move 72-73, 290-291, 293-297, 329, 349-350 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/libroot/posix/string/arch/x86_64/memset.cpp`** (`haiku/src/system/libroot/posix/string/arch/x86_64/memset.cpp` @ `cac14b1573`): wrap 21, 162-171 in a snippet; move 188-189, 191-195, 227, 240-241 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/libroot/posix/string/memcmp.c`** (`haiku/src/system/libroot/posix/string/memcmp.c` @ `cac14b1573`): wrap 13, 48, 169 in a snippet.
- **`distro/kernel/src/system/libroot/posix/string/strcmp.c`** (`haiku/src/system/libroot/posix/string/strcmp.c` @ `cac14b1573`): wrap 10, 13, 41, 199 in a snippet.
- **`distro/kernel/src/system/libroot/posix/syslog.cpp`** (`haiku/src/system/libroot/posix/syslog.cpp` @ `cac14b1573`): move 176 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/libroot/posix/time/clock_support.cpp`** (`haiku/src/system/libroot/posix/time/clock_support.cpp` @ `cac14b1573`): wrap 17 in a snippet; move 56, 110-111, 113-114 out of the snippet, they are Haiku's.
- **`distro/kernel/src/system/libroot/posix/time/timer_support.cpp`** (`haiku/src/system/libroot/posix/time/timer_support.cpp` @ `cac14b1573`): wrap 23 in a snippet.
- **`distro/kernel/src/system/runtime_loader/arch/x86_64/arch_relocate.cpp`** (`haiku/src/system/runtime_loader/arch/x86_64/arch_relocate.cpp` @ `cac14b1573`): wrap 24, 95-96 in a snippet.
- **`distro/kernel/src/tests/system/libroot/posix/string/Jamfile`** (`haiku/src/tests/system/libroot/posix/string/Jamfile` @ `cac14b1573`): wrap 7-9 in a snippet.
- **`distro/keystore/AppAccessRequestWindow.cpp`** (`haiku/src/servers/keystore/AppAccessRequestWindow.cpp` @ `cac14b1573`): move 110, 112, 114 out of the snippet, they are Haiku's.
- **`distro/keystore/Jamfile`** (`haiku/src/servers/keystore/Jamfile` @ `cac14b1573`): move 15-18, 20, 23-24 out of the snippet, they are Haiku's.
- **`distro/keystore/KeyStoreServer.cpp`** (`haiku/src/servers/keystore/KeyStoreServer.cpp` @ `cac14b1573`): move 127-128, 131-134, 136-139, 660, 664 out of the snippet, they are Haiku's.
- **`distro/login/DesktopWindow.cpp`** (`haiku/src/apps/login/DesktopWindow.cpp` @ `cac14b1573`): move 47 out of the snippet, they are Haiku's.
- **`distro/login/Jamfile`** (`haiku/src/apps/login/Jamfile` @ `cac14b1573`): wrap 3-9, 14-17, 20, 23, 25-32, 36, 38-40, 42, 44-47, 49-51, 57-63, 65, 67 in a snippet.
- **`distro/login/Login.rdef`** (`haiku/src/apps/login/Login.rdef` @ `cac14b1573`): wrap 12-13, 16 in a snippet.
- **`distro/login/LoginApp.cpp`** (`haiku/src/apps/login/LoginApp.cpp` @ `cac14b1573`): wrap 7, 9-17, 44-45, 55-59, 62, 64-70, 74, 85, 90-96, 98-108, 117-122, 124-129, 132-142, 315-322, 325-339, 385-387, 389-398, 584-586, 589, 599, 628, 630, 649-653, 655, 671-691, 701, 703, 717, 764-774, 786-787, 810, 822-824, 890, 935, 1141-1147, 1150-1152, 1210, 1250-1252, 1260-1267, 1269-1270, 1278-1282, 1285, 1319-1320, 1323-1329, 1335-1337, 1340-1342, 1425, 1444-1445, 1448, 1455-1456, 1458-1462, 1464-1470, 1473-1479, 1484-1487, 1489-1494, 1496-1505, 1507-1513, 1515, 1517-1522, 1524-1525, 1800-1801, 1806-1807, 1809-1811, 1814-1820, 1822-1830, 1834-1835, 1868-1873, 1890-1892, 1894-1900, 1902-1911, 1914-1918, 1920-1924, 1927-1938, 1968-1983, 1986-2001, 2004-2017, 2020-2028, 2035-2036, 2039-2043, 2045-2059, 2061-2119, 2334-2347, 2349-2351, 2353, 2355-2371 in a snippet; move 42, 81, 697 out of the snippet, they are Haiku's.
- **`distro/login/LoginApp.h`** (`haiku/src/apps/login/LoginApp.h` @ `cac14b1573`): wrap 10-11, 18-20, 46, 65-70, 72-78, 102-108, 116, 120 in a snippet.
- **`distro/login/LoginView.cpp`** (`haiku/src/apps/login/LoginView.cpp` @ `cac14b1573`): fix broken markers: L749 SPDX-SnippetBegin inside the block that starts on line 11; L851 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; wrap 7, 9, 756, 759, 763, 765-771, 775, 778-783, 785-786, 789-790, 792-795, 798-812, 816-828, 830-845, 848, 850, 854-857, 872-878, 1142-1145, 1153-1156 in a snippet; move 21, 40-41, 48, 51, 57, 474, 528-529, 714, 722-723, 728-729, 733-735, 744, 981, 1078 out of the snippet, they are Haiku's.
- **`distro/login/LoginView.h`** (`haiku/src/apps/login/LoginView.h` @ `cac14b1573`): wrap 9 in a snippet; move 37-38, 43 out of the snippet, they are Haiku's.
- **`distro/login/LoginWindow.cpp`** (`haiku/src/apps/login/LoginWindow.cpp` @ `cac14b1573`): wrap 7, 16, 28, 35-36, 39-40, 47, 86-92 in a snippet; move 22 out of the snippet, they are Haiku's.
- **`distro/login/LoginWindow.h`** (`haiku/src/apps/login/LoginWindow.h` @ `cac14b1573`): wrap 24 in a snippet.
- **`distro/mail/src/add-ons/mail_daemon/inbound_protocols/pop3/POP3.cpp`** (`haiku/src/add-ons/mail_daemon/inbound_protocols/pop3/POP3.cpp` @ `cac14b1573`): wrap 778-779 in a snippet.
- **`distro/mail/src/kits/mail/mail_util.cpp`** (`haiku/src/kits/mail/mail_util.cpp` @ `cac14b1573`): wrap 1334-1348 in a snippet.
- **`distro/media/headers/os/drivers/midi_driver.h`** (`haiku/headers/os/drivers/midi_driver.h` @ `cac14b1573`): wrap 29-31, 36-39 in a snippet.
- **`distro/media/headers/os/drivers/usb/USB_audio.h`** (`haiku/headers/os/drivers/usb/USB_audio.h` @ `cac14b1573`): wrap 131 in a snippet.
- **`distro/media/headers/os/midi2/Midi2Defs.h`** (`haiku/headers/os/midi2/Midi2Defs.h` @ `cac14b1573`): wrap 7, 81, 84-102, 105-114, 117-126, 129-134, 136-144, 146-148, 150-152, 159-166, 169-175, 182-187, 193-201, 209-224, 227-232, 235-241, 248-256, 259-266, 269-275, 278-284, 287-293, 296-300, 307-313, 316-321, 323-325, 327-340, 342-356, 358-360, 363-368, 370-372, 374-388, 391-395 in a snippet.
- **`distro/media/headers/os/midi2/MidiProducer.h`** (`haiku/headers/os/midi2/MidiProducer.h` @ `cac14b1573`): wrap 78-80, 93-95, 100-101 in a snippet.
- **`distro/media/src/add-ons/kernel/drivers/audio/hda/hda_codec.cpp`** (`haiku/src/add-ons/kernel/drivers/audio/hda/hda_codec.cpp` @ `cac14b1573`): wrap 1511, 1515, 1519-1523, 1528, 1534, 1538-1557 in a snippet; move 576, 1302-1304 out of the snippet, they are Haiku's.
- **`distro/media/src/add-ons/kernel/drivers/audio/hda/hda_codec_defs.h`** (`haiku/src/add-ons/kernel/drivers/audio/hda/hda_codec_defs.h` @ `cac14b1573`): wrap 76 in a snippet.
- **`distro/media/src/add-ons/kernel/drivers/audio/hda/hda_controller.cpp`** (`haiku/src/add-ons/kernel/drivers/audio/hda/hda_controller.cpp` @ `cac14b1573`): wrap 1199 in a snippet; move 736-737, 742-743, 748, 750-751, 984, 987, 990, 994, 1103, 1113, 1123, 1126, 1129 out of the snippet, they are Haiku's.
- **`distro/media/src/add-ons/kernel/drivers/audio/hda/hda_multi_audio.cpp`** (`haiku/src/add-ons/kernel/drivers/audio/hda/hda_multi_audio.cpp` @ `cac14b1573`): wrap 12-13, 476-481, 483-484, 489-491, 494 in a snippet; move 1246-1247, 1329-1330 out of the snippet, they are Haiku's.
- **`distro/media/src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.cpp`** (`haiku/src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.cpp` @ `cac14b1573`): wrap 890, 981-982, 1098, 1111-1112, 1128-1129, 1148-1151, 1162-1169, 1173-1196 in a snippet.
- **`distro/media/src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.h`** (`haiku/src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.h` @ `cac14b1573`): wrap 69, 92, 296, 305, 326-327 in a snippet.
- **`distro/media/src/add-ons/kernel/drivers/audio/usb/AudioStreamingInterface.cpp`** (`haiku/src/add-ons/kernel/drivers/audio/usb/AudioStreamingInterface.cpp` @ `cac14b1573`): wrap 13, 47, 52, 54-57, 82, 160-171, 177-182, 192-193, 196-206, 337-338, 442-443, 446-447, 461-462, 467-471, 496, 498-504, 547-557 in a snippet.
- **`distro/media/src/add-ons/kernel/drivers/audio/usb/AudioStreamingInterface.h`** (`haiku/src/add-ons/kernel/drivers/audio/usb/AudioStreamingInterface.h` @ `cac14b1573`): wrap 21, 28, 75, 153 in a snippet.
- **`distro/media/src/add-ons/kernel/drivers/audio/usb/Device.cpp`** (`haiku/src/add-ons/kernel/drivers/audio/usb/Device.cpp` @ `cac14b1573`): wrap 11, 44, 56-60, 163-164, 178-179, 189-191, 195-197, 199, 202-203, 205-206, 208-209, 226, 228, 236, 261, 263, 288, 585-591, 593-598, 600-604, 606-608, 611-615, 644, 658-659, 694, 759-760, 900, 940, 943-945, 950-951, 953-956, 958-959, 961-973, 975-979, 1071 in a snippet; move 242-243, 247, 250-252, 283, 359, 367, 369, 371-373, 375, 914, 919 out of the snippet, they are Haiku's.
- **`distro/media/src/add-ons/kernel/drivers/audio/usb/Device.h`** (`haiku/src/add-ons/kernel/drivers/audio/usb/Device.h` @ `cac14b1573`): wrap 57-58, 84-85, 94, 99 in a snippet.
- **`distro/media/src/add-ons/kernel/drivers/audio/usb/Stream.cpp`** (`haiku/src/add-ons/kernel/drivers/audio/usb/Stream.cpp` @ `cac14b1573`): wrap 10-11, 13-14, 21, 44, 53, 58-73, 75, 93, 96-101, 103-114, 123-124, 133-134, 136-137, 164-165, 182, 193-203, 208, 331-332, 337-341, 344-349, 351-363, 372-373, 532, 537-543, 547-548, 558-559, 566-567, 570-571, 580-591, 594-599, 628-638, 641, 663-664, 668-669, 678, 683-686, 708-709, 719, 722-724, 728-730, 732-736, 748, 771-776, 778-794, 796-809, 811-813, 815-818, 821-828, 836-838, 847, 850-860, 898-900, 915-916, 978-981, 1074, 1080, 1110-1111, 1116-1120, 1161, 1228, 1249-1250 in a snippet; move 417, 420-423, 444, 496, 506, 511, 515-516 out of the snippet, they are Haiku's.
- **`distro/media/src/add-ons/kernel/drivers/audio/usb/Stream.h`** (`haiku/src/add-ons/kernel/drivers/audio/usb/Stream.h` @ `cac14b1573`): wrap 12, 33-35, 56, 67, 73, 101-102, 105-106 in a snippet.
- **`distro/media/src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.cpp`** (`haiku/src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.cpp` @ `cac14b1573`): wrap 31-33, 109, 450, 486-494, 527-532, 534-578, 581-593, 596-611, 713-714, 739-743, 754-762, 808-814, 827-834, 837-840, 842, 844-847, 849, 854-857, 859-875, 882-889, 891, 912, 922, 928-936, 1020, 1031, 1035, 1107, 1689-1690, 1707-1709 in a snippet; move 970-973, 1285-1288, 1677 out of the snippet, they are Haiku's.
- **`distro/media/src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.h`** (`haiku/src/add-ons/kernel/drivers/midi/usb_midi/usb_midi.h` @ `cac14b1573`): wrap 22, 26, 119 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/mixer/AudioMixer.cpp`** (`haiku/src/add-ons/media/media-add-ons/mixer/AudioMixer.cpp` @ `cac14b1573`): wrap 116, 1085, 1118-1126, 1128, 1138-1142, 1144-1151, 1315-1320, 1322-1323, 1597-1600, 1602-1611, 1692-1693, 1697-1701, 1771-1772, 1776-1780, 1792-1793, 1797-1801, 2054 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/mixer/Interpolate.h`** (`haiku/src/add-ons/media/media-add-ons/mixer/Interpolate.h` @ `cac14b1573`): wrap 18 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/mixer/MixerCore.cpp`** (`haiku/src/add-ons/media/media-add-ons/mixer/MixerCore.cpp` @ `cac14b1573`): wrap 13, 15-16, 21, 23, 69-75, 77-80, 82-84, 86-94, 121-122, 124, 140-141, 380, 501-506, 679-685, 687-696, 699-701, 704, 706-723, 725-729, 751 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/mixer/MixerCore.h`** (`haiku/src/add-ons/media/media-add-ons/mixer/MixerCore.h` @ `cac14b1573`): wrap 13, 124-126 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.cpp`** (`haiku/src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.cpp` @ `cac14b1573`): wrap 13, 18-19, 22, 38-41, 45-52, 54-59, 61-71, 73-74, 76-78, 95-96, 107-112, 122-127, 129-134, 152, 162-164, 166, 173-174, 177-180, 193-197, 279-282, 287, 292-293, 298-300, 302-305, 307-308, 313, 316-325, 327-337, 339-341, 344-354, 357-361, 363-365 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.h`** (`haiku/src/add-ons/media/media-add-ons/multi_audio/MultiAudioAddOn.h` @ `cac14b1573`): wrap 9, 15, 34, 39-40, 47-48 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioDevice.cpp`** (`haiku/src/add-ons/media/media-add-ons/multi_audio/MultiAudioDevice.cpp` @ `cac14b1573`): wrap 186-190, 196-197, 199, 208-209, 288-294 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioDevice.h`** (`haiku/src/add-ons/media/media-add-ons/multi_audio/MultiAudioDevice.h` @ `cac14b1573`): wrap 13, 25 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/multi_audio/MultiAudioNode.cpp`** (`haiku/src/add-ons/media/media-add-ons/multi_audio/MultiAudioNode.cpp` @ `cac14b1573`): wrap 15, 39, 57-59, 143-146, 371-380, 383-391, 443-444, 461-462, 509-512, 528-531, 1232-1238, 1241-1245, 1832-1833, 1835-1838, 1869-1872, 1874-1877, 1988-1992, 2123-2129, 2131-2132, 2166, 2171-2180, 2396-2397, 2468-2473, 2476-2479, 2481-2482 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/multi_audio/Resampler.cpp`** (`haiku/src/add-ons/media/media-add-ons/multi_audio/Resampler.cpp` @ `cac14b1573`): wrap 14-17, 20-26, 28-29, 32-41, 43-44, 252, 254, 256, 258-259, 348-349, 439-440, 500-501, 516-517, 532-533, 548, 563-564, 579, 639-640, 730-731 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/usb_webcam/AddOn.cpp`** (`haiku/src/add-ons/media/media-add-ons/usb_webcam/AddOn.cpp` @ `cac14b1573`): wrap 19, 26, 79-82 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/usb_webcam/AddOn.h`** (`haiku/src/add-ons/media/media-add-ons/usb_webcam/AddOn.h` @ `cac14b1573`): wrap 53 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamDevice.cpp`** (`haiku/src/add-ons/media/media-add-ons/usb_webcam/CamDevice.cpp` @ `cac14b1573`): wrap 39-40, 49, 51, 79, 222, 225-227, 229 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamDevice.h`** (`haiku/src/add-ons/media/media-add-ons/usb_webcam/CamDevice.h` @ `cac14b1573`): wrap 66 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/usb_webcam/CamRoster.cpp`** (`haiku/src/add-ons/media/media-add-ons/usb_webcam/CamRoster.cpp` @ `cac14b1573`): wrap 49-50, 54, 56, 61, 75, 77, 80 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/usb_webcam/Jamfile`** (`haiku/src/add-ons/media/media-add-ons/usb_webcam/Jamfile` @ `cac14b1573`): wrap 3, 31, 79-86, 115-116 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/usb_webcam/Producer.cpp`** (`haiku/src/add-ons/media/media-add-ons/usb_webcam/Producer.cpp` @ `cac14b1573`): wrap 64, 79-82, 333, 348-350, 493-500, 510-514, 516, 860-862, 864-867, 878-884, 886-889, 891-893, 897-900, 903-908, 917, 919, 923-924, 929-932, 937-942, 944-948, 950-951, 954-955, 961-970, 972, 978, 991, 1005-1006, 1008 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/usb_webcam/Producer.h`** (`haiku/src/add-ons/media/media-add-ons/usb_webcam/Producer.h` @ `cac14b1573`): wrap 116-117 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCCamDevice.cpp`** (`haiku/src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCCamDevice.cpp` @ `cac14b1573`): wrap 24-26, 29, 31, 33, 36, 38-42, 46-50, 73-74, 81-82, 84-87, 89-90, 105-106, 108-111, 114-116, 119, 121, 123-128, 131-132, 134-135, 138-142, 145-152, 155-170, 175-188, 194-208, 211-213, 216-220, 223-225, 227-234, 240, 242-245, 248-252, 255-258, 261-266, 268-271, 277-285, 287-311, 313-337, 339-348, 350, 358-391, 394, 396, 400-402, 404, 406, 408-411, 413-416, 418-429, 432-435, 437-438, 441, 446-450, 458-463, 465, 467-474, 477-481, 483-493, 496-520, 522-537, 539-558, 560, 566-569, 574, 578-582, 586-587, 589, 596-597, 600-605, 607-609, 612-616, 618-620, 622-623, 629-636, 638, 641-649, 651, 653-663, 666-671, 673-674, 676-678, 680-693, 695-698, 700-709, 711-719, 722-727, 729-731, 735-736, 738-745, 747-763, 765-768, 770-774, 777-798, 809-813, 815-816, 818-820, 822-830, 834-847, 849-858, 860-865, 867-872, 874-877, 879-887, 889-896, 901-903, 907-911, 913-914, 916-917, 919-921, 923-927, 929-935, 937-940, 942-943, 949-954, 956-961, 963-968, 971-982, 984-985, 992-996, 998-1000, 1002-1006, 1008-1017, 1019-1035, 1037-1041, 1043-1049, 1051-1056, 1058-1062, 1064-1067, 1069-1076, 1078-1084, 1086-1087, 1095-1098, 1100-1102, 1105-1112, 1114-1130, 1132-1133, 1135-1136, 1140-1150, 1152-1153, 1155-1164, 1166, 1174-1175, 1178, 1180-1181, 1183-1193, 1195-1196, 1198-1202, 1212, 1219, 1223-1224, 1227-1228, 1231, 1234-1238, 1240-1243, 1245-1246, 1252-1255, 1257-1261, 1263-1265, 1267-1278, 1280, 1282, 1284-1287, 1289-1293, 1295-1302, 1304-1310, 1312-1316, 1320-1322, 1328-1332, 1334-1336, 1338-1342, 1344, 1346-1347, 1349-1354, 1357-1358, 1360-1363, 1365-1366, 1368-1375, 1377-1379, 1385-1388, 1390-1394, 1396-1398, 1400-1403, 1405-1411, 1416, 1418, 1420-1432, 1434-1437, 1440-1443, 1447-1449, 1459-1461, 1463-1465, 1468-1471, 1473-1475, 1478-1483, 1485-1487, 1490-1492, 1494-1495, 1497-1499, 1501-1503, 1505-1512, 1514-1515, 1517-1524, 1526-1527, 1529-1538, 1540-1541, 1543-1554, 1556-1560, 1563-1570, 1572-1575, 1577-1580, 1582-1588, 1590-1596, 1599-1607, 1609-1613, 1615-1616, 1618-1627, 1629-1631, 1633-1635, 1637-1641, 1645-1649, 1651-1659, 1661-1668, 1674-1679, 1681-1684, 1686-1691, 1693-1705, 1713-1714, 1716-1724, 1726-1728, 1730-1736, 1738, 1741-1753, 1756, 1766-1767, 1769-1771, 1773-1782, 1784-1789, 1791-1798, 1801-1804, 1808, 1813, 1816-1818, 1820-1824, 1826, 1828-1833, 1836, 1838-1844, 1852-1854, 1856-1860, 1862-1865, 1867-1868, 1870-1871, 1873-1874, 1876-1877, 1879-1880, 1882-1883, 1888-1891 in a snippet.
- **`distro/media/src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCCamDevice.h`** (`haiku/src/add-ons/media/media-add-ons/usb_webcam/addons/uvc/UVCCamDevice.h` @ `cac14b1573`): wrap 14, 17-24, 27-32, 34-36, 38-39, 42-46, 50-55, 58-60, 62-68, 77, 79, 87, 98, 101-108, 110-117, 119-121, 123-132, 134-137, 139-146, 148, 151-152, 155-158, 161, 164-170, 173-180, 182, 184-188 in a snippet.
- **`distro/media/src/kits/device/USBEndpoint.cpp`** (`haiku/src/kits/device/USBEndpoint.cpp` @ `cac14b1573`): wrap 11 in a snippet.
- **`distro/media/src/kits/interface/MenuField.cpp`** (`haiku/src/kits/interface/MenuField.cpp` @ `cac14b1573`): wrap 561-562, 564 in a snippet.
- **`distro/media/src/kits/media/DefaultMediaTheme.cpp`** (`haiku/src/kits/media/DefaultMediaTheme.cpp` @ `cac14b1573`): wrap 31, 39-50, 591, 595-596, 678, 682-683, 774, 778-779 in a snippet.
- **`distro/media/src/kits/media/MediaAddOn.cpp`** (`haiku/src/kits/media/MediaAddOn.cpp` @ `cac14b1573`): wrap 41-46, 49-56, 357, 360, 363, 368, 374-379, 384-385, 390-391, 410, 415, 431, 442, 455-460, 477-478, 495-496 in a snippet.
- **`distro/media/src/kits/media/MediaFormats.cpp`** (`haiku/src/kits/media/MediaFormats.cpp` @ `cac14b1573`): wrap 394, 397-401, 407, 410-414 in a snippet.
- **`distro/media/src/kits/media/MediaNode.cpp`** (`haiku/src/kits/media/MediaNode.cpp` @ `cac14b1573`): wrap 362 in a snippet.
- **`distro/media/src/kits/media/TimeSource.cpp`** (`haiku/src/kits/media/TimeSource.cpp` @ `cac14b1573`): wrap 177, 180-181, 208, 211-212 in a snippet.
- **`distro/media/src/kits/midi2/Jamfile`** (`haiku/src/kits/midi2/Jamfile` @ `cac14b1573`): wrap 16 in a snippet.
- **`distro/media/src/kits/midi2/MidiLocalConsumer.cpp`** (`haiku/src/kits/midi2/MidiLocalConsumer.cpp` @ `cac14b1573`): wrap 12, 15, 200 in a snippet.
- **`distro/media/src/kits/midi2/MidiLocalProducer.cpp`** (`haiku/src/kits/midi2/MidiLocalProducer.cpp` @ `cac14b1573`): wrap 295 in a snippet.
- **`distro/media/src/preferences/media/Jamfile`** (`haiku/src/preferences/media/Jamfile` @ `cac14b1573`): wrap 15 in a snippet.
- **`distro/media/src/preferences/media/MediaViews.cpp`** (`haiku/src/preferences/media/MediaViews.cpp` @ `cac14b1573`): wrap 13-14, 21, 23-24, 30-32, 39-40, 42-45, 49, 57, 140-144, 154-158, 180, 183-187, 190-194, 197-200, 202-205, 207-209, 216-221, 224-230, 232-234, 237, 505-510, 581-583, 781, 784-796, 809-822, 955-956, 994-995, 1078, 1081-1093, 1105-1118 in a snippet.
- **`distro/media/src/preferences/media/MediaViews.h`** (`haiku/src/preferences/media/MediaViews.h` @ `cac14b1573`): wrap 29, 38-40, 101-104, 107-108, 113-114, 143, 145-149, 153-156, 159-161, 171-174, 200-204 in a snippet.
- **`distro/media/src/preferences/media/MediaWindow.cpp`** (`haiku/src/preferences/media/MediaWindow.cpp` @ `cac14b1573`): wrap 26, 203, 212, 218, 237, 239, 244, 387, 486, 548, 565, 632-634, 637-639, 641-643 in a snippet.
- **`distro/media/src/preferences/media/MediaWindow.h`** (`haiku/src/preferences/media/MediaWindow.h` @ `cac14b1573`): wrap 30, 64 in a snippet.
- **`distro/media/src/servers/media/DefaultManager.cpp`** (`haiku/src/servers/media/DefaultManager.cpp` @ `cac14b1573`): wrap 18, 80, 86-88, 236-238, 240-245, 279, 802-803, 811, 818-821, 824-826, 833, 836-837, 858-862, 869, 879, 881-883, 926, 929-931, 933-937, 939-949, 951-957, 968-977, 979, 981-982, 984, 996-997, 999-1014, 1123-1132, 1135-1146, 1296-1298, 1323-1325, 1333-1335, 1342, 1406-1408, 1422-1423, 1429-1437, 1443-1444, 1449 in a snippet; move 262-263, 267, 341, 343, 346, 349, 351, 354, 357, 359, 362, 365, 367-369, 394-396, 398-399, 402, 405-407, 562, 564, 573, 575, 646, 772-773, 778-779, 783-785, 1090, 1155-1158, 1163, 1165-1166, 1168-1171, 1174, 1176, 1179, 1184-1190, 1192, 1196, 1199, 1201, 1203-1204, 1208, 1218, 1220-1222, 1224-1225, 1227-1231, 1234, 1239, 1272-1279, 1281-1282, 1285, 1289 out of the snippet, they are Haiku's.
- **`distro/media/src/servers/media/DefaultManager.h`** (`haiku/src/servers/media/DefaultManager.h` @ `cac14b1573`): wrap 77-78, 127 in a snippet; move 64 out of the snippet, they are Haiku's.
- **`distro/media/src/servers/media/NotificationManager.cpp`** (`haiku/src/servers/media/NotificationManager.cpp` @ `cac14b1573`): wrap 32, 103-104, 117-118, 159-160, 173-174 in a snippet; move 233-234, 236, 305 out of the snippet, they are Haiku's.
- **`distro/media/src/servers/media/media_server.cpp`** (`haiku/src/servers/media/media_server.cpp` @ `cac14b1573`): wrap 305-307, 311, 313-314, 316, 318, 330-332, 335-337, 343-345, 348-349, 355-357, 361, 364, 370-372, 375, 377, 383-385, 388, 390, 396-398, 403-407, 417, 421-422, 435, 442, 448-450, 453-455, 461-463, 466-468, 474-476, 479-480, 486-488, 491-495, 501-503, 506-508, 600-602, 605-607, 613-615, 618-622, 628-630, 633, 635, 641-643, 646-648, 650, 655, 661-663, 665-667, 673-675, 678-679, 685-688, 770-772, 776, 780, 794, 799, 807-809, 811-813, 819-821, 825, 832-834, 838-839, 842-844, 847-849, 852, 858-860, 862-863, 930-932, 936-937, 941, 947-949, 951, 953-955, 961-963, 966-968, 974-976, 979-981, 987-989, 992-994, 1000-1002, 1005-1007, 1025 in a snippet; move 221, 520-521, 529-531, 533-536, 547, 563-564, 572-574, 576-579, 590, 728, 743-747, 752-753, 755-756, 759, 761, 763, 876, 880-881, 883, 885-888, 907, 909-910, 912, 914-917, 919-920, 1038 out of the snippet, they are Haiku's.
- **`distro/media/src/servers/media_addon/MediaAddonServer.cpp`** (`haiku/src/servers/media_addon/MediaAddonServer.cpp` @ `cac14b1573`): wrap 76, 447-448, 452-458, 460-462, 481-482, 530-537, 585, 663-664, 666, 671, 682-683, 820, 848, 991-992 in a snippet; move 552-553, 598 out of the snippet, they are Haiku's.
- **`distro/media/src/servers/media_addon/MediaFilePlayer.cpp`** (`haiku/src/servers/media_addon/MediaFilePlayer.cpp` @ `cac14b1573`): wrap 10-11, 13, 17, 20-23, 26-29, 31, 33-43, 46-50, 52-54, 56-64, 84-85, 87, 96, 104, 120 in a snippet; move 211-212, 214, 234-236, 238-239, 253 out of the snippet, they are Haiku's.
- **`distro/media/src/servers/media_addon/MediaFilePlayer.h`** (`haiku/src/servers/media_addon/MediaFilePlayer.h` @ `cac14b1573`): wrap 31 in a snippet.
- **`distro/media/src/servers/midi/PortDrivers.cpp`** (`haiku/src/servers/midi/PortDrivers.cpp` @ `cac14b1573`): wrap 22-24, 48-49 in a snippet; move 183 out of the snippet, they are Haiku's.
- **`distro/mime_db/application/x-7z-compressed`** (`haiku/src/data/mime_db/application/x-7z-compressed` @ `cac14b1573`): wrap 1-2 in a snippet.
- **`distro/mime_db/application/x-tar`** (`haiku/src/data/mime_db/application/x-tar` @ `cac14b1573`): wrap 1-2 in a snippet.
- **`distro/network/headers/private/netservices/NetworkRequest.h`** (`haiku/headers/private/netservices/NetworkRequest.h` @ `cac14b1573`): wrap 40, 44 in a snippet.
- **`distro/network/netapi/NetworkRoster.cpp`** (`haiku/src/kits/network/libnetapi/NetworkRoster.cpp` @ `cac14b1573`): wrap 227, 235-236, 239-242, 247, 251-252 in a snippet.
- **`distro/network/netapi/NetworkRoster.h`** (`haiku/headers/os/net/NetworkRoster.h` @ `cac14b1573`): wrap 38-40 in a snippet.
- **`distro/network/src/kits/network/libnetservices/HttpRequest.cpp`** (`haiku/src/kits/network/libnetservices/HttpRequest.cpp` @ `cac14b1573`): wrap 570 in a snippet.
- **`distro/network/src/kits/network/libnetservices/NetworkRequest.cpp`** (`haiku/src/kits/network/libnetservices/NetworkRequest.cpp` @ `cac14b1573`): wrap 25, 49-51, 54-56, 58 in a snippet.
- **`distro/network/wlan/mt7922wifi/Jamfile`** (`haiku/src/add-ons/kernel/drivers/network/wlan/Jamfile` @ `cac14b1573`): wrap 1, 3-6, 8-11, 13, 15, 17-27 in a snippet.
- **`distro/notifications/AppGroupView.cpp`** (`haiku/src/servers/notification/AppGroupView.cpp` @ `cac14b1573`): move 350, 399 out of the snippet, they are Haiku's.
- **`distro/notifications/NotificationServer.cpp`** (`haiku/src/servers/notification/NotificationServer.cpp` @ `cac14b1573`): wrap 152 in a snippet.
- **`distro/notifications/NotificationWindow.cpp`** (`haiku/src/servers/notification/NotificationWindow.cpp` @ `cac14b1573`): fix broken markers: L438 SPDX-SnippetBegin inside the block that starts on line 397; L524 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; wrap 283, 291, 446-449, 456-457, 459-461, 463-464, 466-475, 477-479, 482-487, 489-490, 492-496, 498-502, 505-523, 768-773, 775-778, 780-783, 799-800, 802-807, 809-817, 819-824, 830, 832-833, 843-846, 853-858, 860 in a snippet; move 724, 726-727, 729-730, 732-733 out of the snippet, they are Haiku's.
- **`distro/notifications/Notifications.h`** (`haiku/headers/private/notification/Notifications.h` @ `cac14b1573`): wrap 39 in a snippet.
- **`distro/notifications/NotificationsView.cpp`** (`haiku/src/preferences/notifications/NotificationsView.cpp` @ `cac14b1573`): wrap 264 in a snippet.
- **`distro/notifications/PrefletWin.cpp`** (`haiku/src/preferences/notifications/PrefletWin.cpp` @ `cac14b1573`): wrap 17, 101-116, 149-150, 153-156, 161-162 in a snippet.
- **`distro/package/src/servers/package/CommitTransactionHandler.cpp`** (`haiku/src/servers/package/CommitTransactionHandler.cpp` @ `cac14b1573`): move 238-247 out of the snippet, they are Haiku's.
- **`distro/power/server/ac_monitor.cpp`** (`haiku/src/servers/power/ac_monitor.cpp` @ `cac14b1573`): wrap 11, 19-21, 24, 26-27, 45 in a snippet.
- **`distro/power/server/ac_monitor.h`** (`haiku/src/servers/power/ac_monitor.h` @ `cac14b1573`): wrap 15, 20, 29 in a snippet.
- **`distro/power/server/lid_monitor.cpp`** (`haiku/src/servers/power/lid_monitor.cpp` @ `cac14b1573`): wrap 11, 21-23, 26, 28-29, 47 in a snippet.
- **`distro/power/server/lid_monitor.h`** (`haiku/src/servers/power/lid_monitor.h` @ `cac14b1573`): wrap 15, 20, 29 in a snippet.
- **`distro/power/server/power_button_monitor.cpp`** (`haiku/src/servers/power/power_button_monitor.cpp` @ `cac14b1573`): wrap 20, 35, 38 in a snippet.
- **`distro/power/server/power_button_monitor.h`** (`haiku/src/servers/power/power_button_monitor.h` @ `cac14b1573`): wrap 16, 21, 30 in a snippet.
- **`distro/power/server/power_daemon.cpp`** (`haiku/src/servers/power/power_daemon.cpp` @ `cac14b1573`): wrap 20, 30, 58, 77-78, 105, 109, 115, 121, 182-188, 226-227 in a snippet; move 313 out of the snippet, they are Haiku's.
- **`distro/print/pdfwriter/RegExp.cpp`** (`haiku/src/kits/tracker/RegExp.cpp` @ `cac14b1573`): wrap 64, 165, 176-190, 198, 204, 211, 251, 260, 314, 330, 334-335, 352, 355-356, 378-379, 410, 428-430, 440, 485, 496, 498, 502, 545-549, 554, 556-558, 561-563, 589, 607, 609-637, 639, 652, 678-690, 701, 715, 757, 834-835, 838, 851, 858, 872, 907, 939-941, 943-944, 946-947, 950, 955, 961, 1031-1033, 1043, 1066, 1077, 1134, 1136, 1217, 1221, 1223, 1225, 1227, 1230, 1260, 1340 in a snippet.
- **`distro/print/pdfwriter/RegExp.h`** (`haiku/src/kits/tracker/RegExp.h` @ `cac14b1573`): wrap 65-66, 93-97, 100, 108, 110-111, 113-114, 167, 173, 179 in a snippet.
- **`distro/rest/data/launch/user`** (`haiku/data/launch/user` @ `cac14b1573`): fix broken markers: L100 SPDX-SnippetBegin inside the block that starts on line 93; L112 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; wrap 6-11, 109-111 in a snippet.
- **`distro/rest/data/system/boot/SetupEnvironment`** (`haiku/data/system/boot/SetupEnvironment` @ `cac14b1573`): wrap 4-6 in a snippet.
- **`distro/rest/headers/build/os/app/Message.h`** (`haiku/headers/build/os/app/Message.h` @ `cac14b1573`): wrap 87-88 in a snippet.
- **`distro/rest/headers/os/app/Message.h`** (`haiku/headers/os/app/Message.h` @ `cac14b1573`): wrap 119 in a snippet.
- **`distro/rest/headers/private/input/InputServerTypes.h`** (`haiku/headers/private/input/InputServerTypes.h` @ `cac14b1573`): move 53 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/input_server/devices/mouse/MouseInputDevice.cpp`** (`haiku/src/add-ons/input_server/devices/mouse/MouseInputDevice.cpp` @ `cac14b1573`): wrap 217, 396-397, 399-402, 417, 453, 489, 491-504, 506-530, 567, 577-578, 591-598 in a snippet; move 182, 208, 237, 239-240, 242-243, 658-660, 662 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/input_server/devices/mouse/movement_maker.cpp`** (`haiku/src/add-ons/input_server/devices/mouse/movement_maker.cpp` @ `cac14b1573`): wrap 367, 371, 848, 850-851, 853-854 in a snippet; move 151, 334, 356 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/input_server/devices/mouse/movement_maker.h`** (`haiku/src/add-ons/input_server/devices/mouse/movement_maker.h` @ `cac14b1573`): wrap 9, 98-99 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/btrfs/Volume.cpp`** (`haiku/src/add-ons/kernel/file_systems/btrfs/Volume.cpp` @ `cac14b1573`): move 70 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/file_systems/ext2/Attribute.cpp`** (`haiku/src/add-ons/kernel/file_systems/ext2/Attribute.cpp` @ `cac14b1573`): move 220, 223-226, 228, 234, 309-310, 376-377 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/file_systems/ext2/DirectoryIterator.cpp`** (`haiku/src/add-ons/kernel/file_systems/ext2/DirectoryIterator.cpp` @ `cac14b1573`): move 390, 415, 443, 486, 960 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/file_systems/ext2/Volume.cpp`** (`haiku/src/add-ons/kernel/file_systems/ext2/Volume.cpp` @ `cac14b1573`): move 67, 69-73, 75, 77-78, 98-99, 101-102, 111, 133, 135, 453, 579, 622 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/file_systems/iso9660/iso9660.cpp`** (`haiku/src/add-ons/kernel/file_systems/iso9660/iso9660.cpp` @ `cac14b1573`): move 432-433, 736-737, 862 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/file_systems/iso9660/kernel_interface.cpp`** (`haiku/src/add-ons/kernel/file_systems/iso9660/kernel_interface.cpp` @ `cac14b1573`): move 129-130 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/kernel_interface.cpp`** (`haiku/src/add-ons/kernel/file_systems/ntfs/kernel_interface.cpp` @ `cac14b1573`): wrap 639-640 in a snippet; move 496-497, 500-501, 679 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/acls.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/acls.c` @ `cac14b1573`): wrap 287, 294, 298, 301, 312, 559, 562-565, 577-579, 612, 644-646, 648-665, 678-686, 688-712, 785-792, 794, 835-850, 852-899, 922-923, 944, 1083-1088, 1106-1109, 3453-3454, 3544-3545, 3736-3737, 3824, 3831-3832, 3980, 3984-3991, 4021-4024, 4437, 4446-4448, 4450, 4456-4459, 4471 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/acls.h`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/acls.h` @ `cac14b1573`): wrap 114, 171-172 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/attrib.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/attrib.c` @ `cac14b1573`): wrap 419-421, 437, 467, 1227-1228, 1543-1544, 1679-1680, 1682, 1795-1797, 2140, 2314, 2381, 2398-2403, 2442-2444, 2521, 3107-3110, 3123, 3130, 3195, 3245-3248, 3259, 3339-3346, 3464-3465, 3467, 3469-3471, 3473, 3489-3490, 3492-3497, 3499-3501, 3503, 3551-3554, 3563-3571, 3575-3577, 4088, 4140-4141, 4144-4147, 4195, 4276-4277, 4281-4285, 4389, 4557, 4567, 4683-4690, 5068, 5220, 5308-5309, 5319-5320, 5330, 5332, 5403, 5464, 5737, 5977, 6075-6080, 6990, 6992, 7119-7121, 7123-7125, 7127, 7129-7131, 7135-7137, 7165-7167, 7169-7171, 7173-7176, 7180-7182 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/attrlist.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/attrlist.c` @ `cac14b1573`): wrap 61-66, 68-75, 77-82, 84-85, 87-89, 91-97, 109-111, 113-120, 122-127, 169-170, 197-198, 200-202 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/attrlist.h`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/attrlist.h` @ `cac14b1573`): wrap 29-31 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/bitmap.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/bitmap.c` @ `cac14b1573`): wrap 119-120, 122-125, 127-128, 130-131 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/bootsect.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/bootsect.c` @ `cac14b1573`): wrap 65, 86, 89-95 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/compress.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/compress.c` @ `cac14b1573`): wrap 242-243, 484, 488-490, 501-502, 504-508, 510-511, 513-514, 517-518, 521-524, 526-527, 531, 533-534, 536-537, 539-542, 545-547, 549-550, 558-559, 561, 563-566, 569-572, 575-577, 583, 585-586, 592-593, 601-602, 612-617, 619, 626-628, 631, 633-634, 636-637, 640, 642-643, 651-658, 661-662, 665-668, 670-671, 673, 675-677, 682, 684, 771-773, 775-776, 785-786, 788-793, 796, 802-803, 863, 894, 915, 1017, 1053-1054, 1064, 1075, 1095, 1097-1098, 1303, 1307-1308, 1313, 1337, 1420-1421, 1462, 1519-1520, 1524, 1564, 1771-1772, 1834-1835, 1866-1867, 1887, 1893-1894, 1923-1924, 2000-2001, 2012-2013, 2016, 2020-2022 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/config.h`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/config.h` @ `cac14b1573`): wrap 389, 420 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/debug.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/debug.c` @ `cac14b1573`): wrap 62, 67 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/dir.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/dir.c` @ `cac14b1573`): wrap 143, 209-210, 255, 274, 686, 688, 1309, 1337-1338, 1840-1841, 2347, 2399, 2436-2437, 2449-2451, 2542-2544 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/ea.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/ea.c` @ `cac14b1573`): wrap 77-78, 90-91, 93-94, 97-98, 100-108, 229-232, 234, 236-239, 241-249, 251-252, 277-283, 287, 340-342, 344-345, 511-515, 517-518, 520, 523-524, 527, 530-531 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/index.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/index.c` @ `cac14b1573`): wrap 69, 71, 508-509, 566-570, 572, 574-576, 578-585, 587-597, 818, 1037, 1130, 1134, 1138-1139, 1150, 1152-1161, 1195, 1198-1199, 1212-1214, 1224-1230, 1453, 1455-1461, 1465, 1507, 2137-2143 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/index.h`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/index.h` @ `cac14b1573`): wrap 146 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/inode.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/inode.c` @ `cac14b1573`): wrap 244, 258-259, 731-732, 884-885, 1159, 1170, 1178, 1320 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/ioctl.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/ioctl.c` @ `cac14b1573`): wrap 107, 128 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/layout.h`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/layout.h` @ `cac14b1573`): wrap 35-39, 41-43, 759, 769, 816, 826, 944, 999, 1061, 1155, 2483, 2529, 2713 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/lcnalloc.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/lcnalloc.c` @ `cac14b1573`): wrap 153-154, 348, 668, 672, 683-684 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/lcnalloc.h`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/lcnalloc.h` @ `cac14b1573`): wrap 47 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/logfile.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/logfile.c` @ `cac14b1573`): wrap 187-189 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/logging.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/logging.c` @ `cac14b1573`): wrap 388 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/logging.h`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/logging.h` @ `cac14b1573`): wrap 69-73, 75-83, 85-86, 88-90, 96-102, 146-149 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/mft.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/mft.c` @ `cac14b1573`): wrap 92-93, 147, 151, 272-278, 363, 416, 556, 558, 560, 629, 631-632, 650, 657, 659-660, 1616, 1785, 1803-1804, 1982-1983 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/mst.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/mst.c` @ `cac14b1573`): wrap 46 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/object_id.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/object_id.c` @ `cac14b1573`): wrap 134-136, 138-146, 254, 293-296, 298, 308, 318-321, 369, 412, 559-562 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/reparse.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/reparse.c` @ `cac14b1573`): wrap 154, 197-198, 207-208, 211-219, 613, 703, 715, 844-845, 852-854, 859-860, 939-940, 949, 1010-1013, 1015, 1220 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/runlist.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/runlist.c` @ `cac14b1573`): wrap 794, 798-799, 836, 873, 1129, 1217, 1655, 1657, 1827-1828, 1831-1832, 1880, 1890, 1894 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/security.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/security.c` @ `cac14b1573`): wrap 297-298, 300-301, 314-315, 317-318, 380, 489-490, 632, 646, 784, 831, 894-896, 902-904, 1033, 1109, 1293, 1602-1604, 1606, 1608, 1610, 1612, 1655, 1682-1685, 1704, 1761-1764, 1766, 1849, 1937-1939, 2189-2193, 2196-2200, 2288-2293, 2295-2298, 2429-2433, 2595-2596, 2598-2606, 2690-2693, 2697, 3167-3169, 3171-3173, 3179-3180, 3280, 3282, 4038-4055, 4388-4389, 4399, 4472-4473 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/unistr.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/unistr.c` @ `cac14b1573`): wrap 681, 707, 728, 868, 912, 932, 934-937, 939, 979, 982, 1040, 1042-1046, 1081-1082, 1125, 1127-1128, 1149-1152, 1156, 1175, 1214-1215, 1712, 1744-1747, 1764-1766, 1778 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/volume.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/volume.c` @ `cac14b1573`): wrap 65, 306, 322-325, 517, 805, 807, 1000, 1112, 1269 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/win32_io.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/win32_io.c` @ `cac14b1573`): wrap 1533, 1549-1550, 1559 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/libntfs/xattrs.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/libntfs/xattrs.c` @ `cac14b1573`): wrap 239-240, 250 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/lowntfs.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/lowntfs.c` @ `cac14b1573`): move 1046-1047 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/utils/mkntfs.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/utils/mkntfs.c` @ `cac14b1573`): wrap 73-75, 191-192, 428-429, 1735, 1755-1760, 1762, 1862, 1898, 1942, 2243, 2892, 2898-2902, 2904, 3015, 3020-3025, 3027, 3337, 3346, 3456, 3488-3489, 3560, 3578, 3613-3615, 3625, 3939, 4087, 4384, 4718, 4736-4743 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/ntfs/utils/utils.c`** (`haiku/src/add-ons/kernel/file_systems/ntfs/utils/utils.c` @ `cac14b1573`): wrap 77, 98, 411, 987-989 in a snippet.
- **`distro/rest/src/add-ons/kernel/file_systems/udf/Icb.cpp`** (`haiku/src/add-ons/kernel/file_systems/udf/Icb.cpp` @ `cac14b1573`): move 42-43 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/file_systems/xfs/Volume.cpp`** (`haiku/src/add-ons/kernel/file_systems/xfs/Volume.cpp` @ `cac14b1573`): move 163, 168 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/network/datalink_protocols/ipv6_datagram/ipv6_datagram.cpp`** (`haiku/src/add-ons/kernel/network/datalink_protocols/ipv6_datagram/ipv6_datagram.cpp` @ `cac14b1573`): move 679, 1150-1151 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/network/protocols/ipv4/ipv4.cpp`** (`haiku/src/add-ons/kernel/network/protocols/ipv4/ipv4.cpp` @ `cac14b1573`): move 309 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/network/protocols/ipv6/ipv6.cpp`** (`haiku/src/add-ons/kernel/network/protocols/ipv6/ipv6.cpp` @ `cac14b1573`): move 262, 268-273, 278-281, 285, 310-311, 316, 320, 1918-1919, 1922 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/network/protocols/ipv6/ipv6_address.cpp`** (`haiku/src/add-ons/kernel/network/protocols/ipv6/ipv6_address.cpp` @ `cac14b1573`): move 283 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/network/protocols/tcp/tcp.cpp`** (`haiku/src/add-ons/kernel/network/protocols/tcp/tcp.cpp` @ `cac14b1573`): move 212, 215-216, 815 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/kernel/network/protocols/udp/udp.cpp`** (`haiku/src/add-ons/kernel/network/protocols/udp/udp.cpp` @ `cac14b1573`): wrap 146, 1052, 1066, 1068-1072, 1080 in a snippet.
- **`distro/rest/src/add-ons/kernel/network/stack/routes.cpp`** (`haiku/src/add-ons/kernel/network/stack/routes.cpp` @ `cac14b1573`): wrap 771-772 in a snippet.
- **`distro/rest/src/add-ons/print/transports/ipp/IppContent.cpp`** (`haiku/src/add-ons/print/transports/ipp/IppContent.cpp` @ `cac14b1573`): move 276, 283, 286, 626, 637, 640, 655-660, 718, 726, 729, 744-747 out of the snippet, they are Haiku's.
- **`distro/rest/src/add-ons/translators/webp/WebPTranslator.cpp`** (`haiku/src/add-ons/translators/webp/WebPTranslator.cpp` @ `cac14b1573`): move 150 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/aboutsystem/AboutContent.cpp`** (`haiku/src/apps/aboutsystem/AboutSystem.cpp` @ `upstream/c8998989a8`): wrap 20, 23, 25-27, 36-37, 42-47, 58, 73, 164-165, 187-193, 195-196, 198-203, 205-209, 211-214, 216-218, 220-228, 230-231, 233-236, 238-240, 242-246, 248-251, 253-256, 258-259, 262, 265-269, 271-278, 280-281, 284-285, 288, 290-295, 326, 341, 348, 352, 358, 363, 368-369, 381-392, 394-402, 404-414, 432, 434-438, 440-444, 446-453, 455-459, 461-468, 470-477, 479-485, 487-492, 494-500, 502-506, 508-512, 514-518, 520-523, 525-528, 530-535, 537-539, 541-544, 546-550, 552-557, 559-563, 565-569, 571-575, 577-581, 583-587, 589-593, 595-600, 602-607, 609-613, 615-619, 621-625, 627-631, 633-637, 639-643, 645-648, 650-653, 655, 657-674, 676-684, 689-690, 692-700, 704-706, 708-735, 775-780, 782-783, 809, 811-819, 821-828, 830-836, 838-839, 841-844, 846-849, 851-854, 856-859, 861-864, 866-871, 873-874, 876-877, 879-884, 886-888, 890-896, 898-904, 906-907, 909-934, 936-937, 939-942, 944-947, 949-966, 968-972, 974-978, 980-984, 986-994, 996, 1050 in a snippet.
- **`distro/rest/src/apps/aboutsystem/AboutSystem.rdef`** (`haiku/src/apps/aboutsystem/AboutSystem.rdef` @ `cac14b1573`): move 51 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/aboutsystem/Jamfile`** (`haiku/src/apps/aboutsystem/Jamfile` @ `cac14b1573`): move 11, 14-15 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/bootmanager/BootManagerController.cpp`** (`haiku/src/apps/bootmanager/BootManagerController.cpp` @ `cac14b1573`): move 313-314, 316 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/charactermap/CharacterWindow.cpp`** (`haiku/src/apps/charactermap/CharacterWindow.cpp` @ `cac14b1573`): wrap 325, 342 in a snippet.
- **`distro/rest/src/apps/codycam/CodyCam.cpp`** (`haiku/src/apps/codycam/CodyCam.cpp` @ `cac14b1573`): wrap 9, 49, 51, 243-247, 305-307, 791 in a snippet.
- **`distro/rest/src/apps/codycam/VideoConsumer.cpp`** (`haiku/src/apps/codycam/VideoConsumer.cpp` @ `cac14b1573`): wrap 9, 42 in a snippet.
- **`distro/rest/src/apps/deskbar/icons.rdef`** (`haiku/src/apps/deskbar/icons.rdef` @ `cac14b1573`): move 13 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/drivesetup/CreateParametersPanel.cpp`** (`haiku/src/apps/drivesetup/CreateParametersPanel.cpp` @ `cac14b1573`): move 100-105, 107, 109 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/drivesetup/Support.cpp`** (`haiku/src/apps/drivesetup/Support.cpp` @ `cac14b1573`): move 133-135, 141, 168-170, 174-176, 180-181, 183-184, 186-187, 215-224 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/expander/ExpanderThread.cpp`** (`haiku/src/apps/expander/ExpanderThread.cpp` @ `cac14b1573`): wrap 121, 138 in a snippet.
- **`distro/rest/src/apps/firstbootprompt/BootPromptWindow.cpp`** (`haiku/src/apps/firstbootprompt/BootPromptWindow.cpp` @ `cac14b1573`): move 93, 148, 157, 192, 226 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/firstbootprompt/BootPromptWindow.h`** (`haiku/src/apps/firstbootprompt/BootPromptWindow.h` @ `cac14b1573`): move 23, 33 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/installer/InstallerApp.cpp`** (`haiku/src/apps/installer/InstallerApp.cpp` @ `cac14b1573`): move 90, 137 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/installer/Jamfile`** (`haiku/src/apps/installer/Jamfile` @ `cac14b1573`): wrap 3, 10, 18-19, 23-26, 34-36, 38, 44-47, 56-57, 60-61 in a snippet.
- **`distro/rest/src/apps/installer/WorkerThread.cpp`** (`haiku/src/apps/installer/WorkerThread.cpp` @ `cac14b1573`): wrap 31, 110 in a snippet; move 35, 875, 899, 940 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/mediaplayer/Controller.cpp`** (`haiku/src/apps/mediaplayer/Controller.cpp` @ `cac14b1573`): move 713, 1112 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/networkstatus/Jamfile`** (`haiku/src/apps/networkstatus/Jamfile` @ `cac14b1573`): wrap 17, 19-20 in a snippet.
- **`distro/rest/src/apps/networkstatus/NetworkStatusView.cpp`** (`haiku/src/apps/networkstatus/NetworkStatusView.cpp` @ `cac14b1573`): fix broken markers: L67 SPDX-SnippetBegin inside the block that starts on line 60; L75 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; wrap 73-74, 156, 176, 556-557 in a snippet; move 571-574, 576-579, 635, 647-650, 652, 654, 657, 667-670 out of the snippet, they are Haiku's.
- **`distro/rest/src/apps/terminal/TermViewStates.cpp`** (`haiku/src/apps/terminal/TermViewStates.cpp` @ `cac14b1573`): move 723, 871 out of the snippet, they are Haiku's.
- **`distro/rest/src/build/libbe/app/Message.cpp`** (`haiku/src/build/libbe/app/Message.cpp` @ `cac14b1573`): wrap 253-254, 619, 869, 871-873, 876-879, 892-894, 897-898, 934-945, 954, 956-959, 961-962, 965-971, 974-977, 981-982, 2022 in a snippet.
- **`distro/rest/src/kits/app/LinkReceiver.cpp`** (`haiku/src/kits/app/LinkReceiver.cpp` @ `cac14b1573`): move 312, 318 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/app/Looper.cpp`** (`haiku/src/kits/app/Looper.cpp` @ `cac14b1573`): move 1117, 1171-1172, 1179 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/app/MessageAdapter.cpp`** (`haiku/src/kits/app/MessageAdapter.cpp` @ `cac14b1573`): wrap 204, 207-208, 210, 222-224, 231-233, 241-242, 245, 247 in a snippet; move 439, 571-572, 707, 711, 717-719, 806, 810-814, 818, 822, 827, 831-844, 850-851, 857, 860-861, 867-868, 873, 876, 878-879, 883, 888, 891-892, 900-903, 912-913, 915-916, 921-922 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/interface/Font.cpp`** (`haiku/src/kits/interface/Font.cpp` @ `cac14b1573`): move 812, 876 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/network/libnetapi/Certificate.cpp`** (`haiku/src/kits/network/libnetapi/Certificate.cpp` @ `cac14b1573`): move 41, 58-59, 64 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/network/libnetapi/NetworkSettings.cpp`** (`haiku/src/kits/network/libnetapi/NetworkSettings.cpp` @ `cac14b1573`): wrap 712-714, 717, 723-724, 726, 739-740, 742, 747-748, 750 in a snippet; move 835 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/network/libnetapi/ProxySecureSocket.cpp`** (`haiku/src/kits/network/libnetapi/ProxySecureSocket.cpp` @ `cac14b1573`): move 102 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/network/libnetapi/SecureSocket.cpp`** (`haiku/src/kits/network/libnetapi/SecureSocket.cpp` @ `cac14b1573`): move 379, 383 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/network/libnetservices/NetworkCookie.cpp`** (`haiku/src/kits/network/libnetservices/NetworkCookie.cpp` @ `cac14b1573`): move 194-195 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/network/libnetservices/NetworkCookieJar.cpp`** (`haiku/src/kits/network/libnetservices/NetworkCookieJar.cpp` @ `cac14b1573`): move 378 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/network/libnetservices2/HttpParser.cpp`** (`haiku/src/kits/network/libnetservices2/HttpParser.cpp` @ `cac14b1573`): move 186, 189, 191-192, 194, 197, 690, 694-695, 757 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/network/libnetservices2/HttpParser.h`** (`haiku/src/kits/network/libnetservices2/HttpParser.h` @ `cac14b1573`): move 146 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/network/libnetservices2/HttpSession.cpp`** (`haiku/src/kits/network/libnetservices2/HttpSession.cpp` @ `cac14b1573`): move 1006-1008 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/package/ActivateRepositoryConfigJob.cpp`** (`haiku/src/kits/package/ActivateRepositoryConfigJob.cpp` @ `cac14b1573`): wrap 163, 184 in a snippet.
- **`distro/rest/src/kits/package/DaemonClient.cpp`** (`haiku/src/kits/package/DaemonClient.cpp` @ `cac14b1573`): wrap 169-174 in a snippet; move 248 out of the snippet, they are Haiku's.
- **`distro/rest/src/kits/package/Jamfile`** (`haiku/src/kits/package/Jamfile` @ `cac14b1573`): wrap 132, 146 in a snippet.
- **`distro/rest/src/kits/package/manager/PackageManager.cpp`** (`haiku/src/kits/package/manager/PackageManager.cpp` @ `cac14b1573`): wrap 727-728 in a snippet.
- **`distro/rest/src/preferences/network/Jamfile`** (`haiku/src/preferences/network/Jamfile` @ `cac14b1573`): wrap 28 in a snippet.
- **`distro/rest/src/preferences/printers/Jamfile`** (`haiku/src/preferences/printers/Jamfile` @ `cac14b1573`): wrap 17 in a snippet.
- **`distro/rest/src/preferences/printers/JobListView.cpp`** (`haiku/src/preferences/printers/JobListView.cpp` @ `cac14b1573`): move 99 out of the snippet, they are Haiku's.
- **`distro/rest/src/preferences/printers/PrinterListView.cpp`** (`haiku/src/preferences/printers/PrinterListView.cpp` @ `cac14b1573`): move 374-375, 378, 381, 384 out of the snippet, they are Haiku's.
- **`distro/rest/src/preferences/printers/TestPageView.h`** (`haiku/src/preferences/printers/TestPageView.h` @ `cac14b1573`): wrap 12 in a snippet.
- **`distro/rest/src/preferences/repositories/Jamfile`** (`haiku/src/preferences/repositories/Jamfile` @ `cac14b1573`): wrap 15 in a snippet.
- **`distro/rest/src/preferences/screen/Jamfile`** (`haiku/src/preferences/screen/Jamfile` @ `cac14b1573`): wrap 20 in a snippet.
- **`distro/rest/src/preferences/time/Jamfile`** (`haiku/src/preferences/time/Jamfile` @ `cac14b1573`): wrap 30 in a snippet.
- **`distro/rest/src/preferences/virtualmemory/Jamfile`** (`haiku/src/preferences/virtualmemory/Jamfile` @ `cac14b1573`): wrap 11 in a snippet.
- **`distro/rest/src/preferences/virtualmemory/Settings.cpp`** (`haiku/src/preferences/virtualmemory/Settings.cpp` @ `cac14b1573`): wrap 257-258, 260-263 in a snippet.
- **`distro/rest/src/servers/app/ServerApp.cpp`** (`haiku/src/servers/app/ServerApp.cpp` @ `cac14b1573`): fix broken markers: L150 SPDX-SnippetBegin inside the block that starts on line 146; L193 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; wrap 156-157, 168-192, 2714, 2788, 2855-2856, 2944-2945, 3050-3051, 3154-3155, 4031, 4039 in a snippet; move 312, 315-316, 329, 3327, 3329 out of the snippet, they are Haiku's.
- **`distro/rest/src/servers/app/stackandtile/StackAndTile.cpp`** (`haiku/src/servers/app/stackandtile/StackAndTile.cpp` @ `cac14b1573`): move 689 out of the snippet, they are Haiku's.
- **`distro/rest/src/servers/input/AddOnManager.cpp`** (`haiku/src/servers/input/AddOnManager.cpp` @ `cac14b1573`): wrap 23, 30, 37-39 in a snippet.
- **`distro/rest/src/servers/input/InputServer.cpp`** (`haiku/src/servers/input/InputServer.cpp` @ `cac14b1573`): fix broken markers: L82 SPDX-SnippetBegin inside the block that starts on line 76; L100 SPDX-SnippetEnd without a SPDX-SnippetBegin before it; wrap 21, 1362, 1370, 2004, 2012, 2016, 2061, 2063, 2076 in a snippet; move 41, 275, 489-491, 506-507, 509, 511-514, 556, 560-561, 676, 678-679, 681, 683-687, 689, 698, 702-705, 2009, 2367-2369, 2385-2386, 2391-2395, 2399-2401, 2403, 2406-2412, 2414-2415, 2435-2436, 2438 out of the snippet, they are Haiku's.
- **`distro/rest/src/servers/mail/DeskbarView.cpp`** (`haiku/src/servers/mail/DeskbarView.cpp` @ `cac14b1573`): move 561, 563-565 out of the snippet, they are Haiku's.
- **`distro/rest/src/servers/net/DHCPClient.cpp`** (`haiku/src/servers/net/DHCPClient.cpp` @ `cac14b1573`): fix broken markers: L158 snippet 158-167 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L210 snippet 210-220 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L226 snippet 226-248 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L269 snippet 269-287 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L292 snippet 292-298 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L322 snippet 322-328 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L333 snippet 333-339 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L344 snippet 344-350 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L363 snippet 363-369 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L377 snippet 377-383 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L422 snippet 422-432 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L439 snippet 439-445 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L463 snippet 463-468 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L485 snippet 485-490 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L501 snippet 501-523 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L587 snippet 587-602 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L615 snippet 615-621 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L748 snippet 748-754 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1000 snippet 1000-1019 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1055 snippet 1055-1060 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1083 snippet 1083-1099 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1113 snippet 1113-1119 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1131 snippet 1131-1166 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1174 snippet 1174-1189 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1234 snippet 1234-1239 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1258 snippet 1258-1270 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1277 snippet 1277-1282 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1288 snippet 1288-1296 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1311 snippet 1311-1323 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1329 snippet 1329-1334 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1340 snippet 1340-1351 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1357 snippet 1357-1363 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1369 snippet 1369-1375 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1382 snippet 1382-1394 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1399 snippet 1399-1408 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1414 snippet 1414-1425 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1435 snippet 1435-1473 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1529 snippet 1529-1534 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L1545 snippet 1545-1550 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); wrap 1409 in a snippet; move 163-165, 396, 429, 991, 1091-1092, 1094, 1148, 1182, 1186-1187, 1265, 1293, 1346-1347, 1389, 1420-1421, 1451, 1462 out of the snippet, they are Haiku's.
- **`distro/rest/src/servers/net/DHCPClient.h`** (`haiku/src/servers/net/DHCPClient.h` @ `cac14b1573`): fix broken markers: L22 snippet 22-27 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); L63 snippet 63-73 copyright names Haiku instead of R5 (2006-2018 Haiku, Inc.); move 68-70 out of the snippet, they are Haiku's.
- **`distro/rest/src/servers/net/NetServer.cpp`** (`haiku/src/servers/net/NetServer.cpp` @ `cac14b1573`): wrap 41, 1432, 1439 in a snippet; move 857-859, 923, 936, 1482 out of the snippet, they are Haiku's.
- **`distro/rest/src/servers/package/Jamfile`** (`haiku/src/servers/package/Jamfile` @ `cac14b1573`): wrap 27 in a snippet.
- **`distro/rest/src/servers/package/PackageDaemon.cpp`** (`haiku/src/servers/package/PackageDaemon.cpp` @ `cac14b1573`): wrap 19 in a snippet.
- **`distro/rest/src/servers/package/Volume.cpp`** (`haiku/src/servers/package/Volume.cpp` @ `cac14b1573`): move 374-378, 397-402 out of the snippet, they are Haiku's.
- **`distro/rest/src/servers/print/ConfigWindow.cpp`** (`haiku/src/servers/print/ConfigWindow.cpp` @ `cac14b1573`): wrap 24, 32, 44, 307-309, 311, 470, 473-475 in a snippet; move 275 out of the snippet, they are Haiku's.
- **`distro/rest/src/servers/print/PrintServerApp.R5.cpp`** (`haiku/src/servers/print/PrintServerApp.R5.cpp` @ `cac14b1573`): move 214, 235 out of the snippet, they are Haiku's.
- **`distro/rest/src/servers/print/PrintServerApp.Scripting.cpp`** (`haiku/src/servers/print/PrintServerApp.Scripting.cpp` @ `cac14b1573`): move 99, 101 out of the snippet, they are Haiku's.
- **`distro/rest/src/system/kernel/fs/fd.cpp`** (`haiku/src/system/kernel/fs/fd.cpp` @ `cac14b1573`): move 881, 884-885, 887 out of the snippet, they are Haiku's.
- **`distro/rest/src/system/kernel/messaging/KMessage.cpp`** (`haiku/src/system/kernel/messaging/KMessage.cpp` @ `cac14b1573`): move 645-646, 944 out of the snippet, they are Haiku's.
- **`distro/rest/src/system/runtime_loader/elf_tls.cpp`** (`haiku/src/system/runtime_loader/elf_tls.cpp` @ `cac14b1573`): wrap 11, 13, 25, 288-290 in a snippet.
- **`distro/rest/src/system/runtime_loader/elf_tls.h`** (`haiku/src/system/runtime_loader/elf_tls.h` @ `cac14b1573`): wrap 23-26, 127, 131-134, 146-147 in a snippet.
- **`distro/settings/AntialiasingSettingsView.cpp`** (`haiku/src/preferences/appearance/AntialiasingSettingsView.cpp` @ `cac14b1573`): wrap 26, 174, 187, 200 in a snippet.
- **`distro/settings/ColorsView.cpp`** (`haiku/src/preferences/appearance/ColorsView.cpp` @ `cac14b1573`): wrap 31, 128, 133, 145, 202, 217 in a snippet.
- **`distro/settings/FontView.cpp`** (`haiku/src/preferences/appearance/FontView.cpp` @ `cac14b1573`): wrap 28, 137 in a snippet.
- **`distro/settings/LookAndFeelSettingsView.cpp`** (`haiku/src/preferences/appearance/LookAndFeelSettingsView.cpp` @ `cac14b1573`): wrap 53, 362, 449, 484-485, 538, 553, 582 in a snippet; move 380-384, 404-405, 409-411, 421, 423, 500, 502 out of the snippet, they are Haiku's.
- **`distro/smb/headers/private/mount/MountServer.h`** (`haiku/headers/private/mount/MountServer.h` @ `cac14b1573`): wrap 53-58 in a snippet.
- **`distro/smb/src/add-ons/kernel/file_systems/userlandfs/kernel_add_on/FileSystem.cpp`** (`haiku/src/add-ons/kernel/file_systems/userlandfs/kernel_add_on/FileSystem.cpp` @ `cac14b1573`): wrap 316-319, 321 in a snippet.
- **`distro/smb/src/add-ons/kernel/file_systems/userlandfs/server/UserlandFSServer.cpp`** (`haiku/src/add-ons/kernel/file_systems/userlandfs/server/UserlandFSServer.cpp` @ `cac14b1573`): wrap 21, 75-80, 96, 127-128 in a snippet.
- **`distro/smb/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEFileSystem.cpp`** (`haiku/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEFileSystem.cpp` @ `cac14b1573`): wrap 345, 352 in a snippet.
- **`distro/smb/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEVolume.cpp`** (`haiku/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEVolume.cpp` @ `cac14b1573`): wrap 45-51, 338, 350, 358, 365, 367-372, 431, 443, 463, 476-478, 491, 495, 497, 499-500, 504-510, 1133-1134, 1922, 1925, 1936-1938, 1941-1942, 1947-1948, 1975, 1990, 1999, 2021, 2054, 2497, 2514, 2598-2600, 2617, 2621-2622, 2624, 3008-3009, 3012-3014, 3016, 3152-3153, 3194-3195, 3377, 3383-3387, 3724-3726 in a snippet.
- **`distro/smb/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEVolume.h`** (`haiku/src/add-ons/kernel/file_systems/userlandfs/server/fuse/FUSEVolume.h` @ `cac14b1573`): wrap 203 in a snippet.
- **`distro/smb/src/servers/mount/AutoMounter.cpp`** (`haiku/src/servers/mount/AutoMounter.cpp` @ `cac14b1573`): wrap 54, 65, 627, 641-645, 662, 664, 710-714, 728-729, 732-735, 1210-1211 in a snippet.
- **`distro/smb/src/servers/mount/AutoMounter.h`** (`haiku/src/servers/mount/AutoMounter.h` @ `cac14b1573`): wrap 23, 101 in a snippet.
- **`distro/smb/src/servers/mount/Jamfile`** (`haiku/src/servers/mount/Jamfile` @ `cac14b1573`): wrap 8, 10, 12, 20, 29 in a snippet.
- **`distro/translators/rtf/Jamfile`** (`haiku/src/add-ons/translators/rtf/Jamfile` @ `cac14b1573`): wrap 37-38, 42 in a snippet.
- **`distro/translators/rtf/RTF.cpp`** (`haiku/src/add-ons/translators/rtf/RTF.cpp` @ `cac14b1573`): wrap 892, 899 in a snippet; move 726-728, 730, 732-733, 736, 742, 744-745 out of the snippet, they are Haiku's.
- **`distro/translators/rtf/RTFTranslator.cpp`** (`haiku/src/add-ons/translators/rtf/RTFTranslator.cpp` @ `cac14b1573`): wrap 90, 130, 216 in a snippet; move 155-159, 270-273, 278-280, 283, 285, 289-294, 325, 329-332, 335, 337-339, 342, 356-357, 361-362, 379 out of the snippet, they are Haiku's.
- **`distro/translators/stxt/Jamfile`** (`haiku/src/add-ons/translators/stxt/Jamfile` @ `cac14b1573`): wrap 38-39 in a snippet.
- **`distro/translators/stxt/STXTTranslator.cpp`** (`haiku/src/add-ons/translators/stxt/STXTTranslator.cpp` @ `cac14b1573`): wrap 80, 113 in a snippet; move 879, 891 out of the snippet, they are Haiku's.
- **`distro/user-paths/apps/midiplayer/MidiPlayerWindow.cpp`** (`haiku/src/apps/midiplayer/MidiPlayerWindow.cpp` @ `cac14b1573`): wrap 40, 47-59, 344-347, 364-367 in a snippet.
- **`distro/user-paths/apps/poorman/PoorManApplication.cpp`** (`haiku/src/apps/poorman/PoorManApplication.cpp` @ `cac14b1573`): wrap 31, 61 in a snippet.
- **`distro/user-paths/apps/poorman/PoorManPreferencesWindow.cpp`** (`haiku/src/apps/poorman/PoorManPreferencesWindow.cpp` @ `cac14b1573`): wrap 12, 14, 73-80 in a snippet.
- **`distro/user-paths/apps/poorman/PoorManWindow.cpp`** (`haiku/src/apps/poorman/PoorManWindow.cpp` @ `cac14b1573`): wrap 57, 566, 578, 608 in a snippet.
- **`distro/user-paths/apps/poorman/constants.cpp`** (`haiku/src/apps/poorman/constants.cpp` @ `cac14b1573`): wrap 4, 7, 9, 28, 71-84 in a snippet.
- **`distro/user-paths/apps/poorman/constants.h`** (`haiku/src/apps/poorman/constants.h` @ `cac14b1573`): wrap 71 in a snippet.
- **`distro/user-paths/data/mime_db/application/x-vnd.haiku-virtual-directory`** (`haiku/src/data/mime_db/application/x-vnd.haiku-virtual-directory` @ `cac14b1573`): wrap 13-16 in a snippet.
- **`distro/user-paths/preferences/joysticks/JoyWin.cpp`** (`haiku/src/preferences/joysticks/JoyWin.cpp` @ `cac14b1573`): wrap 48-59, 194, 235, 240, 393 in a snippet.
- **`distro/user-paths/storage/mime/DatabaseLocation.h`** (`haiku/headers/private/storage/mime/DatabaseLocation.h` @ `cac14b1573`): wrap 27-28 in a snippet.
- **`distro/user-paths/storage/mime/database_support.cpp`** (`haiku/src/kits/storage/mime/database_support.cpp` @ `cac14b1573`): wrap 22, 26-28, 111, 113, 116-118, 121-123, 125-142, 144-156, 158-160, 163-165, 168, 188-208, 210-214, 217-223, 225-235, 252-260 in a snippet.

### C. `original not found` (66 files)

- **`distro/apps/devicemanager/DeviceModel.cpp`**: no matching original in `haiku/` or `upstream/master` (header: `* Copyright 2008-2026 Haiku Inc. All rights reserved.`).
- **`distro/kernel/src/tests/add-ons/kernel/file_systems/fat/fat_label.cpp`**: no matching original in `haiku/` or `upstream/master` (header: `* Copyright 1999-2001, Be Incorporated.   All Rights Reserved.`).
- **`distro/mime_db/application/vnd.oasis.opendocument.text`**: no matching original in `haiku/` or `upstream/master`.
- **`distro/mime_db/application/vnd.openxmlformats-officedocument.wordprocessingml.document`**: no matching original in `haiku/` or `upstream/master`.
- **`distro/mime_db/text/plain`**: no matching original in `haiku/` or `upstream/master`.
- **`distro/mime_db/text/rtf`**: no matching original in `haiku/` or `upstream/master`.
- **`distro/power/lib/PowerBattery.cpp`**: no matching original in `haiku/` or `upstream/master` (header: `* Copyright 2009-2015, Haiku, Inc. All Rights Reserved.`).
- **`distro/power/lib/PowerBattery.h`**: no matching original in `haiku/` or `upstream/master` (header: `* Copyright 2009-2015, Haiku, Inc. All Rights Reserved.`).
- **`distro/print/pdfwriter/AboutText.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001-2006 Haiku.`).
- **`distro/print/pdfwriter/AdvancedSettingsWindow.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/AdvancedSettingsWindow.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Bezier.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Bezier.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Cache.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2003 OpenBeOS.`).
- **`distro/print/pdfwriter/Cache.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2003 OpenBeOS.`).
- **`distro/print/pdfwriter/DocInfoWindow.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/DocInfoWindow.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/DrawShape.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/DrawShape.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Driver.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001 OpenBeOS.`).
- **`distro/print/pdfwriter/Driver.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Fonts.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001, 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Fonts.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001 OpenBeOS.`).
- **`distro/print/pdfwriter/FontsWindow.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/FontsWindow.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Image.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2003 OpenBeOS.`).
- **`distro/print/pdfwriter/Image.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2003 OpenBeOS.`).
- **`distro/print/pdfwriter/ImageCache.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2003 OpenBeOS.`).
- **`distro/print/pdfwriter/ImageCache.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2003 OpenBeOS.`).
- **`distro/print/pdfwriter/JobSetupWindow.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001-2003 OpenBeOS.`).
- **`distro/print/pdfwriter/JobSetupWindow.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001 OpenBeOS.`).
- **`distro/print/pdfwriter/LinePathBuilder.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/LinePathBuilder.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Link.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Link.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Mask.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2003 OpenBeOS.`).
- **`distro/print/pdfwriter/Mask.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2003 OpenBeOS.`).
- **`distro/print/pdfwriter/MessagePrinter.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001 OpenBeOS.`).
- **`distro/print/pdfwriter/MessagePrinter.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001 OpenBeOS.`).
- **`distro/print/pdfwriter/PDFLinePathBuilder.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/PDFLinePathBuilder.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/PDFSystem.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001-2003 OpenBeOS.`).
- **`distro/print/pdfwriter/PDFText.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `* Copyright 2001-2009, Haiku, Inc. All Rights Reserved.`).
- **`distro/print/pdfwriter/PDFWriter.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `* Copyright 2001-2009, Haiku, Inc. All Rights Reserved.`).
- **`distro/print/pdfwriter/PDFWriter.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `* Copyright 2001-2009, Haiku, Inc. All Rights Reserved.`).
- **`distro/print/pdfwriter/PageSetupWindow.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001 OpenBeOS.`).
- **`distro/print/pdfwriter/PrinterDriver.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001-2003 OpenBeOS.`).
- **`distro/print/pdfwriter/PrinterDriver.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001-2003 OpenBeOS.`).
- **`distro/print/pdfwriter/PrinterPrefs.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/PrinterPrefs.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/PrinterSettings.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001-2003 OpenBeOS.`).
- **`distro/print/pdfwriter/PrinterSettings.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001-2003 OpenBeOS.`).
- **`distro/print/pdfwriter/Report.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Report.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Scanner.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/Scanner.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/StatusWindow.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001 OpenBeOS.`).
- **`distro/print/pdfwriter/StatusWindow.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2001 OpenBeOS.`).
- **`distro/print/pdfwriter/SubPath.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/SubPath.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/XReferences.cpp`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/print/pdfwriter/XReferences.h`**: HaikuArchives / OpenBeOS PDF Writer add-on (not in haiku/ tree) (header: `Copyright (c) 2002 OpenBeOS.`).
- **`distro/rest/src/apps/firstbootprompt/LanguageKeymap.cpp`**: no matching original in `haiku/` or `upstream/master` (header: `* Copyright 2010, Stephan Aßmus <superstippi@gmx.de>`).
- **`distro/rest/src/apps/firstbootprompt/LanguageKeymap.h`**: no matching original in `haiku/` or `upstream/master` (header: `* Copyright 2010, Stephan Aßmus <superstippi@gmx.de>`).
- **`distro/rest/src/apps/recovery/RecoveryHomeIcon.rdef`**: no matching original in `haiku/` or `upstream/master` (header: `Copyright (c) 1991-2000, Be Incorporated. All rights reserved.`).
- **`distro/welcome/welcome_en.html`**: no matching original in `haiku/` or `upstream/master` (header: `* Copyright 2008-2022, Haiku. All rights reserved.`).

## Files not reached

None (0 files). Every Haiku copy in `distro/` on `origin/main` was inventory-checked, matched, and diffed.

## Commands used (reproducible)

All checks ran directly against git objects on `origin/main` (no WSL git, no modifications to the shared tree):

```powershell
# 1. Fetch latest origin/main and inspect Haiku tree commits
git fetch origin main
git rev-parse origin/main
git log -n 5 --oneline origin/main -- haiku/

# 2. List all tracked blobs in distro/ and haiku/ on origin/main
git ls-tree -r --name-only origin/main distro/
git ls-tree -r --name-only origin/main haiku/
git ls-tree -r --name-only origin/main scripts/

# 3. Verify any individual file pair with git diff (same flags as scripts/check-pr-policy.py)
git diff -U0 --no-color --no-renames --ignore-cr-at-eol origin/main:<haiku_path> origin/main:<distro_path>

# 4. Verify a fix PR branch with the repository's policy checker
py scripts/check-pr-policy.py origin/main HEAD
```

The audit pipeline reused `snippet_cover()`, `code_line_flags()`, `trivial()`, `ranges()`, `COPYRIGHT_RE`, and `R5_RE` directly from `scripts/check-pr-policy.py`, combined with:
1. Merging all three discovery sets (header/snippet scan, `haiku/` path/name/Jamfile `SubDir HAIKU_TOP` matching, and `scripts/apply-*.py` copy-target extraction);
2. Comparing each matched copy against `haiku/` at `cac14b157339` (and falling back to `e07b3da53f` or `upstream/master` `c8998989a8b1` when strictly closer);
3. Checking every diff hunk for unmarked R5 code lines, every snippet block for unchanged Haiku code lines and valid `SPDX-SnippetCopyrightText`/`SPDX-License-Identifier` tags, and every file header against its upstream original.
