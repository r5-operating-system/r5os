<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# BeMines mockup (25 Dec 2026)

`bemines.html` shows BeMines' window for R5. The bar at the top picks the layout, the tiles, the theme, light or dark, and glass or no GPU.

## Which class draws what

| Part of BeMines | Now | For R5 |
|---|---|---|
| Window | `BWindow`, as large as the pictures | `BWindow` with `set_window_glass()`; the field grows with it |
| Menu bar | `BMenuBar` | gone; the buttons under the field, as in Patience, Sudoku and Doubles |
| Mines left | red LED figures from pictures | `MinesView`: `R5_GLYPH_FLAG` and a number |
| Time | red LED figures from pictures | the games' `ScoreView` and `GameClock`, with the best time under it |
| Smiley | own button | `FaceButton`, a `BToolButton` with the smiley of the chosen tiles |
| Field | own view, a bitmap for each tile | `FieldView`: the shared board (`GlassTiles`), with the tiles of `TileSet` on it |
| Buttons | none | `BToolButton`: flag, new game, best times, more |
| Level, tiles, sound, help | menus | the menu of the More button |
| Best times | own window, one name for each level | `BHighScoreView` in `BestTimesCard`, a list for each level |
| New best time | own window that asks a name | `BHighScoreView`'s own name entry |
| Own level | window with `BTextControl`s | window with `BSpinner`s |
| New achievement | `BAlert` | `BNotification` |
| Game controller | none | `BGameController` through the games' `ControllerInput` |
| About | `BAlert` | `BAboutPanel` with `SetVersionNote()` |

## What the owner chose (25 Dec 2026)

1. Layout B: the same frame as R5's own games. The smiley stays.
2. A new sharp R5 set of tiles is the default. BeMines, Be, Classic and Gray can still be chosen. Gnome is gone.
