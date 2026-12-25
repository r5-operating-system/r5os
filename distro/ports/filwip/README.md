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
| `LICENSE.filwip` | goes into the package |
| `build-filwip.sh` | builds the package, in WSL, after a Haiku build |

## What it never touches

- A folder itself stays. Only what is in it goes.
- A link is erased as a link. What it points to stays.
- A folder or file on the list that is itself a link is not used.
- Files of another person, and files on another disk that is mounted inside a folder.
- In the folder with saved queries: everything that is not a query.
- Files of a program that is open. The row says which program to close first, because it would write them again.

There is no way to add a path. FilWip 2.0.0 read them from plugin files in the settings, and its list of protected folders had the old home in it.

## What is different

- The list says in plain words what each item is. FilWip always asks before it erases, and says so when something could not be erased.
- `WebPositive: Cookies and website data` also has the cookies of WebKit's curl. FilWip 2.0.0 did not know that file.
- Not in this version: plugins, the preferences, preset files that can be opened from Tracker, and cleaning from the command line without a question. Presets are still there, in the window.

The classes that draw each part are in `docs/design/filwip-mockup/README.md`.

## Changing something

1. A new item goes at the end of the list in `src/CleanItems.cpp`, with a key that never changes, and with `find_directory()` for its place.
2. Run `tests/run.sh` after a change to `Eraser.cpp`, and add a check for what it must leave alone.
3. A new text needs a line in `locales/nl.tsv`, `de.tsv` and `fr.tsv`. The build names the texts that stay English.
4. For a new package, raise `.r5.1` in `build-filwip.sh`. About shows that version.
