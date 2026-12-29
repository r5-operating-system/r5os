<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Quality checks

The workflow `.github/workflows/quality-checks.yml` runs on every pull request
to `main`, next to the policy checks. It looks for bugs, not for style
(`scripts/check-pr-policy.py` checks style). It takes about ten minutes and is
not a required check yet.

It has two steps. Each one fails with the file, the line and what to do.

## 1. Host tests with sanitizers

`scripts/quality/host-tests.py` builds R5 code on Linux with AddressSanitizer
and UBSan and runs it:

- **bfs**: `bfs_shell` from `haiku/src/tools/bfs_shell`, with R5's copies of
  BFS and fs_shell from `distro/kernel` laid over the Haiku files, as
  `scripts/apply-kernel-bugs.py` does for the real build. The test makes a
  64 MiB volume, copies a large file, a small file and an 80-file tree in,
  makes an index, queries by name, and runs `checkfs`. Then it mounts the
  volume again, checks that the index is still there, reads everything back
  and compares it byte for byte, deletes and renames, and runs `checkfs`
  again. `bfs_shell` runs in its non-interactive mode (`-n`), so every
  command's status is checked. Every count `checkfs` prints must be 0.
  After that the same volume is used on a disk that refuses writes to the
  log, the superblock or one metadata block (`bfs-write-faults.cpp`, put
  between `bfs_shell` and its writes by the linker). The volume must become
  read-only, `sync` must say so, and the next mount must find no damage.
  Last, writes into files and attributes that stop early, with and without an
  error (`bfs-short-writes.cpp`, put between BFS and the file cache by the
  linker): the contents and the size are compared, also after a new mount.
  Attributes that are written in pieces, in the inode, out of it and with gaps,
  have to come back whole (`run_bfs_attribute_pieces()`).
  The same for a file that is cut to nothing first, with and without a size
  index, for a rename that has to move an attribute, and for a file that
  `checkfs` removes. Nobody may cut or write a symlink itself, also when BFS gets
  that request past the VFS (`bfs-links.cpp`). Then the old pages of a file that was cut
  (`removed_pages.py`, `removed-pages.cpp`): BFS, FAT, ext2 and NTFS each run in
  fs_shell with real threads, and a stand-in for the page writer writes the old
  pages as late as it can, together with a page of another file. The new data
  has to stay, and a wait that hangs ends the test after 10 seconds. It also
  checks who may set a size, a larger size while another thread uses the file,
  FAT and ext2 on a disk that refuses metadata, BFS when it makes an attribute, a
  link or a file that has to go again while the page writer still has its node, and that `fsync()` and `sync()` end while another
  thread cuts the file. Last, what `sync()`, `fsync()` and the unmount of ext2
  leave on the disk (`ext2_sync.py`, `ext2-sync.cpp`), with a journal, without
  extents and without a journal: `e2fsck` has to find nothing, and a new mount
  every change. The same files have the tests for a full ext2 volume, for sizes at
  the end of an indirect block, for files with holes that Linux tools made, and
  for the order in which the log writes and flushes the drive. While a file, folder or
  symlink is made, renamed or removed, other threads look for it: they may not find
  anything unfinished, and the entry cache may not know a wrong name. One of them
  has the number of a removed file while a new file gets it, and one that of a
  new file that fails. On NTFS symlinks
  with a target that is too long have to give an error (`ntfs_links.py`). ext2 needs
  `mkfs.ext4`, `e2fsck` and `debugfs` (e2fsprogs) and is skipped without them.
  `bfs-no-memory.cpp` lets a transaction not start, as without memory.
  Damage that takes `checkfs` more than one run, or that it cannot repair, is
  made in the image itself: it has to say so, and to repair the rest.
  `bfs-stopped.cpp` lets an index refuse a number halfway through a change.
  `bfs-no-block.cpp` refuses each block in turn that a new folder or index needs.
  Also last, a power cut (`bfs_log.py`, `bfs-log.cpp`): every write of
  `bfs_shell` is written down, and after each block of them (about 90 places per
  test) the volume is mounted, checked and read back. The same with a part of the
  writes since the last flush of the drive's cache left out. That runs twice: with the
  block cache of fs_shell, and with the one of the kernel, which is compiled for
  the host (`kernel_block_cache.h`). Two of the cases are about the blocks of
  removed files, on a nearly full volume. After it, the volume is made smaller
  with `resizefs`.
  Then a smaller volume where files or the log have to move, while each
  write of the superblock fails once.
  And attributes that a file system keeps in kernel memory
  (`attribute_memory.py`, `attribute-memory.cpp`): ramfs, `attribute_overlay` and
  `cdda`, with a `malloc()` that never gives empty memory. Nobody may read that.
- **ext2**: the ext2 file system in the same shell, with R5's copies from
  `distro/kernel` and `distro/rest`. `ext2_volume.py` renames and removes
  files and folders in every combination on ext2, ext3 and ext4 volumes,
  each case on a fresh one. It also writes and shortens files, fills the
  disk, makes calls of the kernel fail while something is created, and damages
  folders, lists of blocks and bitmaps first. Symlinks may not change when a
  program tries to write to them. `e2fsck` may not find anything wrong afterwards,
  and `debugfs` reads the files back. The free blocks hold a pattern before the
  test starts, and none of it may be behind the end of a file in its last block.
  Skipped without `e2fsprogs`, or without
  `haiku/src/add-ons/kernel/file_systems/ext2` in the tree. The GitHub
  workflow does not check that folder out yet, so there it is skipped.
- **installcore**: every source in `distro/installcore` (shared with R5 Setup
  for Windows) compiles on Linux; a test in `distro/installcore/tests/*.cpp`
  is built against it and run. Skipped while the folder is not in the tree.
- **scripts**: the existing host tests in `scripts/` (`HOST_TESTS` in the
  script). The ones it leaves out, and why, are in `NOT_RUN` and printed on
  every run.

A new host test: add a line to `HOST_TESTS` with its source and include
folders. It runs from the repository root and must exit 0.

Warnings that point at real bugs are errors: uninitialised values, array
bounds, use after free, mismatched `new`/`delete`, bad shifts, missing
`return`, format strings, `sizeof` on a pointer and a few more
(`BUG_WARNINGS`). R5 code also gets `-Wall -Wextra` as plain warnings; Haiku
code only the error list, so its old warnings do not hide new ones.

Known old bugs are in `lsan.supp` and `ubsan.supp`, each with its issue;
`ubsan-ext2.supp` is used only for ext2. Do
not add a line there to make a check pass: fix the bug. A suppression matches
any frame of the report's stack, so a line names the function that makes the
allocation (or the file with the bad access), never a caller such as a mount
function, which would hide every leak below it.

Each run starts from a clean build folder, so nothing an earlier run built
is reused.

## 2. Static analysis of the changed lines

`scripts/quality/static-check.py BASE HEAD` looks at the C and C++ files under
`distro/`, `windows/` and `scripts/` that the pull request adds or changes,
and reports only findings on the lines it adds or changes. A new file under
`distro/` that is a copy of a `haiku/` file counts only the lines that differ
from it, as in the policy checks:

- **cppcheck** on every changed file, without the Haiku headers: errors,
  warnings and portability problems (uninitialised variables, null pointers,
  buffer overruns, leaks, use after free, mismatched allocation, overflowing
  shifts). When cppcheck cannot read part of a file without its headers, the
  run lists that file as only partly checked. A C file gets
  `cppcheck-names.h` first: the macros that make memory or walk a list in
  `distro/graphics/linux-layer`, which cppcheck would take for the use of a
  pointer without a value.
- **clang-tidy** on the changed files that `host-tests.py` built, with its
  `compile_commands.json`: the clang static analyzer and a few `bugprone`
  checks. A changed header is analysed through a built file that includes it
  directly, found by resolving the include the way the compiler does. The
  run lists the changed files clang-tidy did not analyse.

A tool that crashes, times out, or cannot compile a file fails the check: that
file was not analysed, and a pass would be wrong.

A finding that is not a bug is silenced on its own line with a comment that
says why: `// cppcheck-suppress <id>` or `// NOLINT(<check>)`.

## Run them yourself

On Linux or in WSL, from the repository root, with the files of your branch
checked out (`haiku/` included):

```sh
sudo apt install g++ cppcheck clang-tidy dosfstools
python3 scripts/quality/host-tests.py
git fetch origin
python3 scripts/quality/static-check.py origin/main HEAD
```

`host-tests.py --only bfs` (or `ext2`, `installcore`, `scripts`) runs one group. The
build goes to `generated/quality/`, which git ignores; delete it when done. Do not
run it inside the shared WSL Haiku tree: copy your branch's files elsewhere,
or use your own worktree.

The BFS tests run side by side, one per processor (`--jobs N` for another
number). Each has a process and a folder of its own in
`generated/quality/bfs/parts`, with its output in `output.txt`. The folder of a
test that failed stays, and the report names it. A new test goes into the list
of its module (`TESTS`) or into `bfs_parts()` in `host-tests.py`, and must not
need what another test left behind.

`--part WORD` runs only the BFS tests with that word in their name, for example
`--only bfs --part "damaged index"`.

## The repository r5-apps

The apps that people install from Appsolutely are in
https://github.com/r5-operating-system/r5-apps. Its workflows check out this
repository and run the same scripts from the folder of r5-apps, with `--apps`:
`host-tests.py`, `static-check.py`, `scripts/check-pr-policy.py` and
`scripts/check-format.py`. Its host tests are listed in its own
`host-tests.json`.

## What is not covered

- The checks test the pull request's own commit, not its merge with `main`,
  so the line numbers match its diff. A conflict with a newer `main` is not
  seen here.
- `haiku/` is not analysed; R5 does not change it (the policy checks fail a
  pull request that does). Haiku files that BFS needs are compiled, with only
  the bug warnings as errors.
- Changed files outside `distro/`, `windows/` and `scripts/` are not
  analysed.
- The checkout uses `filter: blob:none` without a stored token: file
  contents are fetched later without credentials, which only works while the
  repository is public.

## What does not run on Linux

- Most of R5 (the kernel, drivers, app_server, the kits and the applications)
  needs the Haiku headers and the Haiku cross compiler. It is built only by
  `scripts/build-locked.sh` in WSL. cppcheck still reads those files, without
  headers.
- R5 Setup for Windows (`windows/setup`) is built by its own workflow with
  MinGW on Windows; on Linux only cppcheck reads it.
- The host tests listed in `NOT_RUN`: three look for source text that has
  since changed, one needs a syslog from a boot of the reference laptop, four
  need the Mesa and libdrm sources of the WSL build, and one is built by its
  own script with renamed symbols.
