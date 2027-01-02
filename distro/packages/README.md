<!-- SPDX-FileCopyrightText: 2026 R5OS Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# R5 packages

R5-built hpkg packages are not stored in git (since 26 Nov 2026, #4681). Each version is the asset of its own GitHub Release of `r5-operating-system/r5os`, tag `pkg-<name>-<version>`:

`https://github.com/r5-operating-system/r5os/releases/download/pkg-<name>-<version>/<name>-<version>-x86_64.hpkg`

`packages.sha256` in this folder pins every package by file name, sha256 and role. r5servo keeps its own pin in `distro/servo/r5servo.sha256` (tag `r5servo-<version>`).

| Role | What the build does with it |
|---|---|
| `image` | `scripts/pin-mesa-packages.sh` copies it to the download folder of the Haiku tree and puts it in `r5-opengl.repo` |
| `skia` | build-only; unpacked to `~/r5os/skia-build/pkg-root` when that tree is missing or belongs to another version (app_server links it) |
| `pdfium` | build-only; unpacked to `~/r5os/pdfium-build/pkg-root` when that tree is missing or belongs to another version (the PDF translator links it; `distro/pdfium`) |
| `app` | not in the image and not in the build; a package the person installs, published with its pin (the Godot editor and its R5 export templates, `distro/godot/pack-godot.sh`) |
| `base` | input of a packing script (`scripts/build-vkcube.sh`; until Mesa 26 also `distro/mesa/pack-radv.py` and `pack-lavapipe.py`, removed with #5248); fetched only when that script runs |

## Where a package comes from

`scripts/r5-packages.sh` looks in this order and checks the sha256 each time:

1. the local cache, `~/r5os/package-cache` in WSL (`R5_PACKAGE_CACHE` overrides it);
2. the local build output in `distro/packages/x86_64` (ignored by git);
3. the GitHub Release asset, downloaded into the cache.

A wrong hash stops the build. Once a package is in the cache, the build needs no network. A copy of the cache folder is enough to build offline elsewhere.

## A new package version

1. Build it with its recipe; the output lands in `distro/packages/x86_64`. The apps by other makers, the small games and Red Rocks are built in https://github.com/r5-operating-system/r5-apps, with the output in `packages/x86_64` there; steps 2 to 5 are the same.
   A package with the role `app` has the vendor "R5 Operating System", as the store's source has: `package_repo` refuses every other name, and then the source gets none of the new packages.
2. Ask the owner before publishing.
3. From Windows (Git Bash, `gh` signed in): `scripts/publish-package.sh distro/packages/x86_64/<file> <role>`. It creates the release as a pre-release (so no package shows as the Latest release of r5os), downloads the asset again, checks the sha256, and replaces the pin line of that package and role.
4. Change the version where a script names it (the HaikuPorts pin block in `scripts/pin-haikuports-list.sh`, `scripts/install-mesa-packages.sh`, the packing script), and commit `packages.sha256` with it.
5. A package with the role `app` also has its texts, icon and screenshots in `distro/appsolutely/apps.json`. Run `scripts/appsolutely-pages.py --icons DIR` (its first lines say what DIR holds; `--apps DIR` is a checkout of r5-apps, for the icons that are there) and commit the output to `r5-operating-system/appsolutely`; R5's server takes it over every hour. The script stops when `apps.json` and `packages.sha256` do not name the same apps, and it takes version and size from the package. A screenshot shows only what the program draws (no tab, no frame, no desktop) and is called `<package>-<number>.png`. A changed one gets a new number, because the store keeps a picture it already has under that name. "card" is the piece that cards and the banner show; the first lines of the script say how.

## Source

The recipe of each package and where its source comes from are in `docs/LICENSING.md` (source-offer rows) and `THIRD_PARTY_NOTICES.md`, here or in r5-apps.
