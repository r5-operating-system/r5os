<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Lights Off for R5

Lights Off by DarkWyrm and Owen Pan (HaikuArchives), enhanced for R5 Operating System.

The program is written again for R5. From Lights Off 1.1 come the name, the 1050 puzzles, the rules, the sounds and the names of the settings; the icon comes from a later commit of its makers. It is not a patch because the window, the field, the levels and the way it waits all changed.

| File | What it is |
|---|---|
| `lightsoff.ref` | the source archive with its sha256, and the HaikuPorts recipe that the package text comes from |
| `src/` | R5's program (MIT). `PuzzleData.h` has the puzzles of 1.1, `LightsOffIcon.rdef` its icon |
| `locales/` | the translations; Lights Off 1.1 has none |
| `tests/run.sh` | tests the rules and every puzzle on the build computer |
| `build-lightsoff.sh` | builds the package, in WSL, after a Haiku build and a Mesa build (for the Vulkan headers) |

The board, the renderer, the sounds, the controller and the settings file are the code that R5's games share (`distro/apps/doubles`). `make-catalogs.py` is the one of BeMines.

## What is different

- The window has the frame of R5's own games: the moves and the level at the top, buttons under the field, glass with a GPU. The lights glow. The field grows with the window.
- A level is chosen from small boxes: done, open and still closed. All levels of a pack are in view.
- A solved puzzle shows a card on the field, not a separate window.
- The settings are in the person's own `~/config/settings/LightsOff`. The place in every pack is taken over from an older version. A puzzle that is not finished is there the next time.
- It can be played with the keyboard, a finger or a game controller. The arrow keys move the ring; in 1.1 left and right were undo and redo. Those are now Backspace (or Alt+Z) and Alt+Shift+Z.
- 36 puzzles of the pack with seven moves were in it twice. The second ones are new puzzles.
- A random puzzle always needs exactly as many moves as its level says, on every side.

`CHANGELOG.md`, 25 Dec 2026, has the list of faults of 1.1 that are gone. The classes that draw each part are in `docs/design/lightsoff-mockup/README.md`.

## Changing something

1. Change the files in `src/`. Run `tests/run.sh` after a change to `LightGame.cpp` or `PuzzleData.h`.
2. A new text needs a line in `locales/nl.tsv`, `de.tsv` and `fr.tsv`. The build prints how many texts stay English in each language. A line for a text that is no longer there stops the build.
3. For a new package, raise `.r5.1` in `build-lightsoff.sh`. About shows that version.
