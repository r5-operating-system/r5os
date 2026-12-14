<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# R5 Setup for Windows

A Windows program that installs R5 next to Windows on its own partitions. Design: `docs/design/WINDOWS-SETUP.md`; screens: `docs/design/windows-setup-mockup/`.

It is built only on GitHub Actions (`.github/workflows/windows-setup.yml`), with MinGW-w64 GCC from MSYS2. Nothing needs to be installed on a developer's PC.

## Step 1: BFS on Windows

`bfs/` runs Haiku's own BFS add-on inside Haiku's `fs_shell` on Windows, as the Haiku build already does on Linux to make R5's images. No Haiku file is changed:

- `win_compat.h` is included first in every Haiku file and gives MinGW the POSIX pieces Windows lacks.
- `win_host.cpp` is the host layer that Haiku's `libroot_build` is on Linux (`_kernbuild_open()`, positional reads and writes, `stat` with a real file identity), written with the Windows API.
- `fssh_hash.cpp` and `fssh_block_cache.cpp` are copies of two `fs_shell` files that keep a pointer in a `long`. On Windows a `long` is 32 bits, so a pointer above 4 GB lost its upper half. The R5 change in each is marked with SPDX snippets; the Haiku files are unchanged.
- `r5_bfs_copy.cpp` is a test tool: it mounts the BFS volume of an R5 image and a new BFS volume at the same time, copies the first into the second with `fs_shell`'s own copier (attributes included), puts back owner, mode and times, and compares every directory, file, link and attribute.

```
r5-bfs-copy <R5 image> <new image> <size in MiB>
```

The workflow runs it on the newest R5 release. Writing to a real disk partition comes in a later step.
