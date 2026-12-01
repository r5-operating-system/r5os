# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W48](docs/changelog/2026-W48.md): 2026-11-23 to 2026-11-29, 105 entries
- [2026-W47](docs/changelog/2026-W47.md): 2026-11-16 to 2026-11-22, 239 entries
- [2026-W46](docs/changelog/2026-W46.md): 2026-11-09 to 2026-11-15, 183 entries
- [2026-W44](docs/changelog/2026-W44.md): 2026-10-26 to 2026-11-01, 2 entries
<!-- changelog-archive: end -->

## 2026-12-01 - Display: multi-monitor works on the 5625U; on by default

- **Stick of 1 Dec, without seamless** (`generated/boot-5625u-55`). The owner: "everything really perfect now", except where the pointer started.
  - **Placement:** HDMI was dropped at `-1651 -32`, over the panel. The layout snapped it left of the panel: `layout desktop 3840x1112, main 0, 0 at 1920,32, 1 at 0,0`.
  - **Hot plug:**
    - Unplugged at 10:05:30: `connector 1: unplugged`, `screen HDMI-A-1: off`, layout 1920x1080.
    - Plugged in at 10:05:36: `plugged in`, the same layout as before, the same VRAM buffer `0xf4011c0000`.
  - **Also worked:** the main screen choice, Screenshot, Revert, and windows across.
- **Pointer at start:** it started on HDMI, not on the main screen.
  - Cause: input_server scaled its position over the grown desktop.
  - Fix (`InputServer.cpp`):
    - a pointer not moved since start goes to the middle of the main screen;
    - when a screen comes in, the pointer moves with the main screen;
    - one screen with another mode keeps Haiku's rule;
    - otherwise the pointer keeps its place.
- **On by default** (owner):
  - `multi_screen`: on unless `multi_screen false`.
  - `display_core`: on by default on a release-supported GPU. The kernel now publishes the device table's `r5_level` in the shared info (`r5_level`, appended), so no device ID is in the accelerant. `display_core false` and `gpu false` turn it off, and the crash marker still skips it once after a failed start. Every other GPU stays opt-in.
  - `plant-display-core-stick.sh --default` plants the one-shot file as "off", so a stick shows the defaults.
- **Start with a screen on the left** (found in QEMU before the merge, not seen on the stick: there HDMI was dragged left during the session).
  - With `multi_screen_place` already left of the main screen at start, the Deskbar and Tracker's desktop landed on the other screen.
  - Cause, measured with `hey` and a new syslog line per layout:
    - the signed-in desktop starts hidden as one screen at (0, 0), and Tracker and the Deskbar place their windows on it;
    - showing it did not move them;
    - Tracker's `CheckScreenIntersect()` and a `MoveTo()` Tracker computed while hidden, but which arrived after the show, put the desktop window back.
  - Fixes:
    - on show, every window moves by the main screen's place and gets `B_SCREEN_CHANGED` (`Desktop::_R5PlaceWindowsOnShow()`);
    - app_server keeps a desktop-feel window over the main screen whatever move it is sent (`Desktop::MoveWindowBy()`, `ShowWindow()`);
    - a window that starts off-screen goes to the chosen main screen (`VirtualScreen::ScreenFor()`);
    - Tracker's desktop window takes the main screen's place (`DeskWindow.cpp`).
  - Mistake: three tries (`Window.cpp`, Tracker's `Init()` twice) before the race was measured; each cost a build and a QEMU run.
  - QEMU, test screen left of the main screen: the Deskbar at `2303..2559` and the desktop icons and wallpaper on the main screen.
- **What's new:** Build 10083, "Multi-monitor", the owner's text.
- **Not tested yet:**
  - the pointer fix;
  - a start with only the defaults (no one-shot file, no settings lines) on the 5625U.

## 2026-12-01 - Display: seamless boot froze the 5625U; removed

- **Stick of 1 Dec**, with `display_core_seamless true` and `multi_screen true` (report in `generated/boot-5625u-54`):
  - The hook ran ("link 0: VSC SDP colorimetry hidden for seamless boot") and the boot commit returned ("commit of 2 screens: done").
  - Then the panel showed yellow pixels and the machine froze. The report stops after "output 1" during the start, and the marker stayed at 1.
  - The syslog was lost (forced power-off; BFS loses files created since mount).
  - Windows then hung at its next start and went into its recovery environment for a while. When it asked to continue, it started normally.
- **Mistake:** a hardware change went on a stick with only the box behind it. The box checks register writes, not what the panel scans out. AGENTS.md asks for a reference first (here: Linux on this machine), and Linux itself does not boot this panel seamlessly.
- **Removed:**
  - the DM hook, `keepBootPicture` in `libr5display`, the `display_core_seamless` setting, `BOX_SEAMLESS`, and `--seamless` in the stick script;
  - Display Core is back to "no seamless boot", as amdgpu does on DCN 2.1.
- **Not tested on that stick:** the placement fix and hot plug (the machine froze before).
- **Kept:** the placement fix (`r5_nearest_fit()`), QEMU-tested.
- **Safety held:** the marker made the next R5 start skip Display Core.

## 2026-12-01 - Display: screens snap into place; panel without the black flash (opt-in)

- **Stick of 1 Dec (5625U):**
  - Worked:
    - the main screen choice;
    - Screenshot (all screens, or one);
    - windows across the screens.
  - Placing HDMI left of the panel did not take effect. The page stored `multi_screen_place LEN-66ca-U562HTTD -1768 -21`, which overlaps the panel by 152 pixels; app_server refused it and fell back to the right.
  - Hot plug was tried after a restart, when Display Core no longer ran (one-shot switch), so it is untested.
- **Fix:** app_server moves an overlapping or loose place to the nearest place sharing an edge (`r5_nearest_fit()`).
  - QEMU: a drop half over the main screen lands just above it.
- **Seamless boot, opt-in** (`display_core_seamless true`; research in issue #4732):
  - R5's DM asks Display Core for seamless boot and hides the panel's VSC SDP colorimetry capability, the one check this panel fails. R5 drives MSA like the VBIOS.
  - Display Core stays unchanged.
  - Box with `BOX_SEAMLESS=1`: the panel is marked for seamless boot, with no backlight off, no power off and no training; the extended desktop still works.
  - Not on hardware yet.
- `plant-display-core-stick.sh` takes `--seamless` next to `--multi-screen`.

## 2026-11-30 - Display: drag screens, any side, choose the main screen

- **Stick (5625U, `display_core` once, `multi_screen true`)**, the logs in `generated/boot-5625u-51/`:
  - The extended desktop worked: `desktop 3840x1080`, and HDMI on its own buffer `0xf4011c0000` in one commit with the panel (`commit of 2 screens: done`).
  - The owner moved windows across and saw both screens on the Display page.
  - No screen could be picked up on the Display page.
- **Cause:** a click on a tile sends the selection message. The page handled it by rebuilding the tiles (`_UpdatePicture()` → `BScreenArrangement::SetScreens()`), which ends the drag. #4712 never ran the page with two real screens.
- **Fix:** after a click the tiles stay (`DisplayView::fKeepTiles`), and a click on the selected screen changes nothing.
- **Owner's requests, same round** (their desk: HDMI left, laptop right):
  - **Any side.** `multi_screen_place` is relative to the main screen and may be negative.
    - `VirtualScreen::_R5Layout()` places the main screen at (0, 0) and the others, then moves the whole so the desktop starts at (0, 0).
    - The first screen copies its part from its place (`HWInterface::R5SetMainOrigin()`).
    - Desktop moves windows with their screen and sends `B_SCREEN_CHANGED` with each screen's frame.
  - **Main screen.** "Make this my main screen" on the Display page writes `multi_screen_main <key>`.
    - ServerApp swaps the ids of the first screen and the chosen one at the client boundary (`R5ClientScreenID()`), so `B_MAIN_SCREEN_ID` is the chosen screen.
    - The Deskbar and Tracker's desktop window move to it.
    - Revert puts places and main screen back in one write.
  - With Display Core, the main screen's EDID comes from Display Core, so the panel has its own monitor key.
  - A syslog line per layout: `app_server: multi_screen: layout ...`.
- **Screenshot** (owner's request):
  - The whole desktop by default, every screen as one picture; a "Screen" menu (All screens, Screen 1 – name, ...) picks one.
  - app_server's `AS_READ_BITMAP` reads from the whole-desktop back buffer when there is more than one screen. Before, it read the first screen's front buffer, so any other screen came out wrong.
  - `Screenshot.cpp` and `ScreenshotWindow.h` copied into `distro/` for this.
  - QEMU: with PrtScn the preview shows both screens (the test screen's 80 lower lines black); "Screen 1 – QEMU Monitor" gives that screen alone.
- **Mistake on the way:** the checkbox had no target (`SetTarget(this)` missing), so the first QEMU try did nothing. Fixed before the run below.
- **Tested, QEMU/KVM** (private image, the in-memory test screen as the second screen, mouse through QMP):
  - Dragging screen 2 to the left of screen 1 works, and Revert becomes active.
  - Ticking "Make this my main screen" on screen 2: after the swap the page lists it as screen 1 ("The Deskbar is on screen 1"). The Deskbar and the desktop icons left the QEMU screen; the Settings window stayed.
  - Still the same 65 s later.
- **Not proven:**
  - On the 5625U: no stick yet. The owner writes it with me.
  - The test screen's own picture after the change: QEMU was stopped without a disk flush, so neither the picture nor the syslog lines after the drag reached the image.
  - Revert.
- **Limits:**
  - With HDMI as the main screen, a touch on the panel lands on HDMI.
  - Only the main screen has the Tracker desktop (icons, wallpaper).
  - A program that opens a window at a fixed position opens it on the top-left screen.

## 2026-11-30 - Display: extended desktop over the panel and HDMI on Display Core (opt-in)

- Problem: with Display Core (stick 73) both screens showed the same boot frame buffer. app_server knew one screen.
- Change:
  - The layers above the accelerant of #4712 are taken unchanged:
    - app_server: `HWInterface`, `AccelerantHWInterface`, `R5OutputHWInterface`, `ScreenManager`, `VirtualScreen`, `Desktop`, `ServerApp`, `CompositorVulkan`;
    - input_server: the pointer moves over the whole desktop;
    - the Settings Display page;
    - `r5_display_outputs.h` and `r5_monitor_key.h`.
  - #4712's hand-written DCN code is not taken.
  - The accelerant side of `r5_display_outputs.h` is new, on `libr5display` (`r5_display_core.cpp`):
    - every connector except the main screen's (the panel) is an output;
    - it gets its own linear VRAM buffer and its modes from the EDID;
    - one commit shows every shown screen;
    - off is a commit without that output;
    - a hot-plug poll reads the HPD pin every 500 ms and detects again only on a change.
  - `libr5display` gets two calls at the end: `r5_display_edid_modes()` and `r5_display_hpd()`. The AMD engine's `hpd` is `dc_link_get_hpd_state()`.
  - Opt-in: `display_core true` and `multi_screen true`. `plant-display-core-stick.sh --multi-screen` adds the second one.
- Tested, PC box (`BOX_EXTENDED=1`, `BOX_NO_DMUB=1 BOX_EDP_AUX_EDID=1`, also after the #4731 review round):
  - The boot commit, then HDMI on its own buffer: 881 writes, no link training and no stream change. Display Core only changes the HDMI plane, so the panel does not flash.
  - Then HDMI off: only link 1 goes off.
  - The HDMI EDID gives 5 modes. The HPD pins read 1, 1, 0, 0.
- Tested, QEMU/KVM, private image copy:
  - Without settings: the desktop is drawn on one screen.
  - With `multi_screen true` and `multi_screen_test_output 1280x720`:
    - app_server logged `desktop 2560x800, back buffer 2560x800: No error`;
    - the test screen's picture shows the pointer cut at the seam;
    - `hey` moved a StyledEdit window to 700..1400 and 1200..1700.
- Mistake: one QEMU run used an image another session had just built in the shared tree, without this code. It is not counted. Test images are now copied while the build lock is still held.
- Not proven:
  - the 5625U (no stick yet);
  - the Display page with two screens in QEMU (the run that would show it used the wrong image);
  - DP over USB-C (no screen or adapter).
- Limits:
  - The panel keeps its native mode.
  - VRAM for output buffers is not given back until the next start.
  - Comments that say "step 4" or "round 10/11" refer to #4712.

## 2026-11-30 - Display Core: review round on #4731 (Grok review)

- **Problem:** Grok's review of #4731 listed ten findings. Each was checked against the code and against Linux 7.2.11.
- **Changed:**
  - DPCD reads and writes over Display Core's AUX engine retry a DEFER reply (500 us, up to 7 times), like the I2C-over-AUX path. Before, one DEFER failed the whole transfer.
  - `dm_helpers_init_panel_settings` now matches Linux: panel power-sequence extras from the panel patch, DSC allowed on eDP. PSR and Replay stay off only while the DMUB service is not running, because the DMUB firmware runs them.
  - EDID audio without a speaker block gets `DEFAULT_SPEAKER_LOCATION`, as in Linux.
  - The display-core report writes DMCUB code windows 0 and 1 (base, top, offset) at start. The next stick shows where the PSP put the DMCUB code.
  - `docs/DISPLAY-CORE.md`: the DMCUB is loaded by the PSP (the old text said it was not); the GART window is not passed yet; the next-steps list is updated.
- **Not taken:**
  - Grok called finding 1 proven: DMUB starts against an empty code window. It was found by reading code, not measured. In Linux the PSP programs CW0 and CW1 itself and the driver does not copy the code, which R5 does too. Whether R5's CW0 holds the code was never read on the 5625U, so this stays open both ways. That is the reason for the new report lines.
  - `qs_bit` stays 0: Linux does not set it from the EDID either.
  - Passing the GART window needs a kernel field. It is listed as a next step; nothing uses the GART today.
- **Tested:**
  - The PC box (`BOX_EDP_AUX_EDID=1`, with and without `BOX_NO_DMUB=1`): commit of both screens, the same register writes as before.
  - Jam with `build-locked.sh`.
  - Not on the 5625U; the DMUB stays off by default.

## 2026-11-30 - Licences and GFX9 contract for Display Core (#4731)

- `THIRD_PARTY_NOTICES.md` gets "AMD Display Core (libr5display_amd.so)". All 192 built files are MIT, copyright Advanced Micro Devices, Inc. 2012–2026; 187 carry the permission text, 5 the SPDX tag. The compile-time headers (drm_dp.h, drm_dsc.h, drm_hdcp.h, hdmi.h, atom-types.h) are listed with their own notices. No GPL file is built.
- `LICENSES/AMD-Display-Core-MIT.txt` is the unmodified AMD text. `docs/LICENSING.md` gets the inventory row for `distro/display/`.
- `docs/GRAPHICS.md`: the GFX9 ring contract (step 2) now records the DMCUB as tested on sticks 72 and 73, and the reset section notes that the restart repeats the same PSP load, DMCUB included.

## 2026-11-30 - Display: first picture on HDMI from R5 (stick 73, AMD Display Core)

- Stick 73 on the 5625U, with Display Core on through the one-shot switch, without DMUB. The owner saw the picture on both screens: the laptop panel and the Lenovo L22i-30 on HDMI. This is the first time R5 lit HDMI itself; 14 rounds of hand-written DCN code had not.
- The fsynced report (`generated/boot-5625u-54/`):
  - The panel EDID was read over AUX (256 bytes), mode 1920x1080 at 138.77 MHz.
  - HDMI: 1920x1080 at 148.5 MHz.
  - `commit 2 streams: 1`, then both planes "shown" (pitch 7680, the boot frame buffer at `0xf400000000`), and `commit of 2 screens: done`.
  - The marker went back to 0; the one-shot switch reads "off".
- What made the difference since stick 72: the panel EDID over AUX, and the pitch from the kernel's `bytes_per_row`.
- Limits:
  - Both screens show the same boot frame buffer (a mirror). app_server does not know the second screen yet.
  - DMUB is not used (`display_core_dmub` false), because stick 72 had a DMCUB error during the commit with it on.
  - The SMU clock table is Display Core's default, not the SMU's.
  - Off by default. The setting `display_core true` turns it on; the stick used the one-shot file.

## 2026-11-30 - Display: stick 72 read out, two causes found and fixed

- Stick 72 (Display Core with DMCUB): both screens black. This time the report survived, and it names the causes. The one-shot switch read "off" and the marker "0".
  - **Panel:** "link 0: no EDID". The engine read EDID only over DDC; an eDP panel gives it over AUX. Fixed: EDID over I2C-over-AUX, with the E-DDC segment pointer for blocks 2 and up. The DDC path now uses that segment pointer too. Tested in the PC test (`BOX_EDP_AUX_EDID=1`): the panel's 256-byte EDID (one extension; Windows pads it to 384) is read over AUX. The same stick showed that the panel's AUX itself works: its DPCD was read.
  - **HDMI:** Display Core refused the plane ("Pitch support failed validation", 1921 pixels). The driver took the firmware's pitch register plus 1. It now uses the kernel's `bytes_per_row`.
  - **DMCUB:** a "DMCUB error" during the commit. The DMUB start matches Linux's register for register (49 writes, same order; only the window addresses differ). The report now also keeps the DMUB command lines and Display Core's DMCUB state dump.
- GFX9 contract: stick 72 loaded the DMCUB through the PSP (status 0) and then wrote `GFX9 scratch 0xdeadbeef` (`fence landed`). That is the boot `docs/GRAPHICS.md` asked for.

## 2026-11-30 - Display: one full round after stick 71 (DMCUB, full comparison, logs that survive)

- Stick 71 (first Display Core boot, no DMCUB): the HDMI monitor woke up, both screens stayed black, and nothing of the start reached the stick (no syslog, report or marker; the one-shot file still there).
- **BFS:** tested in QEMU by killing it right after the writes. A synced write into an existing file survives. A new file is lost, and a removal is undone. The report, the marker and the one-shot switch are now planted on the stick and only written in place.
- **DMCUB:** the PSP now loads it with the GFX firmware. This is a GFX9 contract change approved by the owner; `docs/GRAPHICS.md` is updated, and the 5625U boot with the fence is still owed.
  - The kernel publishes the result and 1 MiB of VRAM for the DMUB windows in the shared info.
  - The radeon_hd Display Core start uses them, so the VBIOS steps run in the firmware, as on Linux. When the PSP did not load it, the start falls back to the interpreter.
  - Stick 70 (HDMI branch, same PSP step) had the DMCUB at status 0 and the fence landed.
- **Full comparison in the PC test** (R5 model without IOMMU, DMUB on) against Linux without IOMMU:
  - Two faults of mine fixed earlier today: the scanout memory layout and the panel colour depth.
  - The box itself was fixed: it answered from the IOMMU trace, and the DCN segment table is `DMU_BASE`.
  - Result: 665 equal, 120 different. About 110 are status bits and fields that hardware or firmware set.
  - What really remains is the SMU clock table, Linux's SPD/HDR packets, and VSC SDP colorimetry on the panel. None of these explains a black picture. Details in `docs/DISPLAY-CORE.md`.
- Not tested: anything on the 5625U.

## 2026-11-30 - Display: the PSP loads the DMCUB firmware with the GFX firmware

- Problem: Display Core can only use DMUB (the display microcontroller) when its firmware is loaded, and on Renoir Linux has the PSP load it. R5's PSP start did not.
- Change: the owner approved (30 Nov) adding the DMCUB to the PSP firmware pass, as in Linux. Ported from the HDMI branch (`R5-DMUB-FIRST-PASS` in `gfx9_start.cpp`), only the PSP load, not the HDMI code.
  - `radeon_psp_load_engines()` sends `<stem>_dmcub.bin` (GFX_FW_TYPE_DMUB 51, the whole inst_const as Linux sends it) with `LOAD_IP_FW` after the last GFX item. Linux `psp_load_non_psp_fw()` also loads DMCUB after every GFX ucode. A failure is logged and does not stop the ring start.
  - The radeon_hd setting `dcn_psp_dmub_first` (default on for `0x15e7`, off elsewhere); `false` runs the original PSP sequence. The kernel checks the blob's sha256 first.
  - `green_sardine_dmcub.bin` (version `0x0101002B`) is added to the image, `r5_gfx9_firmware.h`, `apply-amdgpu-fw.py`, `THIRD_PARTY_NOTICES.md` and `docs/LICENSING.md`.
  - New shared-info fields for the display engine: `dmub_psp_loaded`, `dmub_fw_version`, `dmub_psp_status`, and a 1 MiB VRAM window for the DMUB regions (`dmub_window_offset`, `_bytes`, `_mc`) that the kernel takes from its pool after the GPU start. The accelerant gets `radeon_vram_address()` and `radeon_read_amdgpu_firmware()`.
- Limits: the staged DMCUB copy (about 120 KiB) is taken from the VRAM pool inside the PSP pass, so the later allocations of the GPU start move up by that much. A restart after a hang loads the DMCUB again but keeps the same window.
- Not tested: not built, not booted. The GFX9 contract needs a 5625U boot that still writes scratch `0xDEADBEEF`, and `docs/GRAPHICS.md` is not updated yet.

## 2026-11-30 - Display: Display Core in the radeon_hd driver (opt-in, off by default)

- Change: the radeon_hd accelerant starts the AMD engine of `libr5display` when the radeon_hd settings say `display_core true` (`r5_display_core.cpp`, one call at the end of the accelerant's start). It is off by default; `gpu false` turns it off too.
  - It shows the boot frame buffer (pipe 0's surface) on every connected screen, in each screen's preferred EDID mode.
  - Without DMCUB, because R5's PSP start does not load it (GFX9 contract): Display Core then runs the VBIOS tables 76, 12 and 4 in the accelerant's AtomBIOS interpreter. The PC test checked this path with `BOX_NO_DMUB=1`.
  - No GART for scanout (`gpu_vm_support` off): the frame buffer is in VRAM, as the firmware scans it.
  - Safety: a marker file skips Display Core once after a start that did not finish. A report file in `~/config/settings/kernel/drivers` is fsynced per line, and `read-stick-logs.py` copies it.
- Build: `scripts/apply-display.py` copies `distro/display` to `src/libs/r5display`, writes `dc-sources.jam` from the fetched Display Core (`fetch-dc.sh`), and adds `libr5display.so` and `libr5display_amd.so` to both images.
  - The engine registers itself through `r5_display_register_engine()`; the earlier weak symbol is gone.
  - Mistakes on the way: jam's line limit (lists now one name per line), a file name that exists twice in Display Core (deeper directories are now searched first), Haiku's own `strlcpy`, and `<float.h>`'s `DBL_EPSILON`.
- Tested: `build-locked.sh` gave `jam_exit=0` and `mesa_exit=0`; both libraries and the accelerant are in `haiku.hpkg`. QEMU (KVM, private image copy) boots to the first-start window, no panic. QEMU has no AMD display, so the new code did not run there.
- Not tested: the 5625U. The first stick boot with `display_core true` is the test.

## 2026-11-30 - Display: AMD Display Core runs on R5's own display layer (PC test, not yet on the laptop)

- Problem: fourteen rounds of copying Linux's register values did not light HDMI on the 5625U. An independent review (`generated/hdmi-research/FRESH-LOOK.md`) found that the copied values belong to a different situation: IOMMU on, two screens, other clocks, and firmware state that a CPU trace does not show. The owner chose to use AMD's own Display Core instead.
- Change: new `distro/display/`, all R5 code MIT.
  - `libr5display` (`lib/R5Display.h`): a vendor-neutral display interface.
  - `libr5display_amd` (`amd/dm/`): R5's replacement for Linux's amdgpu_dm glue, plus small user-space stand-ins for the Linux headers Display Core includes (`amd/compat/`).
  - AMD Display Core itself is not copied into the repository. `amd/fetch-dc.sh` fetches Linux 7.2.11 (commit a2de78ee6e) sparsely; `amd/sources-dcn21.txt` lists the 192 MIT files built for DCN 2.1.
  - `amd/host/`: "Display Core in a box", the engine against a fake 5625U on the PC.
    - It answers reads from Linux's register values of the same laptop and writes the accesses in mmiotrace format.
    - The panel's DPCD comes from Linux's AUX traffic (`aux-from-trace.py`).
    - `compare-state.py` compares its end state with Linux's.
- Result in the box (PC, WSL, gcc 15):
  - Display Core finds the same four connectors as Linux and commits eDP and HDMI 1920x1080 without an error.
  - It sends Linux's SMU messages: DISPCLK 151 and DPPCLK 100 MHz. R5's hand-written start used 720.
  - It sends the same first panel AUX writes.
  - It runs the VBIOS steps as DMUB commands.
  - End state against Linux's: 646 registers equal, 141 different. The bandwidth values differ because R5 has no SMU clock table yet: Display Core used its Renoir defaults. The GART base differs because Display Core reads it from MMHUB, which the box does not model.
- Not tested: anything on the 5625U, a Haiku build, QEMU. `docs/GPU-ARCHITECTURE.md` and `docs/DISPLAY-CORE.md` record the decision and the next steps (SMU clock table, the engine in the accelerant behind an opt-in setting, then one stick).

## 2026-11-30 - About R5: the separate program is now a stub that opens the Settings page (#4728)

- Problem: since #4720 About R5 is a page in Settings, but the old About program (`AboutSystem`, `application/x-vnd.Haiku-About`, about 2300 lines) was still installed. Haiku's `run_be_about()` in `libbe`, a launch by that signature and Tracker's `kShowSplash` still opened its own window. Removing the program outright would make those calls do nothing without an error, and the Settings pages read the What's new and license texts from the program's file. The Information page also takes its icon from that signature.
- Change: `AboutSystem.cpp` is removed. `AboutStub.cpp` (new, MIT) is the program `AboutSystem` with the same signature and the same `AboutSystem.rdef` (texts, icon). It has no window: in `ReadyToRun()` it calls `r5_settings_open_page("about")` and quits. It links `be` and `libr5ui.so`. `libbe` is not changed. `AboutContent.cpp`, `HyperTextView.cpp` and `Utilities.cpp` stay in that directory for the Settings pages. The Jamfile builds only the stub; the catalog for the old window is gone. `scripts/apply-branding.py` no longer rewrites `AboutSystem.cpp`. AGENTS.md ("Settings window") now says About R5 is the Settings page `about`, that every entry point opens it, and that `AboutSystem` is only this stub. `docs/SETTINGS.md` says the same. AGENTS.md ("Versioning") no longer asks the old About window to keep version and build visible while What's new is selected: About R5's header card shows them, and What's new starts with the current build's heading. `scripts/apply-airplay.py` still has an optional patch on `AboutSystem.cpp` in the Haiku tree. That file is no longer compiled, so the patch does nothing; the AirPlay credit is in `AboutContent.cpp`.
- Tested: `scripts/build-locked.sh` (`jam_exit=0`; `AboutStub.o` compiled, `AboutSystem` linked with its resources and packaged). Not booted: how to check `run_be_about()`, `open application/x-vnd.Haiku-About`, Tracker, Deskbar, an `about:` link and the Information icon is in the test issue.
- Limits: not run in QEMU or on hardware.

## 2026-11-30 - Settings: the About R5 documents scroll inside one fixed card, with the text on the card's colour (#4720, Build 10082)

- Problem: after the entry below, the owner reviewed it in QEMU. (1) On What's new, Credits and License info the card's top or bottom edge scrolled out of sight with the page, and the page scrollbar sat outside the card; the owner wants one box with the scrollbar inside it. (2) In dark mode the text area was darker than the card: `BCard` gives its children the dark face (panel mixed with white by 14, `#373d48`) but skips text views on purpose, and the text view set itself back to `B_DOCUMENT_BACKGROUND_COLOR` (`#222732`) when attached and on every `B_COLORS_UPDATED`.
- Change: `AboutTextPage.h`: the card fills the area under the subtitle and stays in place (the page view reports a small minimum and preferred height and no height for width, so the page scrollbar stays hidden). Inside the card, with insets of 1 px so its border stays visible, a Haiku `BScrollView` with `B_NO_BORDER` holds the text and its vertical scrollbar; the text view has the big spacing as its own insets. The text view copies the face of the `BCard` around it when attached and after the card has handled `B_COLORS_UPDATED`. This replaces the height-for-width card of the entry below for these three pages (owner, 30 Nov). The page-scrollbar wheel fix stays for the other pages. `docs/SETTINGS.md` describes the box.
- Tested: `scripts/build-locked.sh` (`jam_exit=0`). QEMU/KVM, own image copy, visible window, font 12: light and dark at 1030×610 and 910×560 (`generated/about-settings-finish/licht2-*`, `donker2-*`, not committed); text and card face measure the same (`#373d48`) in dark. The owner scrolled the three pages with the wheel in light and dark and approved: the card stays, the scrollbar is inside it. My scripted scroll to the end (`hey … _MWC` to the text view) did not move the text, so the end shots show the top; the owner's check covers it.
- Limits: font 18 not checked. Not tested on hardware.

## 2026-11-30 - Settings: About R5 pages fill the page, the document card fits its text, and About R5 opens in Settings (#4720, Build 10082)

- Problem: the owner was not happy with the About R5 layout in PR #4723. (1) On the overview the 2×2 cards ended halfway down the page at font 12: `AboutModule.cpp` added the grid with weight 0 and a glue under it, so the free height went to the glue. (2) On What's new, Credits and License info the document card did not end under the text and the scrollbar behaved strangely: `AboutTextPage.h` guessed the height with a fixed inset (`DefaultItemSpacing() * 2`) instead of the `BCard` insets, measured `MinSize` at the current `Bounds()` width (600 before layout), set a text rect 100000 high with `SetTextRect()` (which also turns that into overridden insets in `BTextView`), and posted itself a `'r5ly'` relayout. (3) The mouse wheel did nothing over a Settings page: `PageScroller` (`SettingsWindow.cpp`) never handled `B_MOUSE_WHEEL_CHANGED`, and the page bar has no target, so `BView` passed the wheel up unused. (4) "About R5" in the Deskbar menu (`run_be_about()` in `BarApp.cpp`) and an `about:` link whose program is missing (`urlwrapper`) still opened the separate About R5 program. (5) The R5 Modern Deskbar button drew a white disc under the wave pebble (THEMING.md A2), so the wave was not see-through.
- Change: (1) the grid gets weight 1 and no glue, as Home's rows do; the rows share the free height, and the page scrollbar takes over when the window is too small. (2) `AboutTextPage.h` no longer measures anything itself: the read-only `BTextView` reports its height for the width (`BTextView::GetHeightForWidth()`), the card's group layout adds its own insets, and `PageScroller` asks for the width it will use. No `SetTextRect()`, no `MinSize`/`PreferredSize` override, no posted relayout; the card has weight 0 with a glue under it, so a short text keeps a short card. The trailing empty lines of the content builders are removed, so the card ends one inset under the last line. (3) `PageScroller::MessageReceived()` moves the page bar with `ScrollWithMouseWheelDelta()`; a list or text field with its own scrollbar still keeps the wheel. (4) Deskbar's `kShowSplash` and `urlwrapper`'s `about:` fallback call `r5_settings_open_page("about")`. `urlwrapper.cpp` is now native source in `distro/kernel/src/bin` (listed in `scripts/apply-kernel-bugs.py`) and links `libr5ui.so` in its own `StdBinCommands` block of that Jamfile. Tracker's `kShowSplash` case was left alone: nothing sends that message to Tracker. The separate About R5 program stays installed. (5) The disc is gone; the wave is a transparent cut-out as in the Settings list (owner, 30 Nov; THEMING.md A2 has the note). `docs/SETTINGS.md` describes the fill, the card height, the entry points and the wheel.
- Tested: `scripts/build-locked.sh` from this worktree, three times (`jam_exit=0`; the second and third are incremental after the wheel and blank-line fixes). QEMU/KVM on an own copy of `r5-os.image`, 1280×800, font 12 (shots in `generated/about-settings-finish/`, not committed): light and dark at 1030×610 and 910×560; the overview cards reach the bottom of the page; each sub-page at the top and scrolled to the end, where the card ends about 20 px under the last line; the end shots taken 3 and 7 s apart are pixel-identical (no jump). The scroll to the end went through the new wheel path (`hey … _MWC` to the page). Revert and Defaults are disabled on all four pages, no wrench on the About icons, only About R5 is unfolded. The Deskbar About R5 message (`Spls`) opened Settings on the About R5 page. The owner checked Search by hand ("about", "credits"): it works.
- Limits: font 18 not checked (the helper that changes the font could not run in the guest, and setting it by hand did not take). The click on the Deskbar menu item itself and an `about:` link were not tried; only the message they send. The Deskbar pebble change was not looked at in R5 Modern in QEMU. Not tested on hardware.

## 2026-11-30 - Settings: About R5 pages (What's new, Credits, License info) and sharp 1:1 icons everywhere (#4720, Build 10082)

- Problem: (1) About R5 lived only in the separate `AboutSystem` program; the owner's 30 Nov design moves it into Settings (overview + What's new, Credits, License info) while keeping `AboutSystem` installed. (2) Icons across Settings and About R5 were soft and showed nearest-neighbour staircase edges because bitmaps were created at truncated fractional sizes (`icon_pixels()` truncates `(int32)side`) and drawn into fractional, off-by-one destination `BRect`s (`BRect(x, y, x + side, y + side)` spans `side + 1` pixels); Home also drew a white disc behind the pebble causing a halo, `AboutSystem` stretched a 256 px PNG with 2×2 bilinear filtering, and `kR5Pebble` was missing the upper-left highlight arc of `distro/artwork/r5-symbol.svg`.
- Change:
  - **Sharp 1:1 icons:** added `r5_draw_bitmap_1to1(BView*, const BBitmap*, BRect)` at the end of `distro/ui/R5UI.h` (`libr5ui.so`, MIT) to draw bitmaps at exact 1:1 pixel size on `floorf` whole-pixel origins. Updated `BSidebarItem` (also removed Home's white disc so the wave hole shows the row colour in light and dark, and floored/reloaded `fLock` on font change), `BPageHeader`, `BActionCard`, `BCardStrip` (1:1 path when not shrinking), `SettingsWindow` (rounded `roundf(u * N)` sizes + `B_FONTS_UPDATED` icon reload), `InformationModule` (`InfoTile`, `DeviceCard`), and `AboutSystem` (`R5MarkView` now renders the HVIF at `roundf(font * 4)` and draws 1:1 instead of stretching `logo.png`). Updated `distro/settings/r5_pebble.inc` (GPL-3.0-or-later) to include the SVG's upper-left highlight arc (`M22,29 C30,17 44,12 58,14`), keeping `distro/artwork/` untouched.
  - **About R5 in Settings:** extracted shared What's new, Credits, and License info builders into `distro/rest/src/apps/aboutsystem/AboutContent.h/.cpp` (added to the native `distro/rest/src/apps/aboutsystem/Jamfile` along with `SubDirHdrs $(HAIKU_TOP) src preferences settings ;` so `AboutSystem.cpp` includes `r5_pebble.inc` directly without extra copy steps in `apply-about.py`). Added four Settings add-ons (`settings_about`, `settings_whatsnew`, `settings_credits`, `settings_licenses`, packaged in `distro/desktop/build/jam/packages/Haiku`) and `distro/settings/about_icons.inc` (unmodified Haiku HVIF exports of `Server_NewsFeed`, `Folder_people`, `Misc_Scroll`, MIT). In `SettingsWindow`, added a separator after the categories followed by About R5 (clicking opens the overview directly) and its three sub-pages; updated `BSidebar::_Install()` so Search matches top-level items too; exempted About R5 pages and its sidebar row from the preferences wrench overlay. Overview card draws the vector R5 symbol with `BShape` (`B_EVEN_ODD`) + `BGradientLinear` (0.7 s fade-in/scale, one 6 s eased 360° gradient turn, then still; instant still when Window effects animations are off), version/arch/build + kernel line (moved from Information's footer; Information's "What's new in this build" now calls `r5_settings_open_page("whatsnew")`), and 2×2 action cards (What's new, Credits, License info, GitHub ↗).
  - **Docs & release notes:** bumped `distro/BUILD` to `10082`, added plain-language `distro/WHATSNEW` entry, updated `AGENTS.md` (Settings window list & wrench exception per 30 Nov owner decisions), `docs/SETTINGS.md`, `docs/LIBR5.md`, `docs/ICONS.md`, and R5Book `docs/r5book/appearance-effects.html`.
- Tested: `scripts/build-locked.sh` (`jam_exit=0`, `mesa_exit=0`, zero warnings in changed files) on merged `origin/main` (`d5c27ccdb2`). QEMU/KVM before/after captures in `generated/about-settings-shots/` at font 12 and 18 in light and dark, 1030×610 and 910×560 (overview fits without scrollbar), plus 400 % crops (`home-icon-400pct-before-after.png`, `hvif-vs-master-400pct.png` from real Haiku `BIconUtils::GetVectorIcon()` vs `rsvg-convert` master SVG across 16–64 px).
- Limits: tested in QEMU only (CPU Painter); not tested on physical hardware (5625U / X1 Carbon) or GPU compositor mode. Separate `AboutSystem` program and Deskbar menu item stay installed as decided.

## 2026-11-30 - Build: the About Jamfile is native source, so "r5_os_version.h not found" cannot come back

- Problem: AboutSystem stopped compiling in the shared WSL tree with `r5_os_version.h: No such file`. This happened at least twice. `AboutSystem.cpp` includes `<r5_os_version.h>` (`headers/private/system`). The tree's Jamfile only had `system` in `UsePrivateHeaders` as an old hand edit: no apply script writes it, and the tree's Haiku git HEAD does not have it. When a second worktree's apply touched that Jamfile, `scripts/tree-owner.sh` put it back to HEAD at the next change of owner and the edit was lost. On 30 Nov that happened between the About in Settings work (#4720) and the HDMI round 13 build.
- Change: `distro/rest/src/apps/aboutsystem/Jamfile` is now the native copy (Haiku's file, with the R5 lines in SPDX snippets). It adds `system` and has the `libr5ui.so` link and the `r5_whatsnew.txt` / `r5_licenses.txt` depends, which `apply-about.py` already wrote. `apply-rest-native.py` copies it before `apply-about.py` runs (line 79 against line 99 of `apply-overlay.sh`), so every apply restores it, and `apply-about.py` finds everything in place ("already").
- Also: `scripts/changelog-archive.py` moved week 48 into `docs/changelog/2026-W48.md` (a new week started on 30 Nov). The older week files are unchanged.
- Tested: `apply-about.py`'s `patch_jam()` run on a copy of the new Jamfile changes nothing ("already Jamfile (about text)", "already Jamfile (libr5ui)"). Not tested: a jam of AboutSystem with this file, because the shared tree was busy with two other builds. The next `build-locked.sh` of any worktree on this main is the compile check.
- Note for #4720: its `apply-about.py` adds `AboutContent.cpp` to this Jamfile after the copy, which still works. Better: put that line in this native Jamfile too, and drop the patch.
