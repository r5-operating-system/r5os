<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# What R5 has: one list for packages, programs and developers

Status: design, 15 Dec 2026, choices made by the owner (end of this page). Nothing is built. Issue #5600.

## The problem

R5 now has its own libraries next to `libbe`: libr5icons, libr5ui, libr5admin, libr5wifi, libr5bt, libr5game, libr5power, libr5doc, libr5spell, libr5security, libr5archive, libr5storage, libr5update and the GPU libraries. It also has its own system calls, such as the chassis type in #5550 and team jails later (#5449). Haiku keeps changing too. Within half a year nobody will know for certain what runs where.

On 15 Dec this went wrong for the first time. The Godot templates link `libr5power.so`, but their package could not say so. The `haiku` package provides only `haiku=<version>` and `cmd:` names, with no `lib:` names, so the templates had to require a build number. Even that was not exact, because the build number was not raised when `libr5power` arrived.

Three questions need an answer:

1. Does a Haiku program run on R5? It should: `libbe` keeps its ABI (AGENTS.md, Compatibility). The list records where that is not yet true.
2. Does an R5 program run on Haiku? Only if it uses nothing that is R5-only.
3. Since which R5 build has something existed?

## The idea: one list, three uses

One file in the repository, `distro/compat/r5-features.tsv`, names everything R5 adds or changes. Every other place is generated from it, so they cannot drift apart:

- **A. The R5Book table** for developers: what is R5-only, since which build, and what it replaces.
- **B. The package metadata**: the R5 system package provides each item, so a package can require it. Installing on Haiku, or on an R5 that is too old, is refused before anything starts.
- **C. A check at run time**: a program asks "does this system have X?" and uses X only when the answer is yes.

### Example of the list

The build numbers below are placeholders. The real ones come from the git history when the list is first filled.

| name | kind | since build | header or call | Haiku equivalent | notes |
|---|---|---|---|---|---|
| `libr5icons` | library | ? | `<R5Icons.h>` | none | |
| `libr5ui` | library | ? | `<R5UI.h>`, `<Card.h>` | none | |
| `libr5admin` | library | ? | `<R5Admin.h>` | none | |
| `libr5power` | library | ? | `<PowerRoster.h>`, `<PowerHold.h>` | none | |
| `libr5storage` | library | ? | `<R5Storage.h>` | `find_directory()` covers part | |
| `r5_get_chassis_type` | system call | (after #5550) | `<R5Chassis.h>` | none | B_NOT_SUPPORTED without SMBIOS |
| `team_jails` | kernel feature | (after #5449) | `enter_team_jail()` | none | |
| `home_layout_users` | behaviour | ? | `find_directory()` | different place | homes in `/boot/home/users/<name>` |

A library's line changes only when a call is added at its end. Calls never change (AGENTS.md, LibR5), so the build where the newest call arrived is enough.

### B. Package metadata

The apply step writes one `provides` line per list entry into the R5 system package, with the build number as the version:

```
provides {
	haiku=...
	lib:libr5power = <build>
	r5:team_jails = <build>
	...
}
```

A package then writes `requires { lib:libr5power >= <build> }`. The Godot templates would use that instead of the haiku build number. A check in `check-pr-policy.py` compares the list with the `Jamfile`s and headers, so a new library cannot ship without a line.

### C. The check at run time

This only works if the program can start in the first place. A program that links `libr5power.so` directly does not start on Haiku: the runtime loader refuses it before its first line runs. So there are two cases:

- **Programs that link directly** (most of them) are protected by B, at install time.
- **Programs that want to run on both Haiku and R5** load the R5 parts themselves at run time (`load_add_on()`), as SDL and kire already do. They first ask whether the part is there.

The check must work without linking anything from R5, or it would fail on Haiku exactly when it is needed. The proposal is a text file that the image installs, `/boot/system/data/r5/features`, generated from the list (one `name build` per line). It comes with a small MIT header, `<R5Features.h>`, that reads it: `r5_has_feature("team_jails")` and `r5_feature_build("libr5power")`. On Haiku the file is missing, so the answer is "no", and the program keeps its Haiku path. A header-only helper needs no library, so it can be copied into any program, including ports such as kire.

## Order

1. Fill the list from the git history, with one line per library, system call and changed behaviour.
2. B: the `provides` lines and the policy check. The Godot templates move to `lib:libr5power`.
3. A: the R5Book page, generated from the list.
4. C: the features file and `<R5Features.h>`, when a program needs it (kire, Godot, SDL).

## Owner's choices (15 Dec 2026)

1. A, B and C all come from one list, in the order above.
2. B: each item is versioned with the R5 build number.
3. C: a features file with a header-only helper, so nothing has to be linked.
4. Changed behaviour (home layout, multi-user, uid 0 no longer the desktop) is in the list too, not only libraries and calls.
