<!-- SPDX-License-Identifier: MIT -->

# Contributing to R5

Thanks for looking. R5 is a small project, and every pull request gets read by a
person. This page covers how a change gets in, and the few rules that trip people
up, mostly about licences.

The full rulebook is [`AGENTS.md`](AGENTS.md). It is written for AI agents and
people alike, and it wins when this page is shorter than it.

## Be kind

Everyone who takes part in R5, in issues, pull requests, reviews, translations
or anywhere else the project meets, follows our
[code of conduct](CODE_OF_CONDUCT.md). It is the Contributor Covenant 2.1. If
someone crosses the line, the code of conduct says how to tell us.

## Where we'd love help most: GPU drivers

If you want to write GPU drivers, you are the person we're looking for. R5 draws
the desktop and runs Vulkan on AMD graphics through a small R5 interface in the
kernel and RADV from Mesa. The same interface is meant for more vendors: Intel is
next ([#4503](https://github.com/r5-operating-system/r5os/issues/4503)), then
NVIDIA ([#4596](https://github.com/r5-operating-system/r5os/issues/4596)), and
more AMD generations are welcome too.

Start with [`docs/GPU-ARCHITECTURE.md`](docs/GPU-ARCHITECTURE.md) for the design
and [`docs/HARDWARE-BRINGUP.md`](docs/HARDWARE-BRINGUP.md) for how we work on real
hardware: capture what Linux does on the same machine first, then compare the
whole R5 path against it. Open an issue or a draft pull request early, so we can
think along before you're deep in.

## You don't have to write C++

Some of the most useful help isn't code:

- **Testing on real hardware.** Boot R5 from a USB stick and tell us what broke.
  Name the machine and attach the syslog. We can't buy every laptop.
- **Bug reports.** A GitHub issue with the steps to make it happen again is worth
  more than a long description.
- **Translations.** R5's own programs keep theirs in `distro/catalogs/`. See
  [`docs/TRANSLATIONS.md`](docs/TRANSLATIONS.md).
- **Documentation.** The R5Book in `docs/r5book/` is the developer guide.
- **Test files.** Documents, images or disk images that break something, with a
  line on what goes wrong.

## How a change gets in

**Talk to us first about bigger changes to the interface.** A new look for
Tracker, the Deskbar, Settings or another part of the desktop starts as an
issue, and the design is worked out with the owner before anyone writes code.
That saves you weeks of work on something we may not take.

**We decide what we work on, and when.** R5 has its own plans, and we look at
pull requests from outside when they fit in. That can take a week or more.
Anything that isn't a clear bug fix, such as a new feature, a large import from
another project or a package update, starts as an issue. The code follows once
we've said yes.

**A few at a time, and tested.** Keep at most three pull requests open at once.
Build each one with `scripts/build-locked.sh`, boot it in QEMU, and say in the
body what you tried before and after the change. We may close pull requests
beyond that, or ones without a test, and ask you to send them again later.

1. Fork `r5-operating-system/r5os`, make a branch, and open a pull request
   against `main`.
2. Keep it to one change. A fix, a refactor and a reformat are three pull
   requests.
3. The owner reviews it, sometimes with help from a second reviewer. Expect
   questions.
4. We build and test it ourselves (QEMU, VirtualBox or real hardware, whatever
   the change needs) before it is merged. Kernel and driver changes get the
   closest look.
5. The owner merges. If a GitHub issue belongs to it, it is closed only when the
   whole request is done and tested.

Please don't send R5 changes to Haiku. Haiku does not accept AI-assisted work,
and R5 uses it.

## AI is allowed

You may use AI tools, and so do we. We review the code, not how it was made. You
are still answerable for every line you send: build it, read it, and say what you
tested and what you didn't.

## Where code goes

R5 builds on the Haiku tree in `haiku/`, but you don't change files there.
Everything R5 adds or changes lives in `distro/` and is copied into the Haiku tree
at build time.

To change a Haiku file, copy it into the matching place under `distro/`, keep its
header and copyright, and make your change in the copy. To build, see "For
developers" in the [README](README.md).

Before you write a helper that more than one program could use, look in R5's own
libraries first (`docs/LIBR5.md`, the headers in `distro/ui` and `distro/icons`),
then in the Haiku kits. A new shared function goes into one of those libraries,
added at the end, and gets a line in `docs/LIBR5.md`.

## 64-bit only

R5 targets 64-bit machines only: AMD64 first, then ARM64, then RISC-V 64. We
don't work on 32-bit x86, ARM32, PowerPC or other old ports, beyond keeping the
tree building. Please don't send changes for those, and don't remove them either.
Code that is specific to one CPU belongs in that architecture's directory, and a
change that works on AMD64 is not yet proven on ARM64 or RISC-V.

## Licences

This is where most first pull requests need a second round. The details are in
[`docs/LICENSING.md`](docs/LICENSING.md).

**A new file you write is MIT.** It starts like this:

```cpp
/*
 * SPDX-FileCopyrightText: 2026 Your Name
 * SPDX-License-Identifier: MIT
 */
```

For a script, a Jamfile or anything with `#` comments, one line is enough:
`# SPDX-License-Identifier: MIT`.

Put your own name there: the copyright is yours. "R5 Operating System
Contributors" is what the R5 team itself uses.

**A change inside a Haiku file** keeps the file's own header, and your part is
marked as an MIT snippet:

```cpp
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Your Name
// SPDX-License-Identifier: MIT

	... your change ...

// SPDX-SnippetEnd
```

Here too your own name goes in. A change you port from another fork keeps the
author it had there.

**Code from someone else keeps its own licence.** GPL stays GPL, with its `-only`
or `-or-later` as written. Don't paste GPL code into an MIT file, and don't
rewrite licence headers. Before you bring in a new third-party component, say in
the pull request what it is, its licence, and who holds the copyright.

**Some parts of R5 are written from public specifications only**, like the Writan
word processor and some drivers. There we can't take code from GPL projects,
not even ported or rewritten from it. The design document of such a part says so.

## The pull request itself

- **Title:** "Area - what the user gets", in plain words. For example "Network
  kit - stricter checks on HTTP answers".
- **Body:** what changed and why, then what you tested and where, then what you
  didn't test.
- **Style:** Haiku's coding style (tabs, 100 columns). Match the file you edit.
  Don't reformat code you aren't changing.
- **Changelog:** a change people will notice gets an entry at the top of
  [`CHANGELOG.md`](CHANGELOG.md): the problem, what changed, its limits, and how
  it was tested. Only claim tests that ran.

## Checks on a pull request

Every pull request to `main` runs a few fast checks ("policy checks" on the
pull request page). They take seconds and catch what is easy to miss by hand:

- **New files have a licence line.** A new code file, script or Jamfile needs an
  `SPDX-License-Identifier` near the top (see Licences above).
- **Your lines in someone else's file are in a snippet.** In a file with a
  Haiku, NTFS-3G or other outside copyright header, every line you add or change
  sits between `SPDX-SnippetBegin` and `SPDX-SnippetEnd`. When you copy a file
  from `haiku/` into `distro/`, only the lines that differ from the Haiku file
  count. Comments and blank lines don't.
- **A snippet wraps whole statements.** An `SPDX-SnippetBegin` or
  `SPDX-SnippetEnd` line you add or move in C or C++ sits between whole
  statements, declarations or `#if` blocks, not inside a function call's
  arguments, an initializer list, a condition or between an `if` and its body.
- **Haiku style on your C and C++ lines.** In R5's and Haiku's C and C++
  under `distro/`, the lines you add pass Haiku's own style checker
  (`scripts/haiku-checkstyle`, a copy of Haiku's `src/tools/checkstyle`) and
  are indented with tabs. Someone else's code (Mesa, libdrm, Skia,
  wpa_supplicant, NTFS-3G, anything under `third_party`) keeps its own style.
  `.editorconfig` sets tabs for your editor.
- **Short commit subjects.** At most 72 characters; merge commits don't count.
- **Code from another project names its source and licence.** A commit that
  takes code from RenkuOS, air/OS, another fork or a Linux reference has both
  `Ported-from:` (project, file, commit) and `Ported-from-license:` (SPDX
  licence) as trailers, next to the SPDX snippet and the
  `THIRD_PARTY_NOTICES.md` entry. One without the other fails.
- **The pull request says how it was tested.** The description has a section
  headed "How this was tested" (a heading or a bold line). Editing the
  description runs the checks again. Locally, without `PR_BODY`, this check is
  skipped.
- **Nothing changes under `haiku/`.**
- **Line endings stay as they were.** A file rewritten from CRLF to LF (or back)
  fails, and so do trailing spaces and other `git diff --check` errors in your
  lines.
- **Kernel code does not touch user memory directly.** A driver that reads or
  writes through an area it mapped with user access, an ioctl buffer or a
  system call's pointer, instead of `user_memcpy()` and friends, crashes under
  SMAP. `scripts/check-smap.py` finds that; a reviewed exception gets a line
  with its reason in `scripts/check-smap-allow.tsv`.
- **Review rules, as warnings.** The rules a script can check from
  `docs/REVIEW-RULES.md` (pull request size and title, dead code, assignments in
  conditions, big arrays on the kernel stack and a few more) show up as
  warnings with their rule number. A separate "format check" shows where
  haiku-format, the formatter Haiku's own review bot uses, would write your
  lines differently. Warnings don't fail the pull request; the
  "Generated with Claude Code" line does. Reviewers also walk through the
  checklist in that file.

Each problem is shown on its file and line. Run the same script before you push:

```sh
git fetch origin
python3 scripts/check-pr-policy.py origin/main HEAD
```

It needs only Python 3 and git, and reads git objects, not your working files,
so commit first. Two labels change what is allowed; only the owner sets them:
`upstream-merge` for a merge from Haiku that touches `haiku/`, and
`third-party-import` for bringing in or updating someone else's code as a whole
(a library update keeps upstream's lines and headers). Files under
`distro/third_party/` and `distro/fonts/` are always taken as upstream wrote
them.

A second workflow, "quality checks", looks for bugs. It builds BFS and the
other code that compiles on Linux with AddressSanitizer and UBSan and runs
its tests, and runs cppcheck and clang-tidy on the C and C++ lines you add or
change. How to run it yourself: `scripts/quality/README.md`.

A third, "compile check", compiles your change for x86_64 the way the real
build does (`@r5-raw`, the same cross compiler and packages). It builds the jam
targets of the files you changed: a Tracker file builds `libtracker.so`, a
Terminal file `Terminal`. A shared header or a build rule builds the whole
system package (`haiku.hpkg`) and the boot loader package. A pull request
with only documentation passes in seconds. Compiler errors show on your diff
and in the run's summary; push a fix and it runs again. It's a compile, not a
test: we still build the image and boot it. How it works:
`docs/design/CI-COMPILE.md`.

That's it. If something here is unclear, ask in your pull request.
