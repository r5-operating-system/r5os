# R5OS changelog (lokaal)

<!-- changelog-archive: begin -->
Older entries are in `docs/changelog/`, one file per ISO week (Monday to Sunday), moved word for word by `scripts/changelog-archive.py`. Search there too (`grep -r <term> CHANGELOG.md docs/changelog/`).

- [2026-W50](docs/changelog/2026-W50.md): 2026-12-07 to 2026-12-13, 650 entries
- [2026-W49](docs/changelog/2026-W49.md): 2026-11-30 to 2026-12-06, 109 entries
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

## 2026-12-14 - exFAT: fragmented files read wrong, old folder blocks over file data, missed names, deep kernel stack

- **Problem:** RenkuOS ports the R5 exFAT write code, and their reviews and tests found faults (`RenkuOS/Source` pull request 1309). All of them are in R5's own copy too:
  - A read of a file in more than one fragment put the next fragment over the start of the same buffer: `read_file_io_vec_pages()` does not move the position when a read starts at the beginning of a vec and ends inside the run. Visible once the file is no longer in the file cache.
  - A removed folder's cluster could be reused for a file while its changed blocks still sat in the block cache. The cache wrote them over the file data later.
  - `read_dir()` got `B_NAME_TOO_LONG` for an entry that did not fit its buffer, after moving past it: the call failed and the entry was lost.
  - Every write operation kept a 4 KiB block buffer on the 16 KiB kernel stack (frames of 4 to 6.5 KiB). RenkuOS got a double fault with an exFAT image file, where the block reads run another file system on top.
  - After `rewinddir()` the first cluster of a folder was skipped: `Rewind()` left the old entry pointer. This came with R5's copy of the file; RenkuOS had it right and nearly lost it in the port.
- **What changed:** The file data transfer moved from `exfat_vfs.cpp` to `exfat_transfer.cpp`. It moves the iovec position itself and calls `block_cache_discard()` before it writes file data. `DirectoryIterator::GetNext()` goes back to the start of an entry that does not fit and returns `B_BUFFER_OVERFLOW`; a name longer than 255 bytes in UTF-8 can never fit and is left out of the listing. `Rewind()`, `Iterate()` and `LookupEntry()` start again from the first block. The write code's block buffer and cluster batches are allocated.
- **Also from the port:** Two checks on damaged volumes that RenkuOS kept and R5 lacked (`RenkuOS/Source` commit `a6f0f36ea2`). The write code could ask the block cache for a block outside the volume, which panics the kernel; `exfat_store_read()` and `exfat_store_write()` now refuse it (their code, Akakor, MIT). A file size beyond the volume on a FAT chain that loops kept a thread walking it; `DataStream::FindBlock()` and the write code's chain walks now stop at the cluster count. Their other fixes are written here independently: `9ec357c0be`, `51968aa079`, `575ea86763`, `0417767422`.
- **Limits:** A file that was damaged on disk by the old cache writes stays damaged. Files that only read wrong are fine again. `exfat_shell` (Haiku's host shell) does not build with the write code; not changed here.
- **Tested:** `scripts/exfat-write-test.sh` now also builds `DirectoryIterator.cpp` and `exfat_transfer.cpp` against stand-ins in `scripts/exfat-host/` (no exfatprogs needed): it passes, and with the old code the rewinddir, small-buffer, fragmented-read and stale-block checks fail. It also fails a frame above 3 KiB in `exfat_update.cpp`. The changed files and `kernel_interface.cpp` compile with the x86_64 cross compiler. The existing writer tests (`exfat_host`, with ASan and UBSan) pass on images from a throwaway formatter; `mkfs.exfat` was not installed, so `fsck.exfat` did not run. Not built into an image, no QEMU, no hardware.
