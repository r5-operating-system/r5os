# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W48](docs/changelog/2026-W48.md): 2026-11-23 to 2026-11-29, 105 entries
- [2026-W47](docs/changelog/2026-W47.md): 2026-11-16 to 2026-11-22, 239 entries
- [2026-W46](docs/changelog/2026-W46.md): 2026-11-09 to 2026-11-15, 183 entries
- [2026-W44](docs/changelog/2026-W44.md): 2026-10-26 to 2026-11-01, 2 entries
<!-- changelog-archive: end -->

## 2026-11-30 - Build: the About Jamfile is native source, so "r5_os_version.h not found" cannot come back

- Problem: AboutSystem stopped compiling in the shared WSL tree with `r5_os_version.h: No such file`. This happened at least twice. `AboutSystem.cpp` includes `<r5_os_version.h>` (`headers/private/system`). The tree's Jamfile only had `system` in `UsePrivateHeaders` as an old hand edit: no apply script writes it, and the tree's Haiku git HEAD does not have it. When a second worktree's apply touched that Jamfile, `scripts/tree-owner.sh` put it back to HEAD at the next change of owner and the edit was lost. On 30 Nov that happened between the About in Settings work (#4720) and the HDMI round 13 build.
- Change: `distro/rest/src/apps/aboutsystem/Jamfile` is now the native copy (Haiku's file, with the R5 lines in SPDX snippets). It adds `system` and has the `libr5ui.so` link and the `r5_whatsnew.txt` / `r5_licenses.txt` depends, which `apply-about.py` already wrote. `apply-rest-native.py` copies it before `apply-about.py` runs (line 79 against line 99 of `apply-overlay.sh`), so every apply restores it, and `apply-about.py` finds everything in place ("already").
- Also: `scripts/changelog-archive.py` moved week 48 into `docs/changelog/2026-W48.md` (a new week started on 30 Nov). The older week files are unchanged.
- Tested: `apply-about.py`'s `patch_jam()` run on a copy of the new Jamfile changes nothing ("already Jamfile (about text)", "already Jamfile (libr5ui)"). Not tested: a jam of AboutSystem with this file, because the shared tree was busy with two other builds. The next `build-locked.sh` of any worktree on this main is the compile check.
- Note for #4720: its `apply-about.py` adds `AboutContent.cpp` to this Jamfile after the copy, which still works. Better: put that line in this native Jamfile too, and drop the patch.
