<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Sudoku for R5: the Doubles look

Status: design, 15 Dec 2026, with the owner's choices. Issue #5602. Sketch: `sudoku-mockup/demo.html`.

## What it is

Haiku's Sudoku (`haiku/src/apps/sudoku`, MIT) gets the look and the shared pieces of Doubles (`docs/design/DOUBLES.md`). It is an R5 copy in `distro/`. Haiku's copyright stays on the copied files, and the R5 parts are SPDX snippets (MIT, "R5 Operating System Contributors"). Haiku's generator, solver, file format, undo, snapshots and export stay as they are. Only the window and the way you play change.

## Owner's rule: one to one with Doubles (15 Dec 2026)

Sudoku must look exactly like Doubles. The board glass, the 8 px board edge and box gap, the radius (8, or 10 in R5 Modern), the tile glass, the thin light edge, the low shadow, Manrope ExtraBold numbers, the score place, the glyph bar, the pixel high scores, the window, light and dark: all are Doubles' own, from the same code (the Game Kit and libr5icons pieces that Doubles adds), not a copy.

## Owner's choices (15 Dec 2026)

1. **Input: a number bar** under the board. It has nine tiles, 1 to 9, in Doubles' light tile (`rgba(184,216,255,.88)`, slate text; translucent slate in the dark theme). Each tile shows in its corner how many of that digit are still missing, and it turns grey when none are left. You pick a square, then a digit. The keyboard uses the arrows, 1 to 9, Backspace or Delete, and N for notes. The controller uses the d-pad to move, A to place, and the shoulders to pick the digit.
2. **Time and best times:** a clock at the top right, where Doubles shows the score, with the best time small under it behind the gold crown. There is a top 10 per level (Easy, Advanced, Hard) of the fastest solves, in Doubles' pixel list with name entry, straight on the window glass. Using a hint or Solve keeps that game out of the list.
3. **Effects:**
   - A light streak runs over a row, column or 3 x 3 box that is full and correct, as with Doubles' moving rows.
   - A wrong digit becomes a red tile (`rgba(229,72,77,.9)`, white digit) and shakes. This only happens with Haiku's "Mark invalid values" on, which is the default in R5.
   - Picking a square gives every tile with the same digit Doubles' yellow merge ring with its soft glow.
   - A correct digit swells like a Doubles merge.
   - There is no party when the puzzle is solved: the best-times list (or the time) is enough.
4. **The rest goes under ⋯:** redo, start again, snapshot and restore, open, save, copy, export as text or HTML, set all hints, solve single field, solve, the level of a new game (Blank, Easy, Advanced, Hard), and About Sudoku with the R5 credits (as About Doubles).

## Look

- **The window:** an ordinary R5 window with the tab "Sudoku" and glass behind it (`set_window_glass()`). There is no menu bar.
- **Top right:** the clock ("4:12") with the best time for this level under it.
- **The board:** nine 3 x 3 boxes in Doubles' board glass. The boxes are 8 px apart (Doubles' gap) and the squares inside a box are 3 px apart. An empty square is Doubles' empty cell.
- **Tiles:**
  - A given digit is Doubles' 2 tile: light blue glass with a slate digit. In the dark theme it is translucent slate.
  - Your own digit is Doubles' 16 tile: sky blue `#3898FF` with a white digit.
  - A wrong digit is the red tile.
- **Selection:**
  - The picked square has a 2 px R5 blue ring.
  - Its row, column and box are a little lighter.
  - Equal digits get the yellow ring.
- **Notes:** the small pencil digits sit in a 3 x 3 grid inside the square, in Manrope SemiBold. The pencil glyph lights up in R5 blue while note mode is on.
- **Under the board:** the number bar, then the glyph bar: undo, notes (pencil), hint (light bulb), new game, best times (cup), more (⋯). Each glyph has a tooltip and a screen reader label.

## Shared pieces

- From Doubles: the undo, new game, cup and more glyphs (libr5icons), and from the Game Kit the high score list with name entry, the pixel font, the light streak and the rumble patterns.
- New in libr5icons: the **pencil** and the **light bulb** glyphs, at the end of the enum, in the same thin line style.
- The high score list must also hold a time, shown as `M:SS` like the clock (4:12), with the fastest first. If Doubles' list only holds points, the Game Kit class gets that as an addition.

## Rumble

With a controller that can rumble: a short tick for a correct digit, a dull bump for a wrong one, and a soft swell for a full row, column or box.

## Where it goes

Sudoku stays under Games in the Deskbar (Doubles moves it there). It keeps its signature, settings and saved files, so an existing game still opens.

## Tests

- A host test of the helper code that is new. Haiku's solver is not changed, so it gets no new test.
- QEMU (lead): screenshots in light and dark, of a picked square with the yellow rings, a wrong digit, notes, a full row, the best times, and the CPU fallback.
- The controller and touch only on hardware.
