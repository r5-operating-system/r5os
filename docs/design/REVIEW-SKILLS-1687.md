<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Pre-PR review skills from RenkuOS (#1687): what R5 can use

**Carried out:** choice B (`docs/REVIEW-RULES.md`, `.claude/skills/r5-native-ui`). Kept as history.

Design note, 20 Dec 2026. Every claim names its source; "not yet known" means
it was not found.

## 1. What RenkuOS proposes

Sources: RenkuOS/Source issue #1687 with all comments
(`gh issue view 1687 -R RenkuOS/Source --comments`, read 20 Dec 2026), pull
request #1704 at commit `56288fe996` of `ltouati/Source`, and pull request
#1705 (description only).

| Item | What it checks | Licence | Copyright holder | Where it lives | Merged? |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `strict-code-reviewer` (`SKILL.md`, 97 lines) | A reviewer persona that grades a diff A to F in six areas: memory and lifetimes, ABI and hardware, DRY/KISS/SOLID, locking and interrupts, security and tests (host ASan/UBSan, `x86_gcc2h`, a Mac-like QEMU boot), and RenkuOS's `REVIEW.md` gates. Verdict `Merge` / `Needs answers` / `Changes required`, findings by severity with blast radius and a fix. | MIT (`license: MIT` and an SPDX line in the file) | Not stated in any file of #1704 (no copyright line). Author: GitHub user `ltouati`. Full name: not yet known. | `Agents/skills/strict-code-reviewer/` in PR #1704 | No. #1704 is open; one review comment (Coldfirex, "Merge", read only) |
| `references/renkuos-pr-checklist.md` (126 lines) | A defect catalogue from RenkuOS reviews: non-recursive mutex self-deadlock on error unwind, spinlocks that must disable interrupts on one CPU, no blocking `malloc`/`create_area` with interrupts off, worker/timer teardown races, error stubs that free a caller's buffer, `uint16` length wrap in bounds checks, `dirent` header subtraction, every constructor and teardown symmetric, firmware from disk is untrusted input, reset hardware after a partial bring-up, quarantine a timed-out DMA buffer, fail-closed hardware crypto, `ReturnAddress()` is not a sender identity, `Errors.h` sign mode, `*`-width varargs in custom printf, `BUnarchiver` out-param traps, `x86_gcc2h` traps, and the Mac-like QEMU table | MIT (SPDX line) | as above | same folder | No |
| `scripts/pr-preflight.sh` (224 lines, bash with Python inside) | Local copy of RenkuOS's `lint.yml`: diff size under 1,000 lines, `REVIEW.md` §4 paths, subject ≤ 72, `Signed-off-by:` with name and e-mail, tool name as author (warning), `Ported-from:` pair, licence line on new files (also Jamfiles and Markdown), 100 columns, leading `&&`/`||`, `strcpy`/`sprintf`, `ReturnAddress().Team()`, optional double-include test of headers | MIT (SPDX line) | as above | same folder | No |
| `security-reviewer` (`SKILL.md`, 62 lines) | A defensive audit in four tracks: kernel core/syscalls/VM, the NVMM hypervisor, file systems/drivers/network, servers/kits/loader. Report: summary with counts, findings by severity with `file:line`, "strong existing defences", P0/P1 roadmap. Full audits may start up to four parallel subagents. | MIT | as above | `Agents/skills/security-reviewer/` in #1704 | No |
| `references/linux-cve-patterns-for-renku.md` (79 lines) | The 1,000 highest-numbered 2026 Linux kernel CVEs (`143132`–`146240` from `vulns.git`), counted by subsystem (37.5 % network, 9.7 % file systems, 9.3 % kernel core, 7.1 % GPU, …) and by cause (use-after-free and teardown races ~14–18 %, bounds and integer wrap ~14.7 %, error-path unwind ~14.4 %, untrusted parsing ~12.5 %, …), with audit patterns per subsystem | MIT | as above | same folder | No |
| `cpp-tdd` skill and two always-on rules (test first, DRY/KISS/SOLID) | Working method, not a check. After review the test rule says "prefer", not "must". | MIT | as above | `Agents/skills/cpp-tdd/`, `Agents/rules/` | No |
| QEMU smoke-boot script (`--profile generic|mac`, Q35 + OVMF, serial scan for `PANIC:`/`kdebug>`) | Described in the issue and the checklist only. | not yet known | not yet known | Not published: #1704 says it follows later with a host driver test harness (~1,100 lines) | No |
| `renkuos-pr-review` skill and `renkuos-code-reviewer` agent (Kevin Adams) | A reviewer-side review of one PR by number, with `gather.sh` fetching the governance documents | `SKILL.md` and scripts MIT; the agent file and README have no licence line (asked in #1705, unanswered) | `KevinAdams05`; his repository `ClaudeSkillsAndAgents` has no licence file (GitHub API 404) | Draft PR #1705, stacked on #1704 | No |

Notes on the sources:

- The pull request #1704 was corrected after review (commit `56288fe996`):
  the §4 path list, the author check, the comment test and four
  differences with `lint.yml` (PR comments by Coldfirex and ltouati). A copy
  should start from that commit, not from the first version.
- The CVE reference counts by ID number, not by date; seven citations lie
  outside the counted range (its own header says so). The CVE IDs were not
  checked here.
- The catalogue is written for RenkuOS's targets: MacBooks (Apple SMC,
  FaceTime HD, Broadcom Wi-Fi), the NVMM hypervisor, `x86_gcc2h`.

## 2. Compared with what R5 already has

R5's own sources: `scripts/check-pr-policy.py` (its usage text lists every
check), `scripts/check-smap.py`, `scripts/quality/` (README),
`docs/REVIEW-RULES.md` (rules R1–R16 and the 15-point reviewer checklist,
already adapted from RenkuOS `REVIEW.md`, `AGENTS.md` and `lint.yml` with a
credit in its header), `AGENTS.md`, and the audits in `docs/reviews/`.

| Check from #1704 | R5 today | Verdict |
| :--- | :--- | :--- |
| Size cap 1,000 lines | `review-pr-size` (R1, warning) | Already in R5 |
| Subject ≤ 72 characters | `subject-length` | Already in R5 |
| `Ported-from:` pair | `ported-from-pair` | Already in R5 |
| Licence line on every new file | `spdx-new-file`, `review-new-file-license` (R2) | Already in R5, and wider (SPDX snippets in Haiku copies, `spdx-snippet`, `snippet-placement`) |
| 100 columns, operators at line start, tabs | `haiku-style` (Haiku's own checkstyle), `indent-tabs`, `format check` (haiku-format) | Already in R5 |
| "How this was tested" kept current | `tested-section` checks the section exists; that it matches the last commit is reviewer work | Already in R5 (existence only) |
| `strcpy`/`sprintf` on added lines | cppcheck + clang-tidy on changed lines (`static-check.py`) | Already in R5, by a real analyser |
| Host ASan/UBSan | `host-tests.py` (BFS, installcore, script tests) | Already in R5 for what builds on Linux |
| Fuzzing of parsers | `scripts/fuzz-*.sh` and `*-fuzz.c(pp)` for Bluetooth, Wi-Fi, AirPlay, MIDI 2, microcode | Already in R5, per subsystem, not per PR |
| User memory from the kernel | `smap` (`check-smap.py`): area with user access, ioctl buffer, syscall pointer | Already in R5, mechanically; RenkuOS has no such check |
| `ReturnAddress()` is not a sender | `AGENTS.md`, LibR5: "Never decide by `BMessage::ReturnAddress()` or `IsSourceRemote()`"; R5 has `r5_admin_send()` with the kernel naming the sender | Rule in R5; **no mechanical check** (grep of `scripts/` finds none). Missing and useful: one small check |
| Error paths, locks, lifetimes, untrusted input, integer width, endianness, ABI | Checklist points 1–7 of `docs/REVIEW-RULES.md` | Already in R5 as headings |
| Non-recursive mutex self-deadlock on unwind; spinlock must disable interrupts; no blocking allocation with interrupts off (`HEAP_DONT_WAIT_FOR_MEMORY`, `are_interrupts_enabled()`) | Covered only by the heading "Locks" (point 2) | **Missing and useful**: concrete Haiku kernel traps for driver work (GPU, Wi-Fi, Bluetooth, USB) |
| Firmware from disk is untrusted; reset hardware after partial bring-up; quarantine a timed-out DMA buffer | Point 4 names disk/network/USB/user space, not firmware files; the GFX9 contract in `AGENTS.md` fixes the PSP/firmware order but not bounds checks on firmware tables | **Missing and useful** for `radeon_hd`, Intel, Wi-Fi and Bluetooth firmware loaders |
| Publish-before-init; post-disconnect `read`/`write`/`ioctl` guard; partial `probe()` must not call full `remove()` | Point 3 "hot-unplug, close while busy" | Partly; the concrete forms are **missing and useful** |
| `uint16` length wrap; `dirent` `d_name` header subtraction | Point 5 "overflow in size arithmetic" | Partly; the two concrete traps are **missing and useful** (file systems: BFS, exFAT, NTFS) |
| Fail-closed hardware crypto, per-packet key snapshot | Not in R5 docs | Missing and useful for Wi-Fi (WPA keys); low volume |
| `Errors.h` sign mode, custom printf `*` width, `BUnarchiver` out-param, placeholder-init traps | Not in R5 docs | Missing; small, worth one line each |
| TLB flush before unlock/CoW, dirty bit after DMA, allocate before lock (VM, from Linux CVEs) | Not in R5 docs; R5 audits (`AUDIT-KERNEL-USER-BOUNDARY-2026-12.md`) chose their own scope each time | **Missing and useful** as a fixed list for the next kernel/VM audit |
| A standing security-audit brief (tracks, severity scale, report form, "strong existing defences") | Each audit in `docs/reviews/` wrote its own brief and scale; the kernel audit of Dec 2026 already uses a four-level scale and `file:line` | Partly; a **fixed audit template** is missing and useful |
| Grade A–F and a persona ("zero tolerance") | R5 asks for findings with proof, not a grade (`docs/REVIEW-RULES.md`, "What must not block") | Not for R5: a grade adds no fact, and the tone fights "review the code, not the tooling" |
| `Signed-off-by:`, `Assisted-by:`, a human `Author:`, `subsystem:` prefix | Listed under "Not taken over from RenkuOS" in `docs/REVIEW-RULES.md`; R5 titles are "Area - what the user gets" (R3) | Not for R5 (decided earlier) |
| `REVIEW.md` §4: two approvals and a Revert Plan for kernel paths | R5 has one owner and a lead review; the GFX9 contract in `AGENTS.md` asks for a 5625U boot instead | Not for R5 as written; the idea "kernel change in its own PR" is already in `AGENTS.md` ("Prefer small diffs. No drive-by refactors") |
| `x86_gcc2h` build and gcc2 traps | R5 is 64-bit only (`AGENTS.md`, "Architectures") | Not for R5 |
| NVMM hypervisor track | The image ships the `nvmm` package (`distro/desktop/build/jam/packages/Haiku`, line 243: `nvmm@x86_64`); R5 has no NVMM code of its own in `distro/` (grep finds only a comment in `cpu.h`) | Useful later, as part of the audit template (B2); no R5 changes there to review today |
| Mac-like QEMU profile (Apple SMC, FaceTime HD) | R5 boots QEMU by the lead only (`AGENTS.md`, Development loop; children never build); its hardware is AMD64 laptops | Not for R5. A generic "serial log has no `PANIC:`/`kdebug>`" pass rule could help the lead, but the script is not published yet |
| Up to four parallel subagents for a full audit | R5 briefs say "no sub-agents unless the lead names a number" | Not for R5 as written; the lead can name the number per audit |
| Test-first rule, DRY/KISS/SOLID rule (always on) | `AGENTS.md` asks for small diffs, reuse first, verification by build and boot; the owner prefers review over new standing rules (memory "review over rules") | Not for R5 as always-on rules; DRY is already checklist point 11 (Reuse) |
| `.claude/skills/` symlink setup | R5 has no `.claude/skills/` in the repository; skills live per user | Possible, see option C |

## 3. Proposal

Four options, cheapest first.

**A. Take nothing.** R5's mechanical checks are already wider than
`pr-preflight.sh`. Cost: none. Loss: the concrete Haiku kernel and driver
traps stay in RenkuOS's tree only.

**B. Catalogue into the checklist, one new check (recommended).**

1. Add a section "Kernel and driver traps" to `docs/REVIEW-RULES.md`, under
   the reviewer checklist, with the items marked "missing and useful" above,
   in R5's own words and with R5 examples where they exist (the `radeon_hd`
   firmware loader, Wi-Fi keys, BFS/exFAT `dirent`). About 30 lines. Every
   review brief already names this file, so every reviewer, human or agent,
   reads it without a new rule in `AGENTS.md`.
2. Add `docs/reviews/AUDIT-TEMPLATE.md`: the four tracks fitted to R5
   (kernel/VM/syscalls; file systems/drivers/network; GPU kernel and DRM
   library; servers/kits/admin port), the severity scale the December
   kernel audit already used, the report form (summary table, findings with
   `file:line`, strong existing defences, P0/P1), and the Linux CVE causes as
   a "look here first" list. Gemini's audits (memory "Gemini audit queue")
   start from it instead of a new brief each time.
3. One mechanical check in `scripts/check-pr-policy.py`:
   `return-address-identity`, a warning on an added line under `distro/` that
   reads `ReturnAddress()` together with `Team()`, `IsSourceRemote()` or a
   uid in the same function. It enforces a rule `AGENTS.md` already has. To
   be sized first with `--all` like `snippet-placement`, so existing hits are
   known before it can fail.

Where: two Markdown files and one check. Credit: the text is adapted, not
copied, as `docs/REVIEW-RULES.md` did; its header comment names the source
(RenkuOS/Source pull request #1704, `ltouati/Source` commit `56288fe996`,
MIT). If a sentence is copied word for word, the commit carries
`Ported-from: RenkuOS/Source PR #1704, Agents/skills/…, 56288fe996` and
`Ported-from-license: MIT`. Documentation is not shipped in the image, so no
`THIRD_PARTY_NOTICES.md` entry is needed (same as `REVIEW-RULES.md`, which
has none; `license-info` checks only what the image ships). Upkeep: none
automatic; the R5 text is ours. Re-read RenkuOS's `Agents/` by hand now and then
(`scripts/track-forks.py` lists only commits that touch R5 code, so it will
not show a change there).

**C. B plus an R5 project skill.** A skill
`.claude/skills/r5-review/SKILL.md` (about 60 lines, MIT) that a session
loads by name: read `AGENTS.md`, `docs/REVIEW-RULES.md` with the new
section, run `check-pr-policy.py` and `check-smap.py` on the branch, walk the
checklist, write findings with proof, no grade. It gives the lead and the
children one reviewer prompt instead of one per brief. It holds no rules of
its own, so it cannot drift from the documents. Cost: a few minutes per
change of `REVIEW-RULES.md` to see the skill still points right. Risk: Cursor
and Gemini do not load `.claude/skills/`; for them the brief keeps naming
`REVIEW-RULES.md`.

**D. Take the RenkuOS skills as they are** (vendored under `third_party/` or
`.claude/skills/`, MIT, with the `Ported-from:` pair). Not recommended:
about half of the text is RenkuOS policy that R5 decided against (sign-off,
§4 approvals, `x86_gcc2h`, Mac QEMU, grading), and an agent reads all of it
as instructions. Keeping it current means following every RenkuOS change,
and #1704 is not merged yet, so its text may still change.

**Recommendation: B.** It takes the part that is new to R5, the concrete
kernel and driver traps and an audit template, puts it where reviews already
look, and adds one check for a rule R5 already has. C can follow later if
the lead finds itself writing the same review prompt again. Wait with B
until #1704 is merged, or copy from commit `56288fe996` and record that
commit.

## 4. Chosen: B (owner, 20 Dec 2026)

Done in the same pull request:

- `docs/REVIEW-RULES.md`: section "Kernel and driver traps" (13 points, in
  R5's words; the Haiku calls it names were checked in `haiku/headers`), rule
  R17, and the source in the header comment.
- `docs/reviews/AUDIT-TEMPLATE.md`: four tracks fitted to R5 (kernel core;
  file systems, drivers and network; GPU kernel interface and DRM library;
  servers, kits and the admin port), the severity scale of
  `AUDIT-KERNEL-USER-BOUNDARY-2026-12.md`, the Linux CVE counts as "where to
  look first", and the report form.
- `scripts/check-pr-policy.py`: `review-return-address` (R17), a warning on an
  added line of R5's or Haiku's C/C++ under `distro/` that calls
  `ReturnAddress().Team()` or `IsSourceRemote()`, or `.Team()` on a messenger
  the same file took from `ReturnAddress()`. A declaration of
  `IsSourceRemote()` does not count. Tests in
  `scripts/test-check-pr-policy.py`.

Sizing before the check went in: run over every C/C++ file of `distro/` at
`origin/main` (`a8de0cd147`), with every line counted as added, it finds 9
lines in 5 files. None is a hole today:

| Where | What | Verdict |
| :--- | :--- | :--- |
| `distro/app_server/AppServer.cpp:243`, `:294` | team of the sender for a `syslog` line | Log only |
| `distro/users/AccountAdmin.cpp:749`, `:763`, `:766`, `:787` | fallback in `sender_team()`, `sender_is_admin()`, `sender_is_root()` when the sender is not kernel-verified | Only `kMsgAdminQuery` reaches it on the normal messenger (`handle_admin_message_fields()`, line 3454 refuses every other request). Login answers with `SendReply()` (`LoginApp::HandleAdmin()`), which goes to the reply address the sender set, so a forged address sends the answer to the forged team, not to the sender. `set_admin_sender(false, ...)` runs after each admin-port message (`LoginApp.cpp:666`). |
| `distro/apps/writan/PageView.cpp:2165` | a drop that comes from this page | Not a permission check |
| `distro/rest/src/apps/deskcalc/CalcView.cpp:334`, `distro/rest/src/kits/app/Looper.cpp:1363` | Haiku code: a drop from another program; the looper's own bookkeeping | Not a permission check |

The check looks at added lines only, so these do not warn on later pull
requests unless the line changes.

## 5. Open questions

- Copyright holder of #1704: no file carries a copyright line; the author is
  GitHub user `ltouati`. A credit names the user until a full name is known.
- Licence of Kevin Adams's agent file (#1705): not yet known. Nothing from
  #1705 is proposed here.
- The QEMU smoke-boot script: not published; not assessed.
