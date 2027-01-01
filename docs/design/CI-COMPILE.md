# Compile check on GitHub (CI step 1)

Status: step 1 built (pull request "Build - GitHub compiles every pull
request"). Not a required check; the owner decides that.

Sessions used to compile on the owner's PC, in the one shared WSL Haiku tree,
under one lock. That lock is the bottleneck. The compile check moves "does my
change build?" to GitHub: a session pushes to its pull request and GitHub
compiles the jam targets that pull request changes, for x86_64. The lead still
builds the image, runs QEMU and writes sticks.

Files: `.github/workflows/compile-check.yml` and `scripts/ci/`.

## 1. How R5 builds today

`scripts/build-locked.sh` takes the WSL lock (`build-lock.sh`), runs
`scripts/apply-overlay.sh` and then `scripts/jam-r5-raw.sh`.

- `apply-overlay.sh` writes `haiku/build/jam/UserBuildConfig` from
  `distro/UserBuildConfig`, the version header, the artwork, and runs about
  60 `apply-*.py` scripts that copy `distro/` into `haiku/` (and the older
  string patches), the catalogs and `pin-haikuports-list.sh`. `tree-owner.sh`
  puts back what another worktree left in the shared tree.
- `jam-r5-raw.sh` runs `pin-mesa-packages.sh` (R5's packages by sha256 from
  GitHub Releases, `distro/packages/packages.sha256`, and the image's
  repository files), writes `haiku-revision`, `r5_os_version.h`, the build
  date, the What's new text and `r5_kdebug_level.h`, and runs
  `jam -q -j<cores> -sHAIKU_REVISION=r5-<BUILD>-<VERSION> @r5-raw`.
- `haiku/` is a full Haiku tree inside this repository (26,000 files).
  The WSL tree was configured once with
  `configure --cross-tools-source ../../buildtools --build-cross-tools x86_64 --distro-compatibility compatible`
  (`scripts/build-image.sh`). Its cross compiler is gcc 13.3.0 with binutils
  2.46.1, built 26 Oct 2026; that is buildtools commit `33d46bf5c300`
  (`github.com/haiku/buildtools`, the merge of binutils 2.46.1, before gcc 15
  reached master). Haiku's jam comes from `buildtools/jam`.

From nothing to `jam -q <target>`, a clean Ubuntu 24.04 runner needs:

1. the repository without `generated/` (`docs/` stays: the apply copies the
   R5Book and icons from it; `haiku.hpkg` takes `haiku/docs/apps`);
2. apt: `ccache nasm bc autoconf automake libtool texinfo flex bison gawk
   zlib1g-dev libzstd-dev libgmp-dev libmpfr-dev libmpc-dev`, and Pillow
   13.0.0 from pip (`generate-r5-artwork.py --check` wants that exact
   version);
3. jam and the cross compiler from buildtools (9 to 10 minutes; cached);
4. AMD Display Core from the Linux 7.2.11 stable tree, which
   `apply-display.py` copies (`distro/display/amd/fetch-dc.sh`, a sparse
   clone, about a minute; cached);
5. `configure` with those tools, then `apply-overlay.sh` (without the lock:
   one tree, one build) and the files `jam-r5-raw.sh` writes before jam;
6. `scripts/ci/fetch-packages.sh`: the host tools `package` and
   `package_repo`; the HaikuPorts repository file; then
   `pin-mesa-packages.sh` unchanged (R5's packages by sha256, the HaikuPorts
   security updates, `r5-haikuports.repo`, `r5-opengl.repo`, the Skia and
   PDFium staging trees); the OpenSSL that `apply-airplay.py` unpacks; and
   the R5 Vulkan headers.

jam runs as `jam -q @r5-raw build <targets>`: the profile's action "build"
with targets builds only those, under the profile, so the build features
and flags are those of the WSL build.

### What only the WSL tree had

Bringing up a fresh tree found inputs that exist on the WSL tree only
because they were made there once. On a new machine (or a re-imported WSL)
the R5 build does not start without them:

| Input | Where it came from | Compile check |
|---|---|---|
| HaikuPorts repository file (`objects/.../repositories/HaikuPorts`) | jam downloads it by the checksum of the package list; after the apply the list is R5's pinned one, and HaikuPorts has no file for that checksum (404). The WSL tree keeps rebuilding `r5-haikuports.repo` from itself. | downloads the file of Haiku's unpinned list (git HEAD), which HaikuPorts has, before `pin-mesa-packages.sh` |
| `package_repo` libraries | `LD_LIBRARY_PATH` is not set by the scripts (issue #5544) | set by `fetch-packages.sh` |
| openssl3 3.5.9-1 | pinned by hash in `pin-mesa-packages.sh`; HaikuPorts "current" no longer has it (404), 3.5.10-1 is there | the pull request bumps the pin to 3.5.10-1 in its own commit (lead's decision) |
| `generated.x86_64/r5-openssl` | `apply-airplay.py` unpacks it only when the package tool and the packages are already there | `apply-airplay.py` again after the packages |
| `~/r5os/mesa-build/vulkan-headers-r5/install/include` | made by `distro/vulkan/build-loader.sh` | Khronos Vulkan-Headers 1.4.367 by sha256 plus R5's `vk_icd.h` and `vulkan_r5.h` |

## 2. Speed

Runner: `ubuntu-24.04`, 4 vCPU, 16 GB, about 14 GB free disk (more after the
background clean-up of Android, .NET, CodeQL and Boost). The numbers are
from the runs of the pull request; section 7 has them.

| Option | Chosen | Why |
|---|---|---|
| Cross compiler kept in the Actions cache, keyed on the buildtools commit and `build_cross_tools_gcc4` | yes | Built once (9 to 10 min; about 100 MB compressed), then restored in seconds. Every run reads it, so it is never the least recently used entry. |
| Cross compiler as a release asset | not now | Survives a week without runs and cache eviction. Needs a job with `contents: write` on main. Main runs many times a day, so the cache does not expire; the asset is the fallback if it ever does. |
| ccache | yes | Haiku's jam has no ccache switch. `configure` takes wrappers: the cross tools through `--cross-tools-prefix` (gcc, g++ and c++ run `ccache <real gcc>`, the rest are links) and the host compiler as `CC`. Content-hashed, so the new file times of a fresh checkout cost nothing. The compiler is identified by the buildtools commit (`compiler_check=string:`), not hashed on every call. |
| Cache jam's objects (`generated.x86_64/objects`) | no | A checkout gives every file a new time, so jam would rebuild all of it anyway. Restoring old times (tree-owner's trick on WSL) is fragile on a fresh tree; ccache gives the same result safely. Jam still links and runs the cheap steps. |
| Packages cache (`generated.x86_64/download`, `~/r5os/package-cache`) | yes | Keyed on the HaikuPorts list, `packages.sha256` and the pin scripts, with a prefix fallback. |
| Changed files mapped to targets | yes | `compile-plan.py`, section 4. |
| Skip when nothing is compiled | yes | The plan needs only `scripts/ci` on disk: such a run takes about 10 s and passes. |
| Sparse, shallow, blob-less checkout | yes | Depth 1; `generated/` and `haiku/docs/` stay off disk. About 20 s. |
| `-j$(nproc)` | yes | 4 jobs. |
| Cancel a superseded run | yes | Concurrency group per pull request (per ref on main). |

### Caches and the 10 GB limit

A cache saved by a pull request is visible only to that pull request; main's
caches are visible to every pull request. So:

- Runs on main (every push, every 3 days on a schedule, and by hand) compile
  the broad set and save the whole ccache (`r5-ccache-x86_64-main-<sha>`,
  ccache limit 5 GB, compressed).
- A pull request restores main's latest ccache, puts back its own earlier
  entries, compiles, and saves only the entries main's cache did not have
  (`scripts/ci/ccache-delta.sh`, `r5-ccache-x86_64-pr<N>-…`). Ten open pull
  requests do not keep ten copies of main's cache.
- The cross compiler is saved once per key. The packages are saved by main,
  and by a pull request only when no packages cache existed at all.
- GitHub evicts least recently used caches above 10 GB and any cache unused
  for 7 days. Every run reads the cross compiler and main's newest ccache,
  so old main caches and closed pull requests' deltas go first.

## 3. The workflow

`compile-check.yml`, job `compile (x86_64)`:

1. Check out `scripts/ci` only, at the pull request's head commit.
2. Plan: the changed files from the pull request API
   (`pulls/<n>/files`, renamed files with their old name too; 3000 or more
   files means the broad set). `compile-plan.py classify` says `skip`,
   `build` or `selftest`. On main the plan is always the broad set.
3. Skip: write that to the summary and stop. Otherwise: widen the checkout,
   install the apt packages, restore the caches (build the cross compiler on
   a miss and save it at once), prepare the tree, map the targets, fetch the
   packages, compile.
4. Errors: the log has jam's whole output; the first 20 gcc and ld errors
   are annotations on the pull request, with the `distro/` path when the
   Haiku file is a copy of one; the summary lists the targets with the
   reason for each, the time, the cache hits, the ccache statistics and the
   first error lines.
5. New warnings: `new-warnings.py` reads jam's output and fails the check for
   every compiler warning on a line that the pull request adds or changes. It
   marks the line. A line that Haiku's own file has too does not count, so a
   Haiku file can be copied to `distro/` with its old warnings. A warning that
   the change causes on a line it does not touch is not found.
7. `scripts/check-package-requires.py` reads the requires of every package
   R5 pins by sha256 (`pin-mesa-packages.sh`, the image lines of
   `distro/packages/packages.sha256`, r5servo) from the package files
   themselves. It checks them against the image's repositories as
   `pin-mesa-packages.sh` makes them: the build-packages snapshot without the
   excluded files, plus the files fetched by hash, plus R5's own packages. A
   requirement nobody meets fails the check, as does a hash-pinned
   HaikuPorts package whose version is not the list's, or whose name the
   excludes miss in either path. That is the error the image's package
   solver or package_repo would give, found without an image (openssl3
   3.5.10-1 and ca_root_certificates, #5557). It runs after the compile,
   also when the compile failed, and takes seconds: the packages are
   already in the cache.

Permissions: `contents: read` and `pull-requests: read` (the file list).
`pull_request`, not `pull_request_target`: no secrets, also for forks.
Actions are pinned by commit, as in the other workflows.

## 4. Changed files to jam targets

`compile-plan.py targets` runs after the apply, so `haiku/` holds the copies.

`src/tools/fs_shell` is left out (`HOST_TESTED`): one of its tools needs FUSE,
and `scripts/quality/host-tests.py` builds and runs those sources.

- A source file (`.c .cpp .S .asm .rdef …`) under `haiku/` is itself; one
  under `distro/` is the file in `haiku/` with the same name and the same
  bytes (or the only file with that name).
- The nearest `Jamfile` at or above it that defines a target gives the
  targets: `Application`, `Addon`, `SharedLibrary`, `KernelAddon`,
  `MergeObject` and the other rules in `TARGET_RULES`, with
  `MultiArchDefaultGristFiles`, simple `local` variables and the x86_64
  values of `$(architecture)` and `$(TARGET_ARCH)` resolved. A Jamfile
  without one sends the search to its parent. A `MergeObject` of one source
  with the name of that source's own object (`ctype_loc_global.o` in libroot)
  is left out: its command links the object into itself, and no build makes it.
- The broad set (`haiku.hpkg haiku_loader.hpkg`) is built for: a header under
  `haiku/headers/` (or a `distro/` header copied there), anything under
  `haiku/build/`, `configure`, `Jamrules`, `distro/UserBuildConfig`,
  `VERSION`, `BUILD`, `distro/packages/`, an `apply-*.py` or the pin
  scripts, a file the plan cannot find in `haiku/`, a Jamfile without a
  target it can read, or more than 40 targets.
- A header next to the sources of one Jamfile builds that Jamfile's targets.
- If jam does not know a name the plan read, `compile.sh` drops it and builds
  the broad set in its place.
- A change to the check itself (this workflow, `scripts/ci/`) and nothing
  else that is compiled builds the broad set, so such a pull request tests
  the check.

Examples (checked with the script): a Tracker source file builds
`libtracker.so`; `src/apps/terminal/TermView.cpp` builds `Terminal`;
`src/kits/interface/View.cpp` builds `<libbe!x86_64>interface_kit.o` and
`libcolumnlistview.a`; a radeon_hd file builds `radeon_hd`; `vm.cpp` builds
`kernel_vm.o`; `Desktop.cpp` builds `app_server`.

## 5. Limits

- x86_64 only, the primary architecture. ARM64 and RISC-V are not compiled.
- The check compiles; it does not prove that the change boots or works.
  Compile success is not a kernel fix (AGENTS.md).
- The pull request's head commit is compiled, not its merge with main, like
  the other checks.
- An object target (`kernel_vm.o`, a kit's `MergeObject`) is compiled but not
  linked into its library.
- `haiku.hpkg` holds what the apply scripts put in it. Programs that only go
  into the image through `UserBuildConfig` (the stick boot tools,
  `installer-check`, `r5-machine-file`) are built when their own files
  change, not by the broad set.
- The requires check models the repositories from the script text, not by
  running `pin-mesa-packages.sh`. A `lib:` or `cmd:` requirement without a
  known provider (Haiku's own commands, for one) is a note, not a failure.
  It does not look at `provides.compatible`, so it can miss a too-new
  library, never report a false one. `zstd_bin` is pinned but not in the
  image; its problems are notes (`BUILD_ONLY` in the script).
- The scripts in `scripts/ci/` copy a few lines of `jam-r5-raw.sh` (the files
  written before jam). A change there should be made in both; the security
  package list is read from `pin-mesa-packages.sh` itself.

## 6. Step 2 (idea only, not built)

An image and a QEMU smoke test in CI, added to this workflow as a second job
that runs after the compile job, only on main and on a label (it needs the
whole image, about an hour warm):

- Reuse the caches of step 1: cross compiler, packages, main's ccache.
- Build `@r5-raw` with `jam-r5-raw.sh`'s full steps (`pin-mesa-packages.sh`
  needs `package_repo` and the HaikuPorts repository cache, so build those
  host targets first, as `fetch-packages.sh` does for `package`).
- Boot it in QEMU with KVM (`/dev/kvm` is available on the Linux runners),
  serial to a file, and pass when the syslog shows the desktop session
  started; keep the serial log and a screendump as an artifact.
- No stick, no package upload, no release.

## 7. Measured

Runs of the pull request on 15 Dec 2026, `ubuntu-24.04`, 4 vCPU. The pull
request changes the pin scripts, so every run built the broad set
(`haiku.hpkg`, `haiku_loader.hpkg`; about 15,800 jam targets, 7,500
compiles).

| Run | Whole job | jam | ccache |
|---|---|---|---|
| Cross compiler built (cache miss) | +9 min 22 s | | |
| AMD Display Core fetched (cache miss) | +57 s | | |
| Broad set, empty ccache, compiler from cache | 12 min 45 s (one run on a slower runner: 17 min 53 s) | 11 min 19 s | 218 of 7,502 hits |
| Broad set, warm, one changed file in `distro/settings` | 4 min 34 s | 3 min 36 s | 7,501 of 7,502 hits |
| The same file with a missing `;` | 3 min 17 s, red | | the error on `distro/settings/SettingsWindow.cpp:973` in the diff and the summary |

So a completely cold run (no cache at all) is about 23 minutes; that
happens once per buildtools commit. Before the job compiles, the checkout,
apt, the caches, configure, the apply and the packages take about a minute
and a half together (checkout 20 s, apt and Pillow 20 to 30 s, apply 12 s,
packages 50 to 70 s).

Not measured yet:

- A pull request whose files map to their own targets (no broad set): every
  run of this pull request was broad. It skips the system and loader
  packages, so it should be well under the warm broad run; the number comes
  from the first such pull request after the merge.
- A pull request with only documentation: the plan stage took 8 s in these
  runs (job set-up, the small checkout, the plan); a whole skip run was not
  seen.
- A run on main (only after the merge).

Cache sizes: cross compiler 99 MB, packages 252 MB, AMD Display Core
290 MB, the whole ccache of the broad set 108 MB (74 MB compressed). Together
under 1 GB of the 10 GB.

## 8. How a session uses it (proposed text)

Proposed for the development loop in `AGENTS.md`; the lead decides.

> To check that a change compiles, push it to the pull request (draft is
> fine) and wait for the check `compile check / compile (x86_64)`. It
> compiles the jam targets of the changed files, or haiku.hpkg and
> haiku_loader.hpkg when a header or build rule changed. A red check has the
> compiler errors on the diff and in the job summary. Fix, push again. The
> check is a compile, not a test: the lead still builds the image, runs QEMU
> and writes sticks. Use `scripts/build-locked.sh` on the WSL tree only when
> the lead asks for it.
