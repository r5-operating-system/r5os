# R5 Operating System

R5 Operating System (R5) is an independent Haiku-based OS. AI-assisted work is allowed here.

Haiku is a codebase and a source of fixes, not the product owner. Do not open PRs against `haiku/haiku`. Do not push to `git.haiku-os.org` or `review.haiku-os.org`. Haiku does not accept AI-generated or AI-modified contributions.

`upstream` is fetch-only (optional merge into `r5`). `origin` is source of truth.

GitHub PRs on `origin` target **`main`**. Do not stack PRs unless the user asks.

Create PRs with Cursor `ManagePullRequest` or with `gh pr create`. If neither works, give the compare URL. A push and a PR still need the user's OK first (Development loop, step 7).

Roadmap (R5 Hub, Store, Vulkan, …): `docs/ROADMAP.md`. Do not implement unrelated roadmap items during a focused fix.

## Name

The product is **R5 Operating System**, short **R5**. Use those names in user-facing text, documentation, What's new, and pull request text. `R5OS` stays only where it is an identifier: the repository, file and directory names, macros such as `R5_OS_VERSION`, branch names, and existing log strings. Do not rename identifiers in bulk. Do not use Haiku or BeOS names or logos as the product name.

## GPU

`docs/GPU-ARCHITECTURE.md` is the plan for 2D and 3D on the GPU. Haiku applications keep their APIs and `libbe` ABI. The software path (app_server Painter, llvmpipe, Lavapipe) always stays installed and working. When a supported GPU passes its checks, rendering uses the GPU by default; otherwise software. The kernel side is a small R5 interface in `radeon_hd`, not a port of Linux `amdgpu`. Vulkan is RADV through the R5 DRM library. The R5 GPU interface is fixed from the first release candidate on: from then, a call that shipped does not change. Until then a call changes whenever that is the right fix; every caller in this repository changes in the same pull request, and `docs/GPU-ARCHITECTURE.md` says what changed. A Mesa update follows the steps in that document, including the libdrm symbol check. The R5 GPU interface header and the R5 DRM library are MIT, like all R5 code, and must stay MIT because every Vulkan and OpenGL application loads them. Mesa with RADV is built from R5's own recipe in this repository. VulkanTeapot (a GLTeapot fork) is the M4 proof of concept. The R5 GPU interface is vendor-neutral: common calls for buffers, address spaces, submission, fences and sync objects, plus a per-vendor information block. The R5 DRM library has one front end per vendor. Intel is the second vendor; no Intel code before step I0 in that document. The render node is `/dev/gpu/radeon_hd/<n>`. OpenGL is Zink on RADV; radeonsi is not built unless the user asks.

Temporary exception (owner, 28 Dec 2026), for the proof in `docs/design/GPU-LINUX-CORE.md` only: the MIT files of Linux 7.3's `i915` and `amdgpu`, and the shared DRM files they need, may be fetched, patched and built as the core of an R5 driver. The limits: no GPL file; whoever writes a replacement for a GPL file does not open that file; nothing of Linux is visible to a person or a program outside the driver, except the licence notices; on by default on every card that the driver knows, except the cards listed as off in `r5_gpu_maker.h`; at each start R5 checks that the card works, without a window, a message or a setting, and the processor renders when it does not (`docs/design/gpu-linux-core/START-CHECKS.md`); `radeon_hd`, the GFX9 sequences and software drawing stay as they are. R5's own drawing driver for Intel goes to the archive and then leaves `intel_extreme`, which keeps the screen until Intel's screen code has been tested. There is no setting back to it. The owner chose on 29 Dec 2026 to go on this way, for AMD too. These limits stay until the owner decides otherwise.

## GFX9 ring (Renoir)

The sequence that landed the fence is `docs/GRAPHICS.md`, section `GFX9 ring on GC 9.3 (fixed)`. Do not change that order, those registers, the PSP load, the firmware blobs, or the ring contents unless the user asks. MEC is started before the GFX ring. A change needs a boot on the 5625U that writes scratch `0xDEADBEEF`, recorded in `CHANGELOG.md`, and an update of that contract. The readback check stays. On a release-supported GPU (only `0x15e7`, the 5625U, since M10) the ring, the kernel stage, the interrupt and the GART are on by default; `false` in the radeon_hd settings turns one off, and `gpu false` turns all GPU use off. On every other GPU the ring stays off until the settings say `gfx9_ring true`, and becomes the default for a family only when it meets "From opt-in to default" in `docs/GPU-ARCHITECTURE.md`. The workload after the first fence (`docs/GRAPHICS.md`, `GFX9 workload on GC 9.3 (fixed)`) follows the same rule, and stays off until the settings say `gfx9_workload true`. The compute stage (`docs/GRAPHICS.md`, `GFX9 compute on GC 9.3 (fixed)`) follows the same rule, and stays off until the settings say `gfx9_compute true`. `gfx9_compute.s` is the shader source. `gfx9_compute_shader.h` is only regenerated from it with the recorded `llvm-mc` command, never edited by hand. The kernel stage (`docs/GRAPHICS.md`, `GFX9 kernel on GC 9.3 (fixed)`) follows the same rule, and stays off until the settings say `gfx9_kernel true` (default on a release-supported GPU). The interrupt stays off until the settings say `gfx9_irq true`, and the GART test until `gfx9_gart true`, with the same exception. The workload and compute stages stay opt-in everywhere. The reset after a hang (`docs/GRAPHICS.md`, `GFX9 reset on GC 9.3 (fixed)`) follows the same rule: do not change the PSP ring stop, the reset frame, the restart or the hang policy unless the user asks; a change needs a boot on the 5625U that passes boots 2 and 3 of the M10 stick. Do not change the stop order, the page-table base, the PTE flags, the invalidate word, or the ring-index formula unless the user asks. A change needs a boot on the 5625U that lands the K2 fence, recorded in `CHANGELOG.md`, and an update of that contract. The stop at shutdown (`docs/GRAPHICS.md`, `GFX9 stop at shutdown on GC 9.3`) follows the same rule: do not change the hook's order (CP halt, RLC halt, PSP DESTROY_TMR, PSP ring stop, interrupts off, VM 0 back, VMIDs 1 to 15 off, VM 0 invalidate, GFXHUB L1 and L2 off) or its registers unless the user asks; a change needs a restart and a power off on the 5625U without the caps lock blinking, followed by a start that writes scratch `0xDEADBEEF`, recorded in `CHANGELOG.md`.

## The pebble

The R5 wave pebble has one source (owner, 9 Dec 2026): `distro/artwork/r5-symbol.hvif`, written by `scripts/generate-r5-artwork.py`, with no gloss line and no shadow. Every program draws it with `r5_pebble_bitmap(side)` from `R5Pebble.h`, at the size it is shown, 1:1, never scaled or cut off, so it is sharp at every size. Its only movement is a fade, out and in like a loading screen, or in once. The boot picture and the splash come from the same generator and have the same size. Do not copy the pebble's bytes or coordinates into another file, do not draw it by hand, and do not add a gloss, shadow, outline or other movement unless the owner asks; the check `pebble-one-source` of `scripts/check-pr-policy.py` fails a pull request that does. A change to the pebble goes through the generator, run in WSL, and its `--check`. Details: `docs/ICONS.md`, "The pebble". Exception (owner, 13 Dec 2026): the 3D demo WavePebble 3D draws the pebble as a glass stone with light, shadow and motion; the mesh comes from the same generator. Its program icon (owner, 20 Dec 2026) is the pebble in perspective, leaning back, with a rim, the black line and a shadow on the floor: the pebble's own style and paths, placed by shape matrices, written by the same generator.

## Settings window

This layout is fixed. Do not move it.

- Every Settings page is an add-on in `add-ons/Settings`, one page per add-on, built with the `Addon` rule (`distro/settings/ModuleAPI.md`). The Settings program holds only the window, Home, the list, search, the lock and the loader. Do not build a page into the program.
- The list starts under the yellow tab and runs down to Search. The list and Search are 200 wide. A home card is at least 280 wide. The window opens at 1030 by 610. The shortest size is 910 by 560. Pages under a category are alphabetical by name. Information stays first under System. A category card and the subtitle of an open page use that page's description. The list shows Home, then the categories, a separator, then About R5 with its four pages (What's new, Credits, License info, Software update). Only the category (or About R5) of the open page is unfolded. Search filters the list and finds all five About R5 pages.
- Leave that order, and these five descriptions, as they are until the user explicitly asks to change them. Another Settings task does not include reordering the list or rewriting these lines. Information: "About this computer". Virtual memory: "Extra memory stored on disk". Wallpaper: "Desktop background". Desktop and Deskbar: "Desktop icons, Deskbar place and menu". Notifications: "Manage alerts and notifications". Each line is both the card and the subtitle.
- The title and the subtitle sit beside the list.
- Every page of this Settings application shows its icon at the right of that title block. A new page adds its icon in `module_icon()` in `distro/settings/SettingsWindow.cpp`. Home uses the Settings application icon. The Settings application icon is the blue gear (owner, 19 Dec 2026), written by `scripts/generate-settings-icon.py`, with no wrench. A category uses the icon already stored for that category.
- Those page icons, and the icons on the home cards, get the Haiku preferences wrench on top. That is `r5_settings_apply_prefs_overlay()`. Do not draw one of those icons without it. The wrench is only for this Settings application and the modules inside it. Exception (30 Nov 2026): About R5 is a Settings page (with What's new, Credits, License info, and Software update under it), and the icons on the About R5 pages—including the page icon at the right of the title and the About R5 row in the list—get no wrench. Exception (owner, 10 Dec 2026): the Online accounts page icon, its home card and its list row are the Locale globe with People at the lower left and get no wrench (`docs/design/MAIL.md`, decision 21); it is drawn with `r5_icon_apply_overlay_at()` in `module_page_icon()`. About R5 is the Settings page `about`: every R5 entry point opens it with `r5_settings_open_page("about")`, and no program builds an About window of its own. The program `AboutSystem` is only a stub with the old signature `application/x-vnd.Haiku-About`: it opens that page and quits, so `run_be_about()` and a launch by that signature land there. Its file keeps the What's new and license texts the Settings pages read, and the icon.
- The page content is the only part that changes. It sits under the subtitle. When a page is taller than that area, a scrollbar appears on the page. The list, the title, and the bottom row do not move.
- A box title in ordinary text is bold: the screen size (or Display), Workspaces, Applications, Menu, Window, Preview, Device, and R5 Operating System. Enable notifications and Enable virtual memory are bold because they are the box title. A menu on the box border stays plain.
- Desktop and Deskbar is a page in this window. It messages the running Deskbar as soon as a value changes, and it does not write Deskbar's settings file. The Deskbar preferences program only opens this page (a launcher since 10 Dec 2026, `docs/design/SETTINGS-LAUNCHERS.md`). "Deskbar preferences…" in the Deskbar menu opens this page. The Deskbar menu has a Settings item with the Settings application icon, under Mount, that opens Settings on Home (`r5_settings_open_page()`). The clock is not part of that page. Where the bar sits is chosen on the screen picture.
- `r5-desktop` gives the session user `config/cache` and `config/settings`, including `settings/system`, before it drops uid. The image creates those directories as root, mode 0755. Driver settings belong to the computer (owner, 9 Dec 2026): `/boot/system/settings/kernel/drivers`, which only root writes. Media's latency choice, Display's screen places and Screen's boot mode are written there through the lock (`r5_admin_set_driver_setting()`), like Virtual memory.
- Notifications is a page under System. It writes `~/config/settings/system/notifications` immediately, the file the notification server reads. Where a notification appears is a screen picture: the four corners, or against the Deskbar. The notification server is a system service (uid 0) and must not create that file. The Notifications program only opens this page (a launcher). Defaults restores notifications on, a timeout of 10 seconds, a width of 300, and the lower right. It does not clear the application list. Revert restores the whole page, including that list.
- Search stays under the list. The bottom row is the lock, Revert, and Defaults, in that order. While the lock is closed and something on the open page or tab waits for it, the line "Click the lock to make changes." stands between the lock and Revert, and a click on a part that waits for the lock opens the administrator prompt and does nothing else (owner, 24 Dec 2026, #5246). There is no Back button and no Home button. Home is the first list item. The lock calls `r5_button_set_lock()` and is the same height as Revert and Defaults. Closed is `R5_ICON_LOCKED` (Haiku `Action_Logout`). Open is `R5_ICON_UNLOCKED` (Haiku `Action_Login`). The lock does not get the wrench. A page that requires an administrator is gray, and nothing is written, until the lock is open. The lock opens the administrator prompt on Sign in's own screen (`BAdminKit::BAdminRequest`, `docs/LIBR5.md`): an administrator answers Yes or No, a standard account picks an administrator and types that password. A Yes covers every such page until Settings quits, or until the screen is locked, the person switches or logs out. An administrator also starts locked (owner's choice, 2 Dec 2026). Lists still scroll.
- Theme is a page under Personalization (23 Nov 2026, `docs/design/THEMING.md`), after Desktop and Deskbar by the alphabetical rule. The subtitle and card are "Choose how windows, controls and the Deskbar look". It shows the theme cards, Mode (Light, Dark), the accent, and the Parts box (Windows, Controls, Scrollbars, Deskbar, Effects), with "Save as theme…" and "Delete" next to the cards. A change is applied at once through libr5ui's `set_theme()`. Revert puts back the theme from when the page was opened; Defaults chooses R5, light. The page is not locked. There is no Appearance page. The Deskbar values are the same as on Desktop and Deskbar, which stays. A theme is a saved combination of parts, not a drawing engine (`docs/LOOK.md`, "Themes").
- Fonts is a page under Personalization, with a box Antialiasing. The subtitle is "Change the default fonts". There is no Appearance page: its colors and its look and feel are on Theme since 25 Nov 2026. A change is applied at once. Revert and Defaults are the window buttons. The page is not locked. The Appearance program only opens this page (a launcher). That does not change the order or the five descriptions above.
- Display is a page under System. It stays gray until an administrator opens the lock. Resolution, colors, and refresh wait for Apply, then ask to keep the picture. After 12 seconds without a choice the previous picture returns. Exception (owner, 12 Dec 2026): Scale is a personal setting. It works while the lock is closed and applies at once, without Apply and without the question to keep the picture. Workspace columns and rows change immediately. Revert restores the mode and the workspace layout from when the page was opened. The separate Screen program stays installed. The screens are drawn by `BScreenArrangement`, which uses `r5_screen_draw()`. Notifications and Desktop and Deskbar use that call.
- Virtual memory is a page under System. It writes `/boot/system/settings/kernel/drivers/virtual_memory` immediately, the file the kernel reads. A change takes effect on the next start. The VirtualMemory program only opens this page (a launcher). Defaults restores swap on, automatic size, and the boot volume. Revert restores the values from when the page was opened.
- A change is applied immediately. There is no Save button. Revert puts the page back to the values from when it was opened, and applies those. Defaults puts a page back to its factory setup, and applies that. Defaults stays disabled on a page that has no factory setup.

Do not open Tracker’s private resources, and do not read `libtracker.so`, to draw an icon. The public calls are `r5_icon_bitmap()`, `r5_vector_icon_bitmap()`, `r5_file_icon_bitmap()`, and `r5_mime_icon_bitmap()`, plus the matching `r5_button_set_*()` calls that size the button, including `r5_button_set_lock()`. Predefined icons are `R5_ICON_BACK`, `R5_ICON_FORWARD`, `R5_ICON_UP`, `R5_ICON_HOME`, `R5_ICON_UNLOCKED`, and `R5_ICON_LOCKED`. Their numbers stay fixed. A new predefined icon is added at the end of that enum, with the unmodified picture and a line in `docs/ICONS.md`. Any other icon is a vector buffer, a file path, or a MIME type passed to those calls. The library is the shared library `libr5icons.so` from `distro/icons`. The regular image and the minimum image both install it in `/system/lib`. Link `libr5icons.so`. Do not put these calls in `libbe`.

`docs/SETTINGS.md` describes the same frame. `docs/ICONS.md` is the icon contract. `docs/LIBR5.md` is the shared-library contract.

## LibR5

These libraries sit next to `libbe`. They do not replace it. A Haiku program that links only `libbe` keeps that ABI. Do not add these calls to `libbe`. Do not add a function here only to rename a `libbe` call.

A helper written for R5, and used by more than one program, goes in one of these libraries. Add the function at the end. Do not change a function that already shipped. Describe the call in `docs/LIBR5.md` in the same change. The C++ is MIT, so any application can link these libraries. Code added to them must be MIT-compatible. A program that does not link it is unchanged.

Before UI work, read `docs/LIBR5.md`, `docs/APPEARANCE-KIT.md`, R5Book and one existing Settings page. Look for an existing implementation in this order: the R5 libraries first (the docs above and the headers in `distro/ui` and `distro/icons`; a header is right where a doc is behind), then the Haiku kits and Haiku's own apps and preferences (`haiku/headers/os`, `haiku/src/kits`, `haiku/src/apps`, `haiku/src/preferences`). Use the first one that fits. When the owner points to an existing implementation, use that one. If none fits, stop and say why; do not write a second one.

API style follows BeOS and Haiku. Something an application asks the person, or an object it keeps (a request, a panel, a view), is a class in an R5 kit namespace (`BAdminKit`, `BAppearanceKit`, …) with the Be Book conventions: `Go()` and `Go(BInvoker*)` like `BAlert`, answers as a `BMessage`, `status_t` results, `InitCheck()`. A quiet system query or service call is a C function with the `r5_` prefix, like `find_directory()` and `get_team_info()`. A kit may have both; the class is built on the C call. Do not invent a pattern that the Be Book or Haiku does not use: find the nearest Haiku class and copy its shape.

- `libr5icons.so`, header `R5Icons.h`, source `distro/icons`. Icons. `docs/ICONS.md`.
- `libr5ui.so`, headers `R5UI.h` and `Card.h`, source `distro/ui`. The screen picture, and the Appearance Kit classes (`BAppearanceKit::BCard`). `docs/LIBR5.md`. Which class to use for what: `docs/APPEARANCE-KIT.md`.
- `libr5admin.so`, header `R5Admin.h`, source `distro/admin`. Admin requests: a request that a service carries out because of who sent it goes through `r5_admin_send()` to the service's admin port, where the kernel names the sender. Never decide by `BMessage::ReturnAddress()` or `IsSourceRemote()`. `docs/LIBR5.md`, "Admin requests"; R5Book `admin-kit.html`.
- `libr5bt.so` (`R5Bluetooth.h`, `distro/bluetooth/lib`) and `libr5wifi.so` (`R5WiFi.h`, `distro/wifi/lib`): the Bluetooth and Wi-Fi Kits. `docs/LIBR5.md`.
- `libr5storage.so`, header `R5Storage.h`, source `distro/storage`. Storage calls: the person's own folders (`r5_find_documents_directory()`). `docs/LIBR5.md`.

The regular image and the minimum image both install them in `/system/lib`. The soname has no version suffix.

More R5 libraries: `libr5archive.so`, `libr5doc.so`, `libr5game.so`, `libr5graphics.so`, `libr5media.so`, `libr5networksettings.so`, `libr5online.so`, `libr5power.so`, `libr5security.so`, `libr5spell.so` and `libr5update.so`. Headers and sources: the table at the top of `docs/LIBR5.md`. `libr5display.so` is private: only the screen drivers use it.

## Compatibility

Keep Haiku APIs and, where practical, ABI for the same CPU architecture. Prefer additive APIs. Do not replace a working component only to look modern.

R5 may add APIs, services, and desktop features without upstream approval. Do not revert R5 behavior just to match Haiku. Do not merge `upstream` blindly: check overlays, APIs, and supported arches.

If a break is required: document why, what it hits, and the migration path.

## Licensing

Full policy, inventory, and the VirtualBox 7.2.22 assessment: `docs/LICENSING.md`. User-facing list: `THIRD_PARTY_NOTICES.md`. Unmodified texts: `LICENSES/`.

R5 is multi-license. New R5-owned files are `MIT` with an SPDX header, so other Haiku-based systems can take them. Since 12 Nov 2026 that is the default for all R5 code, not only libraries and headers. Code from someone else keeps its own license: GPL code stays GPL, and its `-only` or `-or-later` stays as written. Haiku files keep their original license and copyright. Do not relicense GPL-2.0-only code as GPL-3.0. Do not combine GPL-2.0-only with GPL-3.0 in one work. A separate kernel module does not by itself make GPL code independent of the kernel. Do not paste GPL code into an MIT file.

Do not assume the Haiku tree is all MIT. Do not drop a suitable driver only to keep a single license. Do not rewrite license headers in bulk, except by an explicit decision of the user, as on 12 Nov 2026. The file-by-file audit, REUSE lint, and About credits view are not done.

When a file contains both original Haiku code and R5 changes, keep the original header and copyright. Mark the R5 portions with SPDX-Snippet tags, `MIT`: copyright 2026 R5 Operating System Contributors for work by the R5 team, or the author's own name for an outside contributor. Since 3 Dec 2026 new R5 code uses "R5 Operating System Contributors"; existing "R5OS Contributors" lines are the same group and are not rewritten. A change by another fork keeps that fork's author as the snippet copyright. In a BSD or other permissive file the R5 snippet is MIT too. A snippet wraps whole statements, declarations or `#if` blocks, never part of one: an `SPDX-SnippetBegin` or `SPDX-SnippetEnd` line does not sit inside a statement, an argument list, an initializer list or a brace pair; the check `snippet-placement` of `scripts/check-pr-policy.py` fails a pull request that adds or moves one there. A commit that takes code from another project (RenkuOS, air/OS, another fork, a Linux reference) carries two trailers, `Ported-from:` (project, file and commit) and `Ported-from-license:` (its SPDX licence), next to the SPDX snippet and the `THIRD_PARTY_NOTICES.md` entry; the check `ported-from-pair` fails a commit that has one without the other. A binary follows the licenses of the parts it is built from.

Not relicensed on 12 Nov 2026: the VirtualBox Guest Additions patch and notices (GPL-3.0-only) and the R5 artwork and brand files (`distro/artwork/`, `r5_disk_badge.h`), which stay GPL-3.0-or-later until the user decides.

Before adding a component, report project, SPDX license (`-only` or `-or-later`), copyright, integration, source-offer duties, and combination questions. Uncertain kernel integration stays out of the image until reviewed. Credit shipped third-party code from `THIRD_PARTY_NOTICES.md` (AirPlay detail: `distro/airplay/THIRD_PARTY.md`). Do not invent copyright holders.

## AI

Use AI to read code, patch, port, test, review races/overflows, and write changelog/tracker files. Generated code is not automatically correct. Verify against source, build, and boot. Prefer small diffs. No drive-by refactors.

Kernel, MMU, scheduler, drivers, filesystems: inspect the path and fail cases. Compile success is not a kernel fix.

**Hardware and driver work: reference first, whole diff, one round.** When R5 behaves differently from Linux on real hardware, first capture what Linux does on the same hardware: an mmiotrace, register reads and firmware commands (`docs/HARDWARE-BRINGUP.md`, `scripts/hw-trace/`). Then compare the whole R5 path against it, every register write and firmware command, decoded per field. List all differences, and fix them all in one change before the next hardware test. Do not stop at the first finding, and do not test one guess per stick. A brief for such work says so. The owner can override this for a specific test; when the owner does, follow it and say so in the handover. In Nov 2026 one full diff of the HDMI path found 16 differences that eight one-guess sticks had missed.

## Architectures

Official targets are **64-bit only**:

1. **AMD64** (`x86_64`) — primary. Ryzen 5 5625U is the reference machine. A Lenovo X1 Carbon Gen 8 is the second AMD64 machine, for Intel graphics and Wi-Fi.
2. **ARM64** (`aarch64`) — QEMU first, then hardware.
3. **RISC-V 64** (`riscv64`, RV64GC) — after AMD64/ARM64 are usable.

Do not spend effort on 32-bit x86, ARM32, PowerPC, SPARC, or m68k except to keep the tree building. Do not drop Haiku 32-bit ports in drive-by commits.

One OS, three targets. Keep CPU-specific init, traps, page tables, and atomics in arch directories. AMD64 success does not prove ARM64 or RISC-V.

Support levels (do not skip): **buildable → bootable → functional → desktop-capable → release-supported**. Compiling is not “supported”.

## Development loop

1. Run relevant tests; inspect the diff for unrelated edits.
2. Commit locally. Ticket-status changes must include `python3 scripts/tracker-report.py` plus `tracker/r5-status.tsv` and `tracker/STATUS.md` in the same commit.
3. Build AMD64 from your own worktree with `scripts/build-locked.sh` in WSL. It applies `distro/` (`scripts/apply-overlay.sh`) and jams under one lock on the shared WSL Haiku tree. The apply first puts back what another worktree left in that tree (`scripts/tree-owner.sh`). Do not run `apply-overlay.sh`, an `apply-*.py` and `jam-r5-raw.sh` one after the other. Do not reset or `git clean` the shared tree, and do not change another session's files in it.
4. Boot QEMU on your own copy of `r5-os.image`. `scripts/run-qemu-r5.sh` stops every QEMU, so do not use it while another session may run one. When a QEMU or VirtualBox run is done, delete your own image copy and its temporary folder in WSL. Keep only what the report needs (screenshots, logs) in `generated/`. Do not delete another session's files.
5. For arch-specific code, test that arch (or state that it was not tested).
6. Update `CHANGELOG.md` (newest first) for user-visible behavior, chosen paths, mistakes, and limits.
7. Ask before `git push` / PR to `main`.

A USB stick is written only with `scripts/write-stick.py <image>`, from Windows Python (`py`). The script asks for elevation itself, writes only to a known test stick (the SanDisk Ultra USB 3 or the old General UDisk, list `STICK_NAMES`), and checks the read-back hash. After a boot, `scripts/read-stick-logs.py` copies the self-test, the syslog, the session log and the radeon_hd settings into `generated/boot-5625u-<n>/`. It only reads, it refuses disk 0, and it asks for elevation itself. If it needs a change (a larger image, another stick, a new Windows error), change that script. Do not use PowerShell, `dd` or another tool to write a stick, and do not write a new writer script. Build the stick as the normal output (`r5-os-anyboot.iso`), and give a copy a name with `stick` in it only when it must be kept apart. After a matching write the script removes older `*stick*` images in that folder and in the WSL `r5os` folder (`--keep-old` keeps them). Do not leave `-part`, `-m4` or `-vm` images behind; remove them when the stick is written.

Never imply hardware, Wi-Fi, or LAN tests that did not run. **QEMU usernet is not a LAN** (no mDNS multicast, no Wi-Fi device, no AirPlay speakers). For LAN on Windows use VirtualBox bridged (`scripts/run-vbox-r5.ps1`). The image has the 7.2.22 Guest Additions (`docs/VBOX-GUEST.md`): `vboxsf` is present but the script adds no share, the display follows the window for the administrator only ([#4055](https://github.com/r5-operating-system/r5os/issues/4055)), and there is no VirtualBox drag-and-drop. VirtualBox clipboard mode stays off. Text clipboard is COM1 (`docs/vbox.md`), not VBox Shared Clipboard.

If a test cannot run, say which one and why.

## Overlays and native source

R5 is an independent Haiku fork. `origin` is the product. `upstream` is fetch-only. Do not push to Haiku remotes or open PRs against Haiku.

All OS behavior and R5 changes belong in native source under `distro/` (copied into the Haiku tree at apply time). Do not add new overlays. Do not add Python whose purpose is a string patch of Haiku C++.

Copy relevant Haiku files into `distro/` when you need to change them. Keep the original MIT license and copyright notice. Apply R5 changes on top and mark those changes with SPDX-Snippet tags and an MIT notice. The original Haiku portions remain MIT.

Existing `apply-*.py` may only copy `distro/` files, Jam `SubInclude`, launch jobs, or other idempotent hooks. Fail loudly if a required pattern is missing. New features go in `distro/users`, `distro/login`, `distro/graphics`, `distro/media`, `distro/kernel`, and the other `distro/` trees — not `replace_once`.

`replace_once` matching a short substring can insert duplicates. After apply, grep for doubled `SYSTEM_SERVERS`, `SYSTEM_PREFERENCES`, launch jobs, and includes.

Hook new `apply-*.py` into `scripts/apply-overlay.sh`. Keep upstream imports distinct from R5-only changes. Temporary overlays must not become silent architecture.

To retire an overlay: land the native replacement in `distro/`, jam, boot, compare behavior, then remove the old patch. Do not delete overlays wholesale. Keep Python for jam, image, tracker, and tests.

Older string patches are still in some `apply-*.py` scripts. Do not add more. Retire them by copying the file into `distro/` as above. Migration order for accounts: `docs/MULTIUSER.md`; its list of scripts is from October 2026 and not complete, `ls scripts/apply-*.py` is.

## Multi-user

Product accounts: one or more **administrators** (the image account is `user`) and optional **standard** people. Everyone lives in `/boot/home/users/<name>`. Names like `nicky` in tests are fixtures from Users & Accounts, not image users. System logins (`sshd`, `ftp`, `nobody`) are not people.

The image still ships `user` as uid 0. On the first Sign in, Login moves that account to the first free uid ≥ 1000 and keeps a locked `root` at uid 0 (build 10007, `docs/MULTIUSER.md`). Login, launch_daemon, and the registrar stay uid 0. Sign in gates Tracker/Deskbar, which then run as the signed-in account and home; Log out returns to Sign in on the same session. Extra homes are mode `0700`. Uid 0 still reads them. Tested in VirtualBox: `user` cannot list a standard person's home. Fast user switching shipped in build 10074 (`docs/MULTIUSER.md`). Do not claim that uid 0 cannot read homes.

Home layout (owner, 9 Dec 2026): "`/boot/home` becomes a root-owned system folder. Every person, the administrator too, lives in `/boot/home/users/<name>`, mode 0700. Root's home is `/boot/system/var/root`, mode 0700. For uid 0, every `B_USER_*` and `B_FIND_PATH` user location resolves to root's own folder." All administrators are equal; the last-administrator rule protects. There are no compatibility links in `/boot/home`, and no home packagefs. Details and the move of an older disk: `docs/MULTIUSER.md`, "Chosen home layout". Do not hardcode home paths in apps; use `find_directory` / POSIX `getpwuid`.

One desktop is shown at a time; the desktops of other signed-in people are hidden. Do not run the whole desktop as root to make admin UI easy. Privileged work (useradd) through a checked helper. Haiku already has `src/apps/login` (`BLaunchRoster().StartSession`) and `src/bin/multiuser` (`useradd`, `passwd`); reuse them. Ticket #8940 is the login-screen tracker item.

Password material must not appear in logs, process argv, or What’s new text.

## launch_daemon and Deskbar

- A **service** that `Quit()`s is restarted forever.
- A **job** without an `on …` event often never starts. User-session jobs belong in `data/launch/user` under `target desktop` (e.g. `on initial_volumes_mounted`, `requires` Deskbar).
- Deskbar replicants: export `instantiate_deskbar_item` **and** a non-inline `_EXPORT Class::Instantiate(BMessage*)`. Do not `load_add_on` a full server (OpenSSL, Media Kit, globals) into Deskbar. `BView::Archive` may write `class=BView` first; replace it. Dummy AddItem id `999` plus `HasItem=0` means unarchive failed.

## Networking claims

Do not claim AirPlay 2 pairing/PTP, mirroring, or LAN discovery unless implemented and tested on a real network. Credit third-party code (license + AboutSystem / `THIRD_PARTY_NOTICES.md` / `docs/LICENSING.md`).

## Tracker and changelog

Keep `tracker/STATUS.md` current. After any ticket-status change, run `python3 scripts/tracker-report.py` and commit `tracker/r5-status.tsv` with `STATUS.md`. Implemented ≠ tested ≠ verified.

`CHANGELOG.md`: problem, what changed, upstream ticket if any, limits, how/where tested. Newest first. Record mistakes and the fix. Do not claim working behavior without evidence. Distinguish compile, test, and confirmed R5/LAN results. Never invent test results.

`CHANGELOG.md` holds the current week. Older weeks are in `docs/changelog/YYYY-Www.md`, moved word for word; the list is at the top of `CHANGELOG.md`. Search both. When a new week starts, run `python3 scripts/changelog-archive.py` before adding an entry. Do not edit or shorten archived entries.

After a task, report **Veranderd / Getest / Onbewezen / Documentatie**. Tracker edits: `python3 scripts/tracker-report.py` and commit `tracker/r5-status.tsv` with `STATUS.md`. Code, changelog, and tracker must not contradict each other.

GitHub issues on `origin` are the lead, including open Haiku Trac tickets. Those are labeled `haiku` and mapped in `tracker/github.tsv` (`<!-- haiku-ticket:ID -->` in the body). Multi-user: [#63](https://github.com/r5-operating-system/r5os/issues/63). Mixxx: [#55](https://github.com/r5-operating-system/r5os/issues/55). After a new Trac CSV: `scripts/tracker-import.py`, then `scripts/sync-github-issues.py`. The sync creates missing issues and closes ones already `fixed` on `origin/main`, with a comment that quotes the status note. It does not reopen a closed issue because Trac still lists it. When a change lands: comment on the matching issue with build, limits, and how/where it was tested; close it if that request is done. If only part shipped, comment and leave it open. Do not mark CHANGELOG/STATUS done while the GitHub issue stays open, or the reverse. What's new stays user language. The build link belongs on the GitHub issue.

## Website

The site is https://www.r5os.org/ (GitHub Pages of the same repository, shown through R5's own server; https://r5-operating-system.github.io/ keeps working and must not be redirected, because the update service refuses a redirect), repository `r5-operating-system/r5-operating-system.github.io`. Texts are in `content.toml` there, screenshots in `screenshots/`. It takes What's new, the build number, the merged pull requests and the R5Book from `main` here every day, so `distro/WHATSNEW` must stay current. `docs/website/` here keeps the brand material (the brand kit, the logos, the brand guide and the wallpaper page; its `README.md` lists it). GitHub Pages of r5os stays free for the package repository.

## Versioning

Public: **R5 YYYY.N**, in full R5 Operating System YYYY.N (`2026.1`, …). New year resets N to 1. Unreleased: `YYYY.N-dev` in `distro/VERSION`.

Integer **build** in `distro/BUILD` (authoritative). Sequence: `10001`, `10002`, `10003`, … Never reuse or reset. About R5 is the Settings page `about`. Its header card shows `Version YYYY.N-dev • <arch> • Build N`, from `r5_os_version.h`. What's new is a page of its own under About R5; every section heading carries the version and build (`R5 <VERSION> Build <N> - Title`), newest first, so the current version and build are its first line. Do not hardcode a build number in About R5, the splash, or `wsl-install-branding.sh`.

Jam `HAIKU_REVISION` is `r5-<BUILD>-<VERSION>` (`scripts/r5-version.sh --revision`), so every package version is `r1~beta6_r5_<BUILD>_<VERSION>-1` and the build number decides which build is newer, never a label such as `dev` or `alpha` (owner, 9 Dec 2026). Do not use Haiku `hrev` as the distro version. Keep upstream hrev only where it is still needed for debugging.

Bump `distro/BUILD` by **exactly one** when adding a **What's new** section (`distro/WHATSNEW`). Do not bump on every jam. Headings: `R5 <VERSION> Build <N> - Title`. Newest build first. Preserve older build sections; do not reassign history.

What's new starts with the current build's section, so the version and build show at the top of that page. What’s new is for users (no tickets, hashes, filenames). `CHANGELOG.md` is technical. They must not contradict each other. Do not advertise planned work as shipping.

## Code style

Under `haiku/`: Haiku guidelines (tabs, 100 columns, InterCaps, `f`/`k`/`g`/`s`, two blank lines between functions, C++ casts, `int32`/`status_t`).

https://www.haiku-os.org/development/coding-guidelines/

Match the file you edit. Do not mix a fix with a reformat. Style-only commits say “no functional change”. Use `haiku-format` / `src/tools/checkstyle/` when available.

Desktop forms and the account card: `docs/STYLE.md`.
