<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Quality checks

The workflow `.github/workflows/quality-checks.yml` runs on every pull request
to `main`, next to the policy checks. It looks for bugs, not for style
(`scripts/check-pr-policy.py` checks style). It takes a few minutes and is not
a required check yet.

It has two steps. Each one fails with the file, the line and what to do.

## 1. Host tests with sanitizers

`scripts/quality/host-tests.py` builds R5 code on Linux with AddressSanitizer
and UBSan and runs it:

- **bfs**: `bfs_shell` from `haiku/src/tools/bfs_shell`, with R5's copies of
  BFS and fs_shell from `distro/kernel` laid over the Haiku files, as
  `scripts/apply-kernel-bugs.py` does for the real build. The test makes a
  64 MiB volume, copies files and a folder tree in, makes an index, runs
  `checkfs`, deletes and renames, reads a file back, compares it byte for byte
  and runs `checkfs` again. Every count `checkfs` prints must be 0.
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

Known old bugs are in `lsan.supp` and `ubsan.supp`, each with its issue. Do
not add a line there to make a check pass: fix the bug.

## 2. Static analysis of the changed lines

`scripts/quality/static-check.py BASE HEAD` looks at the C and C++ files under
`distro/` and `windows/` that the pull request adds or changes, and reports
only findings on the lines it adds or changes:

- **cppcheck** on every changed file, without the Haiku headers: errors,
  warnings and portability problems (uninitialised variables, null pointers,
  buffer overruns, leaks, use after free, mismatched allocation, overflowing
  shifts). When cppcheck cannot read a file without its headers it says so,
  and that file is not counted.
- **clang-tidy** on the changed files that `host-tests.py` built, with its
  `compile_commands.json`: the clang static analyzer and a few `bugprone`
  checks.

A finding that is not a bug is silenced on its own line with a comment that
says why: `// cppcheck-suppress <id>` or `// NOLINT(<check>)`.

## Run them yourself

On Linux or in WSL, from the repository root, with the files of your branch
checked out (`haiku/` included):

```sh
sudo apt install g++ cppcheck clang-tidy
python3 scripts/quality/host-tests.py
git fetch origin
python3 scripts/quality/static-check.py origin/main HEAD
```

`host-tests.py --only bfs` (or `installcore`, `scripts`) runs one group. The
build goes to `generated/quality/`, which git ignores; delete it when done. Do not
run it inside the shared WSL Haiku tree: copy your branch's files elsewhere,
or use your own worktree.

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
