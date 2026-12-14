# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W50](docs/changelog/2026-W50.md): 2026-12-07 to 2026-12-13, 325 entries
- [2026-W49](docs/changelog/2026-W49.md): 2026-11-30 to 2026-12-06, 102 entries
- [2026-W48](docs/changelog/2026-W48.md): 2026-11-23 to 2026-11-29, 105 entries
- [2026-W47](docs/changelog/2026-W47.md): 2026-11-16 to 2026-11-22, 239 entries
- [2026-W46](docs/changelog/2026-W46.md): 2026-11-09 to 2026-11-15, 183 entries
- [2026-W44](docs/changelog/2026-W44.md): 2026-10-26 to 2026-11-01, 2 entries
<!-- changelog-archive: end -->
## 2026-12-14 - uname: the operating system is R5, the kernel name stays Haiku (#5448)

- **Problem:** `uname -s` and `uname -o` both printed Haiku, so nobody could tell R5 apart. `struct utsname` has no OS field: `uname -o` is coreutils' `HOST_OPERATING_SYSTEM`, which gnulib's `host-os.m4` fixes at configure time (host `haiku` becomes "Haiku"). The image shipped HaikuPorts' prebuilt `coreutils-9.11-2`, so a change in libroot's `uname.c` could not reach `-o`.
- **What changed:** `distro/coreutils/build-coreutils.sh` cross-builds coreutils 9.11 as HaikuPorts' 9.11-2 recipe does (same tarball, the patchset of haikuports commit `3cf2696a2dae` fetched by sha256, the same `PATCH()` sed, `CPPFLAGS`, `LIBS` and configure options), plus the cache variable `gl_cv_host_operating_system=R5`; it stops when `config.h` does not say `HOST_OPERATING_SYSTEM "R5"`. Package `coreutils-9.11.r5.1-1` (sorts above 9.11-2), role `image` in `packages.sha256` with a `SHA256-AFTER-BUILD` placeholder, and `pin-haikuports-list.sh` puts it in the image in place of `coreutils-9.11-2`. Licence report in `docs/LICENSING.md` (GPL-3.0-or-later, tarball and patchset in the same release), `THIRD_PARTY_NOTICES.md`, About credits, R5Book `haiku-additions.html` ("uname").
- **Kept:** `uname -s` = Haiku (libroot `sysname`): `config.guess`, autoconf, HaikuPorts recipes, Makefiles, CMake `CMAKE_SYSTEM_NAME`, Python `platform.system()` and Node `os.type()` read it. The release field stays `R1~beta6` style: CMake `CMAKE_SYSTEM_VERSION`, Python `platform.release()`, Node `os.release()` and version checks parse it, so a change is not clearly safe. `sys.platform`, Rust `target_os` and Go `GOOS` are compile-time and do not read uname.
- **Limits:** A cross build: gnulib takes its cross-compile guesses where HaikuPorts' native build ran tests, and the man pages may be help2man stubs; the lead build compares. The image build stops on the placeholder pin until the package is published (owner's OK). A HaikuPorts coreutils 9.12 would sort above this package in an update from HaikuPorts' repository. Tracker's "system folder" warning still names `sysname` (Haiku).
- **Tested:** `check-pr-policy.py`, `check-smap.py`, `bash -n`. Not built, no QEMU (lead's build checks `uname -a`).
