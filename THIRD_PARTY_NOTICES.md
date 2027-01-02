# Third-party notices

Readable list for users and release builds. The rules are `docs/LICENSING.md`. This is not a complete bill of materials for the Haiku tree or for every package inside an R5 image. Components that have not been inspected are unresolved, not MIT.

The apps by other makers and the small games that people install from Appsolutely are not on the image. Their notices are in `THIRD_PARTY_NOTICES.md` of https://github.com/r5-operating-system/r5-apps.

## Haiku

R5 is an independent system based on Haiku. Haiku’s own copyright notices and licenses stay on Haiku’s files. Much of Haiku is MIT; the tree is not all MIT. This repository does not relicense it.

The seven boot-progress icons are unmodified Haiku drawings, MIT, copyright Haiku, Inc. and its contributors: Kernel, Harddisk_Development, Devices, Harddisk, Virtual_Memory, Config_Folder, and Window. The SVGs and the list are in `distro/artwork/boot_splash/icons-src/`. `SOURCES.md` names each file. The 308×80 strip is built from renders of those SVGs.

The Back, Forward, Up, and Home pictures in `libr5icons.so` are unmodified HVIF from Haiku’s `src/kits/tracker/TrackerIcons.rdef` (`R_ResBackNav`, `R_ResForwNav`, `R_ResUpNav`, `R_HomeDirIcon`), and since 9 Dec 2026 the mail folder, queries folder and Trash (`R_MailDirIcon`, `R_QueryDirIcon`, `R_TrashIcon`). The bytes live in `distro/icons/standard_icons.inc`. The Open Tracker notice is `distro/icons/TRACKER_ICON_NOTICE.txt`. The open and closed locks are unmodified HVIF of Haiku’s `Action_Login` and `Action_Logout` artwork. The bytes live in `distro/icons/lock_icons.inc`. The MIT notice is `distro/icons/HAIKU_ICON_NOTICE.txt`. Since 10 Dec 2026 the icons of the standard folders (`distro/icons/user_folder_icons.inc`) are Tracker's folder from `R_HomeDirIcon` with an unmodified Haiku icon as a badge (Haiku's PDF document icon without its flag, and the `File_Image_3` and `File_Audio` artwork in `distro/icons/haiku-file-icons/`); both notices apply. The Shared folder (23 Dec 2026) is that folder with two people drawn by R5, and Videos has a clapperboard drawn by R5. The C++ around them is MIT (`docs/LICENSING.md`), so any application can link the library. The picture bytes keep their own notices. Settings does not read Tracker’s private resources at run time. `r5_button_set_lock()` is the public call that puts one of those locks on a button.

Sendan (`distro/apps/sendan`) carries two pieces of Haiku Mail, both under the Open Tracker License, copyright Be Incorporated: the toolbar pictures of `src/apps/mail/pictures.rdef`, unmodified, in `MailIcons.rdef` (notice `distro/apps/sendan/MAIL_ICON_NOTICE.txt`), and the HTML-to-text filter of `src/apps/mail/Content.cpp` in `HtmlToText.cpp`, with its license header kept and R5's changes as MIT snippets. The rest of Sendan is MIT.

Cortex (`haiku/src/apps/cortex`), Haiku's media routing program, is BSD-3-Clause: copyright 1999-2000 Eric Moon, and in a few support files also 1998-1999 Be Incorporated, under the same three clauses. Since 18 Dec 2026 its routing view, node manager and add-ons palette are linked into Media and shown as Media's Routing page (`distro/media/src/preferences/media/RoutingView.cpp`); the program Cortex only opens that page. The R5 changes inside Cortex's files (`distro/rest/src/apps/cortex`) are MIT snippets; Media's own files around it are MIT. The licence text is `LICENSES/BSD-3-Clause.txt`, and About R5 credits Cortex with its copyright and licence, as the second clause asks for a binary.

## Identified in this repository

### SDL3 and sdl2-compat

Location: build recipes and patches in `distro/sdl3/` (`build-sdl3.sh`, `patches/`, `src/video/haiku/SDL_bvulkan.{h,cc}`, `src/video/haiku/SDL_bscreensaver.{h,cc}`) and `distro/sdl2/` (`build-sdl2.sh`, `patches/haiku-support.patch`). Upstream tarballs are not stored in git; the built packages (`libsdl3-3.4.22-1-x86_64.hpkg`, `libsdl3_devel-3.4.22-1-x86_64.hpkg`, `libsdl2-2.32.74-1-x86_64.hpkg`, `libsdl2_devel-2.32.74-1-x86_64.hpkg`) are pinned by sha256 in `distro/packages/packages.sha256` and installed in `/boot/system/lib/` and `/boot/system/develop/`.

- **SDL3 3.4.22** (`https://github.com/libsdl-org/SDL`, tag `release-3.4.22`): Zlib license (`Zlib`). Copyright (C) 1997-2026 Sam Lantinga `<slouken@libsdl.org>`. Built from the pinned upstream tarball with HaikuPorts' `SDL_bmodes.cc` bogus-free fix (`haiku-bmodes-free.patch`) and R5's Vulkan WSI changes (`r5-view-surface-vulkan.patch` enabling `SDL_VULKAN` on Haiku and wiring `VK_RFIVE_view_surface`, plus R5's new MIT files `SDL_bvulkan.h` and `SDL_bvulkan.cc`, Copyright 2026 R5OS Contributors). Changes inside SDL3's own files keep the Zlib license.
- **sdl2-compat 2.32.74** (`https://github.com/libsdl-org/sdl2-compat`, tag `release-2.32.74`): Zlib license (`Zlib`). Copyright (C) 1997-2026 Sam Lantinga `<slouken@libsdl.org>`. Built from the pinned upstream tarball with `distro/sdl2/patches/haiku-support.patch` (enabling `SDL_config_unix.h`, `SDL_PLATFORM_HAIKU` dynamic loading of `libSDL3.so.0`, Haiku `OS_GetExeName` via `get_next_image_info`, `SDL_SYSWM_HAIKU` in `SDL_GetWindowWMInfo`, and skipping `dlclose(libSDL3.so.0)` in the library destructor to avoid libglvnd `__glDispatchFini` teardown assertions). Shipped as `libsdl2` so SDL2 programs run on top of R5's Vulkan-enabled SDL3 transparently.

### libarchive (Archive Kit)

Location: the build recipe `distro/libarchive/build-libarchive.sh` (MIT, R5 Operating System Contributors). Upstream tarballs are not stored in git; the recipe fetches them by sha256. The packages `libarchive-3.8.11-1`, `libarchive_tools-3.8.11-1` and `libarchive_devel-3.8.11-1` are GitHub Release assets of this repository, pinned in `distro/packages/packages.sha256`. `libarchive` (`/boot/system/lib/libarchive.so.13`) is in the regular and the minimum image; `libarchive_tools` (`bsdtar`, `bsdcpio`, `bsdcat`, `bsdunzip`) and `libarchive_devel` (`archive.h`, `archive_entry.h`) only in the regular image. The Archive Kit's format add-ons link it (#4972): `TarArchive`, `SevenZipArchive`, `RarArchive` and `CabArchive` (R5's own code, MIT) in the package `archive_formats`, in the regular and the minimum image (#4973 to #4976). Not modified. Report: `docs/LICENSING.md`, "libarchive".

| Piece | Project | License |
|---|---|---|
| `libarchive.so.13` and the four programs | [libarchive](https://www.libarchive.org) 3.8.11. The distribution as a whole is copyright Tim Kientzle; each file names its authors (among them Tim Kientzle, Michihiro NAKAJIMA, Andres Mejia, Grzegorz Antoniak, Joerg Sonnenberger, Martin Matuska, Mike Kazantsev, Tobias Stoeckmann, The NetBSD Foundation). Text: `LICENSES/libarchive-COPYING.txt` | BSD-2-Clause |
| `compress` filters, parts of `archive_entry.c`, `archive_umask.c`, and `lafe_setmode`, `lafe_fnmatch`, `la_queue.h` of the programs | The Regents of the University of California | BSD-3-Clause (the Regents dropped clause 3 for the `compress` code) |
| `archive_parse_date.c`, the PPMd code (`archive_ppmd7.c`, `archive_ppmd8.c`) and the LZMA and BCJ filters in the 7z reader | Tim Kientzle; Igor Pavlov and Dmitry Shkarin | Public domain |
| BLAKE2s (RAR5 checksums, `archive_blake2*`) | Copyright 2012 Samuel Neves | CC0-1.0, chosen of CC0-1.0, OpenSSL and Apache-2.0 |
| xxHash in libarchive (`xxhash.c`) | Copyright (C) 2012-2014 Yann Collet | BSD-2-Clause |
| lz4 1.11.1, only `lib/lz4.c` and `lib/lz4hc.c`, built into `libarchive.so` with hidden symbols | Copyright (c) 2011-2020, Yann Collet. The lz4 program and tests (GPL-2.0-or-later) are not built. Text: `LICENSES/lz4-BSD-2-Clause.txt` | BSD-2-Clause |
| zlib 1.3.2 (`libz.so.1`), HaikuPorts package, linked | (C) 1995-2026 Jean-loup Gailly and Mark Adler. Text: `LICENSES/Zlib.txt` | Zlib |
| bzip2 1.0.8 (`libbz2.so.1.0`), HaikuPorts package, linked | copyright (C) 1996-2019 Julian R Seward. Text: `LICENSES/bzip2-1.0.6.txt` | bzip2-1.0.6 |
| liblzma from XZ Utils 5.8.3 (`liblzma.so.5`), HaikuPorts package, linked. Not 5.6.0 or 5.6.1 | The XZ Utils licence file names no copyright holder for 0BSD. Text: `LICENSES/xz-0BSD.txt`. The `xz_utils` package also carries `xzgrep`, `xzdiff`, `xzless` and `xzmore` (GPL-2.0-or-later), separate scripts that libarchive does not use | 0BSD |
| Zstandard 1.5.7 (`libzstd.so.1`), HaikuPorts package, linked | Copyright (c) Meta Platforms, Inc. and affiliates. Text: `LICENSES/zstd-BSD-3-Clause.txt` | BSD-3-Clause, chosen of BSD-3-Clause OR GPL-2.0-only |

The `libarchive` package carries libarchive's `COPYING` and lz4's `lib/LICENSE` in `/boot/system/data/licenses` (`libarchive`, `lz4`), and in `/boot/system/documentation/packages/libarchive/` a `NOTICES.txt` with every copyright and licence comment of the compiled source files, unmodified, and a `SOURCE.txt` with the source URLs and hashes. The HaikuPorts packages carry their own licence files. No crypto library, iconv, libxml2, expat, libb2 or lzo2 is linked. The rar readers are libarchive's own code; no unRAR code is in libarchive or anywhere in R5. All parts are permissive; no source offer is required.

### FFmpeg (Media Kit)

Location: the build recipe `distro/ffmpeg` (`build-ffmpeg.sh`, `pins.sh`, `notices.py`, MIT, R5 Operating System Contributors) with one patch, `distro/ffmpeg/patches/r5-symbol-versions.patch`, that gives the symbol versions names of their own. The release archive is not stored in git; the recipe fetches it by sha256. The six libraries `libavcodec_r5.so.62`, `libavfilter_r5.so.11`, `libavformat_r5.so.62`, `libavutil_r5.so.60`, `libswresample_r5.so.6` and `libswscale_r5.so.9` are in the package `haiku_datatranslators`, in `/boot/system/lib`, on the regular image. The minimum image has no media plugins and no FFmpeg. The full report is `docs/FFMPEG-LICENSE-REPORT.md`.

| Piece | Project | License |
|---|---|---|
| The six libraries | [FFmpeg](https://ffmpeg.org) 8.1.4. Copyright 2000-2026 Fabrice Bellard and the FFmpeg developers. Built without `--enable-gpl`, `--enable-version3` and `--enable-nonfree`; the recipe stops when a file under the GPL is compiled in. Text: `LICENSES/LGPL-2.1.txt` | LGPL-2.1-or-later |
| `jfdctfst.c`, `jfdctint_template.c`, `jrevdct.c` | Thomas G. Lane, 1991-1996. This software is based in part on the work of the Independent JPEG Group | IJG |
| Parts of the sources with a notice of their own, such as `x86inc.asm` (x264 project), `ilbcdec.c` (the WebRTC project), `speexdec.c` and `af_arnndn.c` (Xiph.Org Foundation and others), `oggdec.c` (Michael Ahlberg, Måns Rullgård), `avsscanf.c` (Rich Felker) and `adler32.c` (Mark Adler) | The holders that each file names | MIT, ISC, BSD-2-Clause, BSD-3-Clause, Zlib |

The libraries are linked with bzip2, dav1d, game_music_emu, libiconv, liblzma, libopenmpt, libtheora, libxml2, OpenSSL and zlib. Those are separate files from HaikuPorts packages, which carry their own licences.

`haiku_datatranslators` has in `/boot/system/documentation/packages/r5_ffmpeg/` the LGPL text (`COPYING.LGPLv2.1`), FFmpeg's `LICENSE.md` and `CREDITS`, a `NOTICES.txt` with every notice of the compiled source files that have a licence of their own, unmodified, and a `SOURCE.txt` with the source, its hash and the `configure` line. The source itself (archive, patch and recipe) is `r5_ffmpeg-8.1.4-1-source.tar.xz` on the release page of the build input `r5_ffmpeg`.

### vkQuake2

Location: the fork [r5-operating-system/vkQuake2](https://github.com/r5-operating-system/vkQuake2) (branch `r5`, forked from `https://github.com/kondrak/vkQuake2`, containing the engine fixes, the MIT R5 platform layer in `r5/`, and `r5/Makefile`), pinned by commit hash in `distro/vkquake2/vkquake2.ref`. This repository holds only the R5 packaging recipe (`distro/vkquake2/build-vkquake2.sh`), the R5-only First-Start window (`distro/vkquake2/r5_first_start.cpp`, `r5_first_start.h`), and the application resource/icon (`distro/vkquake2/vkQuake2.rdef`). The full engine source is not stored in the R5 repository; the license text is `LICENSES/GPL-2.0-or-later.txt` and `vkquake2-1.5.10-1-x86_64.hpkg` is installed in `/boot/system/apps/vkQuake2/` with its Deskbar entry in `Applications`.

vkQuake2 1.5.10 (fork commit `54f6e4916e717b31c9a4bc8b9ddef7eff9acabec` based on upstream `6763f207229f97cffabb6fc2da72017a794b139b`), based on id Software Quake II v3.21 with KolorSoft 1.1 software renderer (`ref_soft`): GNU General Public License v2.0 or later (`GPL-2.0-or-later`). Copyright (C) 1997-2001 Id Software, Inc.; Copyright (C) 2018-2026 Krzysztof Kondrak and contributors. Bundled Vulkan Memory Allocator (`ref_vk/vk_mem_alloc.h`): MIT, Copyright (c) 2017-2026 Advanced Micro Devices, Inc. New R5 files in the fork (`r5/`) and in this repository (`distro/vkquake2/`) are MIT, Copyright 2026 R5OS Contributors; the combined binary is distributed under `GPL-2.0-or-later`. Source offer: the complete corresponding source at the pinned commit in `https://github.com/r5-operating-system/vkQuake2` together with R5's First-Start window and reproducible cross-build script (`distro/vkquake2/build-vkquake2.sh`). No proprietary Quake II game data (`pak0.pak`) is shipped in either repository or the OS image; on first start the user may download the official unmodified Quake II demo (verified by SHA-256) or select their own `baseq2` folder.

Application icon (`distro/vkquake2/vkQuake2.rdef`, `vector_icon` resource): copied unchanged from HaikuPorts (`https://github.com/haikuports/haikuports`, `games-fps/yamagi-quake2/additional-files/yamagi_quake2.rdef.in`, commit `eae0ce36232fda2ed8c8656bec6930a21006e89e`). Author: Sergei Reznikov (2018). License: MIT (HaikuPorts repository license). Note: the icon depicts the Quake II logo silhouette, which is a trademark of id Software / ZeniMax Media.

### Godot Engine (editor and export templates)

Location: the fork [r5-operating-system/godot-r5](https://github.com/r5-operating-system/godot-r5) (forked from `https://github.com/godotengine/godot`, with the MIT R5 platform in `platform/r5/`), pinned by commit hash in `distro/godot/godot-r5.ref`. This repository holds the build script (`scripts/build-godot.sh`), the packing script (`distro/godot/pack-godot.sh`), the editor's resources (`distro/godot/Godot.rdef`), the type of `project.godot` (`distro/godot/x-godot-project.rdef`) and the icon script (`scripts/generate-godot-icon.py`). Godot is not in the image: the packages `godot` (the editor) and `godot_templates` (the R5 export templates, debug and release) are GitHub Release assets of this repository, pinned by sha256 with the role `app` in `distro/packages/packages.sha256`.

Godot Engine 4.8: MIT. Copyright (c) 2014-present Godot Engine contributors; Copyright (c) 2007-2014 Juan Linietsky, Ariel Manzur. The third-party code in Godot is listed file by file in Godot's `COPYRIGHT.txt`: Expat (MIT), Apache-2.0, BSD-2-Clause, BSD-3-Clause, Zlib, OFL-1.1 (fonts), CC0-1.0, CC-BY-4.0, BSL-1.0, FTL, HarfBuzz, IJG, Unicode, Unlicense, MIT-0, X11, WOL and glslang's licence, and MPL-2.0 for the unmodified CA certificate bundle (`thirdparty/certs/ca-bundle.crt`). None is GPL. Both packages carry Godot's `LICENSE.txt` and `COPYRIGHT.txt` in `documentation/packages/<package>/`. Source offer: the fork at the pinned commit.

Program icon (`distro/godot/Godot.rdef`, `vector_icon` resource), and on Haiku's empty sheet the icon of a project file (`distro/godot/x-godot-project.rdef`): Godot's logo, `misc/logo/icon.svg` of the fork, turned into Haiku's vector format by `scripts/generate-godot-icon.py`. Changed for R5: the logo stands in perspective as a board, with sides, a gradient in the blue, a black line and a shadow. Copyright 2017 Andrea Calabró, CC-BY-4.0 (Godot's `COPYRIGHT.txt`, "Files: misc/logo/*"; text in `LICENSES/CC-BY-4.0.txt`).

### Servo (libr5servo.so)

Location: the repository [servo-haiku](https://github.com/r5-operating-system/servo-haiku) (MIT wrapper, `Cargo.toml`, `Cargo.lock`, the patches and the build scripts), at the commit in `distro/servo/servo-haiku.ref`; `distro/servo/BUILD.md` here says how R5 builds it. The full upstream source is not stored in git; the packaged shared library (the `r5servo` package named in `distro/servo/r5servo.sha256`) is fetched by sha256 from a GitHub Release asset of servo-haiku. The package carries `documentation/packages/r5servo/THIRD_PARTY_NOTICES.txt` with the SPDX expression and every licence, copyright and NOTICE file of each crate and bundled C/C++ library, written by servo-haiku's `collect-servo-notices.py`, and `SOURCE_OFFER.txt`. License texts in this repository (servo-haiku has the same in its `LICENSES/`): `LICENSES/MPL-2.0.txt`, `LICENSES/FTL.txt`, `LICENSES/MIT.txt`, `LICENSES/Apache-2.0.txt`, `LICENSES/Apache-2.0-with-LLVM-exception.txt`, `LICENSES/ISC.txt`, `LICENSES/Unicode-3.0.txt`, `LICENSES/BSL-1.0.txt`, `LICENSES/CC0-1.0.txt`, `LICENSES/CDLA-Permissive-2.0.txt`, `LICENSES/Unlicense.txt`, `LICENSES/BSD-3-Clause.txt` and `LICENSES/Zlib.txt` (the generic texts, as Haiku ships them in `data/system/data/licenses`), and, as shipped by those crates, `LICENSES/adler2-0BSD.txt`, `LICENSES/bytemuck-Zlib.txt`, `LICENSES/arrayref-BSD-2-Clause.txt`, `LICENSES/alloc-no-stdlib-BSD-3-Clause.txt` and `LICENSES/aws-lc-OpenSSL-ISC.txt`.

Servo 0.9.0, SpiderMonkey 153 (`mozjs_sys` 153.8.0-0), WebRender 0.70.1, Stylo 0.25.0, and related Mozilla/Servo crates (83 crates): Mozilla Public License 2.0 (MPL-2.0). Copyright Servo Project Developers, Mozilla Foundation, and contributors. Source offer: pinned crate versions (`engine/Cargo.lock`) and all R5 modifications (`patches/`) are published in servo-haiku; its `scripts/build-r5servo.sh` reproduces the patched trees from crates.io.

The other Rust crates are under permissive licences (MIT, Apache-2.0, BSD-3-Clause, BSD-2-Clause, ISC, Zlib, Unlicense, CC0-1.0, 0BSD, BSL-1.0, Unicode-3.0, CDLA-Permissive-2.0, Apache-2.0 WITH LLVM-exception). Where a crate offers a choice, R5 takes the permissive one: one crate is `MIT OR Apache-2.0 OR LGPL-2.1-or-later`, used under MIT. No crate is used under GPL, LGPL or AGPL.

Bundled C libraries inside `libr5servo.so`:
- **FreeType** (`freetype-sys` 0.23.0, `bundled` feature): distributed under the FreeType License (FTL, `LICENSES/FTL.txt`). Portions of this software are copyright © 2025 The FreeType Project (www.freetype.org). All rights reserved.
- **zlib** (`libz-sys` 1.1.33): Zlib license. Copyright Jean-loup Gailly and Mark Adler.
- **zstd** (`zstd-sys`): distributed under BSD-3-Clause. Copyright Meta Platforms, Inc. and affiliates.
- **HarfBuzz** (`harfbuzz-sys`): MIT license. Copyright Behdad Esfahbod and contributors.
- **aws-lc** (`aws-lc-sys` 0.47.0): ISC, Apache-2.0 and MIT, with parts under the OpenSSL and SSLeay licences (`LICENSES/aws-lc-OpenSSL-ISC.txt`). This product includes cryptographic software written by Eric Young (eay@cryptsoft.com), and software developed by the OpenSSL Project for use in the OpenSSL Toolkit (http://www.openssl.org/). `ring` and `rustls`: ISC, Apache-2.0 and MIT.
- **Inside SpiderMonkey** (`mozjs_sys`): irregexp (V8, BSD-3-Clause), double-conversion (BSD-3-Clause), fdlibm (FreeBSD licence), Zydis and Zycore (MIT), LZ4 (BSD-2-Clause), fmt (MIT), xsimd (BSD-3-Clause), function2 (BSL-1.0), gemmology (MIT), xsum (MIT), NSPR (MPL-2.0) and VIXL (BSD-3-Clause). Their licence files are in the package's notices file.

### wpa_supplicant

Location: `distro/wpa_supplicant` (the recipe) and `wpa_supplicant-2.11.r5.8-1-x86_64.hpkg` (the program), a GitHub Release asset of this repository (tag `pkg-wpa_supplicant-2.11.r5.8-1`) pinned by sha256 in `distro/packages/packages.sha256`. The source is not in git. The license text is `LICENSES/wpa_supplicant-BSD-3-Clause.txt`.

wpa_supplicant 2.11, from haiku/wpa_supplicant commit `bdf3144`. Copyright 2002-2022 Jouni Malinen and contributors. License: BSD-3-Clause (the BSD license with the advertising clause removed). The Haiku entry point `wpa_gui-haiku/main_haiku.cpp` is GPL-2.0-only OR BSD, copyright 2011 Michael Lotz. `src/drivers/driver_haiku_events.cpp` is the Haiku file, copyright 2010 Axel Dörfler, GPL-2.0-only OR BSD. R5's changes are applied at build time by `patch-src.py` to `src/drivers/driver_bsd.c` and `wpa_gui-haiku/main_haiku.cpp`. That script is MIT and holds the match strings only. It does not contain those source files. The program is distributed under the BSD alternative. It links OpenSSL 3 from the HaikuPorts package already in the image. It is not part of the kernel.

### USB audio and MIDI behavior from RenkuOS

Location: `distro/media/` `usb_midi`, `multi_audio`, `usb_audio`, the media server, and the media kit.

The files stay Haiku's, MIT, copyright the authors named in each file. The added behavior is ported from RenkuOS commits `fe2de4aa60`, `cb61494f02`, `7405980fad`, `303b85eae5`, `bd571637d2`, `cf885a005b`, `8db4b0d1b4`, `8d3c445d68`, `428e08cd07`, `4b157fb134`, `bc165f5613`, `d1028141c2`, `cf12459a32`, `917e0e9e30`, `2aee4b6c3c`, `e95a210256`, `a842555ed6`, and `b3dc1212e4`. Authors: David Beckman, rations, and atomozero. The Roland cable table is facts about the hardware. No ALSA code is included. The product-name read and the playback pacing from an explicit feedback endpoint are the same ideas as the Media-OS `usb_audio` driver and are written on our file. The Haiku MIT headers stay. The R5 snippets in these files are MIT.

### Desktop font and text fixes from RenkuOS

Location: `distro/desktop/src/servers/app` (`Desktop.cpp`, `DesktopSettings.cpp`, `DesktopSettings.h`), `distro/app_server/font/FontCacheEntry.cpp`, and `distro/desktop/src/kits/interface` (`Window.cpp`, `TextView.cpp`, `textview_support/UndoBuffer.cpp`), and `distro/desktop/src/kits/locale` (`LocaleRosterData.cpp`, `DefaultCatalog.cpp`).

The files stay Haiku's, MIT, copyright the authors named in each file. Ported from RenkuOS (RenkuOS/Source, MIT) commits `4147bce250` (#1229), `f39dfec79d` (#1231), `faebac4fc1` (#1232), `5b780e6053` (#1233), `5a1b4470b8` (#1255) and `9e006dea62` (#1230), copyright Ian (GitHub `idumych`), and `8ed3ee1e94`, copyright 2026 Ian Dumych. Those lines are in SPDX snippets with that copyright, MIT.

### Web font fixes from RenkuOS

Location: `distro/app_server` (`ServerFont.h`, `font/FontCache.cpp`, `font/FontCache.h`, `font/FontCacheEntry.cpp`, `font/FontCacheEntry.h`, `font/FontStyle.cpp`, `font/FontStyle.h`) and `distro/rest/src/servers/app/font` (`AppFontManager.cpp`, `FontManager.cpp`, `FontManager.h`, `GlobalFontManager.cpp`).

The files stay Haiku's, MIT, copyright the authors named in each file. Ported from RenkuOS (RenkuOS/Source, MIT) commits `774c292e2b` and `afb1b2df0e` (#2372), copyright 2026 DruSatori, marked in SPDX snippets.

### Text console fix from RenkuOS

Location: `distro/kernel/src/system/kernel/debug/frame_buffer_console.cpp`, `distro/kernel/src/add-ons/kernel/drivers/common/console.cpp`, `distro/kernel/src/add-ons/kernel/drivers/graphics/virtio/virtio_gpu.cpp`, and `radeon_hd.cpp` and `intel_extreme.cpp` in `distro/graphics/src/add-ons/kernel/drivers/graphics`.

The files stay Haiku's, MIT, copyright the authors named in each file. Ported from RenkuOS (RenkuOS/Source, MIT) commit `cbd4374608` (#2503), copyright 2026 DruSatori, marked in SPDX snippets.

### Picture and text request fixes from RenkuOS

Location: `distro/rest/src/servers/app` (`ServerPicture.cpp`, `ServerPicture.h`, `ServerApp.cpp`, `CursorManager.cpp`, `CursorManager.h`) and `distro/desktop/src/servers/app/ServerWindow.cpp`.

The files stay Haiku's, MIT, copyright the authors named in each file. Ported from RenkuOS (RenkuOS/Source, MIT) commits `89d3310e68` (#2433) and `ad6dd7ac1a` (#2462), copyright 2026 DruSatori, marked in SPDX snippets.

### ActivityMonitor temperatures from RenkuOS

Location: `distro/rest/src/apps/activitymonitor` (`DataSource.cpp`, `DataSource.h`, `ActivityView.cpp`, `SystemInfo.cpp`, `SystemInfoHandler.cpp`).

The files stay Haiku's, MIT, copyright the authors named in each file. The per-instance data sources (`CountInstances()`, `CopyForInstance()`, `Instance()`) and one temperature line per sensor follow RenkuOS (RenkuOS/Source, MIT) commit `2dc8ae6026`; the fixes to the thermal reader follow `99bfc39cd5` and `b62cf03e32`. Copyright atomozero. R5 reads the values through its own `BSensorRoster` instead of the thermal drivers, so the reader itself is not taken. The R5 lines are in SPDX snippets, MIT.

### WebPositive fixes from RenkuOS

Location: `distro/apps/webpositive/src/apps/webpositive` (`BrowserWindow.cpp`, `BrowserWindow.h`, `BrowserApp.cpp`, `BrowsingHistory.cpp`, `BrowsingHistory.h`, `URLInputGroup.cpp`, `CredentialsStorage.cpp`, `DownloadWindow.h`, `SettingsKeys.h`, `SettingsWindow.cpp`, `SettingsWindow.h`, `WebPositive.rdef`, `support/SettingsFile.cpp`, `support/SettingsFile.h`), `distro/user-paths/apps/webpositive` (`DownloadWindow.cpp`, `SettingsKeys.cpp`) and `distro/rest/src/kits/support/Url.cpp`.

The files stay Haiku's, MIT, copyright the authors named in each file. Ported from RenkuOS (RenkuOS/Source, MIT), marked in SPDX snippets: `85e43bfff8` copyright 2026 Thomas Lindell (first in Krakty/Errata `c25a3352fe`), `bc3edeb23e`, `1bdef1c106`, `b51073eaf0` and `16a76a6612` copyright 2026 Alan Shearer, `ce3712e4b4` copyright 2026 Ian Dumych, and `2dcfc0541` (#2346) copyright 2026 DruSatori. `SettingsFile.cpp` and `SettingsFile.h` are R5's, MIT; the way they replace a file follows `bc3edeb23e`.

### Input events for busy programs, from RenkuOS

Location: `distro/desktop/src/servers/app` (`EventDispatcher.cpp`, `EventStream.cpp`, `EventStream.h`, `WaitingEvents.h`) and `distro/rest/src/servers/app/drawing/interface/remote` (`RemoteEventStream.cpp`).

The files stay Haiku's, MIT, copyright the authors named in each file; `WaitingEvents.h` is R5's, MIT. Ported from RenkuOS (RenkuOS/Source, MIT) commit `63cfc1278e` (#2456), copyright 2026 DruSatori, marked in SPDX snippets.

### Registrar fix from RenkuOS

Location: `distro/desktop/src/servers/registrar` (`TRoster.cpp`, `TRoster.h`) and `distro/desktop/src/tests/servers/registrar` (`is_app_registered_test.cpp`, `Jamfile`).

The files stay Haiku's, MIT, copyright the authors named in each file. Ported from RenkuOS (RenkuOS/Source, MIT) commit `602a10be67`, copyright 2026 Ian Dumych. The test is new in that commit and keeps its header, MIT. The other lines are in SPDX snippets with that copyright, MIT.

### Drawing in layers, from RenkuOS

Location: `distro/app_server/drawing/Painter/Painter.cpp` and `distro/app_server/drawing/Painter/bitmap_painter` (`DrawBitmapBilinear.h`, `DrawBitmapNearestNeighbor.h`).

The files stay Haiku's, MIT, copyright the authors named in each file. Ported from RenkuOS (RenkuOS/Source, MIT) commit `0c74d90b31` (#2453), copyright 2026 DruSatori, marked in SPDX snippets.

### Damaged data and failed disk requests, from RenkuOS

Location: `distro/desktop/src/kits/support/ByteOrder.cpp`; `distro/rest/src/kits/app/MessageAdapter.cpp`; `distro/kernel/src/system/kernel/device_manager/` (`IOSchedulerSimple.cpp`, `IOSchedulerSimple.h`); `scripts/message-host/message_adapter_test.cpp`.

The files stay Haiku's, MIT, copyright the authors named in each file. Ported from RenkuOS (RenkuOS/Source, MIT), marked in SPDX snippets. Copyright 2026 Ian Dumych (`2026 idumych`): `1ec0488e86` (`swap_data()` swaps whole values only) and `fab766631d` (a damaged message in an old format is left empty). Copyright 2026 Alan Shearer: `d421481141` of the draft pull request #2178, which was closed and not merged there (a disk request that cannot be carried out fails); `IORequest::Abort()` is R5's. The test has the cases of the tests in the first two.

### USB, input and Bluetooth fixes from air/OS

Location: `distro/kernel/src/add-ons/kernel/bus_managers/usb/Hub.cpp` and `usb_private.h`, `distro/rest/src/add-ons/kernel/bus_managers/usb/usbspec_private.h`; `distro/rest/src/add-ons/kernel/drivers/input/hid_shared/` (`HIDCollection.cpp`, `HIDParser.cpp`, `HIDParser.h`, `HIDReport.cpp`, `HIDReport.h`, `HIDReportItem.cpp`); `distro/kernel/src/add-ons/kernel/drivers/input/usb_hid/HIDDevice.cpp`; `distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_ecm/ECMDevice.cpp` and `distro/rest/.../usb_ecm/ECMDevice.h`; `distro/media/src/add-ons/kernel/drivers/audio/usb/AudioControlInterface.cpp` and `.h`; `distro/kernel/src/add-ons/kernel/network/protocols/bluetooth/l2cap/L2capEndpoint.cpp`; `distro/rest/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/snet_buffer.cpp`; `distro/bluetooth/server/HCITransportAccessor.cpp`.

The files are Haiku's (MIT). Copyright the authors named in each file; the headers stay. The changes are air/OS (airos-works/haiku) commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commits that name them with `Ported-from:`: USB hubs `435607f`, `eda9a8f`; HID `0520170`, `9b1d845`; USB Ethernet and audio `94c99e5`, `b63d986`, `13ee48b`; Bluetooth `9b3a2d5`, `82a98c6` (in part), and for #5550 round 5 `59969a7`, `341e51c`, `1fa2d28`, `244d0f2`, `23a9cfe`, `8ea458f`, `11dbba6`, `2ae5092`, `2de146d` (in `bluetooth.cpp`, `BTCoreData.cpp`, `h2transactions.cpp`, `snet_buffer.cpp`, `L2capEndpoint.cpp`, `LocalDeviceImpl.cpp` and `BluetoothServer.cpp`). The acknowledgement of an ACL packet the radio refused (`h2transactions.cpp`) and a listening L2CAP socket that is readable (`L2capEndpoint.cpp`) follow RenkuOS (RenkuOS/Source, MIT) commits `ef86c20`, `b95df95` and `1bdaf62` by atomozero, marked `2026 atomozero (RenkuOS)`. The snippets are MIT. `scripts/apply-kernel-bugs.py`, `apply-media.py`, `apply-bluetooth.py` and `apply-rest-native.py` copy the files as before.

### Kernel inter-processor message fix from RenkuOS

Location: `distro/kernel/src/system/kernel/smp.cpp`.

The file stays Haiku's, MIT, copyright the authors named in it. `find_free_message()` processes this CPU's own pending inter-processor messages while it waits with interrupts already off, ported from RenkuOS (RenkuOS/Source, MIT) commit `c0f681f521`, copyright 2026 Alan Shearer. R5 declares the existing `find_free_message_interrupts_disabled()` before it instead of moving that function. The lines are in SPDX snippets with that copyright, MIT. `scripts/apply-kernel-bugs.py` copies the file as before.

### Area split fix from RenkuOS

Location: `distro/kernel/src/system/kernel/vm/vm.cpp` and `distro/kernel/headers/private/kernel/vm/VMArea.h`.

The files stay Haiku's, MIT, copyright the authors named in each file. `cut_area()` keeps the part behind a cut mapped, and wired ranges are looked up again after a split, ported from RenkuOS (RenkuOS/Source, MIT) commit `962d652ec4` (#837), copyright 2026 Ian Dumych. The lines are in SPDX snippets with that copyright, MIT. `scripts/apply-kernel-bugs.py` copies the files as before.

### Network stack fixes from open RenkuOS pull requests

Location: `distro/rest/src/add-ons/kernel/network` (`stack/net_socket.cpp`, `stack/net_buffer.cpp`, `stack/interfaces.cpp`, `stack/datalink.cpp`, `protocols/tcp/TCPEndpoint.cpp`, `protocols/ipv4/ipv4.cpp`, `protocols/ipv6/ipv6.cpp`, `datalink_protocols/ipv6_datagram/ipv6_datagram.cpp`).

The files stay Haiku's, MIT, copyright the authors named in each file. Ported from RenkuOS (RenkuOS/Source, MIT) pull requests that were still open when taken, at these commits: #1766 `2fb628b46c` and #1764 `6e029396cb`, copyright 2026 Thomas Lindell; #1665 `470ad4c7c5`, #1661 `04c72eab0d`, #1667 `5efaa48b2c`, #1725 `358ac52278`, #1724 `f0fdcf3203`, `93cf27e17d` and `06c65d7d70`, and #1662 `9102a4359b`, copyright 2026 Ian Dumych; and the merged #1554 `6f5ebd9865`, copyright 2026 Alan Shearer, which #1665 needs. Those lines are in SPDX snippets with that copyright, MIT; where R5 changed a ported block, the snippet names R5 Operating System Contributors too.

### Driver, storage, network and virtio fixes from RenkuOS

Location: `distro/kernel/src/add-ons/kernel` (USB host controllers `xhci`, `ehci`, `ohci`, the USB stack `Transfer.cpp`, `usb_raw`, `usb_disk`, `device_manager/IOSchedulerSimple.cpp`, `virtio`, `virtio_pci`, `nvme_disk` and `libnvme`, and the file systems `bfs/Journal.cpp`, `shared/QueryParserUtils.cpp`, `udf`, `fat`), `distro/rest` (the network stack, `arp`, `tcp`, `ipv4`, `ipv6`, the frame and tunnel modules, `dns_resolver` and `getaddrinfo.c`), and `distro/network` (`HttpRequest.cpp`).

The files stay Haiku's, MIT, copyright the authors named in each file; the `libnvme` files keep their BSD-3-Clause header. Ported from RenkuOS (RenkuOS/Source, MIT) merge commits:

- USB: `5a1e9550bd`, `28f3ef5220`, `c789852c7e`, `9374737478`, `6ffd082b8e`, `f777809185`, `543afa4435`, `d99d9b790c`, `5b4534820b`, `ca8c222049`, `cf1e6e4667`, and `2fc51456e3` for `xhci_isochronous.h` only (copyright 2026 Michael Spanier, MIT, its own header kept).
- Storage: `f6e18c647c`, `6f2ecb2909`, `29fad9d87c`, `414c36d11b`, `fac533c64f`, `6a49147411`, `5a348a5291` (UDF block-size fallback).
- NTFS (`distro/rest/src/add-ons/kernel/file_systems/ntfs`: `kernel_interface.cpp`, `lowntfs.c`, `lowntfs.h`, `ntfs.h`): pull requests that were still open when taken, #2383 `b5f76c6eb2` and #2403 `a218651788` and `7c9f9124b6`, copyright 2026 Alan Shearer. The lines in `lowntfs.c` are GPL-2.0-or-later, like that file.
- FAT without free memory (`distro/kernel/src/add-ons/kernel/file_systems/fat`: `kernel_interface.cpp`, `support.cpp`, `vcache.cpp`, `msdosfs_denode.c`): pull request #2563, `5ea520f18a`, `3e7f371f11`, `b9d8729db2` and `d6e85f5cd2`, copyright 2026 Alan Shearer. `vcache.cpp` keeps its header, Be Sample Code License.
- FAT on a damaged volume: `0771f9c27d` (copyright 2026 David Doane, signed off by the author).
- Intel display (`distro/graphics/src/add-ons/accelerants/intel_extreme`): `d0235114cc` (copyright 2026 Michael Spanier and Ian) and `ab50d5051b` (copyright 2026 Andrea Bernardi); with Haiku `32e15a42c8` (MIT).
- Monitor data (`distro/graphics/src/add-ons/accelerants/common/create_display_modes.cpp`): `9c5ea08390` (copyright 2026 Akakor).
- Disk images (`distro/kernel/src/system/kernel/disk_device_manager`: `KFileDiskDevice.cpp`, `KDiskDeviceManager.cpp`, `ddm_userland_interface.cpp`, and their two headers): pull request #2351, still open when taken, `ea3046699b`, copyright 2026 Alan Shearer.
- Virtio: `b2ab3f6a02`, `5ab36413dd`, `b277828cf7`.
- Network: `c661e7e8e8`, `b381984d56`, `db14653c97`, `6ef458411a`, `a30bcf446e`, `6ca99e503c`, `49198d35c8`, `40b4de98f5`, `7e33c614ae`, `aa77dace05`, `dbc37bfa94`, `89c02f568d`, `6acfbd175d`, `ca6f9600ae`, `8d791fb501`, `3a9e209c1a`, `6e438c2fa1`.
- DHCP without a lease keeps asking (`distro/rest/src/servers/net/DHCPTiming.h`): `32bf4413c8`, copyright 2026 Alan Shearer.
- Connections that are off, and Wi-Fi networks listed with a connection (`distro/rest/src/servers/net/NetServer.cpp`): `1cbe079fb6`, and pull request #2568, still open when taken, `c6326d2700`, copyright 2026 Alan Shearer.
- USB floppy drives (`usb_disk.cpp`, `usb_disk.h`): pull request #1171, `b5109479ef` (merged as `a9dd97a717`), copyright 2026 David Beckman.
- Idle, I2C and scheduler (`cpu.cpp`, `cpu.h`, `x86_cstates.cpp`, `acpi_cpuidle.cpp`, `scheduler.cpp`, `locks/lock.cpp`, `thread.cpp`, `thread_types.h`, `busses/i2c/pch`, and an R5 copy of `drivers/nvmm/nvmm_haiku.cpp` in `distro/rest`): single commits `a432cb2650`, `3fc13fe606`, `72cee9ae21`, `0aed7ba4c7`, `97066a1940`, `3b17b584a2`, `75322b3ca0`, `3478475dfe` by Akakor (GitHub `12akakor`). The stuck-bus recovery in `pch_i2c_transfer.cpp` follows the idea of `b7f0b646e1` by Alan Shearer, written for R5's own transfer code (R5 snippet).
- Certificates for an IP address (`distro/rest/src/kits/network/libnetapi/SecureSocket.cpp`): pull request #2388, still open when taken, `b9c63c4b5f`, copyright 2026 Ian Dumych.
- x86_64 debug exception IST stack (`headers/private/kernel/arch/x86/arch_cpu.h`, `arch_cpu.cpp`, `64/descriptors.cpp`, `64/interrupts.S`): commit `ff544186d2` (GHSA-vvvj-mwr9-grf5), copyright 2026 David Beckman, MIT.
- x86_64 interrupts in the kernel save only x87 and SSE (`64/interrupts.S`, `distro/jam/ArchitectureRules`): Haiku `517805b82c`, copyright 2026 Augustin Cavalier, MIT.
- Memory areas, threads and unmount (`vm/vm.cpp`, `thread.cpp`, `fs/vfs.cpp` in `distro/kernel/src/system/kernel`): `8c1244ad32` (GHSA-67w2-vmv7-vg87), `ceb830815b` (GHSA-4h2r-4v3c-mrq6) and `26c8a3a42d` with its test `cpu_timer_thread_exit_test.c`, copyright 2026 Kevin Adams; and pull request #2570, still open when taken, `9334e9766d`, copyright 2026 pm-rxtech.
- The block cache frees the old copy of a block when a sub transaction is aborted (`cache/block_cache.cpp`, and the copy in `src/tools/fs_shell`): Haiku `188dac8a88`, copyright 2026 Augustin Cavalier, MIT.
- BFS reads and writes pages in the same thread when the caller has the file locked for writing (`bfs/kernel_interface.cpp`): Haiku `9d5d73b3f0`, copyright 2026 Augustin Cavalier, MIT.
- Stack and Tile forgets the active window of a group when it leaves, and lets go of all windows the same way (`stackandtile/SATGroup.cpp`, `StackAndTile.cpp`): Haiku `2733eb2f35`, copyright 2026 Augustin Cavalier, MIT.

Authors, as their commits give them: atomozero, jmgasper, David Beckman, wainohito, Alan Shearer, Janos Szenfner, Dru Satori, Russ Blaisdell, Ian (idumych), Michael Spanier, Akakor, Kevin Adams and pm-rxtech. Those lines are in SPDX snippets with that copyright, MIT, also inside the BSD-3-Clause `libnvme` files. `scripts/apply-kernel-bugs.py` copies the kernel files that had no R5 copy before.

### NFS server errors, from RenkuOS

Location: `distro/rest/src/add-ons/kernel/file_systems/nfs4/NFS4Object.cpp` and `NFS4Inode.cpp`.

The files stay Haiku's, MIT, copyright the authors named in each file. An error a server reports no longer stops the kernel, and a recalled delegation gets one retry, ported from RenkuOS (RenkuOS/Source, MIT) commits `dddc0d8918` and `6d88a5fbb4`, copyright 2026 Janos Szenfner. The snippets are MIT. `scripts/apply-rest-native.py` copies the files.
### Package updates that fail, from RenkuOS

Location: `distro/rest/src/servers/package/` (`CommitTransactionHandler.cpp`, `CommitTransactionHandler.h`, `FSTransaction.cpp`, `FSTransaction.h`).

The files stay Haiku's, MIT, copyright the authors named in each file. A package that cannot be moved back after a failed change stays in the old state directory, ported from RenkuOS (RenkuOS/Source, MIT) commit `3d56d16814`, copyright 2026 Ian Dumych. The snippets are MIT. `scripts/apply-rest-native.py` copies the files.

### exFAT driver

Location: `distro/kernel/src/add-ons/kernel/file_systems/exfat`.

The Haiku files keep their MIT headers; R5's own files (`exfat_update.cpp`, `exfat_vfs.cpp`, `exfat_transfer.cpp` and others) are MIT, copyright R5 Operating System Contributors. Two parts come from others:

- From RenkuOS (RenkuOS/Source, MIT), pull request 1309, copyright 2026 Akakor (GitHub `12akakor`): the block bounds check in `exfat_store_read()` and `exfat_store_write()` (`Volume.cpp`, commit `a6f0f36ea2`); the count of the writes, so that `exfat_fsync()` only flushes the drive when something was written (`Volume.cpp`, `Volume.h`, `exfat_transfer.cpp`, `exfat_vfs.cpp`, commit `cc068c0dc2`); and the error for a folder that was removed (`hold_folder_above()` in `exfat_vfs.cpp`, commit `943051ba6b`). The checks of the on-disk metadata (boot sector, geometry, FAT and directory entries) in `DirectoryIterator.cpp`, `DirectoryIterator.h` and `Volume.cpp` follow RenkuOS commit `35f5845182`, copyright 2026 Janos Szenfner. Those lines are in SPDX snippets with that copyright, MIT.
- `civil_from_days()` in `exfat_update.cpp` is Howard Hinnant's date algorithm from "chrono-Compatible Low-Level Date Algorithms" (https://howardhinnant.github.io/date_algorithms.html), which he donated to the public domain. It is marked in an SPDX snippet.

### NVMM fixes from RenkuOS

Location: `distro/rest/src/add-ons/kernel/drivers/nvmm` (`nvmm.c`, `nvmm_os.h`, `nvmm_haiku.cpp`, `x86/nvmm_x86_svm.c`, `x86/nvmm_x86_vmx.c`) and `distro/kernel/headers/private/kernel/vm/VMAddressSpace.h`.

`nvmm.c`, `nvmm_os.h`, `nvmm_internal.h` (only R5's lines for sleep are new there) and the `x86` files keep their BSD-2-Clause header (copyright Maxime Villard and The DragonFly Project); `nvmm_haiku.cpp` and `VMAddressSpace.h` stay Haiku's, MIT. Ported from RenkuOS (RenkuOS/Source, MIT): merged commits `2f0a4f36` (#1234), `964f44a4` (#1224), `3fe3625b` (#1226), `56c9aaef` and `1ab63904`, copyright 2026 Alan Shearer; open pull requests #1617 (`6e5837bb`) and #1684 (`dc691b6c`, and the destroy of `a7f32b9b`), copyright 2026 Lionel Touati. Those lines are in SPDX snippets with that copyright, MIT, also inside the BSD-2-Clause files. Two lines are Haiku's own commits as RenkuOS carries them (`8f96442cb9`, `6956f1e7bd`, Augustin Cavalier), in snippets with copyright Haiku, Inc., MIT. Design and the list: `docs/design/RENKU-VIRT-1706.md`.

### PCI segments

The x86 PCI host files are Haiku's. Copyright 2022 Haiku, Inc., and the earlier authors named in `pci.cpp`. License: MIT. The code that keeps a firmware segment other than segment 0 is copyright 2026 R5OS Contributors. Those snippets are MIT. The Haiku headers stay.

### PCI bridges the firmware left without bus numbers

The windows and BARs below a bridge that R5 gives bus numbers (`pci.cpp`, issue #5274) are sized and assigned with code from air/OS (airos-works/haiku), copyright jmgasper, MIT: `_HotplugSizeBus()`, `program_bridge_window()` and `_HotplugAssignBus()` of `pci_hotplug.cpp`, commits `e029b90633` and `c12e6f6975`. R5 made them plain functions and added the second try without hot plug room and the 32-bit prefetchable window; those changes are copyright 2026 R5 Operating System Contributors, MIT. The bus numbering itself (`r5_pci_bus_number.h`) is R5's, MIT, written after Linux's `pci_scan_bridge_extend()`; no Linux code is in it.

### libroot, sound and laptop hardware fixes from air/OS

Location: `distro/media/src/add-ons/kernel/drivers/audio/hda/hda_controller.cpp` and `driver.h`; `distro/rest/src/add-ons/kernel/bus_managers/acpi/EmbeddedController.cpp`; `distro/rest/src/add-ons/kernel/busses/i2c/pch/pch_i2c.cpp`; `distro/kernel/src/add-ons/kernel/bus_managers/pci/pci.cpp` and `distro/rest/src/add-ons/kernel/bus_managers/pci/pci.h`; `distro/kernel/src/system/libroot/posix/syslog.cpp`; `distro/rest/src/system/libroot/posix/locale/LocaleInternal.cpp`, `malloc/openbsd/PagesAllocator.cpp`, `wchar/mbstowcs.c` and `wchar/wcstombs.c`; `distro/rest/src/servers/syslog_daemon/syslog_output.cpp`.

The files are Haiku's (MIT; `EmbeddedController.cpp` keeps its BSD-2-Clause header from FreeBSD). Copyright the authors named in each file; the headers stay. The changes come from air/OS (airos-works/haiku), MIT, marked in SPDX snippets with their author and named with `Ported-from:` in the R5 commits: by jmgasper `d0ed6cc`, `7222a91`, `fb2ba14`, `a5531e1`, `7a15e7f`, `3dabe93`, `9eae2a2`, `6a7ef03`, `f2bfc0d`, and the HD Audio `interrupt_lock` from `61b7642d`; by Roman Zaiev `dd691dc` (HD Audio); by Akakor `0383f73` and by Kevin Adams `3e9a7af` (pch_i2c). The snippets are MIT. `scripts/apply-kernel-bugs.py`, `apply-media.py` and `apply-rest-native.py` copy the files.

### Laptop keys and the on-screen level from air/OS

Location: `distro/kernel/src/add-ons/kernel/drivers/display/acpi_video/acpi_video.cpp`; `distro/rest/src/servers/osd/` (`OSDServer.cpp`, `OSDServer.h`, `LevelWindow.cpp`, `LevelWindow.h`, `osd_server.rdef`) and `distro/rest/headers/private/osd/OnScreenDisplay.h`; the brightness steps in `distro/rest/src/bin/screenmode/screenmode.cpp` and the volume level in `distro/rest/src/bin/setvolume.cpp`.

`acpi_video` and `osd_server` are air/OS programs (airos-works/haiku), copyright 2026 Haiku, Inc., MIT, written by jmgasper: `acpi_video.cpp` from commit `fb3d9aa`, the rest from `a4ddc481` (the air/OS tree as R5 read it). Their headers stay. `screenmode.cpp` and `setvolume.cpp` are Haiku's (MIT, the authors named in each file); the air/OS lines are in SPDX snippets marked `2026 jmgasper`. R5's changes (the key queue in `r5_hotkeys.h`, the level view and its icons, the keyboard light and microphone kinds, the R5 look) are copyright 2026 R5 Operating System Contributors, MIT. The R5 commits name the air/OS commits with `Ported-from:`. `scripts/apply-kernel-bugs.py`, `apply-rest-native.py` and `apply-osd.py` copy the files.

The volume icon is Haiku's Speaker icon, unchanged (`distro/rest/src/servers/osd/icons/haiku-speaker.svg`, MIT, the Haiku project), written into the rdef by `scripts/generate-level-icons.py`.

### Accelerometer interface from air/OS

Location: `distro/kernel/headers/private/drivers/accelerometer.h`, and the read and ioctl hooks in `distro/kernel/src/add-ons/kernel/drivers/sensor/amd_sfh/amd_sfh.cpp`.

Both are from air/OS (airos-works/haiku) as of commit `184d47e7ada`, MIT. `accelerometer.h` is unchanged except for two empty lines, with its header "Copyright 2026, air/OS", written by jmgasper. The hooks follow `kionix_accel.cpp`, copyright 2026 Akakor, and are marked in an SPDX snippet. The rest of the driver is R5's own, MIT; `docs/LICENSING.md`, "Clean room: the AMD Sensor Fusion Hub", says how it was written. `scripts/apply-kernel-bugs.py` copies the files.

### Security hardening from air/OS

Location: `distro/rest/headers/posix/fortify/` (`fortify.h`, `stdio.h`, `stdlib.h`, `string.h`, `unistd.h`) and `distro/rest/src/system/libroot/posix/fortify.c` (new files); `distro/rest/headers/posix/stdio.h`, `string.h`, `unistd.h`, `stdlib.h`, `distro/rest/src/system/libroot/posix/Jamfile`, `distro/rest/src/system/libroot/stubbed/libroot_stubs.c` and `libroot_stubs_legacy.c`, `distro/rest/src/system/libroot/os/stack_protector.cpp`; `distro/kernel/src/system/runtime_loader/images.cpp`, `images.h`, `elf_load_image.cpp` and `distro/kernel/headers/private/runtime_loader/runtime_loader.h`.

The new files are air/OS (airos-works/haiku) files by jmgasper, commit `def4410`, with the header "Copyright 2026, Haiku, Inc.", MIT; R5 added an `SPDX-License-Identifier` line to the headers' comment and a `.license` file next to `fortify.c`. The other files are Haiku's (MIT, and NewOS where the file says so). Copyright the authors named in each file; the headers stay. The changes are air/OS commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commits that name them with `Ported-from:`: `73abe38` (the canary's zero byte), `def4410` (`_FORTIFY_SOURCE`), `b0afd6c` (PT_GNU_RELRO, without its lazy binding part, which Haiku does not have). The snippets are MIT. `scripts/apply-rest-native.py` and `scripts/apply-kernel-bugs.py` copy the files.

### Fault signal

Location: `distro/kernel/src/system/kernel/signal.cpp`, `distro/kernel/headers/private/kernel/ksignal.h`, and the page-fault call in `distro/kernel/src/system/kernel/vm/vm.cpp`.

The files are Haiku's. Copyright the Haiku authors named in each file. License: MIT, and NewOS for `vm.cpp`. The added blocks are haiku-pi `6e517bb52c`: a blocked or ignored fault signal is reset to the default and unblocked before it is sent. Copyright 2026 Witold Bołt. The snippets are MIT, like the file. The Haiku headers stay. ARM64 `arch_int.cpp` is not included.

### Exited thread stack

Location: `distro/kernel/src/system/kernel/thread.cpp`.

The file is Haiku's `thread.cpp`. Copyright the Haiku authors named in the file. License: MIT and NewOS. One block is haiku-pi `e09cfa1d9e`: an exited thread's stack stays while its team goes down. Copyright 2026 Witold Bołt. The snippet is MIT, like the file. The Haiku header stays.

### BFS I/O vnode release

Location: `distro/kernel/src/add-ons/kernel/file_systems/bfs/kernel_interface.cpp`.

The file is Haiku's BFS interface. Copyright the Haiku authors named in the file. License: MIT. One block is haiku-pi `44cc183c0c` (star row 57): the last reference from a finished I/O is released through `vfs_put_vnode()`. Copyright 2026 Witold Bołt. The snippet is MIT, like the file. The Haiku header stays.
### USB controller

Location: `distro/kernel/src/add-ons/kernel/busses/usb/xhci.cpp`, `xhci.h`, `xhci_hardware.h`, `ehci.cpp`, `ehci.h`, `ehci_hardware.h`, `uhci.cpp`, `uhci.h`, `ohci.cpp`, `ohci.h`, `distro/kernel/src/add-ons/kernel/bus_managers/usb/Device.cpp`, `Hub.cpp`, `usb_private.h`, `Object.cpp`, `BusManager.cpp`, `Stack.cpp`, and `distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_ecm/ECMDevice.cpp`.

The files are Haiku's. Copyright the Haiku authors named in each file. License: MIT. The headers stay. The added blocks stay MIT. They are not relicensed.

haiku-pi `c65ac5a2e6a6383be3e6630ded05b1a29d506166` clears a finished transfer on a VIA VL805 and left four empty slots after every ring. Copyright 2026 Witold Bołt. RenkuOS `942e51e6d6` and `dc8872b982` replace that pad.

air/OS (airos-works/haiku), copyright jmgasper, unless another author is named:

- `846abe02798c06eac1cba01c7a43b5eb293d9400` resets a control pipe as soon as it halts.
- `bdad03ac62bdf47da071448828b463fc887ebff8` resets a stalled bulk or interrupt pipe. The idea is RenkuOS `5b6210a165` by David Beckman.
- `01e2036af28ef692585487434a6b247d9d332922` and `2ae6e2c26b60f6840fb7f9bbf5368f8cdccc1f8a` warm-reset a SuperSpeed link that is inactive. The warm-reset bit is bit 31.
- `39515d87e198923306f404d02b7f05a2586aeb64` builds the route from the hubs' own ports. The guest test in that commit was not taken.
- `11775b1e9079ac101886941651d4ef1cb458efc4` returns when a transfer event names a slot past the device list. Taken from RenkuOS `a9bba0ca79` by Mas Ahmad Muhammad. The Bay Trail part of that commit was not taken.
- `e04ebcb285d3c54d8d7db73a34423c8bcb7173bd` fails control requests of a device that is going away, and a USB Ethernet adapter only clears a halt after a stall.
- `fa1ebc8a74050bba0c373d95f6307b8b46784e67` resets a built-in device that takes no address, through ACPI, on x86.
- `6d877da0572106eb647c47bd3ef568aa939c9251` lets a high-bandwidth isochronous endpoint send more than one packet per microframe. Co-Authored-By: Claude Fable 5.1.
- `f05c40b74d08cb761f605a314da8a72f5142fdb8` does not clamp an xHCI root hub to 16 ports (`Hub.cpp`, issue #5261).

`df92a69cdb633ebf70dcdd08d68ca8bed9f6a37c` and `c707b89ff80be4fdfa780637da5cf1d38167a46f` are copyright David Beckman. The first waits half a second for a USB object to go idle and panics only when it is still busy. The second writes a repeated transfer error at most once every tenth of a second. The two-second wait in the original note was not taken.

RenkuOS (RenkuOS/Source), copyright rainygirl:

- `64d38d0286e6ae25d125bc6124bde04ba6e71e3f` stops retrying a port that keeps failing to set up, and power-cycles it only when the hub switches power per port.
- `14576fdf3c5bc1e59739126b7e5539ab5bba8a45` lets an unplug clear that ignore, and drops the address-0 descriptor read.
- `03c6ae617edf54bd5b6d8662755042138144fa5d` recovers a UHCI controller from a halt.
- `9c3906bb98ea605152f2cd0ac37f9756162ab670` does not finish a transfer that was already cancelled while that recovery runs.

RenkuOS, copyright David Beckman:

- `9abfa5e06e0c9f381f1c1e532e6d82003c3a1858` enables that port cap on 64-bit x86.
- `42ea6ba8c967dd79c4c3196fbf02f7304d9aba2d` looks again as soon as a high-speed controller hands a port to its companion.
- `cdd493103a956a90295deb22ace647ab9df1f019` explores a controller that starts after the boot volume is mounted from the explore thread.
- `3f4ee2d0facb1d8cd0a04a3938f4185358408d26` puts the packets of one isochronous transfer in a single buffer, so a short packet does not shift the next one.
- `8d6303031ecf2800fdcef718646644ec1b674b67` starts an isochronous chain again when the frame it asked for has already passed, on xHCI and on OHCI.
- `698d1c3159e09ea0245c6756e5c987f12baa6390` gives each EHCI and UHCI controller its own interrupt lock.
- `eae629d59a211e6161eeefd6c4f6bace3e3f4f06` runs an isochronous callback with the lock released.
- `c43a4a2f562fc274c7c50949e57117dac95e56f8` transmits an isochronous OUT payload. `0c200ef849a202bac121c5777aaae29cb01aba10` maps the caller's buffers first.
- `6bdbffb6a85400294f7b8bae64aca459c420d86f` keeps the isochronous chaining anchor per pipe. `d57fdde9ded70c0e6599e0d9b28805fdfb92f99a` places packets per service interval. `f69ee0331005449c26d361aecebb3777469cf8fb` starts the next transfer in the next free frame.
- `0473f845745184b09b126f065bb8ae3e57a5c0c0` reports what an isochronous OUT transfer actually did. `4512333a5d9ef34bd38c5316f5d9f1474c380bb0` uses the caller's length per packet. `c15045f9749b91b736b82fc94c8a2d8e2f0a7d22` reclaims an isochronous transfer on cancel.
- `676e5cffa0e27e20aad2aba5e9e4e2d22848bfcf` detaches a descriptor that is still linked before freeing it.
- `599f04372363519958501400c5649624f1df15bc` survives a UHCI halt instead of panicking. `bb6e0a2b4d807d031835e876c80384f65a00f82b` reschedules UHCI isochronous transfers. `bba308447a8da5fedb587d2df3d03d3fff5434dd` restarts the finisher at the stream's first frame after idle.
- `d38c595a49ecfd4a6b0482ee8e9c40d9ee4eee32` uses the OHCI length per packet and reports the start frame. `6011739554cbf747d50f0a9aa9db5a2740d97f00` frees an OHCI descriptor at the size it was allocated. `5ed8a3e4c59b9060ef4ad416dbc22849156f7189` unlinks an OHCI isochronous transfer before walking its descriptors.

RenkuOS, copyright 2026 DruSatori:

- `79c7f0dfd906181bf9aae9c651e160b0101a70ff` cancels a transfer that was queued on xHCI while a cancel had the endpoint unlocked. R5 also does this when the endpoint could not be stopped.

RenkuOS, copyright atomozero:

- `e28b91f5e8663bbf56ae6c35759ee8e46b777fca` keeps the data toggle of an EHCI transfer that failed. A stall still resets it.
- `925977a925a7378abb0acf65f434db5f7772f85a` refuses an EHCI transfer with no data instead of queueing a NULL descriptor.

RenkuOS, copyright Bryan Irvine:

- `942e51e6d6295bf24c28ec0c36806a5256509ebf` leaves 32 unused TRBs after a transfer and after an endpoint ring, so a controller that reads ahead does not act on a TRB that gets rewritten.
- `dc8872b9823656b7b323821cffc4d998970735d2` keeps that space only on the VIA VL805 (PCI 1106:3483). The kernel debugger's allocation size was not changed. The ACPI `_CCA` path in that commit was not added: this driver always has the PCI id.

`scripts/apply-kernel-bugs.py` copies these files.

### USB webcam

Location: `distro/media/src/add-ons/media/media-add-ons/usb_webcam/`.

The files are Haiku's webcam add-on. Copyright the Haiku authors named in each file, including François Revol. License: MIT. The headers stay. The air/OS rewrite stays MIT. It is not relicensed. `scripts/apply-media.py` copies the files and removes the old `USB_video.h` and `UVCDeframer` sources from the build tree.

air/OS (airos-works/haiku), copyright jmgasper:

- `a314c835a947baedb3a04fa46eec4dc4e74b2eb9` rewrites the USB Video Class path. YUY2, UYVY, NV12, I420 and Motion-JPEG become `B_RGB32`. Frames go out as the camera sends them, at the size the consumer asks for. Camera controls are parameters. One node per camera. The active USB configuration is left as it is, so the microphone stays with `usb_audio`. Co-Authored-By: Claude Fable 5.1.
- `d0df427f165f0dc6ef45c5d675d841200f242ee0` frees the camera when its consumer dies. Co-Authored-By: Claude Fable 5.1. `Producer.cpp` and `Producer.h` only.
- `0af4c0889e` keeps several isochronous transfers queued, in `usb_raw` and the USB kit, so a packet is not lost between two reads. The webcam add-on reads that stream.

`distro/media/src/bin/camtest/` is R5's own test. License: MIT. It is not from air/OS and it is not camgrab.

### Touchpads and TrackPoint

The image built `i2c_hid` and did not install it. RenkuOS `b37a078925` adds it next to `i2c_elan`.

Location: `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/`, `distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/`, `distro/kernel/src/add-ons/kernel/bus_managers/ps2/`, `distro/rest/headers/os/interface/Input.h`, and `distro/rest/src/add-ons/input_server/devices/mouse/`.

The copied files are Haiku's. Copyright the Haiku authors named in each file. License: MIT. The headers stay. `InputReadyLine.cpp` and `InputReadyLine.h` are new in RenkuOS and keep the header that commit wrote: Copyright 2026, Haiku, Inc., MIT. The RenkuOS changes stay MIT. They are not relicensed. No name was added to `elan_iic_devs`. Goodix (`4f32e08ca6`) was not taken. Each commit below is signed off by its author (DCO).

RenkuOS (RenkuOS/Source):

- `5153bac8073787ba8bedc7ac126de57c646fb946`, duncanmcqueen: read an I2C HID report only while the input-ready line is asserted. Intel Sunrise Point-LP (`INT344B`).
- `b37a078925df647ead39f487159acf61234cd6e0`, duncanmcqueen: install `i2c_hid`, and return 0.5 for a compatible-ID match so a hardware-ID driver comes first.
- `dd62b72f0fc8e91179c6c76a9283b55020ed0d5c`, idumych: read that line on AMD GPIO `AMD0030` and `AMDI0030`.
- `29e452e51dfe669b42251c54623125752e948e9f`, Felipe De Bene: collect Synaptics pass-through replies in the interrupt handler.
- `e126f76b753ead750a0387d2250777b99bf1a356`, Felipe De Bene: keep TrackPoint buttons held, and report them through the stick when a pass-through device is published. The finger-count bitmask in that commit was already in this tree. The branch that cleared those buttons when a packet had no change flag is removed here.
- `04fdaf98e4ecdd4ce976b01481736dd3de023e96`, Felipe De Bene: the middle button of a trackpoint scrolls.
- `a9f23126d3e6d0a19d5caa6de856ce916e47cf37`, idumych: the Elan touchpad speaks its own I2C protocol and uses the same input-ready line.
- `cb22fd5cfecf93f5f52e188d2cb985e37fddd8ea`, idumych: a right or middle click on an Elan clickpad.
- `17bb2a0c3e7842996acf3602c55c56f9e76c64a6`, idumych: follow the fingers that stay down, so a drag or a scroll does not jump.

air/OS (airos-works/haiku), copyright jmgasper:

- `a063548811` publishes a precision touchpad as one `input/touchpad` device and switches it to reporting contacts. `TouchpadProtocolHandler.cpp` and `TouchpadProtocolHandler.h`.
- `94736a44f1` starts the movement again when the finger count changes, so the pointer does not jump.
- `1d69faffef` does not treat the finger left after a gesture as a tap.
- `bf91f88318` reports the scroll between whole wheel steps, and whether the gesture began, changed, or ended.

`scripts/apply-kernel-bugs.py` copies the kernel files and adds `i2c_hid` to the package. `scripts/apply-rest-native.py` copies the mouse add-on and `Input.h`.

### USB disk unplug

Location: `distro/kernel/src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk.cpp`.

The file is Haiku's USB disk driver. Copyright the Haiku authors named in the file. License: MIT. One block is haiku-pi `d3cc8e3fd1` (star row 54): the I/O schedulers are deleted before the device lock is taken, and a removed disk's queued transfer returns at once. Copyright 2026 Witold Bołt. The snippet is MIT, like the file. The Haiku header stays.
### Intel display driver (intel_extreme)

Location: `distro/graphics/src/add-ons/kernel/drivers/graphics/intel_extreme/intel_extreme.cpp` and `intel_extreme_private.h`.

The files are Haiku's Intel display driver. Copyright the Haiku authors named in the files. License: MIT. The blocks marked with Kevin Adams (RenkuOS) are the `intel_extreme` part of RenkuOS `dd4c1fd9c7` ("check user pointers and stop trusting shared graphics areas", co-authored by wainohito): a program cannot free the driver's own ring, cursor and overlay memory, and the vblank semaphore is not read back from the shared area. Copyright 2026 Kevin Adams. The snippets are MIT, like the files. The Haiku headers stay. `scripts/apply-intel-extreme.py` copies these files.

`distro/graphics/src/add-ons/kernel/busses/agp_gart/intel_gart.cpp` is Haiku's Intel GART module. Copyright the Haiku authors named in the file. License: MIT. The R5 blocks (Gen 8 and later GTT entries) are MIT. The Haiku header stays.

`distro/graphics/src/add-ons/kernel/bus_managers/agp_gart/agp_gart.cpp` is Haiku's GART bus manager. Copyright the Haiku authors named in the file. License: MIT. The R5 block (`user_memset()` for the aperture) is MIT. The Haiku header stays.
### Intel's graphics driver from Linux (intel_gpu, intel_gpu_screen)

Location: built from Linux 7.3.11, https://cdn.kernel.org/pub/linux/kernel/v7.x/linux-7.3.11.tar.xz (sha256 `8113b22d40f3b971283e134e5c666b3ad7f3874d9c1e9bbc0356ca3ff6cfc65e`), fetched unmodified by `scripts/apply-gpu-maker.py` when the image is built. The 905 files are listed in `docs/design/gpu-linux-core/i915-7.3.11-screen.tsv`. With R5's own layer and shell they are the kernel driver `/system/add-ons/kernel/drivers/bin/intel_gpu_screen`, which has the card with its screens. 545 of them, listed in `i915-7.3.11.tsv`, are also in `intel_gpu`, which renders beside `intel_extreme`. Both are in the regular and the minimum image, for the cards that are on in `r5_gpu_maker.h`.

| Piece | Copyright | License |
|---|---|---|
| The core: Intel's `i915` with its screen code, 294 files (158 without it) | Intel Corporation, and the others that the files name | MIT |
| Shared files of Linux's DRM and TTM, 64 files (25) | Intel, Red Hat, VMware, Advanced Micro Devices, VA Linux Systems, Precision Insight, Tungsten Graphics, Code Aurora Forum, Valve, Canonical, Collabora, Keith Packard, Dave Airlie, David Herrmann, Daniel Vetter and others | MIT, or a permissive text in the file; ten of these and thirteen headers offer the GPL or a free licence, and R5 takes the free one |
| Headers of Linux, compile time, 547 files (362) | The same | The same |
| `distro/third_party/linux-layer`: `lx/` and most of the locks, timers, devices and PCI | 2026 air/OS (airos-works/linux-drm, commit `c3868fd`) | MIT |
| `distro/third_party/linux-layer`: fences, sharing of buffers, scatter lists | Beckhoff Automation GmbH & Co. KG, Matt Macy and the FreeBSD authors that the files name (freebsd/drm-kmod `649a5d179fe9`, freebsd/freebsd-src `a6b40d746b4b`) | BSD-2-Clause |

No file under only the GPL, and none without a licence text, is read or copied. The build checks that for every file that the compiler opened (`scripts/linux-core.py deps`), and stops when one is not free. Every notice of copyright and every licence text: `LICENSES/Linux-graphics-core-Intel.txt`, written from the files by `scripts/linux-core.py notices`; the build stops when it does not match them. A release ships it with this list. No source offer is required. Intel does not endorse R5.

### Repairs for Intel's Arc A cards from Linux's i915

Location: `distro/graphics/linux-layer/xe/r5_xe_wa.c`, `r5_xe_lrc.c` and `r5_xe_gt.c`.

R5's own files. The blocks in SPDX snippets are the register numbers and commands of five repairs from Linux 7.3.11, `drivers/gpu/drm/i915/gt/` (`intel_workarounds.c`, `intel_lrc.c`, `intel_reset.c`, `intel_engine_cs.c`, `intel_engine_regs.h`, `intel_gt_regs.h`). Copyright 2014-2022 Intel Corporation. License: MIT. The snippets are MIT, like the files. They are part of the driver `intel_xe`, which is not in an image.

### AMD's driver from Linux (amd_gpu)

Location: built from Linux 7.3.11, the same archive as for `intel_gpu`, fetched unmodified by `scripts/apply-gpu-maker.py` when the image is built. The 2,877 files are listed in `docs/design/gpu-linux-core/amdgpu-7.3.11.tsv`. With R5's own layer and shell they are one kernel driver, `/system/add-ons/kernel/drivers/bin/amd_gpu`, in the regular and the minimum image. It renders and has the screens on the cards that are on in `r5_gpu_maker.h`.

| Piece | Copyright | License |
|---|---|---|
| The core: AMD's `amdgpu` with its screen code, 958 files | Advanced Micro Devices, and the others that the files name (ATI Technologies, Jerome Glisse, Raptor Engineering, Mauro Rossi, Dave Airlie and others) | MIT; six files offer the GPL or MIT, and R5 takes MIT |
| Shared files of Linux's DRM and TTM, 67 files | Intel, Red Hat, VMware, Advanced Micro Devices, VA Linux Systems, Precision Insight, Tungsten Graphics, Valve, Google, Samsung, The Linux Foundation, NVIDIA, Keith Packard, Dave Airlie, David Herrmann and others | MIT, or a permissive text in the file; where a file offers the GPL or a free licence, R5 takes the free one |
| Headers of Linux, compile time, 1,852 files | The same | The same |
| `distro/third_party/linux-layer` | As for `intel_gpu` | MIT and BSD-2-Clause |
| `distro/third_party/umr/dcn_4_1_0.reg`, a list of registers | 2017 Advanced Micro Devices, Inc. (umr, commit `5ff3c0504af2`) | MIT |

The checks are those of `intel_gpu`: no file under only the GPL and none without a licence text is read or copied, and the build stops when one is not free. Every notice of copyright and every licence text: `LICENSES/Linux-graphics-core-AMD.txt`, written from the files by `scripts/linux-core.py notices`; the build stops when it does not match them. A release ships it with this list. No source offer is required. The firmware has its own entry. AMD does not endorse R5.

### VirtIO serial, tunnels, SMBIOS and unix sockets from air/OS

Location: `distro/rest/src/add-ons/kernel/drivers/misc/virtio_console/` (`virtio_console.cpp`, `Jamfile`), `distro/rest/headers/private/drivers/virtio_console_driver.h`, `distro/rest/headers/private/virtio/virtio.h`, `distro/rest/src/add-ons/kernel/drivers/misc/Jamfile`, `distro/kernel/src/system/kernel/device_manager/device_manager.cpp`, `distro/desktop/build/jam/packages/Haiku`; `distro/rest/src/add-ons/kernel/network/stack/stack.cpp` and `.../datalink_protocols/loopback_frame/loopback_frame.cpp`; `distro/rest/headers/private/drivers/smbios.h` and `distro/rest/src/add-ons/kernel/generic/smbios/smbios.cpp`; `distro/rest/src/add-ons/kernel/network/protocols/unix/unix.cpp`.

`virtio_console.cpp` and `virtio_console_driver.h` are new air/OS (airos-works/haiku) files by jmgasper, commit `e665313`: "Copyright 2026, air/OS", MIT. The header stays. The other files are Haiku's (MIT). Copyright the authors named in each file; the headers stay. The changes are air/OS commits, MIT, in SPDX snippets with their author, in the R5 commits that name them with `Ported-from:`: by jmgasper `e665313` (the device manager's `misc` probe, the queue limit, the package line), `31d4131` (IPv6 over tunnels), `9d8c37e` (the chassis type); by Felipe De Bene `58cc471` (the control buffer checks of `unix_process_ancillary_data()`; air/OS took it from haiku-graviton `3d8d913d`, MIT). The snippets are MIT. `scripts/apply-rest-native.py` and `scripts/apply-kernel-bugs.py` copy the files.

### BFS mount cleanup

Location: `distro/kernel/src/add-ons/kernel/file_systems/bfs/Volume.cpp`.

The file is Haiku's BFS volume. Copyright the Haiku authors named in the file. License: MIT. One block is haiku-pi `9799738757` (star row 50): a failed mount deletes the journal before the block cache. Copyright 2026 Witold Bołt. The snippet is MIT, like the file. The Haiku header stays.

### Storage fixes from air/OS

Location: `distro/kernel/src/add-ons/kernel/file_systems/layers/write_overlay/write_overlay.cpp`; `distro/kernel/src/add-ons/kernel/file_systems/bfs/` (`Inode.cpp`, `Inode.h`, `Journal.cpp`, `Journal.h`, `Volume.cpp`, `kernel_interface.cpp`); `distro/kernel/src/system/kernel/cache/block_cache.cpp`; `distro/kernel/src/tools/fs_shell/block_cache.cpp` and `distro/kernel/headers/private/fs_shell/fssh_api_wrapper.h`; `distro/kernel/src/add-ons/kernel/file_systems/fat/` (`support.cpp`, `kernel_interface.cpp`, `bsd/fs/msdosfs/msdosfs_fat.c`, `msdosfs_lookup.c`); `distro/kernel/src/add-ons/kernel/partitioning_systems/gpt/` (`Header.cpp`, `Header.h`, `gpt.cpp`); `distro/kernel/src/system/kernel/fs/vfs.cpp`; `distro/kernel/src/add-ons/kernel/file_systems/packagefs/` (`indices/LastModifiedIndex.cpp`, `kernel_interface.cpp`, `util/TwoKeyAVLTree.h`, `volume/Volume.cpp`) and `ramfs/LastModifiedIndex.cpp`; `distro/kernel/src/system/kernel/device_manager/IOSchedulerSimple.cpp`, `IOSchedulerSimple.h`, `dma_resources.cpp`, `dma_resources.h`; `distro/kernel/src/add-ons/kernel/busses/scsi/ahci/ahci_port.cpp`; `distro/kernel/src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk.cpp`; `distro/smb/src/add-ons/kernel/file_systems/smbfs/smbfs.cpp`; `distro/kernel/src/system/kernel/disk_device_manager/KPartition.cpp`.

The files are Haiku's (MIT, and NewOS where the file says so), the FreeBSD msdosfs files (BSD-4-Clause, their own headers), and air/OS's SMB file system (MIT). Copyright the authors named in each file; the headers stay. The changes are air/OS (airos-works/haiku) commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commits that name them with `Ported-from:`:

- write_overlay: `3a70ae73`, `7370643c`, `578e05e4`, `4a2d4590`, `6e0ef5aa`, `d8b2337d`, `99239866`, `69d33fc6`, `392c68fa`, `8ffd3262`, `961d4002`, `972498ff`, `87332384`. The file is air/OS's as of `87332384`; its added lines were put in Haiku's pointer style for R5's style check.
- BFS, journal, block cache, FAT, GPT, vfs: `993fd54`, `82f2306`, `a9d9b25` (not its ISO9660 part: R5 has those checks from RenkuOS `c9d97b1520`), `aa04414`, `27e3f6a`, `cff4bc8`, `c594dc6`, `909f62e`, `1ec2a36`, `36b09c0`, `eff77cb`.
- packagefs and ramfs queries: `2711eb8`, `11316e5`, `2ad3e27`, `8d1ca6e`.
- BFS attributes written in pieces: `73e2afb`. R5 has a test of its own for it.
- I/O scheduler: `75517b5`, `419f9a7`, `a81afd5`.
- disk images: `1d1d536`.
- USB disk: `35b3615`, `dc5e9be`, `9b16cc6`.
- SATA (AHCI): `10e693c`, and the check of a read or write against its buffer from `9287b70`, by way of RenkuOS `511e7b2` (copyright 2026 Alan Shearer, MIT).
- SMB symbolic links: `b167698`.

The snippets are MIT, like the files. `scripts/apply-kernel-bugs.py` copies the files (`install_airos_storage()` for the ones that are new in `distro/`).

### Sleep and wake from air/OS

Location, under `distro/kernel/`: `headers/os/drivers/ACPI.h`; `headers/private/kernel/` (`arch/x86/descriptors.h`, `arch/x86/ioapic.h`, `cpu.h`, `real_time_clock.h`, `thread_types.h`); `src/system/boot/platform/efi/arch/x86/arch_smp.cpp`; `src/system/kernel/` (`arch/x86/r5_suspend.cpp`, `arch/x86/r5_s2idle.cpp`, `arch/x86/64/r5_suspend_asm.S`, `arch/x86/64/descriptors.cpp`, `arch/x86/arch_cpu.cpp`, `arch/x86/ioapic.cpp`, `cpu.cpp`, `signal.cpp`, `device_manager/device_manager.cpp`); `src/add-ons/kernel/bus_managers/` (`acpi`, `pci`, `ps2`, `usb/usb_private.h`); `src/add-ons/kernel/busses/usb/xhci.cpp` and `xhci.h`; `src/add-ons/kernel/drivers/disk/nvme` (`nvme_disk.cpp`, `libnvme/nvme.h`, `libnvme/nvme_ctrlr.c`); `src/libs/compat/freebsd_network/driver.c`. Under `distro/rest/`: `src/add-ons/kernel/bus_managers/pci/pci.h` and `src/system/kernel/real_time_clock.cpp`.

`r5_suspend.cpp` and `r5_suspend_asm.S` are based on air/OS's (airos-works/haiku) `arch_suspend.cpp` and `suspend.S` by jmgasper, with the header "Copyright 2026, Haiku, Inc.", MIT; the header stays, and R5's changes are copyright 2026 R5 Operating System Contributors, MIT. `r5_s2idle.cpp` is based on `arch_s2idle.cpp` of air/OS by jmgasper as of `3330e324`, with the same header and license; only the calls of the LPS0 device, the interrupt of ACPI and the order of a sleep come from there. The parts of that file about AMD's power controller are not used: they refer to Linux (GPL) as their source. What R5 has for it comes from FreeBSD ("FreeBSD amdsmu"). The other files are Haiku's (MIT, and NewOS where the file says so) and libnvme (BSD-3-Clause, its own headers). Copyright the authors named in each file; the headers stay. The changes are air/OS commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commits that name them with `Ported-from:`: `3ccc672604`, `44ed654981`, `240e1f126b`, `b26f8fe7c7`, `ce52f4a607`, `2539f12eb4`, `25abe7f153`, `1db94b093f`, `02237ee0`, `ddcb1d7b`, `204bdc38`, `a18b7823`, `c25db3b`. The snippets are MIT. Where air/OS changed a file more than once, R5 read it as of `c728a7e888`. The order of a sleep (`r5_sleep.cpp`), the virtio parts, the AHCI part, the QEMU graphics part and the programs' part are R5's own, MIT. `scripts/apply-kernel-bugs.py` and `apply-rest-native.py` copy the files.

### Page writer runs and cached read copy, from air/OS

Location: `distro/kernel/src/system/kernel/vm/vm_page_writer.cpp` and `distro/kernel/src/system/kernel/cache/file_cache.cpp`.

The files are Haiku's (MIT). Copyright the authors named in each file; the headers stay. The changes are the page writer and cached read copy parts of air/OS (airos-works/haiku) commit `efe7568` by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commit that names it with `Ported-from:`. Where the page writer snippets also hold R5's merge with Haiku's quota code, they name 2026 R5 Operating System Contributors too. The snippets are MIT, like the files. `scripts/apply-kernel-bugs.py` copies the files.

### Time conversion, from air/OS

Location: `distro/rest/headers/private/` (`libroot/libroot_private.h`, `libroot/locale/ICUTimeConversion.h`, `system/real_time_data.h`), `distro/rest/src/system/kernel/real_time_clock.cpp`, `distro/rest/src/system/libroot/` (`add-ons/icu/ICUTimeConversion.cpp`, `os/time.cpp`, `posix/time/localtime.cpp`, `stubbed/libroot_stubs.c`, `stubbed/libroot_stubs_legacy.c`).

The files are Haiku's (MIT). Copyright the authors named in each file; the headers stay. The changes are air/OS (airos-works/haiku) commit `216917c` by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commit that names it with `Ported-from:`. The snippets are MIT, like the files. `scripts/apply-rest-native.py` copies the files.

### packagefs memory, from air/OS

Location: `distro/rest/src/add-ons/kernel/file_systems/packagefs/` (`indices/Index.cpp`, `Index.h`, `LastModifiedIndex.h`, `NameIndex.cpp`, `NameIndex.h`, `SizeIndex.cpp`, `SizeIndex.h`, `nodes/Node.h`, `UnpackingLeafNode.cpp`, `UnpackingLeafNode.h`, `package/Package.cpp`, `Package.h`, `PackageDirectory.cpp`, `PackageDirectory.h`, `volume/Volume.h`) and `distro/kernel/src/add-ons/kernel/file_systems/packagefs/` (`indices/LastModifiedIndex.cpp`, `kernel_interface.cpp`, `volume/Volume.cpp`).

The files are Haiku's packagefs (MIT). Copyright the authors named in each file, mostly Ingo Weinhold; the headers stay. The changes are air/OS (airos-works/haiku) commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commit that names them with `Ported-from:`: `ea8cfba` (8 bytes less per file), `da29308` (indices built on the first query), `0e9006e` (directories one package provides read on first use), `d90c0b5` (all of a package's left-out directories in one pass). The snippets are MIT, like the files. `scripts/apply-kernel-bugs.py` and `scripts/apply-rest-native.py` copy the files.

### Locks and polling, from air/OS

Location: `distro/kernel/src/system/kernel/` (`locks/lock.cpp`, `locks/user_mutex.cpp`, `events/wait_for_objects.cpp`, `fs/fifo.cpp`, `fs/vfs.cpp`, `scheduler/scheduler.cpp`, `thread.cpp`), `distro/kernel/headers/private/kernel/cpu.h`, `distro/kernel/src/system/libroot/` (`os/locks/mutex.cpp`, `posix/pthread/pthread_mutex.cpp`, `pthread_rwlock.cpp`); `distro/rest/headers/private/` (`kernel/lock.h`, `kernel/vfs.h`, `kernel/fs/fd.h`, `kernel/fs/select_sync_pool.h`, `net/net_stack_interface.h`, `system/user_mutex_defs.h`, `libroot/user_mutex_spin.h`), `distro/rest/src/system/kernel/fs/` (`fd.cpp`, `fifo.h`, `socket.cpp`), `distro/rest/src/add-ons/kernel/network/stack/` (`net_socket.cpp`, `stack_interface.cpp`, `stack_private.h`), `distro/rest/src/system/libroot/posix/pthread/pthread_cond.cpp`, `distro/rest/src/system/runtime_loader/runtime_loader.cpp`, `distro/rest/src/bin/debug/strace/mutex.cpp`, `distro/rest/src/tests/add-ons/kernel/kernelland_emu/lock.cpp` (the kernel emulation that userlandfs and the file system tools link).

The files are Haiku's (MIT, and NewOS where the file says so). Copyright the authors named in each file; the headers stay. `user_mutex_spin.h` is a new air/OS file, copyright 2026 Haiku, Inc., MIT, with its header as written (`user_mutex_spin.h.license` says so). The changes are air/OS (airos-works/haiku) commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commits that name them with `Ported-from:`: `72d400e` (kernel mutexes spin while the holder runs) with the mutex part of `a562571`, `bffd3e0` (user mutexes released, not handed over), `ca68707`, `300887e`, `bdaa35b` (poll() and select()). R5's `#pragma GCC visibility` lines around `LocalRWLock` stand in for air/OS's anonymous namespace; they are copyright 2026 R5 Operating System Contributors. The snippets are MIT, like the files. `scripts/apply-kernel-bugs.py` and `scripts/apply-rest-native.py` copy the files.

### Profiler timer

Location: `distro/kernel/src/system/kernel/debug/user_debugger.cpp` and `distro/kernel/src/system/kernel/scheduler/scheduler.cpp`.

The files are Haiku's. Copyright the Haiku authors named in the files. License: MIT, and NewOS for the scheduler. The blocks are haiku-pi `5180e96119` (star row 23): a profiling timer is cancelled when its thread exits or is switched away, and it is unlinked before it is armed again. Copyright 2026 Witold Bołt. The snippets are MIT, like the file. The Haiku headers stay.
### Kernel and VM fixes from air/OS

Location: `distro/kernel/src/system/kernel/` (`signal.cpp`, `thread.cpp`, `team.cpp`, `port.cpp`, `sem.cpp`, `locks/lock.cpp`, `condition_variable.cpp`, `low_resource_manager.cpp`, `events/event_queue.cpp`, `events/wait_for_objects.cpp`, `fs/fifo.cpp`, `device_manager/legacy_drivers.cpp`, `scheduler/scheduler.cpp`, `scheduler/scheduler_thread.h`, `scheduler/power_saving.cpp`, `vm/vm.cpp`, `vm/vm_page_writer.cpp`, `vm/VMCache.cpp`, `vm/VMAnonymousCache.cpp`, `vm/VMArea.cpp`, `arch/x86/64/thread.cpp`, `arch/x86/64/stubs.S`, `arch/x86/arch_cpu.cpp`, `arch/x86/arch_int.cpp`, `arch/x86/ioapic.cpp`, `arch/x86/arch_user_debugger.cpp`, `arch/arm64/arch_int.cpp`, `arch/arm64/arch_thread.cpp`, `arch/riscv64/arch_thread.cpp`); `distro/kernel/headers/private/kernel/` (`thread_types.h`, `condition_variable.h`, `low_resource_manager.h`, `vm/VMCache.h`, `vm/VMArea.h`, `arch/x86/arch_thread.h`, `arch/arm64/arm_registers.h`); `distro/kernel/src/tests/add-ons/kernel/kernelland_emu/low_resource_manager.cpp`; `distro/kernel/src/system/boot/platform/efi/arch/x86/arch_smp.cpp`, `smp_trampoline.S` and `x86_64/long_smp_trampoline.S`; `distro/rest/src/system/kernel/fs/socket.cpp`.

The files are Haiku's (MIT, and NewOS where the file says so). Copyright the authors named in each file; the headers stay. The changes are air/OS (airos-works/haiku) commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commits that name them with `Ported-from:`:

- signals, locks, pipes, ports and threads: `1c57bf6`, `084b0ac`, `b5265e7`, `e7f1872`, `c818cce`, `c99c85d`, `0b5135c` (its arm64 part and the debugger FPU check), `05cee54`, `a562571` (not its mutex part), `aa6f99c`.
- scheduler: `38e93bb`, `970bce8`, `78e2276`.
- memory: `ddef47f`, `a7227e0`, `7b408b3`, `12c3b12`, `c2dd932`, `7463e50`.
- program arguments: `67c9b50`, `d677354`.
- x86 and the EFI loader: `da6e413`, `631c74f`, `d8118d6`.

The snippets are MIT, like the files. `scripts/apply-kernel-bugs.py` copies the files (`install_airos_kernel()` for the ones that are new in `distro/`).

### Memory given back, from air/OS

Location: `distro/rest/src/system/kernel/slab/Slab.cpp` and `ObjectCache.cpp`, `distro/rest/src/system/kernel/fs/Vnode.h` and `unused_vnodes.h`, `distro/kernel/src/system/kernel/fs/vfs.cpp`, `distro/kernel/src/system/kernel/sem.cpp`, `distro/kernel/src/add-ons/kernel/file_systems/packagefs/kernel_interface.cpp`, `distro/rest/src/add-ons/kernel/file_systems/packagefs/nodes/UnpackingDirectory.cpp`.

The files are Haiku's (MIT, and NewOS where the file says so). Copyright the authors named in each file; the headers stay. The changes are air/OS (airos-works/haiku) commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commits that name them with `Ported-from:`: `55a050a` (empty slabs go back over time), `6fd366d` (unused vnodes nobody came back to for two minutes are freed), `3178e8a` (packagefs read buffers without a depot), `beae149` (a deactivated package is freed), `3a27032` (the semaphore table grows on demand). The snippets are MIT, like the files. `scripts/apply-kernel-bugs.py` and `scripts/apply-rest-native.py` copy the files.

### Robustness from air/OS

Location: `distro/kernel/src/system/kernel/smp.cpp` and `distro/kernel/headers/private/kernel/smp.h` (new R5 copies), `distro/kernel/src/system/kernel/main.cpp`, `distro/kernel/src/system/kernel/shutdown.cpp`.

The files are Haiku's (MIT, and NewOS where the file says so). Copyright the authors named in each file; the headers stay. The changes are air/OS (airos-works/haiku) commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commits that name them with `Ported-from:`: the ICI watch `c6b9a44`; the shutdown thread `5ff4cd7`, merged into R5's shutdown hooks (that snippet carries both copyrights). The idea of `48b5d91` (no blocking call in a restart from the kernel debugger) is R5's own line in `arch_cpu.cpp`; no air/OS code. The snippets are MIT. `scripts/apply-kernel-bugs.py` copies the files.

### I/O request iteration

Location: `distro/kernel/src/system/kernel/device_manager/IORequest.cpp` and `IORequest.h`.

The files are Haiku's. Copyright the Haiku authors named in the files. License: MIT. One block is haiku-pi `90fa3bc401` (star row 19): a fragmented file is walked in a loop instead of by recursion. Copyright 2026 Witold Bołt. The snippet is MIT, like the file. The Haiku headers stay.

### Fragmented files and the disk, from air/OS

Location: `distro/kernel/src/system/kernel/` (`fs/vfs_request_io.cpp`, `fs/vfs.cpp`, `device_manager/IORequest.cpp`, `device_manager/IORequest.h`, `thread.cpp`, `vm/vm.cpp`), `distro/kernel/headers/private/kernel/thread_types.h`, `distro/kernel/src/tests/system/kernel/` (`Jamfile`, `fragmented_image_test.cpp`, `fragmented_mmap_test.cpp`, `fragmented_read_test.cpp`).

The three tests are air/OS (airos-works/haiku) files by jmgasper, with the header "Copyright 2026, Haiku, Inc.", MIT; the header stays. The other files are Haiku's (MIT, and NewOS where the file says so). Copyright the authors named in each file; the headers stay. The changes are air/OS commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets: `bd9b4e9` (the thread that asks for a transfer sends all of its parts), `0a02bee` (`mmap()` reads ahead without the address space locked), `4db9671` (a file is not removed by the thread that reports transfers), `8b742e4` (`fragmented_read_test`). How the sending thread waits is R5's own, MIT. `scripts/apply-kernel-bugs.py` copies the files.

### BFS indices when a file is removed, from air/OS

Location: `distro/kernel/src/add-ons/kernel/file_systems/bfs/kernel_interface.cpp`, `distro/tests/kernel/bfs_index_race_test.cpp`.

The driver file is Haiku's (MIT). Copyright the authors named in it; the header stays. The check in `bfs_free_cookie()` follows air/OS (airos-works/haiku) commit `10de4a1287` by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, with a part for aborted files by R5. The test is a file of the same commit, copyright 2026 Haiku, Inc., MIT; its header stays (`bfs_index_race_test.cpp.license` says so).

### Page writer flush after a timeout

Location: `distro/kernel/src/system/kernel/vm/vm_page_writer.cpp`.

The file is Haiku's page writer. Copyright the Haiku authors named in the file. License: MIT and NewOS. One block is haiku-pi `1539d29eee` (star row 18): when the flush wait times out, the modified pages already queued are still written. Copyright 2026 Witold Bołt. The snippet is MIT, like the file. The Haiku header stays.

### Synchronous writes, from air/OS

Location: `distro/kernel/src/system/kernel/fs/vfs.cpp`, `distro/rest/src/system/kernel/fs/fd.cpp`, `distro/rest/headers/private/kernel/vfs.h`, `distro/tests/kernel/bfs_fdatasync_test.cpp`.

The first three files are Haiku's (MIT, and NewOS where the file says so). Copyright the authors named in each file; the headers stay. `vfs_sync_after_write()` and its callers follow air/OS (airos-works/haiku) commit `0ec682feb9` by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets; R5 changed how it writes the pages, what an interrupted write returns and when the position moves. The test is an air/OS file by jmgasper as of `e97157b617`, copyright 2026 Haiku, Inc., MIT, with rounds added by R5 in SPDX snippets; its header stays (`bfs_fdatasync_test.cpp.license` says so).

### Wired range shrink

Location: `distro/kernel/src/system/kernel/vm/vm.cpp`.

The file is Haiku's `vm.cpp`. Copyright the Haiku authors named in the file. License: MIT and NewOS. One block is haiku-pi `6f810ed2d7`: a partial wire shrinks to the pages that were wired. Another block was haiku-pi `894c4abe7f` (star row 21): a protection change does not insert a copy-on-write cache above a file; air/OS's check from "Kernel and VM fixes from air/OS" now takes its place and covers that case. Copyright 2026 Witold Bołt. The snippets are MIT, like the file. The Haiku header stays.

### Runtime-loader TLS generation

Location: `distro/rest/src/system/runtime_loader/elf_tls.cpp`.

The file is Haiku's `elf_tls.cpp`. Copyright 2014 Paweł Dziepak. License: MIT. One block is the haiku-pi change `5db923abc6`: a new thread's TLS vector starts at the current generation. Copyright 2026 Witold Bołt. The startup images' TLS template bytes are also placed at a fixed offset from the thread pointer. That placement is copyright 2026 R5OS Contributors. The snippets are MIT, like the file. The Haiku header stays.

### Teapot control points

Location: `distro/apps/vulkanteapot/fg_teapot_data.h`.

The file is the freeglut 3.8.0 header `src/fg_teapot_data.h`, with the copyright line the permission text requires written above that text. The data are Martin Newell's patches as redistributed by freeglut. Copyright 1999-2000 Pawel W. Olszta. License: MIT (the X11 permission grant in the file). The control points stay under that notice. The Haiku `glut_teapot.c` file that says GPL licensing is not permitted is not used.

### Jolt Physics (WavePebble 3D)

Location: built by `distro/apps/pebble3d/build-wavepebble3d.sh` from the release tarball of [Jolt Physics](https://github.com/jrouwe/JoltPhysics) 5.7.0 (`v5.7.0.tar.gz`, SHA-256 `9a0a405f2375dc4bd9f72486c56e1cbc7794c6a62e42fc48fadea45dfc93dacc`), with one R5 change, `distro/apps/pebble3d/jolt-haiku.patch` (`Jolt/Core/Core.h` takes the BSD branch on R5). The source is not stored in this repository. Jolt is linked statically into the demo WavePebble 3D (`wavepebble3d` package, Deskbar › Demos). Copyright 2021 Jorrit Rouwe. License: MIT. Text: `LICENSES/JoltPhysics-MIT.txt`, and in the package `documentation/packages/wavepebble3d/JoltPhysics-LICENSE`. The patch is MIT like Jolt. No source offer is required.

### AirPlay receiver

Location: `distro/airplay`.

| Piece | Project | License |
|---|---|---|
| RAOP / classic AirPlay flow | Shairport (James Laird), Shairport Sync (Mike Brady) | MIT |
| ALAC decoder | David Hammerton | MIT |
| AES-128-CBC | kokke tiny-AES-c | Unlicense |
| RSA and Apple-Challenge | OpenSSL 3 from HaikuPorts (`libcrypto`) | OpenSSL 3’s license (Apache-2.0 for OpenSSL 3) |

Copyright, URLs, and what was not copied (AirPlay 2 pairing, NQPTP, FairPlay) are in `distro/airplay/THIRD_PARTY.md`.

### Play on a TV (cast_server)

Location: `distro/cast`.

R5's own code, MIT. The numbers of the seven fields of a message come from `cast/common/channel/proto/cast_channel.proto` of [Open Screen](https://chromium.googlesource.com/openscreen/), commit `7113726c`. Copyright 2019 The Chromium Authors. License: BSD-3-Clause, text `LICENSES/BSD-3-Clause.txt`. No other code of it is used, and Google's Cast SDK is not used. Details: `distro/cast/THIRD_PARTY.md`.

Chromecast and Google Cast are trademarks of Google LLC.

### SMB client library

Location: `distro/smb/src/libs/libsmb2`, public headers `distro/smb/headers/libs/libsmb2`.

libsmb2 6.2 (tag `libsmb2-6.2`, `d67e213`), from https://github.com/sahlberg/libsmb2, as brought into air/OS (`github.com/airos-works/haiku`). Copyright 2016 Ronnie Sahlberg. Portions of the sources are copyright 2017 Primary Data Inc. License: LGPL-2.1-or-later. The license text is `LICENSES/LGPL-2.1.txt` and `distro/smb/src/libs/libsmb2/LICENCE-LGPL-2.1.txt`. The Haiku notes are `README.haiku`. The Kerberos wrapper is not included. The library is linked statically into the smbfs add-on. The source of libsmb2 and the object files of smbfs are available so that add-on can be linked again. The source is in this repository at `distro/smb/src/libs/libsmb2/` and `distro/smb/headers/libs/libsmb2/`. The object files are those of the smbfs add-on built from `distro/smb/src/add-ons/kernel/file_systems/smbfs/`.

### SMB file system

Location: `distro/smb/src/add-ons/kernel/file_systems/smbfs`.

A userlandfs add-on from air/OS (`github.com/airos-works/haiku`). Copyright 2026 Haiku, Inc. License: MIT. It links `libsmb2.a`, so the add-on as shipped combines that MIT code with LGPL-2.1-or-later. The notices stay on each part.

The userlandfs files that add-on runs in are copied from Haiku into `distro/smb/src/add-ons/kernel/file_systems/userlandfs/`. They keep the Haiku MIT header. The changes are from air/OS, by jmgasper <jmgasper@gmail.com>: `00e1291e8095e94362e211d2b8dfaed38127a2cd`, `08a75db478698cd9c1e35649b30bf57f08e6d4d8`, `5b3aae72a780e69adb4ae4e010a986e696711fb7`, and `6b3fed7c57ba230d356ada64e394ca02e3d4310b`. `scripts/apply-smb.py` copies them with the rest of `distro/smb`.

The mount server side is `distro/smb/src/servers/mount` and `distro/smb/headers/private/mount/MountServer.h`. Same origin, MIT. Passwords are stored with `BKeyStore` under `smb://server/share`. The server retries a share that failed because the network was not up, and posts a notification when the failure is not that kind.

Tracker preferences gain the Network shares page, and the Mount menu lists shares that are not mounted. Those files are `distro/desktop/src/kits/tracker/NetworkSharesSettings.cpp`, `NetworkSharesSettings.h`, `MountMenu.cpp`, `TrackerSettingsWindow.cpp`, and `TrackerSettingsWindow.h`. MIT, from the same air/OS import. The message handling added to `Tracker.cpp` is an R5 snippet.

The MIT text used for covered files is `LICENSES/MIT.txt`. The Unlicense text is `LICENSES/Unlicense.txt`. The Apache-2.0 text is not in `LICENSES/` yet.

R5-owned source in this tree is MIT where the file is ours as a whole (since 12 Nov 2026). The R5 artwork stays GPL-3.0-or-later. The list of those paths, and the Haiku files that stay on their own license, is in `docs/LICENSING.md`.

### CPU topology, scheduler and deep idle

The files are Haiku's x86 CPU code, CPU header, scheduler, and ACPI C-state module: `arch_cpu.cpp`, `cpu.h`, `low_latency.cpp`, `power_saving.cpp`, `scheduler.cpp`, `scheduler_cpu.cpp`, `scheduler_cpu.h`, `scheduler_thread.cpp`, `scheduler_thread.h`, `acpi_cpuidle.cpp`, `apic.cpp`, and `ioapic.cpp`. Copyright the Haiku authors named in each file. License: MIT. The headers stay. The changes below stay MIT and are not relicensed. `scripts/apply-kernel-bugs.py` copies them and adds `x86_acpi_cstates` to the image.

air/OS (airos-works/haiku), copyright jmgasper:

- `49eda6ac001a7f1e7d32ab9d65f7ee2c39582277` reads the SMT threads of an AMD Zen core from CPUID `0x8000001E`, and marks Zen 5c cores as slower. The cache sharing is no longer counted twice.
- `7abf76e98596d58cf3b796f9cd92f9016b199c9c` gives each CPU a speed (`cpu_ent::capacity`), set for Intel hybrid cores, and the scheduler prefers the faster cores. The arm64 and device-tree parts of that commit were not taken.
- `1376a518e2accbf222e1c69bc7528f7af03bf314`, `71eadca3af904d365bcc4ccd5448d44bbb928db6`, `a4ddc48124a93dc20169128216f9f7965580d488`, `f100985748f98d988411799151f9fdf0cd0ab673`, `3fbd41c840a4cfaf93532b44c1e9e5f243440157`, `1aa18e8aa529e5a7de1c7af1c4fb3361488b55ea`, `10c5b544a8d3b35eabd4e972a9769a8407f5b4b1`, `f1d93470320dec9f7e3aeb2d56dcb7abe5914c63`, `417666ae7744b470bb18621bac7cde9a346ed023`, and `c3de7f3ac6bbc8fb3ff485ea063ef493516fb4be` place threads on idle, SMT and faster cores in both scheduler modes, and fix the cases those changes found.
- `2c48d1ae0ca03c267b2bd278aef39567f8d80ce2`, `32a4200329c6e4b9fc8830e9af63e5f5b212fb8f`, and `e24004dc25f370061be94abbc1009a88e0a71433` let the ACPI C-state module run on AMD and newer firmware, and choose the state by how long a CPU stays idle.
- `3683cfbe47` (air/OS, jmgasper) chooses the cpuidle and cpufreq module before installing it (`cpu.cpp`).
- `30da1eeda2b5e7d5d49d28b7ebcd95305b54e5df` takes the ACPI processor ids only from enabled MADT entries (`apic.cpp`, `ioapic.cpp`), so the ACPI C-state module can match every CPU.
- `557b04d2b2`, `8a4a43fa74`, `f2e1981be0`, and `d10c133b83` reschedule returning CPUs with pinned threads waiting (`scheduler.cpp`), keep both load heaps locked during power-saving placement (`power_saving.cpp`), exclude CPU hotplug from the idle load timer (`scheduler_cpu.cpp`), and preserve pinned-thread load across CPU parking (`scheduler_cpu.cpp`, `scheduler_thread.cpp`).

The line that prints the raw CPUID words of the topology is R5's own, MIT, in SPDX-Snippet tags.

### Wi-Fi, Bluetooth and the Wi-Fi Kit

The MediaTek MT7921/MT7922 Wi-Fi driver `mt7922wifi` (`distro/network/wlan/mt7922wifi`), the Wi-Fi panel, state machine and glyphs in `libr5wifi.so` (`distro/wifi/lib`), the WiFi program (`distro/wifi/app`), and the MediaTek Bluetooth loader `h2mediatek` in Haiku's `h2generic` (`distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic`) are from air/OS (`github.com/airos-works/haiku`), copyright 2026 Haiku, Inc., written by jmgasper. License: MIT. They are not relicensed. The driver is the state of air/OS `e3c4cc898c3ecb8f1f05aff79987e3f9a5f8f8a9`; the Wi-Fi Kit is the WiFi preferences, `WirelessNetworkList.h` and `BNetworkRoster::AddPersistentNetwork(network, password)` of `295ea77d36e80c0ee65d23f7e277292eac0a5ff4` (itself `4ba582512b3ab95535530ceaa08c8e4291993dc6`) with the icons of `206f54fad9be69bb3fe2325de808d2b720ee7b8d`; the Bluetooth loader is `70bebdce2ed7da0353d3dd3b72874b884cc8f320`, `d970346c43b51ef7a9b6f0feac04bb866a97d626`, the h2generic part of `295ea77d36`, and `63151e84e14ab9773ee03a530e7c9558d618fb54` (`44e20014ac289d130f263fe5acbb23e3ca93aeed` is taken and reverted, as air/OS did in `5f37ae22f74b131311732d0fcde1b42be09235ad`). The HE media types and the transmit-rate ioctl header are the matching hunks of `295ea77d36`.

R5 changes, all MIT: the firmware file names per PCI part in the driver (an SPDX snippet), the panel as `WiFiView` in a shared library with `R5WiFi` header names, and `_reserved` fields.

The FreeBSD network and wireless layers Haiku runs these drivers on (`src/libs/compat/freebsd_network`, `src/libs/compat/freebsd_wlan`) keep their own licenses (Haiku's MIT, FreeBSD's BSD). The fixes taken into them are air/OS commits: `db88e0c67ce4f7be26c2aaec5f825c21c6514322`, `01d5a4d53a4941b1baf96a4f05a7c3e04bf2f1c9`, `bdc484fbe61ad70f338c05b877829d9d6957bf19`, `291ad13a8aa04883e92e2ce63246a113c8a454f5`, `4797f2fb9ce4e3b4a9851a9beee991aa2c7928cb` and `efd664942774869d6790b0305486e4618a427943` by jmgasper; `2307520ffbb1b75fb44dd1768cbe0da1044f5992`, `d341df45ce30a91c83ebf20c3c68c148334a2b23`, `e6027d523b3265c4bfe1364b697e47982787fab3` and `a9899f43add1b82d87bbe4169fc94a331c7ec638` by Felipe De Bene; `db80c70462b2842adff39e8b2ec3e2e6de448703`, `5b2e7b33b001202d3bebdfe2d015f13236a4bf8a`, `69fac4c61ddb5674a84cbc36c9cfa1203fe4bf7d`, `745966932b6dab32906d7ac9c0c20968327cffab` and `88320aa9666f4d8b646115a3add80129624ca5e2` by Ian. `scripts/apply-kernel-bugs.py` and `scripts/apply-wireless.py` copy them.

`memcpy` for x86_64 (`distro/kernel/src/system/libroot/posix/string/arch/x86_64/memcpy.cpp`) and its test are Haiku's, MIT, with air/OS `6178b691d287eac6f53f4726589c29327012ee8c` by jmgasper (MIT): no `rep movsb` when source and destination are less than 16 bytes apart modulo the page size. R5 widened that window to 32 bytes after measuring the 5625U (MIT).

### USB devices from air/OS

Location: `distro/kernel/src/add-ons/kernel/drivers/bus/usb/usb_raw.cpp` and `usb_raw.h`, `distro/media/headers/os/device/USBKit.h` `distro/media/src/kits/device/USBEndpoint.cpp` and `distro/kernel/src/add-ons/kernel/drivers/input/hid_shared/JoystickProtocolHandler.cpp`; `distro/rest/src/add-ons/kernel/drivers/common/usb_modeswitch.cpp`, `distro/rest/src/add-ons/kernel/drivers/input/wacom/wacom.c` and `distro/rest/src/add-ons/input_server/devices/wacom/MasterServerDevice.cpp` (new copies).

The files are Haiku's, MIT. Copyright the Haiku authors named in each file; the headers stay. The changes are air/OS (airos-works/haiku) commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commits that name them with `Ported-from:`: `226e5d4` (bulk and interrupt transfers with a timeout, fitted into R5's usb_raw wait), `518a982` (Realtek Wi-Fi dongles out of driver CD mode, IDs from usb-modeswitch-data) `dbdef53` (each Wacom tablet opened once) and, of `38afc26`, only the joystick lock fix (rewritten by R5 to copy before locking; R5's game controllers already handle Xbox pads and rumble). The snippets are MIT. `scripts/apply-kernel-bugs.py`, `scripts/apply-media.py` and `scripts/apply-rest-native.py` copy the files.

### Touch screens from air/OS, Renku Mobile and RenkuOS

Location: `distro/rest/src/add-ons/kernel/drivers/input/hid_shared/` (`TabletProtocolHandler.cpp`, `TabletProtocolHandler.h`, `HIDFinger.h`), `distro/rest/src/add-ons/input_server/devices/tablet/TabletInputDevice.cpp`, `distro/rest/src/add-ons/input_server/filters/touch/` and `distro/desktop/src/servers/app/EventDispatcher.cpp`.

The files outside `filters/touch` are Haiku's, MIT. Copyright the Haiku authors named in each file; the headers stay. `HIDFinger.h` is an air/OS file, copyright 2026 Haiku, Inc., MIT, with its header as written. From air/OS (airos-works/haiku), copyright jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets: `26d5c5d716` (all fingers of a report), `6f4b03b4d7` and `7bcc8da1a3` (which digitizers are part of a display), `8898940e35` (a double tap is a double click) and `048d8b30af` (the move before a press). The touch filter follows the press that is held back, the axis lock and the glide of air/OS' `MobileTouchFilter.cpp` (`184d47e7ad`), copyright 2026 air/OS and 2026 Renku Mobile contributors, MIT; no word list or emoji of its keyboard is in R5. From RenkuOS (RenkuOS/Source), copyright idumych, MIT, signed off by the author (DCO): `22b395157537` takes the place of the pointer from a press and a release too. The R5 parts are MIT. `scripts/apply-rest-native.py` and `scripts/apply-desktop-native.py` copy the files.

### Network fixes from air/OS

Location: `distro/rest/src/libs/compat/openbsd_wlan/net80211/ieee80211_haiku.cpp` and `ieee80211_input.c`; `distro/network/netapi/NetworkDevice.cpp`; `distro/rest/src/add-ons/kernel/drivers/network/ether/rtl8125/dev/pci/if_rge.c`; `distro/kernel/src/add-ons/kernel/drivers/network/ether/virtio/virtio_net.cpp`; `distro/rest/src/add-ons/kernel/network/stack/net_socket.cpp`; `distro/rest/src/servers/net/DHCPClient.cpp`.

`ieee80211_haiku.cpp`, `NetworkDevice.cpp`, `virtio_net.cpp`, `net_socket.cpp` and `DHCPClient.cpp` are Haiku's (MIT). `ieee80211_input.c` is OpenBSD's net80211 and `if_rge.c` OpenBSD's RTL8125 driver, both ISC under their own headers. Copyright the authors named in each file; the headers stay. The changes are air/OS (airos-works/haiku) commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commits that name them with `Ported-from:`: Wi-Fi `a071f23`, `cf957fa`, `37f5314`, `d4e48a1`, `54db0e0`, and the join request's minimum length from `61b7642d`; Ethernet `6122e2d`, `25d0b57` (merged with RenkuOS's receive length check by Janos Szenfner, both copyrights on that snippet); network stack and DHCP `c8cec8d`, `d56e13c` (in part). The snippets are MIT. `scripts/apply-rest-native.py` copies the `distro/rest` files; `scripts/apply-kernel-bugs.py` copies `virtio_net.cpp`.

### Intel Wi-Fi fixes from air/OS and RenkuOS

Location: `distro/rest/src/add-ons/kernel/drivers/network/wlan/iaxwifi200/dev/pci/` (`if_iwx.c`, `if_iwxreg.h`, `if_iwxvar.h`); `distro/rest/src/libs/compat/openbsd_wlan/net80211/` and `crypto/aes.c`; `distro/rest/src/libs/compat/openbsd_network/compat/machine/bus.h`.

`if_iwx.c` and the net80211 files are OpenBSD's (ISC, under their own headers); `ieee80211_haiku.cpp`, `bus.h` and the Jamfile are Haiku's (MIT). Copyright the authors named in each file; the headers stay. The changes are marked in SPDX snippets with their author, MIT, in the R5 commit that names them with `Ported-from:`. From air/OS (airos-works/haiku) by jmgasper: the Intel Wi-Fi part of `4ba582512b` (802.11ax association, the transmit rate ioctl and the net80211 HE parsing; its Bluetooth part was already taken), `81fa994567`, the `ieee80211_haiku.cpp` part of `1cdbaccb21`, `63a4d8130b`, `4057d184ed`, `d0672092d6` and `4ae535c9e2`. From RenkuOS (RenkuOS/Source): `a9d0b81e21` and `9062ad2823` by Dru Satori; `cc2016f117`, `dfc1400e88` and the net80211 part of `8bc7f7c4cc` by Michael Spanier; the `openbsd_wlan` user pointer check of `dd4c1fd9c7` by Kevin Adams. `ieee80211_roam_logic.c` and `ieee80211_roam_logic.h` are new RenkuOS files, copyright 2026 Michael Spanier, MIT, under their own header. Where both projects changed the scan request, the snippet names both and R5 Operating System Contributors, MIT. Since 30 Dec 2026 the files are based on Haiku's sync with OpenBSD of December 2026 (iwx 1.230). Two repairs come from OpenBSD itself (openbsd/src): `f7a55a1bdf55` and `4e8c66288ad4` by Stefan Sperling, in `ieee80211_node.c` and `ieee80211_input.c`, BSD-3-Clause like those files, in snippets with that name. `scripts/apply-rest-native.py` copies the files.

### TCP and stack fixes from air/OS

Location: `distro/rest/src/add-ons/kernel/network/` (`protocols/tcp/` `TCPEndpoint.cpp`, `TCPEndpoint.h`, `EndpointManager.cpp`, `EndpointManager.h`, `BufferQueue.cpp`, `BufferQueue.h`, `tcp.cpp`, `tcp.h`; `protocols/ipv4/ipv4.cpp`, `protocols/ipv6/ipv6.cpp`, `protocols/udp/udp.cpp`; `stack/` `datalink.cpp`, `interfaces.cpp`, `interfaces.h`, `link.cpp`, `routes.cpp`, `stack.cpp`, `utility.h`), `distro/kernel/src/add-ons/kernel/network/stack/utility.cpp`, `distro/rest/headers/private/net/` (`NetSecret.h`, `ProtocolUtilities.h`, `net_stack.h`, `net_stat.h`), `distro/rest/headers/posix/netinet/tcp.h`, `distro/rest/src/bin/network/netstat/netstat.cpp`.

The files are Haiku's (MIT). Copyright the authors named in each file; the headers stay. `NetSecret.h` is a new air/OS file, copyright 2026 Haiku, Inc., MIT, with its header as written (`NetSecret.h.license` says so). The changes are air/OS (airos-works/haiku) commits by jmgasper, MIT, marked `2026 jmgasper` in SPDX snippets, in the R5 commit that names them with `Ported-from:`: `86c715c`, `9fef06f`, `b300981`, `f02f5d1`, `4c7aadb`, `085f54a`, `8534766`, `99b606f`, `128b0c8`, `6ae22d4`, `d4f4ec1`. The whole-range check in the statistics syscall is copyright 2026 R5 Operating System Contributors. The snippets are MIT, like the files. `scripts/apply-rest-native.py` and `scripts/apply-kernel-bugs.py` copy the files.

### Patience card faces

The card faces of Patience are the English pattern playing cards by Dmitry Fomin, Wikimedia Commons, `File:English_pattern_playing_cards_deck.svg` (https://commons.wikimedia.org/wiki/File:English_pattern_playing_cards_deck.svg; the version of 24 Feb 2017, 2563226 bytes, SHA-1 `6eed42d35d5320d0ae8466357d46af9b79667079`). License: Creative Commons CC0 1.0 Universal Public Domain Dedication (`CC0-1.0`), checked on the file page on 15 Dec 2026; no credit is required, R5 gives it anyway, here and in About Patience. The SVG is not stored in git: `scripts/generate-patience-cards.py --fetch` fetches it once, checks the SHA-1, renders it with rsvg-convert and cuts the 52 cards into `distro/apps/patience/cards.png` (the green ground and the black outline cut off, the corners rounded, 256 colours), unmodified otherwise. The card back and the icon are R5's own (MIT). Text: `LICENSES/CC0-1.0.txt`.

### Game controllers

The controller mapping database is `gamecontrollerdb.txt` of SDL_GameControllerDB (https://github.com/mdqinc/SDL_GameControllerDB), commit `22de0d7ef9fe1e6f852a50a9403a7a48f9be30ad` (16 Nov 2026), unmodified, in `distro/game/data` and on the regular image in `/boot/system/non-packaged/data/game_controllers`, with its `LICENSE` beside it. License: zlib (`Zlib`). Copyright (C) 1997-2025 Sam Lantinga. The entries are written by many contributors; they are facts about the hardware. sha256 of the file: `97be227812c9ae6f7918aee5d1e7bc6dccbc944c25cf00c93c78d01baadd61f6`. `libr5game.so` reads it the way SDL documents the format; no SDL code is in R5.

Rumble, trigger effects and motion of the DualSense and DualShock 4 (`libr5game.so`, `GameControllerReports.cpp`, and hid_shared's `R5HIDReports.h`, both MIT) are written from facts about the controllers' reports read in SDL's `SDL_hidapi_ps4.c`, `SDL_hidapi_ps5.c` and `test/testcontroller.c` (https://github.com/libsdl-org/SDL; zlib, Copyright (C) 1997-2026 Sam Lantinga). No SDL code is copied. HID PID force feedback is written from the USB-IF "Device Class Definition for Physical Interface Devices (PID)" 1.0.

Phase 2, the Switch Pro Controller, the Joy-Cons and the Xbox controllers over Bluetooth and USB (`libr5game.so`, hid_shared's `R5HIDReports.h` and usb_hid's R5 parts, all MIT), is written from facts read in SDL's `SDL_hidapi_switch.c` and `SDL_hidapi_xboxone.c` (the same project, license and copyright, commit `4cc7adcaee482b63b4e1a0de77f52e200aa87b90`) and Microsoft's description of the Gaming Input Protocol over USB ([MS-GIPUSB]). No SDL code is copied.

The controller pictures are the Gamepad Line Art Pack by gidedin (https://gidedin.itch.io/gamepad-line-art-pack), `gamepad-line-art-pack.zip` (3761733 bytes), downloaded 17 Nov 2026. License: CC0 1.0 Universal (`CC0-1.0`), a public domain dedication; no credit is required, R5 gives it anyway. The SVGs, `LICENSE.txt` and `README.md` are kept unmodified in `distro/game/art/gamepad-line-art-pack`; `scripts/gen-controller-pictures.py` turns the regular drawings into the outlines `libr5game.so` draws (`distro/game/lib/GameControllerPictureData.h`). The dedication grants no trademark rights: Xbox, PlayStation, DualShock, DualSense, Nintendo Switch and Joy-Con are trademarks of their respective owners. The drawings carry no logos, the names only say which controller a drawing shows, and neither the pack nor R5 is affiliated with, sponsored by or endorsed by Microsoft, Sony Interactive Entertainment or Nintendo. The Sega Genesis / 8BitDo M30 picture is R5's own drawing (`distro/game/art/r5/genesis-m30.svg`, MIT).

Which picture a controller gets comes from the vendor and product IDs and controller types in SDL's `src/joystick/controller_list.h` (https://github.com/libsdl-org/SDL, commit `b2de7a19ad3c0d5063a5fb8e4cf5deeeb9ce4560`, 16 Nov 2026; zlib, `Zlib`, Copyright (C) Valve Corporation), and from the Sega Genesis style entries of the database above. Only these facts are written into the generated table; no SDL code or file is in R5.

Two joystick fixes are from RenkuOS (RenkuOS/Source), copyright atomozero, MIT, signed off by the author (DCO): `244bf4329209480d11f504217a34fef22c874cc5` frees the data of a joystick opened before (`src/kits/device/Joystick.cpp`, in `distro/game/kit`), and `823649eb6e7366c12908fd2637e6d0e0557296c1` waits for the joystick update thread and starts a joystick at zero (`hid_shared/JoystickProtocolHandler.cpp` and `.h` in `distro/kernel`, and `headers/private/device/joystick_driver.h` in `distro/game/headers`). The files keep their Haiku headers: MIT (Michael Lotz; Marcus Overhagen, Stefano Ceccherini, Fredrik Modéen) and, for `joystick_driver.h`, the Be Sample Code License (Be Incorporated, 1999). The RenkuOS lines are SPDX snippets with atomozero's copyright; R5's own lines in the same files are MIT snippets. `scripts/apply-game.py` copies them.

### Device Manager

Device Manager is MIT. It builds Haiku's Devices code unchanged from `src/apps/devices` (`dm_wrapper.c`, `Device*.cpp`, `DriverUtils.cpp`): MIT, copyright 2006-2026 Haiku, Inc., authors Pieter Panman and Leo Rouleau as named in those files. Its icon is the Devices icon, MIT, copyright Haiku, Inc. Hardware names come from the lists in Haiku's `src/data/ids`, the same ones Devices uses. The PCI ID list (Martin Mares and Albert Pool, pci-ids.ucw.cz) may be distributed under GPL-2.0-or-later or BSD-3-Clause; Device Manager uses it under BSD-3-Clause. The USB ID list (maintained by Stephen J. Gowdy, linux-usb.org) states no license in the file; it is not yet reviewed beyond that. ACPI and PnP names come from the UEFI registry files Haiku ships in the same folder. The R5 parts are copyright 2026 R5OS Contributors, MIT.

### Power service

`distro/power/server/` is Haiku's `power_daemon` (`src/servers/power/`), as air/OS (airos-works/haiku) changed it. Copyright the Haiku authors named in each file (Jérôme Duval, Rene Gollent, Nathan Whitehorn and others). License: MIT. The headers stay.

air/OS's `power_policy.cpp`, `power_policy.h` and its changes to the AC, lid and power-button monitors and to `power_daemon.cpp` are from the air/OS tree as R5 has it (`a4ddc48124a9`, one squashed commit of jmgasper's work; the commits it squashes are not in that clone). Copyright jmgasper. The policy files carry air/OS's own header, "Copyright 2026, Haiku, Inc.", which stays. License: MIT. R5 kept the settings file, the profile per power source and the lid handling at start, and left out the sleep, the deep sleep, the wired-network handling, the app_server display layout and the thermal trip monitor (step 3 of `docs/POWER.md`). R5's changes are MIT `SPDX-Snippet` blocks, copyright 2026 R5OS Contributors.

`distro/power/lib/PowerBattery.cpp` and `PowerBattery.h` are PowerStatus's `ACPIDriverInterface` (Haiku `src/apps/powerstatus`), moved into `libr5power.so`. Copyright 2009-2015 Haiku, Inc., Axel Dörfler and Clemens Zeidler. License: MIT. The headers stay.

### Skia (in app_server)

Skia, branch `chrome/m158`, commit `707e33875fb45f2997a4d781128bec122fb777b4` (13 Nov 2026), built from R5's recipe `distro/skia` into the build-only package `skia_devel-158.0-1` (`libskia.a` and its headers). M12 links it statically into `/system/servers/app_server`; until that step app_server does not contain it, and the package itself is never installed in the image. Built with its Graphite Vulkan backend only; no codecs, no ICU, no HarfBuzz.

| Piece | Project | License |
|---|---|---|
| Skia core and Graphite | skia.googlesource.com/skia ("Copyright (c) 2011 Google Inc." in `LICENSE`; files by Google Inc., Google LLC, The Android Open Source Project and others, see `AUTHORS`) | BSD-3-Clause |
| skcms | `modules/skcms` in Skia ("Copyright (c) 2018 Google Inc.") | BSD-3-Clause |
| Vulkan Memory Allocator 3.4.0 | GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator ("Copyright (c) 2017-2026 Advanced Micro Devices, Inc.") | MIT |
| Vulkan headers (compile time only) | Khronos Group, in Skia's `include/third_party/vulkan` | Apache-2.0 |

R5 patch: `distro/skia/patches/gcc13-to-array.patch` removes `const` from the two members of one constant table in `src/ports/SkFontHost_FreeType.cpp`, because GCC 13.3's `std::to_array` cannot build it. Nothing else of Skia is changed. The licence texts, unmodified: `LICENSES/Skia-BSD-3-Clause.txt`, `LICENSES/skcms-BSD-3-Clause.txt`, `LICENSES/VulkanMemoryAllocator-MIT.txt`; the package also carries them and `AUTHORS` in `documentation/skia`. A release ships the three texts with this list and on the Licenses tab of About. No source offer is required. Skia's licence does not allow the names of Google or the contributors to be used to endorse or promote R5.

### PDFium (in the PDF translator)

PDFium, branch `chromium/8206`, commit `9469fd74d12d2ed03cbbf600962d95cb032bf7b9` (4 Dec 2026), built from R5's recipe `distro/pdfium` into the build-only package `pdfium_devel-8206.0-2` (`libpdfium.a` and its public headers). It is linked statically into `/system/add-ons/Translators/PDFTranslator` and nowhere else; the package itself is never installed in the image. Built with its AGG renderer; V8 (JavaScript), XFA forms, Skia, partition_alloc, brotli and the Rust codecs are left out. FreeType, ICU, zlib, libpng and libjpeg-turbo are the system's (Haiku packages, credited above). The licence report: `docs/PDFIUM-LICENSE-REPORT.md`.

| Piece | Project | License |
|---|---|---|
| PDFium | pdfium.googlesource.com/pdfium ("Copyright 2014 The PDFium Authors" in `LICENSE`; see `AUTHORS`) | BSD-3-Clause |
| Anti-Grain Geometry 2.3, PDFium's copy | `third_party/agg23` ("Copyright (C) 2002-2005 Maxim Shemanarev (McSeem)") | AGG 2.3 notice (`LicenseRef-AGG-2.3`; PDFium's README calls it MIT) |
| Little CMS 2.19.1, PDFium's copy | `third_party/lcms` ("Copyright (c) 2023 Marti Maria Saguer") | MIT |
| OpenJPEG 2.5.4, PDFium's copy | `third_party/libopenjpeg` (Université catholique de Louvain (UCL), Belgium, and the other OpenJPEG authors, 2002-2014 and later) | BSD-2-Clause |
| Abseil | chromium.googlesource.com/chromium/src/third_party/abseil-cpp, commit `56722f9eb6` ("Copyright 2017 The Abseil Authors" in its files) | Apache-2.0 |
| Highway | google/highway, commit `2607d3b5b0` ("Copyright 2020 Google LLC" in its files) | Apache-2.0 |
| libyuv | libyuv, commit `1e2e3a3599` ("Copyright 2011 The LibYuv Project Authors") | BSD-3-Clause, with its patent grant (`PATENTS`) |
| fast_float 8.3 | fastfloat/fast_float, commit `42f254836e` ("Copyright (c) 2021 The fast_float authors"), header only | MIT (offered as MIT, Apache-2.0 or BSL-1.0; R5 takes MIT) |
| dragonbox 1.1.3 | jk-jeon/dragonbox, commit `beeeef91cf` ("Copyright 2020-2025 Junekey Jeon"), header only | BSL-1.0 (offered as Apache-2.0 WITH LLVM-exception or BSL-1.0; R5 takes BSL-1.0) |
| HarfBuzz 14.2.0 (font subsetting) | the release Writan uses, `distro/third_party/harfbuzz` | MIT-Modern-Variant |

R5 changes: `distro/pdfium/patches/` (`build-haiku-is-linux.patch` and `build-gcc13-c2x.patch` in Chromium's `//build`, `pdfium-allocator-compare-const.patch` in PDFium) and the GN files in `distro/pdfium/gn`, all listed in `distro/pdfium/COMPAT.md`. The licence texts, unmodified: `LICENSES/PDFium-BSD-3-Clause.txt`, `LICENSES/AGG-2.3.txt`, `LICENSES/lcms2-MIT.txt`, `LICENSES/OpenJPEG-BSD-2-Clause.txt`, `LICENSES/abseil-Apache-2.0.txt`, `LICENSES/highway-Apache-2.0.txt`, `LICENSES/libyuv-BSD-3-Clause.txt`, `LICENSES/libyuv-PATENTS.txt`, `LICENSES/fast_float-MIT.txt`, `LICENSES/BSL-1.0.txt`, and HarfBuzz's `distro/third_party/harfbuzz/COPYING`; the package also carries them in `documentation/pdfium`. No source offer is required. The BSD licences of PDFium, libyuv and OpenJPEG do not allow the names of Google, Foxit or the contributors to be used to endorse or promote R5.

### Realtek card readers (OpenBSD rtsx)

Location: `distro/kernel/src/add-ons/kernel/busses/mmc/rtsx`, installed as `busses/mmc/rtsx` in the system package.

`rtsx.cpp`, `rtsxreg.h` and `rtsxvar.h` are from OpenBSD rtsx(4) (`sys/dev/ic/rtsx.c` 1.22, `rtsxreg.h` 1.5, `rtsxvar.h` 1.6, and the device list and flags of `sys/dev/pci/rtsx_pci.c` 1.16). Copyright (c) 2006 Uwe Stuehler, Copyright (c) 2012 Stefan Sperling. License: ISC, the notice is kept in each file:

> Permission to use, copy, modify, and distribute this software for any purpose with or without fee is hereby granted, provided that the above copyright notice and this permission notice appear in all copies.
>
> THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

The R5 lines in those files, and the RTS5228 part and Haiku attachment beside them, are copyright 2026 R5OS Contributors, MIT. The RTS5228 part contains no Linux code (clean room, `docs/LICENSING.md`).

### NTFS file system (ntfs-3g)

Location: `haiku/src/add-ons/kernel/file_systems/ntfs` at build time, with R5's updated files copied from `distro/rest/src/add-ons/kernel/file_systems/ntfs`; installed as the kernel add-on `file_systems/ntfs` in the regular and the minimum image (Haiku's `minimum` image definition, `SYSTEM_ADD_ONS_FILE_SYSTEMS`).

`libntfs/`, `lowntfs.c`, and the upstream utility files (`utils.c`, `mkntfs.c`, `attrdef.c` and `sd.c`) are from the NTFS-3G project (originally Linux-NTFS), https://github.com/tuxera/ntfs-3g. R5 updated the built `libntfs` files and the upstream-changed utility sources (`utils.c` and `mkntfs.c`) to NTFS-3G 2026.11.30 (upstream tarball sha256 `ef7162b8a94dc1a718d6e1e035345ae5ab96e8fa662b08ffccf06dd46baded43`) while carrying over Haiku's kernel adaptations. The unchanged `attrdef.*`, `sd.*`, `boot.h` and `utils.h` utility files are identical to the upstream 2026.11.30 files. `boot.c` is Haiku's own boot-sector data file, not upstream's GPL-3.0-or-later `boot.c`; it and Haiku's device-interface files remain local adaptations. License: the NTFS-3G-derived files are GPL-2.0-or-later ("either version 2 of the License, or (at your option) any later version", in each file header). Copyright holders named in those headers include Anton Altaparmakov, Szabolcs Szakacsits, Richard Russon, Yura Pakhuchiy, Yuval Fledel, Erik Larsson, Lode Leroy, Erik Sornes and Jean-Pierre Andre; each file lists its own. Haiku's `kernel_interface.cpp` is MIT (Haiku, Inc., 2021), but it is linked with `libntfs.a` and `utils.c` into one add-on, so the add-on as shipped is GPL-2.0-or-later. The disk system add-on `disk_systems/ntfs` (`NTFSAddOn.cpp`, `InitializeParameterEditor.cpp`, MIT) does not link that library.

The image already ships the unmodified GNU GPL version 2 text as `GNU GPL v2` in the Haiku package's `data/licenses` (`haiku/data/system/data/licenses/GNU GPL v2`). A release must also offer the corresponding source of this add-on for that exact build; it is in this repository under the path above. Not a file-by-file audit of the add-on.

### GNU coreutils

Location: built from the unmodified GNU coreutils 9.11 tarball plus HaikuPorts' patchset (haikuports commit `3cf2696a2dae`, the coreutils-9.11-2 recipe) by `distro/coreutils/build-coreutils.sh`; installed in `/boot/system/bin` by the package `coreutils-9.11.r5.1-1`, which replaces HaikuPorts' coreutils-9.11-2 in the image. It is a GitHub Release asset of this repository (tag `pkg-coreutils-9.11.r5.1-1`) pinned by sha256 in `distro/packages/packages.sha256`.

GNU coreutils, https://www.gnu.org/software/coreutils/, tarball sha256 `394024eda0a5955217ceda9cd1201e65dc8fa3aa29c2951135a49521d57c3cc3`. License: GPL-3.0-or-later. Copyright Free Software Foundation, Inc. (the package names the years from `src/uname.c`). HaikuPorts' patches are by the HaikuPorts contributors named in each patch and are under the same licence as the files they change. The only R5 difference is a configure cache variable (`gl_cv_host_operating_system=R5`), so `uname -o` prints R5; no source file is changed by R5. Text: `LICENSES/GPL-3.0-or-later.txt`; the package carries it as `data/licenses/coreutils`. The source tarball and the patchset are published in the same GitHub Release as the package. No R5 code is linked into these programs.

### ntfsresize (installer)

Location: built from the unmodified NTFS-3G 2026.11.30 tarball by `distro/ntfsresize/build-ntfsresize.sh`; installed as `/boot/system/bin/ntfsresize` by the package `ntfsresize`, regular image. The installer starts it to make room for R5 next to Windows.

ntfsresize and the libntfs-3g it is linked with (static) are from the NTFS-3G project (originally Linux-NTFS), https://github.com/tuxera/ntfs-3g, tarball sha256 `ef7162b8a94dc1a718d6e1e035345ae5ab96e8fa662b08ffccf06dd46baded43`. License: GPL-2.0-or-later. Copyright 2002-2006 Szabolcs Szakacsits, 2002-2005 Anton Altaparmakov, 2002-2003 Richard Russon, 2007 Yura Pakhuchiy, 2011-2018 Jean-Pierre Andre, and the authors named in each libntfs-3g file. Text: `LICENSES/GPL-2.0-or-later.txt`; the package carries it as `data/licenses/ntfs-3g`. The source tarball is published in the same GitHub Release as the package. The installer's own code (`NtfsResize.cpp`, MIT) only starts the program and reads what it prints.

### TimGM6mb (sounds for MIDI music)

Location: `/boot/system/data/synth/TimGM6mb.sf2`, from the HaikuPorts package `timgmsoundfont-2011.12.11-1`, regular image. The Midi Kit's software synthesizer reads it.

TimGM6mb, a General MIDI sound font. Copyright 2004 Tim Brechbill, 2010 David Bolton; packaged for Haiku by Pete Goodeve (2011). License: GPL-2.0-only. The package names "Public Domain"; Debian's copyright file and the MuseScore handbook give GPL version 2, and quote the author that some samples are his own and the others are in the public domain or under the GPL. R5 follows the stricter statement. The text: `LICENSES/GPL-2.0-or-later.txt` (the same GPL version 2 text), on the image in `/boot/system/data/licenses/GNU GPL v2`. The sound font is the form in which it is edited, so the file is its own source.

### AMD Display Core (libr5display_amd.so)

Location: built from Linux 7.2.11 (`drivers/gpu/drm/amd/display`, commit `a2de78ee6ed8bf8cd99d177c74865a6e8c3cb6ea`), fetched unmodified by `distro/display/amd/fetch-dc.sh`. The 199 files built for DCN 2.1 are listed in `distro/display/amd/sources-dcn21.txt`. They are linked with R5's own glue (`distro/display/amd`, MIT, R5OS Contributors) into `/system/lib/libr5display_amd.so` in the regular and the minimum image. It is used only when the radeon_hd setting `display_core` is on (`docs/DISPLAY-CORE.md`).

| Piece | Copyright | License |
|---|---|---|
| Display Core, DML, DMUB service, BIOS parser, infoframes (`dc/`, `dmub/`, `modules/info_packet`) | Advanced Micro Devices, Inc., 2012–2026 (each file names its years) | MIT: the AMD permission text in 194 files, `SPDX-License-Identifier: MIT` in 5 |
| AMD register and AtomBIOS headers (`drivers/gpu/drm/amd/include`, `amdgpu/ObjectID.h`), compile time | Advanced Micro Devices, Inc.; `atom-types.h` Red Hat Inc. 2008 | MIT |
| `include/drm/display/drm_dp.h`, compile time | Keith Packard, 2008 | permissive notice in the file (HPND style) |
| `include/drm/display/drm_dsc.h`, `drm_hdcp.h`, compile time | Intel Corp. 2018; Google, Inc. 2017 | MIT |
| `include/linux/hdmi.h`, compile time | Avionic Design GmbH, 2012 | MIT |

No GPL file of the Linux tree is compiled or copied; Linux's own glue (`amdgpu_dm`) is not used. The licence text, unmodified: `LICENSES/AMD-Display-Core-MIT.txt`. A release ships it with this list. No source offer is required. AMD does not endorse R5.

### Writan and the Document Kit

Writan, the R5 word processor, and its translators (`docs/WRITAN.md`). Writan, `libr5doc.so` and the translators' own code are MIT, copyright 2026 R5OS Contributors. Nothing GPL, LGPL or MPL is compiled in.

| Piece | Project | License |
|---|---|---|
| `distro/third_party/harfbuzz` (static, in Writan) | HarfBuzz 14.2.0, text shaping. Copyright holders in its `COPYING` and `AUTHORS`; `src/COPYING.ms-use` Microsoft | MIT-Modern-Variant; MIT for `COPYING.ms-use` |
| ICU (linked, `icu` build feature) | Unicode, Inc. and others | Unicode-3.0 |
| `distro/third_party/pugixml` (static, in the ODT and DOCX translators) | pugixml 1.15, Copyright (c) 2006-2025 Arseny Kapoulkine | MIT |
| `distro/third_party/miniz` (static, in the ODT and DOCX translators and the zip add-on of the Archive Kit) | miniz 3.0.2, Copyright 2013-2014 RAD Game Tools and Valve Software, Copyright 2010-2014 Rich Geldreich and Tenacious Software LLC | MIT |
| ZIP local headers in the ODT writer, the `mc:AlternateContent` fallback rule in the DOCX reader, and Writan's AutoCorrect (the built-in replacement list, the rules for when a word is replaced, and smart quotes) | [WordCraft](https://github.com/storytold/wordcraft) commit `2d9790c3743bd565f8708f85b448b69c93a739bd` (4 Dec 2026). MIT chosen from MIT OR Apache-2.0. Copyright (c) 2026 ArtCraft Team and the WordCraft contributors. Translated from `crates/validate/tests/common/raw_zip.rs`, the choice/fallback rule in `crates/docx/tests/it/fixtures.rs`, and `engine/src/cmd/tools/autocorrect.rs`, `typing.rs` and `text/autoformat.rs` (Writan `AutoCorrect.cpp`, round 7). Round 8, equations: `crates/doc/src/math_edit.rs` (the Document Kit's `EquationEdit.cpp` and private `EquationEdit.h`), `crates/layout/src/math.rs` and `math/` (Writan `EquationLayout.cpp`, on HarfBuzz's MATH table reader), `crates/engine/src/math_gallery.rs` (Writan `EquationGallery.cpp`), and the typing and form rules of `crates/engine/src/cmd/equation.rs` (Writan `PageView.cpp`). No Rust, and no WordCraft brand, fonts or UI. Text: `LICENSES/WordCraft-MIT.txt` | MIT |
| Parts and markup kept as read, Word settings merge, watermark, right-to-left paragraphs, ODT list labels and row heights, the ODT table-of-contents entry template, and floating pictures (wrap, place, the outline Tight wrapping follows) in the DOCX and ODT translators and Writan's layout | [craft-libs](https://github.com/storytold/craft-libs) commit `5299d8d97dc04648dff735d1bd6f60bd18f10b35`, the commit WordCraft pins (4 Dec 2026). MIT chosen from MIT OR Apache-2.0. Copyright (c) 2026 ArtCraft Team and the craft-libs contributors. Translated from `crates/docx/src/read/embed.rs`, `read/story/vml.rs`, `write/settings_merge.rs`, `write/watermark.rs`, `write/bidi.rs`, `crates/odf/src/text/kept.rs`, `styles.rs`, `writer.rs`, `writer/tables.rs`, `writer/drawing.rs`, `body/drawing.rs`, `frames.rs`, `crates/docx/src/read/story/drawing.rs`, `write/story/drawing.rs` and `crates/wordmodel/src/kept.rs`, `settings.rs`, `bidi.rs`, `wrap.rs` (round 7); `crates/math/src/math.rs`, `math_tree.rs`, `math_linear.rs`, `math_symbols.rs`, `symbol_fonts.rs`, `omml.rs`, `omml/read.rs`, `mathml.rs` and `crates/odf/src/text/formula_size.rs` (the Document Kit's `Equation*.cpp`, round 8). No Rust or Cargo, and no brand, fonts, assets or UI. Text: `LICENSES/craft-libs-MIT.txt` | MIT |
| `distro/fonts/noto`: Noto Sans Arabic 2.013 and Noto Sans Hebrew 3.001, Regular and Bold, and Noto Sans Math 3.000 Regular (Writan's equations, round 8), unmodified | Copyright 2022 The Noto Project Authors | OFL-1.1 |
| Settings page icons in `distro/apps/writan/Writan.rdef` (`File_Text`, `Document_Save`, unmodified HVIF; `Document_Save` from `darealshinji/haiku-icons`) | Copyright 2007-2026 Haiku, Inc. | MIT |
| Document icons for text, RTF, ODT and DOCX files (`distro/mime_db`, `distro/artwork/writan-document-*.hvif`): Haiku's PDF document icon without its flag, with an R5 label | Copyright Haiku, Inc.; label 2026 R5OS Contributors | MIT |
| Icon of `.hpkg` packages (`distro/mime_db/application/x-vnd.haiku-package`): the three blocks of Haiku's application icon in front of R5's box | Copyright Haiku, Inc.; box 2026 R5 Operating System Contributors | MIT |
| Icons of archives (ZIP, 7Z, RAR and nine others, `distro/mime_db/application`): Haiku's folder in a color, with R5's letters | Copyright Haiku, Inc.; letters 2026 R5 Operating System Contributors | MIT |
| Icons of Backgrounds and Input: R5's drawings with the brush of Haiku's Backgrounds icon and the mouse of Haiku's Input icon | Copyright Haiku, Inc.; the rest 2026 R5 Operating System Contributors | MIT |
| Icons of app_server, input_server, net_server and keystore_server: R5's server with the blocks of Haiku's program icon, the mouse of Haiku's Input icon, the globe of Haiku's net_server icon and the padlock of Haiku's keystore_server icon | Copyright Haiku, Inc.; the rest 2026 R5 Operating System Contributors | MIT |

Each project's license text ships next to its files (`COPYING`, `LICENSE.md`, `LICENSE`, `OFL-NotoSansArabic.txt`, `OFL-NotoSansHebrew.txt`), and each folder has a `README.R5.md` with version, archive and SHA-256. The fonts are installed in `/system/data/fonts/ttfonts` with their OFL texts. Writan's own program icon (`distro/artwork/writan-icon.hvif`, since 20 Dec 2026) is R5 work, MIT; the earlier tile (`distro/artwork/writan-icon.svg`) is R5 artwork, GPL-3.0-or-later. Writan's About window names HarfBuzz, ICU, pugixml and miniz. No source offer is required.

### Spelling Kit dictionaries and hyphenation patterns

The Spelling Kit (`libr5spell.so`, `distro/spelling`) is R5's own code, MIT, copyright 2026 R5 Operating System Contributors. It reads the documented Hunspell and TeX pattern formats; no Hunspell or Hyphen code is compiled in or was used. The data files below are shipped unmodified in `/boot/system/data/spelling` and `/boot/system/data/hyphenation`, each with its licence file in a `licenses` folder next to it. Loading them does not change the licence of the kit or of the programs that use it. Details and versions: `distro/spelling/data/README.md`.

| Data | Project | License |
|---|---|---|
| `en_US`, `en_GB` (`en_GB-ise`) | SCOWL 2026.02.25, Copyright 2000-2026 Kevin Atkinson; affix file after Ispell, Copyright 1993 Geoff Kuenning | SCOWL licence (MIT-like); BSD for the affix file |
| `nl_NL` | OpenTaal 2.20.19, Stichting OpenTaal | BSD-3-Clause (chosen of BSD-3-Clause or CC-BY-3.0) |
| `fr_FR` ("toutes variantes") | Grammalecte 7.7, Olivier R. and contributors | MPL-2.0; the files are their own source form; licence text `LICENSES/MPL-2.0.txt` and in the image as `MPL v2.0` |
| `hyph-en-us` | hyph-utf8, Copyright 1990, 2004, 2005 Gerard D.C. Kuiken | permissive (copying and distribution permitted with the copyright notice) |
| `hyph-en-gb` | hyph-utf8, Copyright 1992, 1996, 2005, 2016 Dominik Wujastyk, Graham Toal | MIT |
| `hyph-nl` | hyph-utf8, Copyright 1996 Piet Tutelaers | MIT |
| `hyph-fr` | hyph-utf8, Copyright 1994-2002 Daniel Flipo, Bernard Gaulle, 2016 Arthur Reutenauer | MIT |
| `hyph-de-1996` | hyph-utf8, Copyright (c) 2013-2024 Stephan Hennig, Werner Lemberg, Günter Milde, Sander van Geloven, Georg Pfeiffer, Gisbert W. Selke, Tobias Wendorf, Keno Wehr | MIT |

## Project documents

### Contributor Covenant

Location: `CODE_OF_CONDUCT.md`. Not part of the image.

| Piece | Project | License |
|---|---|---|
| Code of conduct | Contributor Covenant, version 2.1 (https://www.contributor-covenant.org/version/2/1/code_of_conduct.html). Unmodified apart from the contact for reports. | CC-BY-4.0 |

The attribution is the last section of the file itself. The license text is `LICENSES/CC-BY-4.0.txt`. The website repository carries the same file.

### Interface skill from air/OS

Location: `.claude/skills/r5-native-ui/`. Instructions for coding agents, not part of the image.

| Piece | Project | License |
|---|---|---|
| Rules for menus, alerts, keyboard, threads and layout, and the order of the checklist | air/OS skills (https://github.com/airos-works/airos-skills), `skills/airos-native-ui` at commit `39c6f7599`, Copyright (c) 2026 The air/OS contributors. Shortened and rewritten for R5; its icon and touch skills are not used. | MIT |

## Built outside this repository, not in the image

### VirtualBox Guest Additions 7.2.22

Oracle VirtualBox 7.2.22 Haiku additions. License: GPL-3.0-only. Some IPRT files are GPL-3.0-only OR CDDL-1.0; we take the GPL-3.0-only choice. The Oracle tarball is not in git. The R5 build fixes are `distro/vbox-guest/virtualbox-7.2.22-r5os.patch`. The binaries are not in git. The daily image installs them, plus the unmodified GNU GPL version 3 and that source, at `/boot/system/non-packaged/data/licenses/virtualbox`. They are not MIT.

The “or later” name on `LICENSES/GPL-3.0-or-later.txt` is the grant for the R5 artwork. It is not added to the VirtualBox sources. Haiku’s MIT notices stay on the Haiku files. See `docs/LICENSING.md` and `distro/vbox-guest/README.md`.

### OpenGL stack on the image

Location: GitHub Release assets of this repository (tag `pkg-<name>-<version>`), pinned by sha256 in `distro/packages/packages.sha256`; not stored in git since 26 Nov 2026. Copied onto the image after jam. Mesa 22.0.5 is removed from that image.

| Piece | Project | License |
|---|---|---|
| `libglvnd` 1.7.0 (`libGL.so.1`) | NVIDIA, 2013 | MIT |
| Mesa 26.3.2 llvmpipe (`libEGL_mesa.so.0`) and Lavapipe | Brian Paul and others | MIT |
| `libLLVM.so.21.1` only | University of Illinois at Urbana-Champaign, 2003-2025 | Apache-2.0 with LLVM exception |
| Vulkan loader 1.4.367 | The Khronos Group Inc. R5 builds revision 2 and adds the view-surface lines. | Apache-2.0. `vulkan_r5.h` in the same package is MIT (R5OS Contributors, 2026). |
| vulkaninfo 1.4.367 (`vulkan_tools`) | The Khronos Group Inc., Valve Corporation, LunarG, Inc., RasterGrid Kft. | Apache-2.0 |

The LLVM license text shipped inside the runtime package is `LICENSES/Apache-2.0-with-LLVM-exception.txt`. These packages were not audited file by file. This is CPU drawing, not the graphics chip.

The view-surface file in Lavapipe, `wsi_common_haiku.cpp`, is R5's own code, MIT, copyright 2026 R5OS Contributors. The same Mesa 26.3.2 build also ships RADV (`libvulkan_radeon.so`), Lavapipe and Zink. `src/amd/vulkan/radv_device.c` is SPDX MIT, copyright 2016 Red Hat and Bas Nieuwenhuizen, and says it is based in part on ANV, copyright 2015 Intel Corporation. `src/gallium/frontends/lavapipe/lvp_device.c` is MIT, copyright 2019 Red Hat. `src/gallium/drivers/zink/zink_context.c` is MIT, copyright 2018 Collabora Ltd. Mesa's `docs/license.rst` says the core is MIT and that individual files can differ. These three files were read. The same build also makes ANV, the Intel Vulkan driver (`libvulkan_intel.so`, package `mesa_anv`); `src/intel/vulkan/anv_device.c` is MIT, copyright 2015 Intel Corporation. The packages were not audited file by file.

libdrm 2.4.134 is built in this tree and installed as `libdrm.so.2` and `libdrm_amdgpu.so.1`. `xf86drm.c` is MIT, copyright 1999 Precision Insight, Inc. and 2000 VA Linux Systems, Inc. `amdgpu/amdgpu.h` is MIT, copyright 2014 Advanced Micro Devices, Inc. `data/amdgpu.ids` ships unmodified. Its first lines are a syntax comment and `1.0.0`. They name no copyright holder. The libdrm tree was not audited file by file.

`distro/graphics/libdrm-r5/xe_drm.h` is `include/drm-uapi/xe_drm.h` of Mesa 26.3.2, unchanged: the calls of Intel's driver `xe`, which libdrm 2.4.134 does not have. MIT, copyright 2023 Intel Corporation. It is only compiled into libdrm, not installed.

### Manrope

Location: `distro/fonts/manrope`. Installed on the image at `data/settings/fonts` and loaded by Settings only.


| Piece | Project | License |
|---|---|---|
| `manrope-regular.ttf`, `manrope-bold.ttf` | Manrope, Mikhail Sharanda, 2018. Mirko Velimirovic and Mikhail Sharanda made the variable family in 2019. These two files are the unmodified static fonts from `googlefonts/manrope`. | OFL-1.1 |

Copyright line in the font's license file: Copyright 2018 The Manrope Project Authors (https://github.com/googlefonts/manrope). No Reserved Font Name is declared after that line. The files are not modified, so the name stays Manrope. `OFL.txt` and `FONTLOG.txt` ship next to the fonts. The SPDX text is `LICENSES/OFL-1.1.txt`. The same files are installed under `data/fonts/ttfonts`. app_server uses Manrope Regular and Bold as the default plain and bold fonts when the user has not saved a font choice. The fixed font stays Noto Sans Mono. Noto Sans remains the fallback if Manrope is missing.

### MediaTek MT7921 firmware

Location: `distro/firmware/mediatek`. Installed at `system/non-packaged/data/firmware/mt7922wifi/` (Wi-Fi) and `system/non-packaged/data/firmware/h2generic/` (Bluetooth), each with `LICENCE.mediatek`.

| Piece | Project | License |
|---|---|---|
| `WIFI_MT7961_patch_mcu_1_2_hdr.bin` (version 20260224110909a), `WIFI_RAM_CODE_MT7961_1.bin` (20260224110949), `BT_RAM_CODE_MT7961_1_2_hdr.bin` (20260224111243) | MediaTek Inc., via linux-firmware (git.kernel.org, 12 Nov 2026) | `LICENCE.mediatek` (`LicenseRef-LICENCE.mediatek`) |
| `BT_RAM_CODE_MT7961_1a_2_hdr.bin` (20260224111231, the MT7920 "flavor" of the same release) | MediaTek Inc., via linux-firmware commit `546a25acc8e8a05d48821e3baefdb9fa2cd20730` (git.kernel.org, 15 Dec 2026) | `LICENCE.mediatek` (`LicenseRef-LICENCE.mediatek`) |

The blobs are unmodified. sha256 starts: `WIFI_MT7961_patch_mcu_1_2_hdr.bin` `a276c06c2b772adb`, `WIFI_RAM_CODE_MT7961_1.bin` `b94217a951518a9c`, `BT_RAM_CODE_MT7961_1_2_hdr.bin` `7a440a0f7404c73a`, `BT_RAM_CODE_MT7961_1a_2_hdr.bin` `671d18fd594a73bc` (full: `671d18fd594a73bc4747c1922b17271878c8bb26fa8fd122238e797d52e337e9`). MediaTek allows use and redistribution with devices that contain MediaTek chipsets, but not in a form that would require the files themselves to be covered by the GPL or LGPL. R5 ships them as separate files that the drivers read at run time, the same way as the AMD firmware. This is not an open-source license. The text is `LICENSES/LICENCE.mediatek`. MediaTek does not endorse R5.

### Cirrus CS35L41 speaker firmware

Location: `distro/firmware/cirrus`, installed unmodified in `system/non-packaged/data/firmware/cirrus` on the regular image together with `LICENSE.cirrus`, plus a symlink `cs35l41-dsp1-spk-prot-103c8a29.wmfw` to the program. The cs35l41 driver loads them only when its settings say `cs35l41_firmware true`.

| Piece | Project | License |
|---|---|---|
| `halo_cspl_RAM_revB2_29.63.1.wmfw` (playback 6.61.1, release 29.63.1), four `cs35l41-dsp1-spk-prot-103c8a29-spkid*.bin`, four `cs35l41-dsp1-spk-cali-103c8a29-spkid*.bin` | Cirrus Logic, via linux-firmware (`gitlab.com/kernel-firmware/linux-firmware`). The wmfw and the prot bins are on that tree's main. The cali bins are from commit `9f47713653` (HP consumer laptops) and are not separate files on that main. | Cirrus Logic firmware agreement (`LICENSE.cirrus`) |

The blobs are unmodified. On this ENVY (ACPI `CSC3551`, subsystem `103C8A31`, Windows config `CONF_0252`) they are the same bytes as the Windows driver `csaudioext`: the wmfw is `halo_cspl_RAM_revB2_29.63.1.wmfw`, and the `103C8A29_211103` tunings match spkid 0 or 1, left (`A0`) or right (`A1`), with `_cal` for the calibration bin. sha256: wmfw `c11cb3e25825c673a955a3519370ad77fbcd8bcf68808e8e34140a70caefcec4`, prot spkid0 l0 `119725a44103865c9f83283b6d7f82d7979db5a2ea943fe95b3efa58d7adec0b`, r0 `59c2e439ff12c78b355da6bfe91ce36ce4be9d5144e2e06af7e0108ac5a8796b`, spkid1 l0 `f99008ec0a9c50470e7fedcf31786a31664171b4ccc1a3e2bdd7bb0d6bf56e2d`, r0 `18636548a651ddf39e74c65bba738b9cd0c71c19c9fce6468c6cf094b286f934`, cali spkid0 l0 `5b927b28e587f42774f5949582b53f5f2399af3899ddc0fbf059ebeba62b9c91`, r0 `37a472da1dbcece7c9938cc09a2e8c186e2ae8080c7d31d394682b0586f701c5`, spkid1 l0 `0af356009cf503159e34ecbcfba28ce305afb040068c7ca5741cb53993148e9a`, r0 `a17badce983bfdce7f4773ddb14471224342452a22ef3ab64f9ef826ecfbdd5a`. Cirrus allows redistribution only complete and unmodified, only for use with Cirrus Logic semiconductor devices, and only with this agreement beside the files. This is not an open-source license. There is no source offer. The text is `distro/firmware/cirrus/LICENSE.cirrus`. The Windows diagnostic wmfw and `103C8A29_211103_diag.bin` are not in that publication and are not included. Cirrus Logic does not endorse R5.

### Intel Bluetooth loader and firmware

The Intel Bluetooth loader `bt_firmware` (`distro/bluetooth/bt_firmware`) and its hook in `bluetooth_server` (`distro/bluetooth/server/ControllerFirmware.cpp` and `.h`, and the setup thread in `DeviceManager::AddDevice()`) are from air/OS (`github.com/airos-works/haiku`), copyright 2026 Haiku, Inc., written by jmgasper. License: MIT. They are not relicensed. Commits: `4ba582512b3ab95535530ceaa08c8e4291993dc6` (the loader), `1c765e2802` (an Intel Reset and one more try after a failed download) and `224e784bc9` (the server runs `bt_firmware` before it opens a new controller), at air/OS `4236e95d9f52d9414368112a37276b124132160a`. The air/OS files say they follow the behaviour of Linux `btintel.c` (GPL-2.0-only): command numbers, file names and the order of the steps. air/OS does not say whether code was translated; R5 takes them on the same terms as `h2mediatek` and did not review them line by line against Linux.

R5 changes, all MIT, in SPDX snippets: only the Intel half is taken (the Realtek parts of `bt_firmware` and its host test are left out, because `h2realtek` loads Realtek radios), the server logs to the syslog, and the Jamfile builds the Intel files only.

Firmware: `distro/firmware/intel-bt`. Installed at `system/non-packaged/data/firmware/intel/` with `LICENCE.ibt-firmware`, on the regular and the minimum image.

| Piece | Project | License |
|---|---|---|
| `ibt-19-0-4.sfi` (801412 bytes) and `ibt-19-0-4.ddc` (9 bytes), version `BT_Quasar_REL53843_22.180.2607.53843`, for the Intel AX201 (variant 19). The image adds linux-firmware's WHENCE links `ibt-19-0-0`, `-0-1`, `-0-3`, `-16-4`, `-32-0`, `-32-1`, `-32-4`, `-240-1` and `-240-4` (`.sfi` and `.ddc`) to these two files | Intel Corporation, via linux-firmware (gitlab.com/kernel-firmware/linux-firmware, commit `7d1d3d659ed51dc821c846aefa2fff66e988dca2`, fetched 12 Dec 2026) | `LICENCE.ibt-firmware` (`LicenseRef-LICENCE.ibt-firmware`) |

The blobs are unmodified. sha256: `ibt-19-0-4.sfi` `2e6a2027b9eeb3aa94255f10752bb828077739104b8be6769c7500322edddfd6`, `ibt-19-0-4.ddc` `fe272982577efdc289cfe3e8bedafca607c0b7d6c9df1aab1880e22ef930d077`. Copyright 2014 Intel Corporation. Intel allows redistribution and use in binary form without modification, if the copyright notice and the disclaimer are reproduced in the documentation, and forbids using its name to endorse a product and any reverse engineering, decompilation or disassembly. `bt_firmware` reads the file headers and sends the file as it is. The licence also grants a limited patent licence for use with an operating system under an OSI-approved licence. This is not an open-source licence. The text is `LICENSES/LICENCE.ibt-firmware`. Intel does not endorse R5.

### Realtek RTL8761CU Bluetooth firmware

Location: `distro/firmware/realtek`. Installed at `system/non-packaged/data/firmware/h2generic/` with `LICENCE.rtlwifi_firmware.txt`, in the regular image. It is the patch for the ASUS USB-BT600 dongle (USB `0b05:1d70`).

| Piece | Project | License |
|---|---|---|
| `rtl8761cu_fw.bin` (10296 bytes, file version `0x4618d3f3`), `rtl8761cu_config.bin` (11 bytes) | Realtek Semiconductor Corporation, via linux-firmware (git.kernel.org, commit `35e542439e8aaca81fa1527fe3887afbb68a6779`, "rtl_bt: Add firmware and config files for RTL8761CUV"; fetched 17 Nov 2026) | `LICENCE.rtlwifi_firmware.txt` (`LicenseRef-LICENCE.rtlwifi_firmware.txt`) |

The blobs are unmodified. sha256: `rtl8761cu_fw.bin` `525bfa5ab9a3ed74b788f9ac494467c522a436c1bc5290ebcb05c7f920533c09`, `rtl8761cu_config.bin` `3142c2732470e4edcdb68edf58cc505b581e38d56b3ec09c64eddcb1d5099507`. Copyright (c) 2010, Realtek Semiconductor Corporation. Realtek allows redistribution and use in binary form without modification, if the copyright notice and the disclaimer are reproduced in the documentation, and forbids using its name to endorse a product and any reverse engineering, decompilation or disassembly. R5 only reads the file headers (signature, patch table, trailer), never the code inside. The licence also grants a limited patent licence for use with an operating system under an OSI-approved licence. This is not an open-source licence. The text is `LICENSES/LICENCE.rtlwifi_firmware.txt`. Realtek does not endorse R5.

### FreeBSD rtlbtfw

The Realtek loader in `h2generic` (`h2realtek.cpp`, `h2rtkfw.h`) is R5's own MIT code, written from the protocol and file format of FreeBSD's `usr.sbin/bluetooth/rtlbtfw`. Two of its tables, the chip table and the project ids in `h2rtkfw.h`, are FreeBSD's data and are marked as a `BSD-2-Clause` snippet. Copyright (c) 2013 Adrian Chadd, (c) 2019 Vladimir Kondratyev, (c) 2023 Future Crew LLC. License: BSD-2-Clause, text in `LICENSES/rtlbtfw-BSD-2-Clause.txt`. No GPL source (Linux `btrtl`, `btusb`) was read.

### FreeBSD amdsmu

The part of S0ix for AMD's power controller (`distro/kernel/headers/private/kernel/r5_amd_pmc.h`, `src/system/kernel/arch/x86/r5_s0ix_vendor.cpp`) is R5's own MIT code. The registers, the message numbers and the table of host bridges in `r5_amd_pmc.h` are data of FreeBSD's `sys/dev/amdsmu` (`amdsmu_reg.h`, `amdsmu.h`) and are marked as a `BSD-2-Clause` snippet. Copyright (c) 2025 The FreeBSD Foundation; developed by Aymeric Wibo under sponsorship from the FreeBSD Foundation. License: BSD-2-Clause, text in `LICENSES/amdsmu-BSD-2-Clause.txt`. FreeBSD's structure of the controller's log is not used, because it is marked there as copied from Linux. No Linux source was read.

### AMD CPU microcode

Location: `distro/firmware/amd-ucode`. Installed on the boot volume at `system/non-packaged/data/firmware/amd-ucode/`.

| Piece | Project | License |
|---|---|---|
| `microcode_amd_fam15h.bin`, `microcode_amd_fam16h.bin`, `microcode_amd_fam17h.bin`, `microcode_amd_fam19h.bin`, `microcode_amd_fam1ah.bin` | Advanced Micro Devices, Inc., 2010-2025, via linux-firmware tag `20261019` | AMD microcode license |

The blobs are unmodified. sha256: `microcode_amd_fam15h.bin` `9d4a668410e72a4bdb86dc23e4261eca04daa83456ada02504115223f356981a`, `microcode_amd_fam16h.bin` `e02ad653b39c975d6c52674b50f23727bb6706bab7b4e5b391a4ce229e7ff121`, `microcode_amd_fam17h.bin` `966e4b796ec689c618868d08f8a37f347b0e7bfce4ae9df793e08471d363b7d0`, `microcode_amd_fam19h.bin` `c614d6db8056c5c67a9189b225124127d56990a190305bcb3927d50e132de7dd`, `microcode_amd_fam1ah.bin` `a6b22566f5aac770bdeae5610d417ee35ffd4af13eeaa624a2995f57e2d5b274`. `LICENSE.amd-ucode` is the unmodified AMD text and is installed beside the blobs. Redistribution of the binaries is allowed when that notice stays with them. This is not an open-source license. AMD does not endorse R5.

### Intel CPU microcode

Location: `distro/firmware/intel-ucode`. Installed on the boot volume at `system/non-packaged/data/firmware/intel-ucode/`.

| Piece | Project | License |
|---|---|---|
| `06-1a-04` to `06-dd-01` (97 files, family 06 from Nehalem, Atom from Silvermont) | Intel Corporation, 2018-2021, via `intel/Intel-Linux-Processor-Microcode-Data-Files` release `microcode-20261110` | Intel microcode license |

The files are unmodified (18,821,120 bytes). `LICENSE.intel-ucode` is the unmodified Intel text and is installed beside them; it is also in `LICENSES/`. Redistribution is allowed in binary form without modification, with the copyright notice and disclaimer reproduced. Reverse engineering is not allowed. This is not an open-source license. Intel does not endorse R5.

### AMD Renoir graphics firmware

Location: `distro/firmware/amdgpu`. Installed at `system/non-packaged/data/firmware/amdgpu/`.

| Piece | Project | License |
|---|---|---|
| `renoir_pfp.bin`, `renoir_me.bin`, `renoir_ce.bin`, `renoir_rlc.bin`, `renoir_mec.bin`, `green_sardine_pfp.bin`, `green_sardine_me.bin`, `green_sardine_ce.bin`, `green_sardine_rlc.bin`, `green_sardine_mec.bin`, `green_sardine_mec2.bin`, `green_sardine_dmcub.bin` | Advanced Micro Devices, Inc., 2024, via linux-firmware | AMD GPU microcode license |

The blobs are unmodified. sha256: `renoir_pfp.bin` `0c815572cc466d6c1e608e1d36ab16f35660179e19f0feeabc448b85e8158af4`, `renoir_me.bin` `38574ad3c583f3965cf1c4be84f9d0c3818511781c03733b28f07683061b1189`, `renoir_ce.bin` `b4ea0bf5d589d82ccef52e54536221f094b66b648514b14f03cf4ad50f9a4f72`, `green_sardine_pfp.bin` `94e1474b3c8d422e35661d2d584297d891464c173ebf4ad45536277bdf7bdcdc`, `green_sardine_me.bin` `671af908c8d631e659895d62db2e6bffc1d2c87d6db4c08246be0216f468fb9c`, `green_sardine_ce.bin` `3bba10cff48ec51eb63e78078456596258c9fea2e8b38d91d02be66c0aca70fd`, `green_sardine_dmcub.bin` `1c9d74c58dd14dacd6d4a330dcf9820b2263d6a7d39fa54c826636a797b4b6a8` (version `0x0101002B`, 121,608 bytes, header 1.0). `renoir_rlc.bin` and `green_sardine_rlc.bin` are the same file, `66f4397c2e9d19af245f9da290c8678eb1a51cc815fa7864a9383c2cd0db319d`. `renoir_mec.bin`, `green_sardine_mec.bin` and `green_sardine_mec2.bin` are the same file, `0e4c6712f75af494c3fd70386bc07739cab3aafd77c4fe8efb46c0bc1ae4eba6`. `LICENSE.amdgpu` is the unmodified AMD text and is installed beside them. Redistribution of the binaries is allowed when that notice stays with them. This is not an open-source license. AMD does not endorse R5. Linux loads these through the PSP unless the load type is direct. RLC is header 2.1, ucode `0x3c`, 16896 bytes. PFP, ME, and CE stay header 1.0.

### Firmware for graphics cards (packages)

Made by `distro/gpu-firmware/pack-gpu-firmware.sh`. Installed at `/boot/system/data/firmware/`.

| Piece | Project | License |
|---|---|---|
| `r5_amd_gpu_firmware`: the files of `amdgpu/` and `radeon/` | Advanced Micro Devices, Inc., via linux-firmware `20261224` | `LICENSE.amdgpu`, `LICENSE.radeon`; MIT for 27 old `radeon` files |
| `r5_intel_gpu_firmware`: the files of `i915/` and `xe/` | Intel Corporation, via linux-firmware `20261224` | `LICENSE.i915`, `LICENSE.xe` |

The files are unmodified. `distro/gpu-firmware/firmware.tsv` has the licence and SHA-256 of each one. The licence texts are in the packages and in `distro/gpu-firmware/licenses`.

### Firmware for Intel Wi-Fi cards (package)

Made by `distro/wifi-firmware/pack-wifi-firmware.sh`. Installed at `/boot/system/data/firmware/`. It replaces the HaikuPorts package of the same name.

| Piece | Project | License |
|---|---|---|
| `intel_wifi_firmwares`: 53 files for the drivers `iaxwifi200`, `idualwifi7260`, `iprowifi3945` and `iprowifi4965` | Intel Corporation, via linux-firmware `20261224` and older commits of it | `LICENCE.iwlwifi_firmware`; the older cards have their own texts beside the files |

The files are unmodified, only their names are the ones the drivers ask for. `distro/wifi-firmware/firmware.tsv` has the name, the commit and the SHA-256 of each one. Redistribution is allowed in binary form without modification, with the copyright notice and the disclaimer. Reverse engineering is not allowed. This is not an open-source license. Intel does not endorse R5.

### AMD GFX9 clear-state table

Location: `distro/graphics/src/add-ons/accelerants/radeon_hd/clearstate_defs.h` and `clearstate_gfx9.h`. Compiled into the `radeon_hd` accelerant. Not installed as a separate file.

| Piece | Project | License |
|---|---|---|
| `clearstate_defs.h`, `clearstate_gfx9.h` | Advanced Micro Devices, Inc., 2012 and 2017, via Linux v6.12 `drivers/gpu/drm/amd/amdgpu/` | MIT |

The files are unmodified. sha256 `70eb9f9a57d2cacb2ee2d7b9f17485384019ac03c845ce4bea941acdae137285` and `e885c7f6475efd74e7729688a70992ff9543979363eb029c628bd95627fb34b5`. The permission text stays in each file. AMD does not endorse R5.

### Mesa packet definitions

Location: `distro/graphics/third_party/mesa-25.3.6/src/amd/common/sid.h`. Read by `scripts/check-pm4.py` on the host. Not compiled into the image.

| Piece | Project | License |
|---|---|---|
| `sid.h` | Advanced Micro Devices, Inc., 2011, Mesa 25.3.6 `src/amd/common/sid.h` | MIT |

The file is unmodified. sha256 `ab108b90f8d4443eaf6742f1bf6f4454fc43bd5c9f3373cb1e02f1f0cf5308d3`. The permission text stays in the file. AMD does not endorse R5.

### Shader compiler (build tool)

`glslangValidator` from glslang 16.6.0 (Khronos Group) compiles the compositor's GLSL to SPIR-V on the build host (`scripts/gen-compositor-shaders.sh`). Nothing of glslang is in the image: only SPIR-V generated from R5's own MIT shader source.

| Piece | Project | License |
|---|---|---|
| `glslangValidator` 16.6.0 | KhronosGroup/glslang (Google, Inc., The Khronos Group Inc., and others) | BSD-3-Clause, BSD-2-Clause, MIT, Apache-2.0, NVIDIA and Khronos licences per file; the generated parser `glslang_tab.cpp` is GPL-3.0-or-later WITH Bison-exception-2.2 |

### Monocypher

Location: `distro/security/monocypher/monocypher.c`, `monocypher.h`, and the optional Ed25519 files `monocypher-ed25519.c` and `monocypher-ed25519.h` (8 Dec 2026). Compiled into `libr5security.so` (installed in `/system/lib` on both the regular and minimum images).

| Piece | Project | License |
|---|---|---|
| `monocypher.c`, `monocypher.h` (4.0.2) | Loup Vaillant (`https://github.com/LoupVaillant/Monocypher`, tag `4.0.2`) | BSD-2-Clause OR CC0-1.0 (R5 takes it under CC0-1.0) |
| `monocypher-ed25519.c`, `monocypher-ed25519.h` (4.0.2, `src/optional/`) | Loup Vaillant (same repository and tag) | BSD-2-Clause OR CC0-1.0 (R5 takes it under CC0-1.0) |

All four files are unmodified upstream sources. sha256: `monocypher.c` `02174117935699d418443c75a558a287deb06ef8cf7c1adced61d9047d2f323d`, `monocypher.h` `fcaf6ed771358bb4f40fba016f6518ae86ec02b1b877d2cc35ad92d3a26fd7b3`, `monocypher-ed25519.c` `97d581639dfa72be08a6d57deb7d79b736be001cb416819cab196d22559d242b`, `monocypher-ed25519.h` `3a3035181f991a158d0e1c7567258f0bae8ba0f1f23c5512b4a1db1b3c9730ce`. Source and version record: `distro/security/monocypher/SOURCE.md`. Credited here and in About R5 although CC0-1.0 does not require attribution. The R5 C++ Security Kit wrapper (`distro/security/*.cpp`, `*.h`) is MIT, copyright 2026 R5OS Contributors.

### XZ Embedded (R5 Setup for Windows)

Location: not in this repository. The Windows build of R5 Setup (`windows/setup/CMakeLists.txt`) fetches XZ Embedded from `https://github.com/tukaani-project/xz-embedded.git` at commit `ae63ae3a36ed01724674e8f3d750dc47bf125410` (tag `v2024-12-30`) and compiles its decoder (`xz_crc32.c`, `xz_crc64.c`, `xz_dec_stream.c`, `xz_dec_lzma2.c`) unmodified into `R5Setup.exe`, which unpacks the downloaded R5 image with it. Authors Lasse Collin and Igor Pavlov; 0BSD, as its `COPYING` says. Text: `LICENSES/xz-0BSD.txt`.

| Piece | Project | License |
|---|---|---|
| XZ Embedded decoder | Lasse Collin, Igor Pavlov (tukaani-project/xz-embedded, `v2024-12-30`) | 0BSD |

R5 Setup also compiles Monocypher's `monocypher-ed25519.c` (above) to check the release signature.

### Base of the Linux graphics layer, from air/OS and FreeBSD

Location: `distro/third_party/linux-layer/`. Nothing builds it into an image yet.

`include/lx/` and `src/lock.c`, `sched.c`, `timer.c`, `workqueue.c`, `device.c` and `pci.c`, and `haiku/Haiku.cpp` and `haiku/Pci.cpp`, are from air/OS (airos-works/linux-drm, `haiku/compat`), commit `c3868fd`, copyright 2026 air/OS, MIT. `include/linux/dma-fence*.h` and `src/dma-fence*.c` are from FreeBSD's drm-kmod, commit `649a5d179fe9`, copyright Beckhoff Automation GmbH & Co. KG, BSD-2-Clause. So are `include/linux/dma-buf.h`, `include/linux/sync_file.h` and `src/sync_file.c`, and `src/dma-buf.c`, which is copyright 2016 Matt Macy, BSD-2-Clause. `include/linux/scatterlist.h` is from FreeBSD's `linuxkpi`, commit `a6b40d746b4b`, BSD-2-Clause, copyright 2010 Isilon Systems, Inc., 2010 iX Systems, Inc., 2010 Panasas, Inc., 2013-2017 Mellanox Technologies, Ltd., 2015 Matthew Dillon, 2016 Matthew Macy. The headers stay. R5's changes are in SPDX snippets, MIT; `distro/graphics/linux-layer/README.md` lists them. The files in `distro/graphics/linux-layer/` are R5's, MIT.

### List of registers from AMD's umr

Location: `distro/third_party/umr/`. Nothing builds it into an image yet.

`dcn_4_1_0.reg` is from umr (https://gitlab.freedesktop.org/tomstdenis/umr), commit `5ff3c0504af2`, unmodified. MIT, copyright 2017 Advanced Micro Devices, Inc.; text in `distro/third_party/umr/LICENSE`.

## Not included

The Linux `amdgpu` driver is not imported. The clear-state table above is the only file taken from that tree.

### libharu (Save as PDF)

Location: `distro/print/libharu`, copied to `src/libs/libharu` by `scripts/apply-print-pdf.py`.

libharu 2.4.6 (tag `v2.4.6`, 26 Mar 2026), from https://github.com/libharu/libharu. Copyright (C) 1999-2006 Takeshi Kanno, (C) 2007-2009 Antony Dovgal. License: Zlib (`distro/print/libharu/LICENSE`, `LICENSES/Zlib.txt`). Unmodified; the Chinese, Japanese and Korean predefined fonts and encodings are left out, and `hpdf_config.h` is added (`distro/print/libharu/README.R5.md`, with the archive's SHA-256). Linked statically into the PDF Writer printer driver, with zlib and libpng from the image.

### Epson ESC/P-R (Epson Inkjet printer driver)

Location: `distro/print/escpr`, copied to `src/add-ons/print/drivers/epson_inkjet` by `scripts/apply-print-escpr.py`.

Epson Inkjet Printer Driver (ESC/P-R) for Linux 1.8.10 (`epson-inkjet-printer-escpr`), Copyright (C) Seiko Epson Corporation 2000-2016, (C) AVASYS Corporation 2000-2009. License: GPL-2.0-or-later (`distro/print/escpr/COPYING`, `LICENSES/GPL-2.0-or-later.txt`). The library in `lib/` is unmodified except for one marked change in `epson-escpr-api.c`; `EscprJob.c` is the package's `src/filter.c` rewritten for the driver. R5's driver files around it are MIT; the `Epson Inkjet` add-on as a whole is GPL-2.0-or-later. Details and the archive's SHA-256: `distro/print/escpr/README.R5.md`.

### IPP Everywhere (printer fixes and capabilities)

Location: `distro/rest/src/libs/print/libprint/JobSetupDlg.cpp`; later steps of issue #5254 add the AirPrint driver, the IPP transport and print_server.

Parts of R5's printing code come from IPP Everywhere by Il Felice, https://github.com/ilfelice/IPPEverywhere, commit [`2033b94381daa5d5661f8fcd27211408b083bb9a`](https://github.com/ilfelice/IPPEverywhere/commit/2033b94381daa5d5661f8fcd27211408b083bb9a). Used with the author's agreement of 11 December 2026. License: MIT (`LICENSES/MIT.txt`). Copyright 2026 Il Felice. Taken over so far: two fixes to libprint's print dialog ("all pages" stored as `INT32_MAX`, and "Pages per sheet" read from the menu). The file is Haiku's, MIT, copyright Y. Takagi; the fixes are SPDX snippets with copyright 2026 Il Felice, and the file header names the source.

### PDF Writer (Save as PDF)

Location: `distro/print/pdfwriter`, copied to `src/add-ons/print/drivers/pdf_writer`.

PDF Writer from https://github.com/HaikuArchives/PDFWriter (commit `ec11100d870e967d04fd1b89bc6964beddbe0122`, the source of HaikuPorts `pdfwriter-1.0`). Copyright 2001-2009 Haiku, Inc. and the OpenBeOS authors (Philippe Houdoin, Simon Gauvin, Michael Pfeiffer). License: MIT. `RegExp.cpp` and `RegExp.h` are Be Incorporated's, Open Tracker License (MIT-style). The PDFlib Lite library it was written for is not used: R5 replaced it with `PDFlibHaru.cpp` on libharu (MIT, R5). R5's changes are SPDX snippets (MIT): text as UTF-8, the CJK tables removed, a private temporary folder, the output into the account's Documents (`SaveToDocuments.cpp`).

## Not done

Settings › About R5 › License info (`distro/about/licenses.txt`) has an entry for every section above that ships; `scripts/check-license-info.py` checks that. A full scan of `haiku/`, firmware, fonts, and package dependencies is still open, and the HaikuPorts packages on the image (OpenSSH, OpenSSL, Pe, Vision and others) are only credited through their own licence files, because the build does not write the `COPYRIGHTS` attribute that would list them on that page.
