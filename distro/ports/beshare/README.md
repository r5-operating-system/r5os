<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# BeShare for R5

BeShare 3.04 by Jeremy Friesner, enhanced for R5 Operating System. It talks to the same servers and the same people as every other BeShare.

Why R5 has its own: BeShare keeps its files in the home folder of the person who runs it, but the HaikuPorts package adds an install script that makes links in `/boot/home`. In R5 that folder belongs to the system and every person lives in `/boot/home/users/<name>`. The owner chose R5 versions for apps like this one on 25 Dec 2026.

| File | What it is |
|---|---|
| `beshare.ref` | the source archive with its sha256, and the HaikuPorts recipe that the flags come from |
| `patches/0001-r5.patch` | R5's changes to the original files |
| `src/` | the files that are R5's own (MIT) |
| `LICENSE.beshare` | goes into the package |
| `build-beshare.sh` | builds the package, in WSL, after a Haiku build |

## What is different

- The window uses `libr5ui`: glass bars with a GPU, plain ones without. It follows the theme, so the colour window and `/color` are gone.
- People are in a list with two lines each, with the number of files at the right. The rest is in the tooltip.
- All settings are in one window with pages. The settings file has the same names as before, so an older one keeps working. Only the places of the splitters start again.
- Santa's Gift Bag (`libsanta`) is not used any more. `BColumnListView` and `BSplitView` do its work.
- The install script is gone.
- The bugs that were found on the way are fixed. `CHANGELOG.md`, 25 Dec 2026, has the list.

The classes that draw each part are in `docs/design/beshare-mockup/README.md`.

## Changing something

1. Unpack the archive, remove what the build script removes, apply the patch and copy `src/` over it. The build script leaves exactly that in `~/r5os/beshare-build/work/BeShare`.
2. Change the files. New files go to `src/`.
3. Make the patch again with `git diff` from the unpacked archive, without `santa`, `SplitPane.*` and `ColorPicker.*`.
4. For a new package, raise `.r5.1` in `build-beshare.sh` and in `R5_VERSION_STRING` together. The script stops when they differ.
