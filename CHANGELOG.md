# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W48](docs/changelog/2026-W48.md): 2026-11-23 to 2026-11-29, 105 entries
- [2026-W47](docs/changelog/2026-W47.md): 2026-11-16 to 2026-11-22, 239 entries
- [2026-W46](docs/changelog/2026-W46.md): 2026-11-09 to 2026-11-15, 183 entries
- [2026-W44](docs/changelog/2026-W44.md): 2026-10-26 to 2026-11-01, 2 entries
<!-- changelog-archive: end -->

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
