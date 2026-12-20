<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT

The tracks, the report form and the Linux CVE list are adapted from the
agent skill security-reviewer by ltouati (MIT), RenkuOS/Source pull request
#1704 at commit 56288fe996c31a1f582f59fcb1284614116a65c2 of ltouati/Source
(docs/design/REVIEW-SKILLS-1687.md). The severity scale is the one of
AUDIT-KERNEL-USER-BOUNDARY-2026-12.md.
-->

# Security audit template

Start every security audit of R5 from this file: copy it to
`docs/reviews/AUDIT-<AREA>-<YYYY-MM>.md` and fill it in. The reviewer
checklist and "Kernel and driver traps" in `docs/REVIEW-RULES.md` apply too.
The audit is read only: it changes no code.

## Header

- **Target:** branch and commit (`origin/main` at `<hash>`).
- **Scope:** which tracks below, which directories, what is left out.
- **Method:** source inspection; every claim has `file:line`. A path not
  followed to the end is marked "not checked" with the reason.
- **Severity:**
  - **Critical:** an ordinary (non-root) program can become root, read or
    write kernel or another program's memory, or panic the machine.
  - **High:** a cross-user boundary is bypassed, kernel state that other
    programs use is corrupted, or a non-root program can tamper with the
    network or hardware system-wide or take a subsystem down.
  - **Medium:** a conditional privilege or isolation weakness, or non-root
    access to debug and diagnostic controls.
  - **Low:** a portability hazard (ARM64, RISC-V), a defence-in-depth gap, or
    an edge case that is not security critical.

## Tracks

Pick the tracks the scope needs. Only R5 code is in scope: `distro/`, and
`haiku/` only where R5 ships it unchanged and the finding is in a path R5
uses.

### 1. Kernel core, system calls and memory

`distro/kernel`, the kernel parts of `distro/rest`.

- User pointers: `IS_USER_ADDRESS()` on start and end (with wraparound)
  before `user_memcpy()`, `user_strlcpy()`; no direct access (the SMAP check
  `scripts/check-smap.py` covers part of this); a user struct read once, not
  twice (TOCTOU).
- Information leaks: a struct copied out to user space is cleared first,
  padding and tail included; a `status_t` is set on every path.
- Arithmetic: `size + offset`, `count * sizeof(...)`,
  `pageCount * B_PAGE_SIZE`, shifts (`1 << n` with `n` checked), signed and
  unsigned.
- References: every get has one put, also on error paths; an object is
  unlinked from every list and hash before it is freed.
- Memory: a stale writable TLB entry is flushed before a page is unlocked or
  a copy-on-write page is put in; a page written by DMA is marked dirty; the
  destination is allocated before a cache lock is taken; one CPU and many.
- Privilege: uid, team and mount checks; signal frames and registers that a
  program can set.

### 2. File systems, drivers and the network

`distro/kernel`, `distro/rest/src/add-ons/kernel`, the Wi-Fi, Bluetooth and
USB trees.

- On-disk, on-wire and descriptor data: block counts, extents, name lengths
  (`dirent`), chains that can loop, failed lookups that are not holes.
- Firmware files: every offset, size and index checked before MMIO.
- Driver life cycle: publish after init, "removed" checks after hot-unplug,
  partial bring-up undone in reverse, timed-out DMA buffers kept until reset,
  interrupt status cleared before unmasking.
- Locks: no callback while an internal lock is held, no blocking call with
  interrupts off, no mutex taken twice on an error path.
- Network: entries removed from tables on interface down and socket close;
  locks released on every veto path of an open or up hook; keys in hardware
  fail closed.

### 3. GPU kernel interface and DRM library

`radeon_hd` and the Intel driver, `distro/graphics`, the R5 GPU interface
(`docs/GPU-ARCHITECTURE.md`).

- Buffer, address space and submission calls: handles and sizes from the
  program are checked; a buffer is not freed while a fence may still use it;
  a partial unmap clears the whole mapping.
- Command streams from a program: sizes and indices against the ring and the
  buffer list.
- Per-open limits: the number of buffers, contexts and sync objects one
  program can make.
- Do not change the GFX9 contract (`AGENTS.md`, "GFX9 ring") in a fix; report
  it instead.

### 4. Servers, kits and the admin port

`distro/users`, `distro/login`, `distro/admin`, `distro/app_server`, the
other servers and `libr5*`.

- Who sent a request: only through `r5_admin_send()` and the admin port, or
  `r5_admin_is_local()` inside one team; never `ReturnAddress()` or
  `IsSourceRemote()` (rule R17).
- `BMessage` fields: types, counts and sizes checked; `area_id` and `port_id`
  from a message not trusted; shared memory copied before it is checked.
- Paths: symlinks (`r5_admin_open_nofollow()`), `..`, a check and a use on
  the same open file, temporary files.
- Resource use: queues and allocations a program can grow without limit.
- Programs started with arguments from a message (`BRoster`, `exec*`).

## What Linux fixes most (where to look first)

From the 1,000 highest-numbered 2026 Linux kernel CVEs in `vulns.git`, as
counted in the RenkuOS source above (not checked again for R5). By cause:
use-after-free and teardown, hot-unplug, timer and work-queue races (about
14-18 %); bounds, length, offset, shift and integer wraparound (14.7 %);
error-path unwind, missing error checks and double free (14.4 %); parsing of
untrusted disk, wire, descriptor and firmware data (12.5 %); locking, TOCTOU
and deadlocks (8-10 %); NULL dereference of optional or disconnected objects
(7.5 %); TLB, cache, dirty-page and DMA coherency (5.9 %); reference counts
and uninitialised memory (3-5 %). By area: networking and Wi-Fi 37.5 %, file
systems 9.7 %, kernel core 9.3 %, GPU 7.1 %, storage, PCI and DMA 6.1 %, USB,
HID, audio and media 5.8 %, memory management 5.0 %.

## Report

1. **Summary:** scope, the boundaries audited, and a table of counts per
   severity with the finding IDs.
2. **Findings**, most severe first. Each one: ID, severity, `file:line`,
   what goes wrong and how a program gets there, the impact, the fix. Every
   Critical and High finding is read again in the source before it is
   reported.
3. **Strong defences:** what was checked and holds, so the picture is fair.
4. **Not checked:** what the scope left out, and why.
5. **Order of fixes:** P0 (now) and P1 (hardening).

A finding that is fixed is recorded in `CHANGELOG.md` with the audit's file
name and finding ID. A finding that waits gets a GitHub issue.
