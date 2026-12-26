<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# BeMines for R5

BeMines by DarkWyrm and HaikuArchives, enhanced for R5 Operating System.

The program is written again for R5. From BeMines 1.2.1 come the name, the four picture sets, the sounds, the icon, the achievements, the help texts and the translations. Why it is not a patch: the window, the tiles, the best times and the settings all changed, and the rules had faults that could write outside the field.

| File | What it is |
|---|---|
| `bemines.ref` | the source archive with its sha256, and the HaikuPorts recipe that the package text comes from |
| `src/` | R5's program (MIT) |
| `locales/` | R5's translations of the texts that BeMines 1.2.1 does not have |
| `make-catalogs.py` | puts those and BeMines' own translations together |
| `tests/run.sh` | tests the rules on the build computer |
| `LICENSE.bemines` | goes into the package |
| `build-bemines.sh` | builds the package, in WSL, after a Haiku build |

## What is different

- The window has the frame of R5's own games: the mines and the time at the top, buttons under the field, glass with a GPU. The field grows with the window.
- There is a new set of tiles, drawn in code and sharp at every size. The sets BeMines, Be, Classic and Gray are still there. Gnome is not, because nobody knows where its pictures come from.
- The first tile is never a mine.
- Best times are a list for each level. The times of an older version are taken over.
- The settings are in the person's own `~/config/settings/BeMines`. A game that is not finished is there the next time.
- It can be played with the keyboard, a finger or a game controller.
- A game with the sonar does not count for the best times and the achievements. The sonar could win every game.
- The game pauses and covers the field when another window is in front.

`CHANGELOG.md`, 25 Dec 2026, has the list of faults of 1.2.1 that are gone. The classes that draw each part are in `docs/design/bemines-mockup/README.md`.

## Changing something

1. Change the files in `src/`. Run `tests/run.sh` after a change to `MineGame.cpp`.
2. A new text needs a line in `locales/nl.tsv`, `de.tsv` and `fr.tsv`. The build prints how many texts stay English in each language. A line for a text that is no longer there stops the build.
3. For a new package, raise `.r5.1` in `build-bemines.sh`. About shows that version.
