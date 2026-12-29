<!--
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT

The reviewer checklist and several rules are adapted from RenkuOS
(https://github.com/RenkuOS), MIT: PlanAndGovernance REVIEW.md at commit
276548e0d9492be24e34ed87f3c11a5228c87fa7 and Source AGENTS.md and
.github/workflows/lint.yml at commit df460eb5812410ca8afc1315c7812ecc103138c9.
The section "Kernel and driver traps" is adapted from the agent skills
strict-code-reviewer and security-reviewer by ltouati (MIT), RenkuOS/Source
pull request #1704 at commit 56288fe996c31a1f582f59fcb1284614116a65c2 of
ltouati/Source (docs/design/REVIEW-SKILLS-1687.md).
-->

# Review rules

What reviewers of Haiku and RenkuOS ask for again and again, as one list for
R5. Rules a script can check run on every pull request; the rest is a fixed
checklist that every reviewer, human or agent, walks through. A review brief
names this file.

## Where the rules come from

- **Haiku coding guidelines**
  (https://www.haiku-os.org/development/coding-guidelines/). R5 code follows
  them (`AGENTS.md`, "Code style").
- **Haiku's Gerrit reviews.** 1,500 merged changes of the `haiku` project,
  read through the public REST API (read only). 104 of them had comments by
  people, 325 comments in all. In an earlier sample of 673 comments, 584
  (87%) came from the formatting bot. The human comments were sorted by
  keyword, by hand where the keyword was unclear, so the counts below are
  approximate.
- **RenkuOS.** `REVIEW.md` in PlanAndGovernance (the checklist in its section
  9, the size caps in section 2, "what must not block" in section 10),
  "Code Review" in Source `AGENTS.md`, and the lint workflow in Source
  `.github/workflows/lint.yml`. RenkuOS is MIT; the text here is adapted, not
  copied.
- **RenkuOS's review of R5's exFAT code** (RenkuOS/Source#1309): snippet
  markers inside statements, magic numbers, a 4 KB buffer on the kernel
  stack, state not reset on an error path, block numbers from disk not
  checked against the volume, a FAT chain that can loop, a feature that no
  document mentions, and 6,900 lines in one pull request.

### What Haiku's reviewers raised

| Topic | Comments | Example (fragment) |
|---|---:|---|
| Code suggestions, other | 61 | |
| Wording, comments, docs | 40 | |
| Formatting (by people, on top of the bot) | 36 | |
| "Why is this needed?" | 26 | |
| Tests, tickets, testing on hardware | 22 | "test this on real hardware" |
| Simplify | 14 | |
| Dead or commented-out code | 14 | "removed rather than commented out?" |
| Error handling | 13 | "The return value should be checked" |
| Scope, split the change | 13 | "I would split ufs.h" |
| Portability: gcc2, 32-bit, signed char, 2038 | 12 | "really work on C89 and GCC2?" |
| Explicit comparison (`!= NULL`, `!= 0`) | 11 | "fShortcutKey != 0" |
| ABI and fragile base class | 9 | "Doesn't this change ABI then?" |
| The same fix needed elsewhere | 9 | "Same problem as above" |
| Commit message | 6 | |
| Reuse existing code | 6 | "a pity to not reuse inet_to_string" |
| Includes, locking, magic numbers, license headers | 10 | |

## Rules a script checks

`scripts/check-pr-policy.py` ("policy checks") and `scripts/check-format.py`
("format check") run on every pull request to `main`. The rules on code look
at added lines only, so old code does not fail a new pull request; R1 to R4
look at the pull request as a whole. Each message carries the rule number.

| Rule | Check | Level | What it wants |
|---|---|---|---|
| R1 | `review-pr-size` | warning | At most 1,000 changed lines (added plus removed) that a reviewer reads; 400 is the aim. Third-party code, firmware, fonts, catalogs, packages, spelling lists and tracker files do not count. Bigger: split, or say in the body why not and what to read first. |
| R2 | `spdx-new-file`, `review-new-file-license` | error, warning | A new file has an SPDX line (error). A new file of R5's own, of any type, is MIT (warning); not checked under `third_party`, for a copy of a Haiku file, or with the label `third-party-import` or `upstream-merge`. |
| R3 | `review-pr-title` | warning | Title "Area - what the user gets": an area (an app name may be lower case), a hyphen or dash, then what the user gets. |
| R4 | `review-generated-line` | **error** | No "Generated with/by Claude Code" attribution line in the body or a commit message. The check reads the text as GitHub shows it: quote blocks (`>`), fenced code and HTML comments are skipped; tags, link targets, entities, zero-width characters and the marks `*`, `_` and `~` are taken out first. A line that starts with the words is the line, also in a sentence, so a mention of the rule must be quoted (`"..."`) or in code (`` `...` ``). Commit messages are skipped under `third-party-import` and `upstream-merge`. |
| R5 | `subject-length` | error | Commit subjects of 72 characters or fewer. With the label `upstream-merge`, Haiku's own commits are skipped. |
| R6 | `spdx-snippet`, `snippet-placement`, `ported-from-pair` | error | R5 lines in someone else's file sit in whole-statement snippets; a port names its source and licence. |
| R7 | `review-kernel-stack` | warning | No local array of 512 bytes or more in a function body of kernel code (a path with `/kernel/`, not a header); the kernel stack is small. Struct, class and union members and `fName` members are per-object buffers and pass. A pointer counts 8 bytes, the common types their own size, an unknown type 4. |
| R8 | `tested-section` | error | The body says how the change was tested. |
| R9 | `haiku-style`, `indent-tabs` | error | Haiku style on added lines: tabs, 100 columns, spacing. |
| R9a | `product-name` | error | Text a person sees says R5, not Haiku or BeOS: strings in C, C++ and rdef files and translations under `distro/`. Credits, copyrights, log lines and comparisons pass; the texts that really are about Haiku are in `scripts/check-product-name-allow.tsv`, each with its reason. |
| R10 | `review-dead-code` | warning | No `#if 0`, commented-out prints or statements. |
| R11 | format check | warning | haiku-format would not change the line. |
| R12 | `review-assign-in-condition` | warning | No assignment inside an `if` condition, `if (x = f())` or `if ((x = f()) != B_OK)`. A `while` condition is not checked: `while ((c = getc(f)) != EOF)` is a common idiom that the guidelines only advise against, so the reviewer judges it. |
| R13 | `review-null-before-delete` | warning | `delete` and `free()` take NULL. Checked: `if (p)`, `if (p != NULL)` or `!= nullptr` whose only statement is `delete p` or `free(p)`, on the same line, the next line or in braces, with no `else`. |
| R14 | `review-return-parens` | warning | `return value;`, not `return (value);`. |
| R15 | `review-compare-result` | warning | Compare a result explicitly: `strcmp(a, b) == 0`, not `!strcmp(a, b)` or a bare `strcmp(a, b)` in an `if` or `while`, also after `&&` or `\|\|`. A comparison at the start of the next line counts. |
| R16 | `review-bautolock` | warning | The `AutoLock` template, not `BAutolock`. |
| R17 | `review-return-address` | warning | No decision by the reply address: `ReturnAddress().Team()`, a call of `IsSourceRemote()`, or `.Team()` on a messenger taken from `ReturnAddress()` in the same file. The sender sets that address, so it does not say who sent the message (`AGENTS.md`, "LibR5"; `docs/LIBR5.md`, "Admin requests"). A request that is carried out because of who sent it goes through `r5_admin_send()`; inside one team, `r5_admin_is_local()`. A log line or a reply may use it: say so to the reviewer. |

**Blocking.** Of the new rules only R4 blocks: it is an owner rule about one
line of a known shape, so false hits are rare, and the fix (remove the line)
is always possible. The others start as warnings, because
a pattern match cannot see why code was written that way (a `while` with an
assignment in a Haiku copy, a large stack array in a boot loader) and a
false error would teach people to ignore the check. A warning that turns out
to be right almost every time can become an error later, in its own pull
request. R2, R5, R6, R8 and R9 were already errors.

R11 runs haiku-format, the formatter Haiku's own bot uses
(https://github.com/owenca/haiku-format, Apache-2.0). It is built in GitHub
Actions from a pinned commit, with the sha256 of the LLVM sources and of the
patch checked, and kept in main's Actions cache (refreshed every three days,
because GitHub drops a cache after seven days without use). It is not part
of R5. The format check never fails: its suggestions are warnings, and a
problem with the formatter itself (a failed build, a git error) is a warning
too. To run it locally, build it as its `linux.md` describes and run
`python3 scripts/check-format.py origin/main`.

The checks fetch history with `filter: blob:none` and no stored token; the
missing file contents are fetched later without credentials, which only
works while the repository is public.

## Reviewer checklist

Walk through every point for every pull request. Write down the points that
applied and what you found; "not applicable" is a fine answer. This is the
judgment work that no script does.

1. **Error paths.** Every failure returns a status, frees what was taken,
   releases locks and resets state (`fCurrent = NULL`). A return value that
   can fail is checked.
2. **Locks.** Locks are taken in one order, never held while sleeping or
   calling out to user code, and held by an `AutoLocker`, not by hand.
3. **Lifetimes and teardown.** Who owns each object and who frees it;
   reference counts; what happens on unload, hot-unplug, close while busy.
4. **Untrusted input.** Data from disk, the network, USB or user space is
   checked before use: sizes and block numbers against the real bounds,
   chains and lists against loops, copies from user space with
   `user_memcpy()`. Fixed buffers are big enough for the worst case.
5. **Integer width and portability.** Overflow in size arithmetic, signed
   versus unsigned, `off_t` and `size_t`, 32-bit builds, `B_PRI*` in format
   strings, times past 2038.
6. **Endianness and alignment.** On-disk and on-wire fields are converted;
   packed structures are not read through unaligned pointers.
7. **ABI.** A shipped Haiku or R5 call, class layout or virtual table does
   not change (`AGENTS.md`, "Compatibility" and "LibR5"). New calls are added
   at the end.
8. **Magic numbers.** Hardware values and limits are named constants, taken
   from a cited source.
9. **Scope.** The pull request does what its title says. No drive-by
   refactor, no feature that no document mentions, no reformat mixed with a
   fix.
10. **The same bug elsewhere.** When a fix is for a pattern, search the
    tree for the same pattern and fix or file every place.
11. **Reuse.** Nothing is written that the R5 libraries, the Haiku kits or
    Haiku's own apps already have (`AGENTS.md`, "LibR5").
12. **Explicit and simple.** Comparisons are explicit (`!= NULL`, `!= 0`),
    names say what they hold, and the code is no more clever than needed.
13. **Tests.** The body says how it was tested and where, and nothing more
    than what ran. A kernel or driver change was booted, not only compiled.
14. **Provenance and licence.** Code from another project carries its
    licence, a `Ported-from:` pair and a `THIRD_PARTY_NOTICES.md` entry; GPL
    code does not land in an MIT file.
15. **Docs and changelog.** User-visible behaviour is in `CHANGELOG.md`, a
    new library call in `docs/LIBR5.md`, a rule change in the document that
    holds that rule.

### Kernel and driver traps

Concrete forms of points 2 to 5 that reviews of Haiku and RenkuOS kernel
code keep finding. Read them for every change under `distro/kernel`, a
driver, a file system or the network stack.

- **A Haiku `mutex` is not recursive.** On an error path inside a
  `MutexLocker` scope, a cleanup helper that takes the same mutex again
  deadlocks. Unlock first, or call a helper that expects the lock held.
- **Spinlocks and interrupts.** A spinlock is taken with interrupts off
  (`InterruptsSpinLocker`); on one CPU, an interrupt that wants the same lock
  otherwise spins forever. With interrupts off or a spinlock held: no
  sleeping, no `create_area()`, no `user_memcpy()`, no plain `malloc()`; use
  `malloc_etc()` with `HEAP_DONT_WAIT_FOR_MEMORY | HEAP_DONT_LOCK_KERNEL_SPACE`
  and check `are_interrupts_enabled()` before a fallback that can block.
- **Teardown order.** A worker thread, timer or interrupt handler is stopped
  and waited for before the ring, buffer or channel it uses is freed, and
  before interrupts are unmasked again. A timer that re-arms itself checks a
  "stopping" flag under its lock.
- **Publish after init.** A `/dev` node, an interrupt handler or a network
  interface is published only when the device is fully set up. After a
  disconnect or hot-unplug, `read`, `write` and `ioctl` check a "removed"
  flag under the device lock.
- **Partial bring-up.** A failed `init_driver()`, `probe()` or attach undoes
  only what it did, in reverse order, and does not call the full uninit or
  remove path. Hardware that was let out of reset goes back into reset, so the
  next open does not start allocators under running firmware.
- **Timed-out DMA.** A buffer whose command timed out while the device or
  firmware may still own it is not freed into a pool until the device is
  reset; a late answer would write into reused memory.
- **Firmware files are input.** Firmware comes from a file on disk that a
  user can replace. Every offset, size, count, stride and table index taken
  from it is checked for overflow (`count * size`, `offset + size`),
  alignment and the size of the BAR or buffer before it reaches MMIO or a copy.
- **Narrow lengths.** A length helper that returns `uint16` wraps at 65,536
  inside a bounds check. Compute in `size_t` and check by subtraction
  (`remaining >= header && nameLength <= remaining - header`), and test with a
  value above `UINT16_MAX`.
- **`dirent` buffers.** A `read_dir` or `read_attr_dir` hook subtracts
  `offsetof(struct dirent, d_name)` and the NUL from the buffer size before it
  bounds the copy of `d_name`.
- **Symmetric setup and teardown.** Every constructor (also a copy or
  secondary one) sets every field (`area_id` to `-1`, not `0`), and the
  teardown path removes everything the setup path added: list and hash
  entries, routes, references.
- **Keys in hardware.** A frame for a key slot that is invalid (during a
  rekey or teardown) is dropped, never sent in the clear; the key is copied
  into the queued frame under the lock, not pointed to.
- **Error codes.** Shared code returns Haiku's `B_*` codes, because `EINVAL`
  and friends change sign with `B_USE_POSITIVE_POSIX_ERRORS`.
- **Archives.** A helper such as `BUnarchiver::FindObject()` that clears its
  out parameter on failure must not be handed a member that still holds an
  object.

A security audit uses `docs/reviews/AUDIT-TEMPLATE.md`.

### What must not block

From RenkuOS's REVIEW.md, section 10, adapted: review the code, not the
tooling. These are not reasons to hold a pull request back:

- the author used AI tools, or another editor;
- style that the format check already reports as a warning;
- a better design that belongs in another pull request (file an issue);
- old problems in lines the pull request did not touch (file an issue).

## Not taken over from RenkuOS

- **Signed-off-by and Assisted-by trailers.** Not R5 policy; R5 records
  provenance with `Ported-from:` and AI use is allowed (`AGENTS.md`).
- **A subsystem prefix in commit subjects.** R5 titles are "Area - what the
  user gets", which R3 checks on the pull request.
- **Build and boot in QEMU on every pull request** (`pr-gate.yml`). R5's
  image build needs the shared Haiku tree and takes too long for a GitHub
  runner. The quality checks build and test the parts that build on
  Linux. A later step could add it.
