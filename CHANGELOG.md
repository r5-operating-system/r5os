# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W48](docs/changelog/2026-W48.md): 2026-11-23 to 2026-11-29, 105 entries
- [2026-W47](docs/changelog/2026-W47.md): 2026-11-16 to 2026-11-22, 239 entries
- [2026-W46](docs/changelog/2026-W46.md): 2026-11-09 to 2026-11-15, 183 entries
- [2026-W44](docs/changelog/2026-W44.md): 2026-10-26 to 2026-11-01, 2 entries
<!-- changelog-archive: end -->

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

## 2026-11-30 - Build: the About Jamfile is native source, so "r5_os_version.h not found" cannot come back

- Problem: AboutSystem stopped compiling in the shared WSL tree with `r5_os_version.h: No such file`. This happened at least twice. `AboutSystem.cpp` includes `<r5_os_version.h>` (`headers/private/system`). The tree's Jamfile only had `system` in `UsePrivateHeaders` as an old hand edit: no apply script writes it, and the tree's Haiku git HEAD does not have it. When a second worktree's apply touched that Jamfile, `scripts/tree-owner.sh` put it back to HEAD at the next change of owner and the edit was lost. On 30 Nov that happened between the About in Settings work (#4720) and the HDMI round 13 build.
- Change: `distro/rest/src/apps/aboutsystem/Jamfile` is now the native copy (Haiku's file, with the R5 lines in SPDX snippets). It adds `system` and has the `libr5ui.so` link and the `r5_whatsnew.txt` / `r5_licenses.txt` depends, which `apply-about.py` already wrote. `apply-rest-native.py` copies it before `apply-about.py` runs (line 79 against line 99 of `apply-overlay.sh`), so every apply restores it, and `apply-about.py` finds everything in place ("already").
- Also: `scripts/changelog-archive.py` moved week 48 into `docs/changelog/2026-W48.md` (a new week started on 30 Nov). The older week files are unchanged.
- Tested: `apply-about.py`'s `patch_jam()` run on a copy of the new Jamfile changes nothing ("already Jamfile (about text)", "already Jamfile (libr5ui)"). Not tested: a jam of AboutSystem with this file, because the shared tree was busy with two other builds. The next `build-locked.sh` of any worktree on this main is the compile check.
- Note for #4720: its `apply-about.py` adds `AboutContent.cpp` to this Jamfile after the copy, which still works. Better: put that line in this native Jamfile too, and drop the patch.
