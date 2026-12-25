<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# FilWip for R5

FilWip by Ramshankar and HaikuArchives, enhanced for R5 Operating System. This is a changed version. Ramshankar did not make or check it, and is not responsible or liable for it.

FilWip erases files, so the part that does it is written again from the start and has a test of its own. No code of FilWip 2.0.0 is in it. The name, the idea, the icon and the manual come from FilWip.

| File | What it is |
|---|---|
| `filwip.ref` | the source archive with its sha256, and the HaikuPorts recipe that the package text comes from |
| `src/Eraser.cpp` | counts and erases; plain POSIX |
| `src/CleanItems.cpp` | the list of what can be erased, and where it is |
| `src/` (the rest) | the window and the thread that does the work |
| `tests/run.sh` | tests `Eraser.cpp` on the build computer |
| `locales/` | the translations |
| `build-filwip.sh` | builds the package, in WSL, after a Haiku build |

## What it never touches

- A folder itself stays. Only what is in it goes.
- A link is erased as a link. What it points to stays.
- A folder or file on the list that is itself a link is not used. For the Trash that also goes for the folders above it: from your own folder, or from the first folder of another disk, every step has to be a real folder on that same disk. For the other items a link higher up, such as a `config/settings` that you moved yourself, is followed.
- What was not there when the files were counted, just before the question. A disk that is connected while the question is open is not touched, and neither is a file that is thrown away then. Only what somebody puts deeper in a folder that was already counted goes with that folder.
- Files of another person, and files on another disk that is mounted inside a folder. A FAT stick belongs to one person as a whole, so another person's stick is not counted or offered.
- In `~/queries`: everything that is not a query, and all folders. The queries there are the ones you saved and the recent ones that Tracker keeps for some days.
- Files of a program that is open. The row says which program to close first, because it would write them again.

The Trash of another disk is only on the list when `find_directory()` gives that disk one: BFS and FAT, not exFAT or NTFS, and not a disk that can only be read.

The first account of every R5 computer has the same number, so the Trash on a BFS disk of somebody else can look like your own. When there is something in a Trash on another disk, the row and the question name the disks.

Folders in folders are followed for about 430 levels. What is deeper stays and is reported.

What cannot be read is not called empty. The row says so, and what could not be erased is reported, also when the window is closed halfway.

There is no way to add a path. FilWip 2.0.0 read them from plugin files in the settings, and its list of protected folders had the old home in it.

## What is different

- The list says in plain words what each item is. FilWip always asks before it erases, and says so when something could not be erased.
- `WebPositive: Cookies and website data` also has the cookies of WebKit's curl and the website data in `config/settings/WebKit`. FilWip 2.0.0 did not know those. The places are read from the source of haikuwebkit 1.10.0. That folder belongs to WebKit, so another program that shows pages with it loses its website data too. The row says so.
- WebPositive's `Cache` is not on the list. FilWip 2.0.0 had it, but nothing was found that makes that folder: not in WebPositive, and not in the settings code of haikuwebkit 1.8.0, 1.9.26 and 1.10.0.
- The places of the Terminal history are in the program file of bash 5.3.015, for `bash` and for `sh`.
- NetSurf's places and signature are read from the source of NetSurf 3.11 (`frontends/beos/gui.cpp` and `res.rdef`).
- Not in this version: plugins, the preferences, preset files that can be opened from Tracker, and cleaning from the command line without a question. Presets are still there, in the window.

The classes that draw each part are in `docs/design/filwip-mockup/README.md`.

## Changing something

1. A new item goes at the end of the list in `src/CleanItems.cpp`, with a key that never changes, and with `find_directory()` for its place.
2. Run `tests/run.sh` after a change to `Eraser.cpp`, and add a check for what it must leave alone.
3. A new text needs a line in `locales/nl.tsv`, `de.tsv` and `fr.tsv`. The build names the texts that stay English.
4. For a new package, raise `.r5.1` in `build-filwip.sh`. About shows that version.
