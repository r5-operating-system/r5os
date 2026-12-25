<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Lights Off mockup (25 Dec 2026)

`lightsoff.html` shows two layouts of Lights Off's window for R5. The bar at the top picks the theme, light or dark, and glass or no GPU.

## Which class draws what

| Part of Lights Off | In 1.1 | For R5 |
|---|---|---|
| Window | `BWindow` of a fixed size | `BWindow` with `set_window_glass()`; the field grows with it |
| Menu bar | `BMenuBar`, menus of up to 100 levels | gone; the buttons under the field, as in Patience, Sudoku and Doubles |
| Level and moves | two `BStringView`s | `TopView`, with the numbers in the games' `number_font()` |
| Field | 64 buttons with a picture each | `LightsView`, a `GlassBoardView`, with `LightsScene` |
| Buttons | none | `BToolButton`: undo, redo, start again, levels, more |
| Choosing a level | menu | `LevelsView`: boxes, with the packs in a `BMenuField` |
| Solved | `BAlert`, then the window waits | a card on the field and `BPartyEffect` |
| Sounds | `BSimpleGameSound`, found through `path` | the games' `GameSounds`, beside the program |
| Settings | a fixed file | the games' `GameSettings` |
| Game controller | none | `BGameController` through the games' `ControllerInput` |
| Help | a web page in the browser | `HelpWindow` |
| About | own window | `BAboutPanel` with `SetVersionNote()` |

## What the owner chose (25 Dec 2026)

1. Layout B: the same frame as R5's own games, and levels in little boxes.
2. The old puzzles stay. Only the 36 that were in a pack twice are replaced.
3. The old sounds stay.

The mockup shows five boxes in a row. The program picks five, ten, fifteen or twenty, whichever gives the largest boxes, so that a pack of 100 levels needs no scroll bar.
