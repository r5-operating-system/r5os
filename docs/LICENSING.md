# R5 licensing

R5 is an independent, multi-license operating system based on Haiku. It is not an MIT-only project. Different open-source licenses may sit in the same repository, image, and release. One license in the tree does not pull every other component under it.

This file is the policy. `AGENTS.md` points here. `THIRD_PARTY_NOTICES.md` is the readable list of components we have actually identified. `LICENSES/` holds unmodified license texts for licenses this repository declares.

A file-by-file audit of the Haiku tree, the build packages, firmware, and generated files has **not** been done. Unknown components stay unresolved. A later REUSE check would not by itself mean the distribution is compliant.

## Default for new R5 code

New source that R5 owns — applications, services, drivers, libraries and headers — is **MIT**, when R5 has the rights to license that file. Code from someone else keeps its own license, and GPL code stays GPL.

```cpp
// SPDX-FileCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
```

### The change of 12 Nov 2026

Until 12 Nov 2026 the default for R5 code was GPL-3.0-or-later, with MIT for libraries and public headers. On 12 Nov 2026 the rights holder relicensed R5's own code to MIT, so that other Haiku-based systems (air/OS, RenkuOS, haiku-pi) can take it. Most of the Haiku world is MIT, and RenkuOS accepts MIT only.

- **Rights.** Every commit under `distro/`, `docs/`, `scripts/` and `tools/` was made by the R5 accounts (`r5-operating-system`, `r5-operating-system`), with Cursor and Claude as co-authors. No outside contributor wrote R5 code. That is what allows the relicense.
- **Snippets by other forks.** The haiku-pi blocks (Witold Bołt) and the air/OS blocks (jmgasper) were changes to Haiku's MIT files. haiku-pi and air/OS state no other license, so those blocks are MIT, like the files they were written for. R5 had marked them GPL-3.0-or-later as part of its own snippet rule. They are now marked MIT again, and the authors' copyright lines stay.
- **GPU code.** The R5 GPU code follows Linux `amdgpu` behaviour and register values. Every Linux file it names (`gfx_v9_0.c`, `gmc_v9_0.c`, `gfxhub_v1_0.c`, `amdgpu_ids.c`, `amdgpu_vm.*`, `amdgpu_kms.c`, `amdgpu_drv.c`, `amdgpu_device.c`, `amdgpu_discovery.c`, `soc15.c`, `soc15d.h`, `vega10_ip_offset.h` and others) carries the MIT permission text in Linux v6.12 (`amdgpu_vm_pt.c`: GPL-2.0 OR MIT). Checked on 12 Nov 2026. libdrm and RADV are MIT.
- **Not relicensed:** the VirtualBox Guest Additions patch and the R5 notice text for it (GPL-3.0-only, `distro/vbox-guest`, `scripts/apply-vbox-guest.py`), and the R5 artwork and brand files (`distro/artwork/`, `distro/desktop/src/kits/tracker/r5_disk_badge.h`, `scripts/generate-r5-artwork.py`), which stay GPL-3.0-or-later until the rights holder decides.
- **Earlier releases.** Builds published before this change were offered under GPL-3.0-or-later. That offer stays valid for those builds. The same code is now also available under MIT.
- `CHANGELOG.md` keeps its history as written.

Use that header only for a file R5 can license as a whole. Do not put it on a Haiku file, on third-party code, or on a file whose origin is unclear.

Existing Haiku code keeps its original license and copyright notices. Do not relicense the Haiku tree, and do not strip MIT, BSD, GPL, or other notices.

The public MIDI kit (the headers plus `libmidi2.so`), the R5 GPU interface, the R5 DRM library and the LibR5 libraries must stay MIT, because applications link them. Device Manager (`distro/apps/devicemanager`) is MIT as a whole; the Devices files it builds are Haiku's and stay MIT. Details: `docs/DEVICE-MANAGER.md`.

## Kernel and drivers

MIT is the default for new R5-owned code, also in the kernel and in drivers. A driver taken from another project keeps that project's license.

- GPL-2.0-only code stays GPL-2.0-only. Do not relicense it as GPL-3.0.
- GPL-2.0-or-later may be offered under GPL-3.0 only when that grant is what the original license actually says.
- A new R5 component uses the license that fits a legal integration. Record which license and why.
- Do not drop a suitable driver only to keep one GPL version across the tree.
- Do not combine GPL-2.0-only code with GPL-3.0-only or GPL-3.0-or-later code into one combined work.
- GPL-2.0-only code may be shipped beside GPL-3.0 code when it stays an independent work and its own terms are met.
- A separate source file or kernel module does not by itself make a component independent of the kernel it links into.

MIT, BSD, and Apache-2.0 code can go into a GPL-3.0 combined work when their notices and other conditions stay intact. The GPL-3.0 obligations then apply to that combined work. The permissive notices still apply to those parts.

Flag an uncertain kernel integration for legal review before it is put in an image.

## How components combine

Judge the real relationship, not the directory name:

1. Independent programs distributed together (aggregation).
2. Libraries linked dynamically.
3. Libraries linked statically.
4. Source copied into another project.
5. Drivers loaded as kernel modules.
6. Code compiled into the kernel.
7. Programs that only talk over IPC or another system interface.

Starting point, not a substitute for the license text:

| License | With GPL-3.0 |
|---|---|
| MIT, BSD-2-Clause, BSD-3-Clause | Compatible, if their conditions are kept |
| BSD-4-Clause | Generally incompatible |
| Apache-2.0 | Compatible with GPL-3.0 |
| GPL-2.0-only | Not compatible in one combined work |
| GPL-2.0-or-later | May be distributed under GPL-3.0 |
| GPL-3.0-only, GPL-3.0-or-later | Compatible with GPL-3.0 |
| LGPL-2.1 | Check the linking rules in that license |
| LGPL-3.0 | Compatible with GPL-3.0 |
| MPL-2.0 | Conditional, including its secondary-license terms |
| AGPL-3.0 | Compatible in combination; network-use source duties also apply |

`OR` in an SPDX expression means the recipient may choose. `AND` means every listed license applies. Do not write `OR` to skip a question.

## Haiku files and R5 edits

When changing an existing Haiku file:

- Keep the original copyright lines and license header.
- Do not replace an MIT header with a GPL header because R5 code was added.
- Do not claim ownership of the Haiku work.
- Add a copyright line only where there is a real basis for it.

When a clearly separate R5 piece is added inside a differently licensed file, mark it with the REUSE snippet tags. Example:

```cpp
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

void R5OS_NewFeature()
{
}

// SPDX-SnippetEnd
```

Use that only around code that can honestly be treated as its own contribution. If the new behavior is woven through the Haiku function, the snippet does not make it a separate work. Prefer a new file when that split is technically real. Do not use SPDX tags to imply that a GPL piece is independent of the code it is built into.

Do not rewrite Haiku headers in bulk. Do not run an automated license rewrite without a reviewed inventory. Where a header should stay untouched, use a sidecar `.license` file or `REUSE.toml` after that file has been checked.

## Third-party code

Before a component is introduced, report:

1. Project and source URL.
2. License and SPDX identifier, including `-only` or `-or-later`.
3. Copyright holders.
4. Direct dependencies that matter, and relevant transitive ones.
5. How it is integrated.
6. Whether it can sit with GPL-3.0, or which other compatibility question applies.
7. Patents, firmware, trademarks, attribution, and redistribution limits.
8. What a binary release must ship as source.
9. Whether a lawyer still needs to look at it.

Check individual files when the project is not one license. Do not relicense third-party GPL as MIT. Do not remove upstream conditions. Modifications must be allowed by that license, and they must be disclosed when the license requires it.

Firmware and other blobs are a separate question. An open driver does not license its firmware. Leave unclear redistribution rights out of official images.

## AI-assisted code

AI-assisted development is allowed. Generated code is not assumed to be public domain, and it is not assumed to be original. Review substantial generated kernel, graphics, network, and protocol code for a match to existing third-party work. If it follows an existing implementation, name that source and keep its license. Do not assign copyright to R5 for code R5 does not own. Do not list AI output as a human author. For new R5-owned work, use MIT when the rights are there. Note the origin of a large assisted implementation when that helps a later license review.

### Clean room: the CS35L41 amplifier driver

The CS35L41 speaker amplifier driver (`distro/media/src/add-ons/kernel/drivers/audio/cs35l41`, MIT) has no public datasheet, and the only full implementation is the GPL-2.0 Linux driver. It was written clean room. A reader (Gemini, 20 Nov 2026) read Linux v7.3.5 and wrote facts only, no code: register addresses, values, sequences and file formats (`CS35L41-SPEC.md`, `CS35L41-SPEC-2.md`, outside the repository, with the Linux files read listed in them). A second person (Jarvis) checked the specs for code and replaced code-like names with plain words. The builder (Claude) never opened Linux source for cs35l41, cs_dsp, wm_adsp or HD Audio side codecs; it used only those specs, R5's `distro/` tree and Haiku's own MIT code. Names, structure and comments are R5's own. The generic interface `AudioAmp.h` and its module are MIT and vendor-neutral.

### Clean room: the RTS5228 card reader

The Realtek card reader driver (`distro/kernel/src/add-ons/kernel/busses/mmc/rtsx`) has two parts. The base is OpenBSD rtsx(4) (`sys/dev/ic/rtsx.c`, `rtsxreg.h`, `rtsxvar.h`, `sys/dev/pci/rtsx_pci.c`), ISC, copyright 2006 Uwe Stuehler and 2012 Stefan Sperling; `rtsx.cpp`, `rtsxreg.h` and `rtsxvar.h` keep that header, and the R5 lines in them (Haiku waiting, DMA, the RTS5228 calls) are MIT snippets. OpenBSD does not support the RTS5228, and the only full implementation is the GPL-2.0 Linux driver. That part was written clean room, the same way as the CS35L41: a reader (Gemini, 22 Nov 2026) read Linux v7.3.5 and wrote facts only (`RTS5228-SPEC.md`, outside the repository, with the Linux files read listed in it); Jarvis checked the spec for code. The builder (Claude) never opened Linux source for the card reader, nor the Linux-derived files of the closed PR #4118 (`rtsx_5228.cpp`, `rtsx_5228_regs.h`); it used only that spec, OpenBSD's ISC files and Haiku's MIT MMC stack. `rtsx_5228.cpp`, `rtsx_5228.h`, `rtsx.h`, `rtsx_haiku.cpp` and the Jamfile are MIT, copyright 2026 R5OS Contributors, with R5's own names.

## SPDX, REUSE, and license texts

New R5 files and other files we deliberately cover follow the [REUSE specification](https://reuse.software/).

`LICENSES/` contains the unmodified text for each license a covered file actually uses. The filenames are SPDX identifiers. Today:

- `LICENSES/MIT.txt` — MIT, used by R5's own code, by Haiku, and by components already in this tree.
- `LICENSES/GPL-3.0-or-later.txt` — GNU GPL version 3. Used by the R5 artwork, and by the VirtualBox Guest Additions under their GPL-3.0-only terms.
- `LICENSES/OFL-1.1.txt` — SIL Open Font License 1.1, used by Manrope. The font directory also keeps the upstream `OFL.txt`, which adds the copyright line.

Add a text when a covered file needs it. Do not edit the official wording. A root `LICENSE` file, if one is added later, explains this policy. It does not override per-file notices.

## Notices, releases, and About

`THIRD_PARTY_NOTICES.md` lists components that have been identified: name, version, project, license, whether we changed it, how it is integrated, and what a release must ship. Unresolved stays labeled unresolved. The list is not legal approval.

For a public image, check what the image actually contains. Where the license requires it, ship the license text, copyright notices, and the corresponding source for that exact build, including scripts needed to build it. GPL-3.0 also has installation-information duties for user products. Publishing this git repository is not automatically enough. The source offer has to match the binaries people received.

About has a Licenses tab beside Credits and What's new. The words on that tab are `distro/about/licenses.txt`. Each part is one block, and a new part uses the same block:

```
# Name
One short sentence.

License: SPDX-ID
Source: https://example.com
```

A line that starts with `# ` is the heading. `Source: ` is followed by one URL. This is the list for that tab, not a second copy of every package, and it is not the file-by-file audit. Credits still names people and projects. System information stays on the logo page. The window title is About R5. The tab has not been checked on a booted screen.

## Checks we have not wired up

Planned for the release checklist, not running now: `reuse lint`, an SPDX bill of materials, and a scan for missing notices. Those tools check metadata shape. They do not decide whether two components form one work.

No Developer Certificate of Origin is in place. Do not state that R5 owns everything in the repository.

## Inventory

Not a file-by-file audit. Read the header of the component you touch. Haiku itself is mixed.

| Component | In this git tree? | License as documented | Notes |
|---|---|---|---|
| AirPlay receiver pieces | yes, `distro/airplay` | MIT (Shairport, ALAC), Unlicense (tiny-AES-c), OpenSSL 3 from HaikuPorts. `AirPlayDeskbar` is a separate MIT program | Detail: `distro/airplay/THIRD_PARTY.md`. Unlicense text: `LICENSES/Unlicense.txt`. Apache-2.0 text is not in `LICENSES/` yet |
| OpenBSD rtsx(4) | yes, `distro/kernel/src/add-ons/kernel/busses/mmc/rtsx` (`rtsx.cpp`, `rtsxreg.h`, `rtsxvar.h`) | ISC (Uwe Stuehler 2006, Stefan Sperling 2012), with R5 MIT snippets | Ported to Haiku's mmc_bus. The RTS5228 part beside it is MIT and clean room, see above. ISC combines with MIT and GPL. Credited in `THIRD_PARTY_NOTICES.md` |
| VirtualBox 7.2.22 Haiku Guest Additions | patch in `distro/vbox-guest`; tarball and binaries copied onto the image at apply time, not stored in git | GPL-3.0-only (`COPYING` and the Haiku additions makefile). Some IPRT files are GPL-3.0-only OR CDDL-1.0. The HaikuPorts 6.1.26 recipe’s GPL-2.0 plus CDDL is an older recipe | The image ships `COPYING` (the unmodified GNU GPL version 3), `VirtualBox-7.2.22.tar.bz2`, and `virtualbox-7.2.22-r5os.patch` under `/boot/system/non-packaged/data/licenses/virtualbox`. Apply stops if that tarball or the built ELFs are missing |
| libglvnd 1.7.0, Mesa 25.3.6 (llvmpipe and Lavapipe), LLVM 21.1.8 runtime, Vulkan loader 1.4.367 | hpkgs in `distro/packages/x86_64`. The loader hpkg is built by `distro/vulkan/build-loader.sh` (revision 2). `mesa_devel` is libglvnd plus Mesa 25 headers. The image solver uses a catalog with Mesa 22 removed, and without the HaikuPorts loader | libglvnd and Mesa: MIT. LLVM: Apache-2.0 with LLVM exception. Vulkan loader: Apache-2.0 (Khronos). The R5 lines in the loader patch are Apache-2.0 snippets. `vulkan_r5.h` is MIT. `vk_icd.h` stays Apache-2.0 OR MIT, with Apache-2.0 snippets on the two placeholders. Not re-audited file by file | OpenGL apps compile against libglvnd. Mesa 25 is the EGL vendor at run time. Drawing is llvmpipe. Lavapipe is installed and was not what the OpenGL probe loaded. Not a GPU driver |
| Manrope Regular and Bold | yes, `distro/fonts/manrope`. Unmodified static TTF from `googlefonts/manrope`, plus that project's `OFL.txt` and the published `FONTLOG.txt` | OFL-1.1. Copyright 2018 The Manrope Project Authors. Designed by Mikhail Sharanda, 2018 | Installed in `data/fonts/ttfonts`. Default plain and bold UI fonts when no font settings are saved. Fixed font stays Noto Sans Mono. No Reserved Font Name is declared. The font is not relicensed. `LICENSES/OFL-1.1.txt` is the SPDX text |
| libglvnd 1.7.0, Mesa 25.3.6 (llvmpipe and Lavapipe), LLVM 21.1.8 runtime, Vulkan loader 1.4.367, vulkaninfo 1.4.367 (`vulkan_tools`) | hpkgs in `distro/packages/x86_64`. The loader hpkg is built by `distro/vulkan/build-loader.sh` (revision 2). `mesa_devel` is libglvnd plus Mesa 25 headers. The image solver uses a catalog with Mesa 22 removed, and without the HaikuPorts loader | libglvnd and Mesa: MIT. LLVM: Apache-2.0 with LLVM exception. Vulkan loader and vulkaninfo: Apache-2.0 (Khronos, and for vulkaninfo also Valve, LunarG, RasterGrid). The R5 lines in the loader patch are Apache-2.0 snippets. `vulkan_r5.h` is MIT. `vk_icd.h` stays Apache-2.0 OR MIT, with Apache-2.0 snippets on the two placeholders. Not re-audited file by file | OpenGL apps compile against libglvnd. Mesa 25 is the EGL vendor at run time. Drawing is llvmpipe. Lavapipe is installed and was not what the OpenGL probe loaded. Not a GPU driver |
| Skia `chrome/m158` (`707e33875f`) with skcms and the Vulkan Memory Allocator 3.4.0 | recipe in `distro/skia` (MIT); the source is fetched by hash at build time, not stored in git; the build-only package `skia_devel-158.0-1` is in `distro/packages/x86_64` | Skia and skcms: BSD-3-Clause (Google Inc., Google LLC, The Android Open Source Project and others, see Skia's `AUTHORS`). VMA: MIT (Advanced Micro Devices, 2017-2026). Skia's Vulkan headers: Apache-2.0, compile time only. Not re-audited file by file | Static library for app_server only (M12, `docs/APP-SERVER-GPU-DRAWING.md`); not in a public header, `libbe` or a `libr5*` library, and the package is not installed in the image. One R5 patch, `distro/skia/patches/gcc13-to-array.patch`. Texts: `LICENSES/Skia-BSD-3-Clause.txt`, `LICENSES/skcms-BSD-3-Clause.txt`, `LICENSES/VulkanMemoryAllocator-MIT.txt`. Approved by the user on 15 Nov 2026 (Q1) |
| wpa_supplicant 2.11, haiku/wpa_supplicant `bdf3144` | recipe in `distro/wpa_supplicant` (MIT script). The source is fetched by hash, not stored in git. The image package `wpa_supplicant-2.11.r5.6-1-x86_64.hpkg` is in `distro/packages/x86_64` | Upstream `COPYING`: BSD with the advertising clause removed (BSD-3-Clause). Copyright 2002-2022 Jouni Malinen and contributors. Text: `LICENSES/wpa_supplicant-BSD-3-Clause.txt`. `wpa_gui-haiku/main_haiku.cpp` is GPL-2.0-only OR BSD (Michael Lotz, 2011). `driver_haiku_events.cpp` stays the Haiku file (Axel Dörfler, 2010, GPL-2.0-only OR BSD). `patch-src.py` edits `driver_bsd.c` and `main_haiku.cpp` at build time. The script is MIT and does not contain those files. The binary is distributed under the BSD alternative | Userspace program. It is not linked into the kernel. SAE frames use the ioctl that already shipped. OpenSSL 3 (`libcrypto`) is the HaikuPorts package already in the image. Source offer: `pins.sh` names the commit and the sha256 of the GitHub archive |
| SDL_GameControllerDB (`gamecontrollerdb.txt`), commit `22de0d7ef9fe1e6f852a50a9403a7a48f9be30ad` | yes, `distro/game/data`, unmodified, with its `LICENSE` | Zlib. Copyright (C) 1997-2025 Sam Lantinga; the entries are by many contributors and are facts about the hardware | Data file read at run time by `libr5game.so` (`docs/GAME-CONTROLLERS.md`, section 4, the license check). Regular image, `/boot/system/non-packaged/data/game_controllers`. No SDL code is copied. R5's own entries would go in a separate MIT file (`r5_gamecontrollerdb.txt`), never into the copy; none ship yet |
| SDL hidapi drivers (`SDL_hidapi_ps4.c`, `SDL_hidapi_ps5.c`, `test/testcontroller.c`), as a reference only | no, read 17 Nov 2026 | Zlib. Copyright (C) 1997-2026 Sam Lantinga | Facts about the DualSense and DualShock 4 reports (IDs, offsets, flag bits, the CRC seed, the sensor scale) for rumble, trigger effects and motion in `libr5game.so` and hid_shared's `R5HIDReports.h` (`docs/GAME-CONTROLLERS.md`, section 8). No SDL code is copied; R5's code is new and MIT. Cited in those files |
| SDL hidapi drivers (`SDL_hidapi_switch.c`, `SDL_hidapi_xboxone.c`, commit `4cc7adcaee482b63b4e1a0de77f52e200aa87b90`), as a reference only | no, read 17 Nov 2026 | Zlib. Copyright (C) 1997-2026 Sam Lantinga | Facts about the Switch Pro Controller, Joy-Con and Xbox reports (report and subcommand IDs, offsets, the HD rumble bytes and frequency codes, the IMU calibration layout and scale, the GIP header, start packets, acknowledgement and input layout, the Xbox rumble bytes) for phase 2 in `libr5game.so`, hid_shared's `R5HIDReports.h` and usb_hid (`docs/GAME-CONTROLLERS.md`, section 9). No SDL code or table is copied; the Switch amplitude steps are computed. R5's code is new and MIT. The GIP header also follows Microsoft's [MS-GIPUSB] description. No GPL driver (Linux `hid-nintendo`, `hid-microsoft`, `xpad` or others) was read |
| USB HID PID 1.0 ("Device Class Definition for Physical Interface Devices") and the HID Usage Tables | no, a specification | USB-IF document | Implemented from its descriptions for HID PID force feedback in `libr5game.so` (`GameControllerReports.cpp`, MIT). No code. Linux `hid-pidff`, `hid-playstation` and `hid-sony` (GPL-2.0) were not read |
| Gamepad Line Art Pack by gidedin (https://gidedin.itch.io/gamepad-line-art-pack), downloaded 17 Nov 2026 | yes, `distro/game/art/gamepad-line-art-pack`: the SVGs, `LICENSE.txt` and `README.md`, unmodified; the converted outlines in `distro/game/lib/GameControllerPictureData.h` | CC0-1.0, a public domain dedication by gidedin. No trademark rights: Xbox, PlayStation, DualShock, DualSense, Nintendo Switch and Joy-Con are their owners' trademarks; no logos in the drawings | The controller pictures of `BGameControllerView` in `libr5game.so` (both images), made by `scripts/gen-controller-pictures.py`. Credited in `THIRD_PARTY_NOTICES.md` although CC0 does not ask for it. `docs/GAME-CONTROLLERS.md`, section 7 |
| SDL `src/joystick/controller_list.h`, commit `b2de7a19ad3c0d5063a5fb8e4cf5deeeb9ce4560` | no; only facts from it | Zlib. Copyright (C) Valve Corporation | The vendor and product IDs and the controller type of each entry, used as facts to choose a controller picture; written into the generated table in `GameControllerPictureData.h`. No SDL code or file is copied |
| Linux DRM / `amdgpu` driver | no | GPL (kernel) | The driver is not imported. The GFX9 clear-state table below is a separate MIT file from that tree |
| libdrm 2.4.124 | built from `src-third` at image time, not stored as an hpkg in git | MIT on the files that were read: `xf86drm.c` (Precision Insight, 1999; VA Linux Systems, 2000) and `amdgpu/amdgpu.h` (Advanced Micro Devices, 2014). Not re-audited file by file | Installed as `libdrm.so.2` and `libdrm_amdgpu.so.1`. `amdgpu.ids` is the unmodified data file. Its header names no copyright holder |
| Mesa 25.3.6 RADV, Lavapipe and Zink | hpkgs built from the Mesa recipe and copied onto the image | MIT on the files that were read: `radv_device.c` (Red Hat and Bas Nieuwenhuizen, 2016; based in part on ANV, Intel, 2015), `lvp_device.c` (Red Hat, 2019), `zink_context.c` (Collabora, 2018). `docs/license.rst` says the core is MIT and that other files can differ. Not re-audited file by file | RADV is `libvulkan_radeon.so`. Lavapipe is the software Vulkan device. Zink is the OpenGL-on-Vulkan path and is not the default. `wsi_common_haiku.cpp` is R5, MIT, copyright 2026 R5OS Contributors, and is linked into Lavapipe. It was not copied from another project |
| PyInstaller 6.x | build tool, not stored in git | GPL-2.0-or-later with a special exception for the bundled program | Packaging tool used by `tools/r5-befs/build-exe.ps1` to build the standalone Windows binary `r5-befs.exe`. The PyInstaller bootloader exception allows the bundled program (`r5_befs.py` and `r5_befs_gui.py`, MIT) to be distributed under its own license without relicensing either work |
| glslang 16.6.0 (`glslangValidator`) | build tool, not stored in git; built from the 16.6.0 source tag (sha256 `9c09b901149c729df745057dafa815278aaa101b84d2b6e14f16a42de52f97f2`) into `~/r5os/mesa-build/glslang-16.6.0` on the build host | BSD-3-Clause, BSD-2-Clause, MIT, Apache-2.0, an NVIDIA licence and a Khronos licence (per file, see its `LICENSE.txt`). `glslang/MachineIndependent/glslang_tab.cpp` and `.h`, the Bison-generated parser, are GPL-3.0-or-later WITH Bison-exception-2.2 and are compiled into the tool | Host tool only: `scripts/gen-compositor-shaders.sh` turns R5's own GLSL (`distro/app_server/compositor/compose.comp`, MIT) into SPIR-V words in `compositor_shaders.h`. No glslang code is linked into app_server or shipped in the image, so no source offer applies. The Bison exception lets output of the parser skeleton be used under any terms. Accepted as a build tool by the user on 13 Nov 2026 |
| NTFS file system, NTFS-3G (originally Linux-NTFS) | yes, Haiku's `haiku/src/add-ons/kernel/file_systems/ntfs` (`libntfs/`, `utils/`, `lowntfs.c`); unchanged by R5 | GPL-2.0-or-later in each file header (Anton Altaparmakov, Szabolcs Szakacsits, Richard Russon, Yura Pakhuchiy, Jean-Pierre Andre and others, per file). Haiku's `kernel_interface.cpp` is MIT | Linked into the kernel add-on `file_systems/ntfs`, in the regular and the minimum image, so that add-on is GPL-2.0-or-later as shipped. Not in the R5 notices until 23 Nov 2026, found during the installer design (`generated/INSTALL-UPDATE-DESIGN.md`). GPL v2 text: Haiku's `data/licenses/GNU GPL v2` in the image. A release offers the add-on's source. The disk system add-on `disk_systems/ntfs` is MIT and does not link it. Credited in `THIRD_PARTY_NOTICES.md` and on the Licenses tab of About |
| Monocypher 4.0.2 | yes, `distro/security/monocypher/monocypher.c` and `monocypher.h`, unchanged from `LoupVaillant/Monocypher` tag `4.0.2` (`SOURCE.md` records sha256) | BSD-2-Clause OR CC0-1.0 (Copyright 2017–2020 Loup Vaillant in `monocypher.c`, 2017–2019 in `monocypher.h`; R5 takes it under CC0-1.0) | Compiled into `libr5security.so` (regular and minimum images) as the cryptographic engine beneath R5's MIT C++ Security Kit (`BSecurityKit`). No source-offer duties under CC0-1.0; credited in `THIRD_PARTY_NOTICES.md` and `distro/about/licenses.txt`. Approved by the owner on 24 Nov 2026 (`generated/GUEST-SHARED-DESIGN.md`) |
| Servo 0.8.0 + SpiderMonkey 153 (`mozjs_sys` 153.6.0-1) + WebRender 0.70.1 + Stylo 0.23.0 + bundled C libraries (`libr5servo.so`) | recipe and R5 wrapper in `distro/servo/` (MIT), `Cargo.lock` and third-party patches in `distro/servo/patches/`. The full upstream source is not stored in git; the prebuilt package `r5servo-0.8.0-3-x86_64.hpkg` is fetched from a GitHub Release asset of this repository pinned by sha256 | `cargo metadata` (646 crates, 0 missing SPDX, 0 GPL/LGPL/AGPL): 84 MPL-2.0 (file-level weak copyleft: Servo 0.8.0, SpiderMonkey 153, WebRender 0.70.1, Stylo 0.23.0, cssparser, selectors, etc.; `LICENSES/MPL-2.0.txt`), 562 permissive crates (MIT, Apache-2.0, BSD-2/3-Clause, ISC, Zlib, Unlicense, CC0-1.0, 0BSD, BSL-1.0, Unicode-3.0, CDLA-Permissive-2.0, Apache-2.0 WITH LLVM-exception). Bundled C libraries: FreeType (`freetype-sys` 0.23.0, FTL chosen over GPL-2.0-or-later, `LICENSES/FTL.txt`), zlib (`libz-sys` 1.1.33, Zlib), zstd (`zstd-sys`, BSD-3-Clause chosen over GPL-2.0), HarfBuzz (`harfbuzz-sys`, MIT), `aws-lc-sys`/`ring`/`rustls` (ISC, Apache-2.0, MIT). R5 wrapper in `distro/servo/` is MIT | Userspace shared library `/boot/system/lib/libr5servo.so` loaded by Aomi (`dlopen`). Not linked into the kernel or `libbe`. Source offer: `distro/servo/BUILD.md`, `distro/servo/engine/Cargo.lock`, and `distro/servo/patches/` name every pinned crate version and carry every R5 modification; full upstream source is fetched from crates.io by `scripts/build-r5servo.sh` and not stored in git. The package carries every crate's and bundled library's licence, copyright and NOTICE files in `documentation/packages/r5servo/THIRD_PARTY_NOTICES.txt` (`distro/servo/collect-servo-notices.py`); one crate offered as MIT OR Apache-2.0 OR LGPL-2.1-or-later is used under MIT. Texts in `LICENSES/` (MPL-2.0, FTL, MIT, Apache-2.0, ISC, Unicode-3.0, BSL-1.0, CC0-1.0, CDLA-Permissive-2.0, Unlicense, the generic BSD-3-Clause and Zlib texts, and the 0BSD, Zlib, BSD-2-Clause, BSD-3-Clause and aws-lc OpenSSL/ISC texts as their crates ship them). Credited in `THIRD_PARTY_NOTICES.md` and `distro/about/licenses.txt` |

Add a row when a component is introduced. Update the row when its license or integration changes.

### R5 files in `distro/`

Checked file by file on 2026-10-31. A header was added only where the file is one work we can name. Haiku copies keep the copyright and license already in the file. R5 edits that run through those functions were not wrapped in SPDX snippets and were not relicensed.

| Path | SPDX | Why |
|---|---|---|
| `distro/kernel/src/add-ons/kernel/file_systems/exfat/` | MIT | Haiku's exFAT driver (Jérôme Duval, Axel Dörfler, John Scipione, Haiku, Inc.) copied so it can write. Those files keep their headers. `exfat_update.cpp`, `exfat_update.h` and `exfat_vfs.cpp` are new, MIT, copyright 2026 R5OS Contributors. Written from the public exFAT specification (Microsoft, 2019) and Haiku's own FAT and block cache. Linux `fs/exfat`, exfatprogs and exfat-fuse were not read. `exfat_host.cpp` is the host test and is not in the image |
| `distro/kernel/src/add-ons/kernel/generic/gpio/`, `distro/kernel/headers/os/drivers/GPIO.h` | MIT | GPIO module for kernel drivers. Copyright 2026 R5OS Contributors |
| `distro/media/src/add-ons/kernel/drivers/audio/cs35l41/`, `distro/media/src/add-ons/kernel/generic/audio_amp/`, `distro/media/headers/os/drivers/AudioAmp.h` | MIT | CS35L41 driver and the speaker amplifier interface. Copyright 2026 R5OS Contributors. Clean room, see above |
| `distro/kernel/src/add-ons/kernel/busses/mmc/rtsx/rtsx_5228.*`, `rtsx.h`, `rtsx_haiku.cpp`, `Jamfile` | MIT | Realtek card reader: the RTS5228 part and the Haiku attachment. Copyright 2026 R5OS Contributors. Clean room, see above |
| `distro/kernel/src/system/kernel/device_manager/device_manager.cpp` | MIT, with an MIT snippet | Haiku file (Axel Dörfler). The R5 snippet lets PCI class 0xff devices find `busses/mmc` |
| `distro/ui/` | MIT | `libr5ui.so` and `<R5UI.h>`. Copyright 2026 R5OS Contributors. Applications link this library, so the C++ is MIT |
| `distro/vulkan/include/vulkan/vulkan_r5.h` | MIT | Public header for `VK_RFIVE_view_surface`. Copyright 2026 R5OS Contributors. Applications include it |
| `distro/vulkan/include/vulkan/vk_icd.h` | Apache-2.0 OR MIT | Vulkan-Headers 1.4.367, unmodified except two placeholders. Those lines are Apache-2.0 snippets, copyright 2026 R5OS Contributors |
| `distro/graphics/src/add-ons/kernel/drivers/graphics/r5gpu/` (`r5_gpu_core.cpp`, `r5_gpu_backend.h`, `r5_gpu_internal.h`) | MIT | The GPU core and the backend interface. Copyright 2026 R5OS Contributors. See `docs/GPU-ARCHITECTURE.md`, "GPU Driver Kit". The AMD file `radeon_hd/r5_gpu.cpp` is MIT too since 12 Nov 2026 |
| `distro/graphics/headers/private/r5gpu/r5_vram_pool.h` | MIT | The visible-VRAM bump and the reserved-range check. Copyright 2026 R5OS Contributors |
| `distro/icons/` except `standard_icons.inc`, `lock_icons.inc`, `TRACKER_ICON_NOTICE.txt`, and `HAIKU_ICON_NOTICE.txt` | MIT | `libr5icons.so` and `<R5Icons.h>`. Copyright 2026 R5OS Contributors. Applications link this library, so the C++ is MIT. The picture bytes are not relicensed |
| `distro/icons/standard_icons.inc`, `TRACKER_ICON_NOTICE.txt` | Open Tracker | Unmodified Tracker HVIF. The notice file stays |
| `distro/icons/lock_icons.inc`, `HAIKU_ICON_NOTICE.txt` | MIT | Unmodified Haiku `Action_Login` and `Action_Logout`. The notice file stays |
| `distro/login/LockWindow.*`, `R5Desktop.cpp`, `SessionLog.h`, `TrayApp.cpp`, `default_deskbar_items.sh` | MIT | New R5 files. They link into Login. The other Login sources stay MIT (François Revol, 2008). The Login binary is one combined work; the MIT notices stay on those files |
| `distro/login/Login*.cpp`, `Login*.h`, `DesktopWindow.*`, `main.cpp`, `Login.rdef` | MIT, unchanged | Haiku Login |
| `distro/users/` | MIT | New Users & Accounts preference |
| `distro/network/` | MIT | New IPv6 and Wi-Fi code. Four headers had said “Copyright 2026, R5OS” and MIT. That was R5’s own grant; the whole directory is MIT since 12 Nov 2026. They are compiled into `net_server`. Haiku’s `net_server` files stay MIT. The linked server is one combined work |
| `distro/print/airprint/` | MIT | New print add-on, loaded by the print server |
| `distro/vboxclip/` | MIT | Separate COM1 clipboard program |
| `distro/zeroconf/` | MIT | New mDNS code |
| `distro/airplay/` except `AirPlayDeskbar.cpp`, `AirPlayDeskbar.rdef`, and `third_party/` | MIT | RAOP flow follows Shairport. Not relicensed to GPL |
| `distro/airplay/AirPlayDeskbar.cpp`, `AirPlayDeskbar.rdef` | MIT | Separate Deskbar program. It includes the MIT AirPlay headers |
| `distro/airplay/third_party/alac.*` | MIT | David Hammerton, 2005. The permission text in `alac.c` stays |
| `distro/airplay/third_party/aes.*` | Unlicense | kokke tiny-AES-c |
| `distro/app_server/`, `distro/boot/`, `distro/debugger/`, `distro/user-paths/` | unchanged | Haiku files. Headers were not rewritten |
| `distro/kernel/x86/r5_pstate.cpp`, `r5_pstate.h` | MIT | New readout, compiled into the kernel. The kernel is a combined work with Haiku's MIT sources. A GPL-3.0 kernel combination was not reviewed, so this file stays MIT |
| `distro/cpu/r5_pstate_log.cpp` | MIT | Separate log program. It only reads `/dev/misc/r5_pstate` |
| `distro/graphics/` `radeon_hd` `accelerant.cpp`, `connector.cpp`, `display.cpp`, `gpu.cpp`, `mode.cpp`, `pll.cpp`, `driver.cpp`, `radeon_hd.cpp` | MIT, with MIT snippets | Copies of Haiku’s accelerant and kernel driver. Copyright Haiku, Inc., MIT header kept. R5 edits (Barcelo object table, EDID fallback, PLL 2.2, VRAM size, DCN init that leaves the firmware scanout, DPMS skip, PSP load, opt-in GFX9 start, MEC start, scratch test, and the GFX ring submission) are `SPDX-Snippet` blocks, copyright 2026 R5OS Contributors, MIT. `gfx9_start.cpp` was MIT by the user's decision on 5 Nov 2026 and is MIT since 12 Nov 2026. The Haiku parts stay MIT. `1002:15e7` is claimed. DCN does not run the DCE encoder, clock, AUX, modeset, or encoder DPMS. Renoir may program the GFX ring for the clear-state preamble and one scratch packet, and restores those registers if the packet does not land |
| `distro/graphics/` `radeon_hd` `clearstate_defs.h`, `clearstate_gfx9.h` | MIT | Unmodified from Linux v6.12 `drivers/gpu/drm/amd/amdgpu/`. Copyright 2012 and 2017 Advanced Micro Devices, Inc. The permission text stays in the files. sha256 `70eb9f9a57d2cacb2ee2d7b9f17485384019ac03c845ce4bea941acdae137285` and `e885c7f6475efd74e7729688a70992ff9543979363eb029c628bd95627fb34b5`. `gfx9_start.cpp` includes them. AMD does not endorse R5 |
| `distro/graphics/third_party/linux-v6.18/amdgpu_ids.c`, `amdgpu_vm.c` | MIT | Unmodified Linux v6.18 `drivers/gpu/drm/amd/amdgpu/`. `amdgpu_ids.c` copyright 2017 Advanced Micro Devices, Inc. `amdgpu_vm.c` copyright 2008 Advanced Micro Devices, Inc., 2008 Red Hat Inc., and 2009 Jerome Glisse. The permission text stays in the files. sha256 `90583999baf5b8b1195f3ddfdd1839fb14db4019354be5699c1f925769b6a7ae` and `799e6a31a822707fa345c7a89cf790c519c0ea6d92563466f234d081bbf56ba5`. Not compiled and not in the image. The driver uses the portable forms in `r5_vmid.h` and `r5_vm.h`. AMD does not endorse R5 |
| `distro/apps/vulkanteapot/fg_teapot_data.h` | MIT | freeglut 3.8.0 `src/fg_teapot_data.h`. Copyright 1999-2000 Pawel W. Olszta. The X11 permission text stays in the file. The control points are Martin Newell's patches as freeglut ships them. Haiku `glut_teapot.c` is not used |
| `distro/firmware/amd-ucode/microcode_amd_fam15h.bin`, `_fam16h.bin`, `_fam17h.bin`, `_fam19h.bin`, `_fam1ah.bin` and `LICENSE.amd-ucode` | AMD microcode license (binary redistribution, `LicenseRef-LICENSE.amd-ucode` in linux-firmware `WHENCE`) | Unmodified containers from linux-firmware tag `20261019`. One license covers every family (one `WHENCE` entry); the text in the tree is the same as `LICENSES/LICENSE.amd-ucode` at that tag. Copyright 2010-2025 Advanced Micro Devices, Inc. Not an open-source license. The license text ships next to the blobs. `microcode_amd.bin` (families 10h to 14h, below x86-64-v2) is not shipped. Installed at `system/non-packaged/data/firmware/amd-ucode/` on the regular and the minimum image so the bootloader can read it. Update: copy the files of a newer linux-firmware tag unmodified, record the tag here and the sha256 in `THIRD_PARTY_NOTICES.md` |
| `distro/firmware/intel-ucode/06-*` (97 files) and `LICENSE.intel-ucode` | Intel microcode license (binary redistribution without modification; `LICENSES/LICENSE.intel-ucode`) | Unmodified files from `intel/Intel-Linux-Processor-Microcode-Data-Files`, release `microcode-20261110` (commit `d71fe4e2f0`), folder `intel-ucode/`: family 06 from model 0x1A (Nehalem) up, without the Atoms before Silvermont (0x1C, 0x26), which are below x86-64-v2. Not shipped: family 0F, family 06 below 0x1A, and `intel-ucode-with-caveats/06-4f-01`. Copyright 2018-2021 Intel Corporation. Not an open-source license: binary only, unmodified, the copyright notice and disclaimer reproduced, no endorsement by the Intel name, no reverse engineering. The license text ships next to the files. Installed at `system/non-packaged/data/firmware/intel-ucode/` on the regular and the minimum image. Separate files the boot loader reads; nothing links them. Update: copy the same selection from a newer release unmodified and record the release here |
| `distro/firmware/amdgpu/renoir_pfp.bin`, `renoir_me.bin`, `renoir_ce.bin`, `renoir_rlc.bin`, `renoir_mec.bin`, `green_sardine_pfp.bin`, `green_sardine_me.bin`, `green_sardine_ce.bin`, `green_sardine_rlc.bin`, `green_sardine_mec.bin`, `green_sardine_mec2.bin`, and `LICENSE.amdgpu` | AMD GPU microcode license (binary redistribution) | Unmodified blobs from linux-firmware. `1636` and `164c` use the `renoir` set. Barcelo `15e7` and Cezanne `1638` use `green_sardine`. Copyright 2024 Advanced Micro Devices, Inc. Not an open-source license. The license text ships next to the blobs. Installed at `system/non-packaged/data/firmware/amdgpu/`. Linux sends these through the PSP |
| `distro/kernel/src/system/kernel/arch/x86/arch_timer.cpp` and `arch_cpu.cpp` | MIT and NewOS, with MIT snippets | Copies of the Haiku kernel files. Original copyright and MIT/NewOS headers stay. R5 edits (TSC divide guards, Haiku #20400, `r5_pstate_publish`, microcode `installed_cpu` match, the raw CPUID topology print) are `SPDX-Snippet` blocks, copyright 2026 R5OS Contributors, MIT. The Zen SMT topology, Zen 5c and Intel hybrid core speeds in `arch_cpu.cpp` are air/OS `49eda6ac00` and `7abf76e985` (jmgasper), MIT, not relicensed (`THIRD_PARTY_NOTICES.md`, CPU topology). `scripts/apply-kernel-bugs.py` copies the files.|
| `distro/kernel/src/system/kernel/thread.cpp` | MIT and NewOS, with an MIT snippet | Copy of Haiku's `thread.cpp`. The dying-team stack is haiku-pi `e09cfa1d9e`, copyright 2026 Witold Bołt, in an MIT `SPDX-Snippet`. `scripts/apply-kernel-bugs.py` copies it |
| `distro/kernel/src/system/kernel/vm/vm.cpp` | MIT and NewOS, with MIT snippets | Copy of Haiku's `vm.cpp`. The wired-range shrink is haiku-pi `6f810ed2d7`. A protection change skips copy-on-write for a file cache, haiku-pi `894c4abe7f` (star row 21). Copyright 2026 Witold Bołt, in MIT `SPDX-Snippet` blocks. `scripts/apply-kernel-bugs.py` copies it |
| `distro/kernel/src/system/kernel/vm/vm.cpp` | MIT and NewOS, with an MIT snippet | Copy of Haiku's `vm.cpp`. The wired-range shrink is haiku-pi `6f810ed2d7`, copyright 2026 Witold Bołt, in an MIT `SPDX-Snippet`. `scripts/apply-kernel-bugs.py` copies it |
| `distro/kernel/src/add-ons/kernel/file_systems/bfs/kernel_interface.cpp` | MIT, with an MIT snippet | Copy of Haiku's BFS interface. One block is haiku-pi `44cc183c0c` (star row 57): the last reference from a finished I/O is released through `vfs_put_vnode()`. Copyright 2026 Witold Bołt. The snippet is MIT. `scripts/apply-kernel-bugs.py` copies it |
| `distro/kernel/src/add-ons/kernel/busses/usb/xhci.cpp`, `xhci.h`, `xhci_hardware.h`, `ehci.cpp`, `ehci.h`, `ehci_hardware.h`, `uhci.cpp`, `uhci.h`, `ohci.cpp`, `ohci.h`, `distro/kernel/src/add-ons/kernel/bus_managers/usb/Device.cpp`, `Hub.cpp`, `usb_private.h`, `Object.cpp`, `BusManager.cpp`, `Stack.cpp`, and `distro/kernel/src/add-ons/kernel/drivers/network/ether/usb_ecm/ECMDevice.cpp` | MIT | Copies of the Haiku USB sources. Copyright the Haiku authors named in each file. The MIT headers stay. Added blocks stay MIT: haiku-pi `c65ac5a2e6` (Witold Bołt), the air/OS commits named in `THIRD_PARTY_NOTICES.md` (jmgasper, including `6d877da057` for high-bandwidth isochronous endpoints, David Beckman, and the RenkuOS ideas credited there), and the RenkuOS commits named there (rainygirl, David Beckman, Bryan Irvine, atomozero). Not relicensed. `scripts/apply-kernel-bugs.py` copies them |
| `distro/media/src/add-ons/media/media-add-ons/usb_webcam/` | MIT, with an MIT snippet | Copies of Haiku's webcam add-on. Copyright the Haiku authors named in each file, including François Revol. The MIT headers stay. air/OS `a314c835a947baedb3a04fa46eec4dc4e74b2eb9` and `d0df427f165f0dc6ef45c5d675d841200f242ee0` (jmgasper) rewrite the USB Video Class path and free the camera when its consumer dies. They stay MIT. Not relicensed. `UVCCamDevice.cpp` reads an isochronous camera through the USB-kit stream (air/OS `0af4c0889e`, MIT). Its own log lines are an MIT `SPDX-Snippet`. `scripts/apply-media.py` copies the files |
| `distro/media/src/bin/camtest/` | MIT | R5's own camera test. It lists video inputs and counts frames. It is not camgrab |
| `distro/kernel/src/add-ons/kernel/drivers/bus/usb/usb_raw.cpp` and `usb_raw.h` | MIT | Copies of Haiku's raw USB driver. Copyright the Haiku authors named in each file. The continuous isochronous stream is air/OS `0af4c0889e`, jmgasper, MIT. `scripts/apply-kernel-bugs.py` copies them |
| `distro/media/src/kits/device/USBEndpoint.cpp` and `distro/media/headers/os/device/USBKit.h` | MIT | Copies of the Haiku USB kit. Copyright the Haiku authors named in each file. The stream calls are air/OS `0af4c0889e`, jmgasper, MIT. Any application may include the header. `scripts/apply-media.py` copies them |
| `distro/rest/src/apps/codycam/CodyCamLog.h` | MIT | R5's log for CodyCam. The CodyCam sources stay MIT. `scripts/apply-rest-native.py` copies it |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/` | MIT | RenkuOS `5153bac807`, duncanmcqueen. Read an I2C HID report only while the input-ready line is asserted. `InputReadyLine.cpp` and `InputReadyLine.h` keep the MIT header that commit wrote |
| `distro/power/server/` | MIT, with MIT snippets | Haiku's `power_daemon` as air/OS changed it (`a4ddc48124a9`, jmgasper). Haiku and air/OS headers stay; air/OS's `power_policy.*` keep "Copyright 2026, Haiku, Inc.". R5's policy, admin port and display timeout are `SPDX-Snippet` blocks, copyright 2026 R5OS Contributors. Not relicensed. `scripts/apply-power.py` copies them (`THIRD_PARTY_NOTICES.md`, Power service) |
| `distro/power/lib/` | MIT | `libr5power.so`. `PowerRoster.*`, `PowerProtocol.h` and `Jamfile` are R5's own. `PowerBattery.*` are PowerStatus's `ACPIDriverInterface` moved out of Haiku `src/apps/powerstatus` (Haiku, Inc., Axel Dörfler, Clemens Zeidler); their header stays and the R5 parts are snippets |
| `distro/kernel/src/add-ons/kernel/power/cpufreq/` (`amd_pstates/`, `intel_pstates/`), `distro/kernel/headers/os/drivers/cpufreq.h`, `distro/kernel/headers/private/system/syscalls.h` | MIT, with MIT snippets | Copies of Haiku files (Jérôme Duval, Paweł Dziepak, Haiku, Inc.); the profile, cpufreq version 2 and the two syscalls are R5 snippets. `amd_cppc_acpi.*` and `r5_power_profile.h` are R5's own, written from the ACPI specification |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/TouchpadProtocolHandler.cpp`, `TouchpadProtocolHandler.h`, and the touchpad block in `ProtocolHandler.cpp` | MIT | air/OS `a063548811`, jmgasper. One precision touchpad, reporting contacts. Not relicensed |
| `distro/kernel/src/add-ons/kernel/drivers/input/hid_shared/HIDReportItem.h` | MIT | Copy of Haiku's header. Copyright Michael Lotz. One method, `Maximum()`, is air/OS, jmgasper, MIT. `scripts/apply-kernel-bugs.py` copies it |
| `distro/rest/headers/os/interface/Input.h`, `distro/rest/src/add-ons/input_server/devices/mouse/movement_maker.cpp`, and `movement_maker.h` | MIT, with MIT snippets | Copies of the Haiku sources. Copyright the Haiku authors named in each file. The gesture fixes are air/OS `94736a44f1`, `1d69faffef`, and `bf91f88318`, jmgasper. `scripts/apply-rest-native.py` copies them |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/Driver.cpp` and the Haiku package line for `i2c_hid` | MIT | RenkuOS `b37a078925`, duncanmcqueen. Install `i2c_hid`. A compatible-ID match returns 0.5 |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_hid/InputReadyLine.cpp` and `InputReadyLine.h` | MIT | RenkuOS `dd62b72f0f`, idumych. AMD GPIO `AMD0030` and `AMDI0030` |
| `distro/kernel/src/add-ons/kernel/bus_managers/ps2/` | MIT | RenkuOS `29e452e51d`, Felipe De Bene. Synaptics pass-through replies are collected in the interrupt handler |
| `distro/kernel/src/add-ons/kernel/bus_managers/ps2/ps2_synaptics.cpp`, `ps2_dev.h`, and `ps2_standard_mouse.cpp` | MIT | RenkuOS `e126f76b75`, Felipe De Bene. TrackPoint buttons stay held and are reported through the stick. The finger-count bitmask in that commit was already in this tree |
| `distro/rest/src/add-ons/input_server/devices/mouse/MouseInputDevice.cpp` | MIT | RenkuOS `04fdaf98e4`, Felipe De Bene. The middle button of a trackpoint scrolls. `scripts/apply-rest-native.py` copies it |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/` | MIT | RenkuOS `a9f23126d3`, idumych. The Elan touchpad speaks its own I2C protocol. `elan_iic_devs` is unchanged |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.cpp` and `ELANDevice.h` | MIT | RenkuOS `cb22fd5cfe`, idumych. Right and middle clicks on an Elan clickpad |
| `distro/game/lib/`, `distro/game/tests/`, `distro/settings/GameControllersModule.cpp`, `distro/game/art/r5/`, `scripts/gen-controller-pictures.py` | MIT | `libr5game.so` (`<GameController.h>`, `<GameControllerView.h>`), its test, the Game controllers page, R5's own Genesis / M30 drawing and the picture generator. `GameControllerPictureData.h` is generated: R5's code and table (MIT) around outlines converted from the CC0 pack. Copyright 2026 R5OS Contributors. Applications link this library, so the C++ is MIT |
| `distro/game/kit/Joystick.cpp` | MIT, with MIT snippets | Copy of Haiku's `BJoystick`. Copyright Marcus Overhagen, Stefano Ceccherini, Fredrik Modéen. RenkuOS `244bf43292`, atomozero, MIT snippet: an earlier `Open()`'s data is freed |
| `distro/game/headers/private/device/joystick_driver.h` | Be Sample Code License, with MIT snippets | Copy of Haiku's header, copyright 1999 Be Incorporated, header kept. RenkuOS `823649eb6e`, atomozero (zeroed data), and R5's `R5_JOYSTICK_GET_INFO` are MIT snippets |
| `distro/kernel/src/add-ons/kernel/drivers/input/hid_shared/JoystickProtocolHandler.cpp` and `.h` | MIT, with MIT snippets | Copies of Haiku's files, copyright Michael Lotz. RenkuOS `823649eb6e`, atomozero (the destructor waits for the update thread). R5: `R5_JOYSTICK_GET_INFO` and the battery |
| `distro/kernel/src/add-ons/kernel/drivers/input/usb_hid/HIDDevice.cpp` and `.h`, `hyperv/hid/HIDDevice.h` | MIT, with MIT snippets | Copies of Haiku's files, copyright Michael Lotz and John Davis. R5: vendor and product ID and the product name for `R5_JOYSTICK_GET_INFO` |
| `distro/game/data/gamecontrollerdb.txt`, `LICENSE` | Zlib | Unmodified SDL_GameControllerDB; see the inventory above |
| `distro/kernel/src/add-ons/kernel/drivers/input/i2c_elan/ELANDevice.cpp` and `ELANDevice.h` | MIT | RenkuOS `17bb2a0c3e`, idumych. Follow the fingers that stay down so a drag or a scroll does not jump |
| `distro/kernel/src/add-ons/kernel/drivers/disk/usb/usb_disk/usb_disk.cpp` | MIT, with an MIT snippet | Copy of Haiku's USB disk driver. One block is haiku-pi `d3cc8e3fd1` (star row 54): the I/O schedulers are deleted before the device lock is taken, and a removed disk's queued transfer returns at once. Copyright 2026 Witold Bołt. The snippet is MIT. `scripts/apply-kernel-bugs.py` copies it |
| `distro/kernel/src/add-ons/kernel/file_systems/bfs/Volume.cpp` | MIT, with an MIT snippet | Copy of Haiku's BFS volume. One block is haiku-pi `9799738757` (star row 50): a failed mount deletes the journal before the block cache. Copyright 2026 Witold Bołt. The snippet is MIT. `scripts/apply-kernel-bugs.py` copies it |
| `distro/kernel/src/system/kernel/debug/user_debugger.cpp` and `distro/kernel/src/system/kernel/scheduler/scheduler.cpp` | MIT, and NewOS for the scheduler, with MIT snippets | Copies of Haiku's user debugger and scheduler. The blocks are haiku-pi `5180e96119` (star row 23): a profiling timer is cancelled when the thread exits or is switched away, and it is unlinked before it is armed again. Copyright 2026 Witold Bołt. The snippets are MIT. `scripts/apply-kernel-bugs.py` copies the files |
| `distro/kernel/headers/private/kernel/cpu.h`, `distro/kernel/src/system/kernel/scheduler/` (`low_latency.cpp`, `power_saving.cpp`, `scheduler_cpu.cpp`, `scheduler_cpu.h`, `scheduler_thread.cpp`, `scheduler_thread.h`, and the air/OS blocks in `scheduler.cpp`), `distro/kernel/src/add-ons/kernel/power/cpuidle/x86_acpi_cstates/acpi_cpuidle.cpp`, and `distro/kernel/src/system/kernel/arch/x86/apic.cpp` and `ioapic.cpp` | MIT | Copies of Haiku's CPU header, scheduler, ACPI C-state module and x86 APIC code. Copyright the Haiku authors named in each file. The MIT headers stay. The changes are air/OS commits by jmgasper, listed in `THIRD_PARTY_NOTICES.md` (CPU topology, scheduler and deep idle). They stay MIT. Not relicensed. `scripts/apply-kernel-bugs.py` copies them |
| `distro/kernel/src/system/kernel/cpu.cpp` | MIT | Haiku's kernel CPU code with air/OS `3683cfbe47` (jmgasper): the cpuidle and cpufreq module is chosen before it is installed. Not relicensed. `scripts/apply-kernel-bugs.py` copies it |
| `distro/wifi/lib` (`libr5wifi.so`) and `distro/wifi/app` (WiFi) | MIT | air/OS's WiFi preferences and `WirelessNetworkList.h`, copyright 2026 Haiku, Inc. (jmgasper). R5 moved the window into `WiFiView`, renamed the headers and added `_reserved`; those changes are MIT, as LibR5 code must be. Not relicensed. `scripts/apply-wireless.py` copies them (`THIRD_PARTY_NOTICES.md`, Wi-Fi) |
| `distro/network/wlan/mt7922wifi` | MIT, with an MIT snippet | air/OS's MediaTek driver, copyright 2026 Haiku, Inc. (jmgasper). The firmware name per PCI part is an R5 `SPDX-Snippet`, MIT. The driver comments follow the Linux `mt7921` driver. Whether code was copied from it or only its behaviour followed is not stated in air/OS; Linux mt76 is ISC, not GPL, so either way it combines with this tree. Not reviewed line by line. `scripts/apply-wireless.py` copies it |
| `distro/network/netapi/NetworkRoster.h` and `NetworkRoster.cpp` | MIT | Haiku's network roster with air/OS's additive `AddPersistentNetwork(network, password)` and the cookie fix in `GetNextPersistentNetwork()` (jmgasper). Not relicensed |
| `distro/kernel/src/libs/compat/freebsd_network/...` and `distro/kernel/src/libs/compat/freebsd_wlan/...` | MIT (Haiku files) and BSD (FreeBSD net80211 files) | Copies of the compatibility layers with the air/OS fixes listed in `THIRD_PARTY_NOTICES.md` (jmgasper, Felipe De Bene, Ian). Each file keeps its own header. Not relicensed |
| `distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/...` and `distro/kernel/src/add-ons/kernel/bluetooth/hci/bluetooth.cpp` | MIT | Haiku's h2generic and HCI with air/OS's MediaTek loader (`h2mediatek.cpp`, `h2mediatek.h`) and fixes (jmgasper). Not relicensed |
| `distro/kernel/src/add-ons/kernel/power/cpufreq/amd_pstates/amd_pstates.cpp` | MIT, with an MIT snippet | Haiku's AMD P-states module. The per-CPU CPPC values and the per-CPU log line are an R5 `SPDX-Snippet` |
| `distro/kernel/src/system/libroot/posix/string/arch/x86_64/memcpy.cpp` and `distro/kernel/src/tests/system/libroot/posix/string/` | MIT | Haiku's memcpy and its test Jamfile, with air/OS `6178b691d2` (jmgasper) and its `memcpy_test.cpp`. R5's wider window (32 bytes, measured on the 5625U) is an R5 `SPDX-Snippet`, MIT. Not relicensed |
| `distro/rest/src/apps/networkstatus/NetworkStatusView.cpp`, `.h` and `Jamfile` | MIT, with MIT snippets | Haiku's NetworkStatus. The R5 Wi-Fi window link, the Wi-Fi arcs and the Wi-Fi settings item are `SPDX-Snippet` blocks |
| `distro/kernel/build/jam/images/FloppyBootImage` | MIT | Haiku's floppy boot image rules. R5 sets `USB_BOOT = 0` in an `SPDX-Snippet` (MIT): the BIOS CD floppy archive leaves out the USB modules to stay under 2.5 MB. `scripts/apply-kernel-bugs.py` copies it |
| `distro/settings/WiFiModule.cpp` and `WiFiModule.h` | MIT | R5's Wi-Fi page in Settings. It links `libr5wifi.so` |
| `distro/firmware/mediatek` | MediaTek firmware licence (`LICENSES/LICENCE.mediatek`) | Unmodified MT7961 Wi-Fi and Bluetooth firmware from linux-firmware. Not open source; redistributable with MediaTek devices, as separate files. See `THIRD_PARTY_NOTICES.md` |
| `distro/firmware/cirrus` | Cirrus Logic firmware agreement (`distro/firmware/cirrus/LICENSE.cirrus`) | Unmodified CS35L41 playback firmware and the HP `103C8A29` speaker tunings from linux-firmware. Not open source. Redistribution only unmodified, only with Cirrus Logic devices, and only with that agreement. Installed unmodified in `system/non-packaged/data/firmware/cirrus` of the regular image, with `LICENSE.cirrus` beside the files; the cs35l41 driver loads it only with `cs35l41_firmware true`. See `THIRD_PARTY_NOTICES.md` |
| `distro/firmware/realtek` | Realtek firmware licence (`LICENSES/LICENCE.rtlwifi_firmware.txt`) | Unmodified `rtl8761cu_fw.bin` and `rtl8761cu_config.bin` from linux-firmware (commit `35e542439e`), for the ASUS USB-BT600 (`0b05:1d70`). Copyright 2010 Realtek Semiconductor Corporation. Not open source; binary redistribution without modification is allowed, with the notice and disclaimer reproduced; no reverse engineering. Separate files that `h2generic` reads at run time, regular image only. See `THIRD_PARTY_NOTICES.md` |
| `distro/kernel/src/add-ons/kernel/drivers/bluetooth/h2/h2generic/h2realtek.cpp`, `h2realtek.h`, `h2rtkfw.h` | MIT, with one BSD-2-Clause snippet | R5's Realtek loader, copyright 2026 R5OS Contributors, written from FreeBSD `rtlbtfw` (BSD-2-Clause). The chip table and the project ids in `h2rtkfw.h` are FreeBSD's data, an `SPDX-Snippet` under BSD-2-Clause (Adrian Chadd, Vladimir Kondratyev, Future Crew LLC; `LICENSES/rtlbtfw-BSD-2-Clause.txt`). BSD-2-Clause combines with MIT. No GPL source read. `h2mediatek.cpp` gets one MIT snippet, `h2_firmware_load()`, so both loaders read firmware the same way |
| `distro/kernel/src/system/kernel/device_manager/IORequest.cpp` and `IORequest.h` | MIT, with an MIT snippet | Copies of Haiku's I/O request. One block is haiku-pi `90fa3bc401` (star row 19): iteration runs in a loop instead of by recursion. Copyright 2026 Witold Bołt. The snippet is MIT. `scripts/apply-kernel-bugs.py` copies the files |
| `distro/kernel/src/system/kernel/vm/vm_page_writer.cpp` | MIT and NewOS, with an MIT snippet | Copy of Haiku's page writer. One block is haiku-pi `1539d29eee` (star row 18): after the flush wait times out, the writer still writes the modified pages it has. Copyright 2026 Witold Bołt. The snippet is MIT. `scripts/apply-kernel-bugs.py` copies it |
| `distro/kernel/src/add-ons/kernel/bus_managers/pci/pci.cpp`, `distro/kernel/src/add-ons/kernel/busses/pci/ecam/ECAMPCIControllerACPI.cpp`, and `distro/kernel/src/add-ons/kernel/busses/pci/x86/` | MIT, with MIT snippets | Copies of the Haiku PCI host sources. Copyright 2022 Haiku, Inc., and for `pci.cpp` also the earlier Haiku authors in that file. Segment 0 is unchanged. The other firmware segments are copyright 2026 R5OS Contributors, MIT. `scripts/apply-kernel-bugs.py` copies the files |
| `distro/kernel/src/system/runtime_loader/arch/x86_64/arch_relocate.cpp`, `distro/kernel/src/system/runtime_loader/export.cpp`, `distro/kernel/headers/private/runtime_loader/runtime_loader.h`, `distro/rest/src/system/runtime_loader/elf_tls.h`, `distro/rest/src/system/runtime_loader/r5_tpoff.h`, and the three thread entry files under `distro/kernel/src/system/libroot/` | MIT, and NewOS for the runtime-loader header, with MIT snippets | Copies of the Haiku sources. The initial-exec TLS offset is copyright 2026 R5OS Contributors, MIT. `scripts/apply-kernel-bugs.py` copies the kernel-tree files. `scripts/apply-rest-native.py` copies the files under `distro/rest/` |
| `distro/kernel/src/system/kernel/signal.cpp` and `distro/kernel/headers/private/kernel/ksignal.h` | MIT, with an MIT snippet | Copies of Haiku's signal sources. `send_fault_signal()` is haiku-pi `6e517bb52c`, copyright 2026 Witold Bołt, in an MIT `SPDX-Snippet`. The page fault in `vm.cpp` calls it. ARM64 `arch_int.cpp` is not copied. `scripts/apply-kernel-bugs.py` copies the files |
| `distro/rest/src/apps/aboutsystem/AboutSystem.rdef` (the `vector_icon` snippet only) | GPL-3.0-or-later | The R5 icon of About R5, written by `scripts/generate-r5-artwork.py` from the R5 artwork. It stays GPL like `distro/artwork`; the other R5 snippets in that file are MIT (decided 12 Nov 2026) |
| `distro/artwork/r5-symbol.svg`, `r5-symbol.png`, `r5-os-deskbar.png`, `r5-os-logo.png`, `r5-os-splash.png`, `r5-os-splash.bgr`, `distro/artwork/brand-kit/`, and `distro/desktop/src/kits/tracker/r5_disk_badge.h` | GPL-3.0-or-later | New R5 mark, the Wave Pebble. Copyright 2026 R5OS Contributors. `scripts/generate-r5-artwork.py` writes them from the SVG. The words are set in Manrope, which stays OFL-1.1 and is not relicensed. The badge header is the same picture as bytes so Tracker can draw it on the boot disk |
| `distro/artwork/boot_splash/icons-src/` | MIT | Seven unmodified Haiku icons: Kernel, Harddisk_Development, Devices, Harddisk, Virtual_Memory, Config_Folder, and Window. Copyright Haiku, Inc. and its contributors. `SOURCES.md` names each file. `png/1.png`–`7.png` are 160 px renders of those SVGs. `splash_icons.png` and `splash_icons.bgr` are the 308×80 strip built from the PNGs |
| `distro/smb/src/libs/libsmb2/` and `distro/smb/headers/libs/libsmb2/` | LGPL-2.1-or-later | libsmb2 6.2, tag `libsmb2-6.2` (`d67e213`), https://github.com/sahlberg/libsmb2, as imported from air/OS. Copyright 2016 Ronnie Sahlberg. Portions copyright 2017 Primary Data Inc. The LGPL-2.1 text is `LICENSES/LGPL-2.1.txt`. Linked statically into the smbfs add-on. The source of libsmb2 and the object files of smbfs are available so that add-on can be linked again. The source is in this repository at these paths. The object files are those of the smbfs add-on built from `distro/smb/src/add-ons/kernel/file_systems/smbfs/`. Not relicensed |
| `distro/smb/src/add-ons/kernel/file_systems/smbfs/` | MIT | userlandfs add-on from air/OS. Copyright 2026 Haiku, Inc. The MIT header stays. It links `libsmb2.a` (LGPL-2.1-or-later), so the add-on as shipped is that combination. The LGPL notices stay. Not relicensed |
| `distro/smb/src/add-ons/kernel/file_systems/userlandfs/` | MIT | Haiku userlandfs files. The MIT header stays. The changes are from air/OS `00e1291e8095e94362e211d2b8dfaed38127a2cd`, `08a75db478698cd9c1e35649b30bf57f08e6d4d8`, `5b3aae72a780e69adb4ae4e010a986e696711fb7`, and `6b3fed7c57ba230d356ada64e394ca02e3d4310b`, by jmgasper. `scripts/apply-smb.py` copies them. Not relicensed |
| `distro/smb/src/servers/mount/`, `distro/smb/headers/private/mount/MountServer.h` | MIT | Mount server list, keystore, retry, and notifications, from air/OS. Copyright 2026 Haiku, Inc. on the new files. `AutoMounter` and `MountServer.h` keep the Haiku MIT header. Not relicensed |
| `distro/desktop/` interface, Tracker, Deskbar, locale, control look, preferences, `Desktop.cpp`, `DefaultDecorator.cpp` | MIT, with MIT snippets | Copies of the Haiku sources. Copyright and MIT header stay. R5 edits are `SPDX-Snippet` blocks, copyright 2026 R5OS Contributors, MIT. `scripts/apply-desktop-native.py` copies them.|
| `distro/rest/` except `getaddrinfo.c`, `ping6.c`, `elf_tls.cpp`, and `r5_tpoff.h` |
| `distro/rest/src/system/runtime_loader/elf_tls.cpp` | MIT, with MIT snippets | Copy of Haiku's runtime-loader TLS. Copyright 2014 Paweł Dziepak. The new-thread generation line is haiku-pi `5db923abc6`, copyright 2026 Witold Bołt, in an MIT `SPDX-Snippet`. The initial-exec placement of startup TLS templates is copyright 2026 R5OS Contributors, MIT. `scripts/apply-rest-native.py` copies it. This row is the exception to the `distro/rest/` row | MIT, or MIT and NewOS, with MIT snippets | Copies of the remaining Haiku sources: network stack, net server, package volume, input, DriveSetup, accounts, locked preferences, LaunchDaemon, Installer, boot prompt, About, Deskbar `icons.rdef`, the home desktop resource, `ServerApp.cpp`, `runtime_loader.cpp`, and the interface and locale headers. Original copyright and MIT/NewOS headers stay. `runtime_loader.cpp` also keeps the NewOS notice. R5 edits are `SPDX-Snippet` blocks, copyright 2026 R5OS Contributors, MIT. `scripts/apply-rest-native.py` copies them. The IPP sources had no license header; the Takagi date line stays |
| `distro/rest/src/system/libnetwork/netresolv/net/getaddrinfo.c` and `src/bin/network/ping/ping6.c` | BSD-3-Clause, with MIT snippets | WIDE Project copyright, and for `ping6.c` also the Regents of the University of California. Those license texts stay. R5 edits are `SPDX-Snippet` blocks, copyright 2026 R5OS Contributors, MIT. |
| `distro/package/.../CommitTransactionHandler.cpp` | MIT, with MIT snippets | Haiku package daemon, copyright Haiku, Inc. The two script-start and script-finish log lines are R5 snippets |

`scripts/` is R5 build tooling and still has no SPDX headers. This was not a pass over the Haiku tree, the packages, or the image.

### VirtualBox 7.2.22, assessed against this policy

Source: Oracle VirtualBox 7.2.22, built from the Haiku guest additions in that tarball, plus `distro/vbox-guest/virtualbox-7.2.22-r5os.patch`. Not from HaikuPorts 6.1.26. The tarball itself is not in git. How to build: `distro/vbox-guest/README.md`.

The additions are GPL-3.0-only. That matches the default direction for new R5 code. It is not MIT, and it must not be pasted into MIT sources or relicensed. Files that say GPL-3.0-only OR CDDL-1.0 can be used under the GPL-3.0-only choice; the CDDL terms are then not the ones we take.

Userspace `VBoxService`, `VBoxTray`, and `VBoxControl` are separate programs. Shipping them next to the rest of R5 is aggregation if they are not linked into Haiku applications. A binary image that includes them must ship this GPL-3.0 text and the corresponding 7.2.22 source, including our build fixes.

Kernel modules (`vboxguest`, `vboxdev`, `vboxsf`, `vboxvideo`, and the accelerant) load into the kernel and call kernel exports. MIT allows that kernel to be distributed in a GPL-3.0 combination. An image that contains one of these modules ships under GPL-3.0-only for the combination: the unmodified GNU GPL version 3 in `LICENSES/GPL-3.0-or-later.txt`, and the corresponding 7.2.22 source, including the build fixes. The “or later” grant on that filename is not added to the VirtualBox sources. Haiku's copyright lines and MIT notices stay on the Haiku files. Those files are not relicensed, and the modules are not pasted into them.

The combined work is the kernel image that loads the module. `vboxguest` and `vboxdev` may be shipped on that basis. On the throwaway disk, `vboxvideo` painted the desktop and followed one host size hint, and `vboxsf` copied one small file each way from a shell. Tracker was not opened on the share.

The daily image now installs those modules, the accelerant, `VBoxService`, `VBoxTray`, and `VBoxControl`, together with the unmodified GNU GPL version 3 and the 7.2.22 source plus this patch. The mouse filter is not installed. The shipped clipboard is still COM1. VirtualBox drag-and-drop stays off. The binaries and the tarball stay out of git. `scripts/apply-vbox-guest.py` copies them onto the image and fails if they are missing. A boot of that daily image is a separate test from the throwaway.
