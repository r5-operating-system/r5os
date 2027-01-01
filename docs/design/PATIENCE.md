<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Patience for R5

Status: design, 15 Dec 2026, with the owner's choices. **Built** in #5605 (16 Dec 2026, `distro/apps/patience`). Sketch: `patience-mockup/demo.html`.

## What it is

Patience is a new R5 game (MIT). It plays Klondike, the solitaire game that Windows shipped. Only the rules are the classic game's; the code and the look are R5's own. It is in the Doubles style (`docs/design/DOUBLES.md`) and uses the same shared pieces: the window glass, the glyph bar, the clock place, the pixel high scores with name entry, the effects and rumble from the Game Kit, and the glyphs from libr5icons. It goes under Games in the Deskbar, next to Doubles and Sudoku.

## Owner's choices (15 Dec 2026)

1. **Game:** Klondike, as in Windows. You turn one card at a time by default; three at a time is under ⋯. A pass through the stock is unlimited.
2. **Cards:** real playing cards, with the complete English pattern deck by Dmitry Fomin from Wikimedia Commons (CC0; the deck file and the twelve court cards checked on 15 Dec 2026, the other single-card files are checked when they are added). The back is R5's own design: R5 blue glass, thin white wave lines, a white inner edge, and the R5 wave pebble in the middle, drawn with `r5_pebble_bitmap()` (see "The pebble" in AGENTS.md). The cards keep Doubles' thin light edge and low shadow.
3. **Moving cards:** drag them, or tap a card and it jumps to the best place (the foundation first). A double click sends a card to its foundation. The keyboard and the controller pick a card with the arrows and place it with Enter or A.
4. **Winning:** the card wave. The cards leave the four foundations one by one, king first, and fly over the window in an R5 wave, then Doubles' firework and the pixel list.
5. **Score:** time and moves. The clock is at the top right, with the best time and the move count under it. The top 10 per mode (draw one, draw three) holds name, time and moves, fastest first. A game where you used a hint stays out of the list.
6. **Window:** wide (the owner, 15 Dec 2026), and the table is transparent: the cards and the empty places lie straight on the window glass. An empty place is Doubles' empty cell.

## Look

- **The window:** an ordinary R5 window with the tab "Patience" and glass behind it (`set_window_glass()`). There is no menu bar.
- **The table:** at the top are the stock, the waste and four foundation places, each foundation showing its suit faintly. Under them are the seven columns. Cards that face down overlap tightly; cards that face up overlap so that the corner index shows.
- **Under the table:** the glyph bar: undo, hint (light bulb), new game, best times (cup), more (⋯: draw one or three, redo, About Patience with the R5 credits).
- **A hint:** the card that can move gets Doubles' yellow ring for a moment.
- **A card that reaches a foundation:** it swells, like a Doubles merge.

## Shared pieces

Everything is taken from Doubles and Sudoku. The only addition is the card wave in the Game Kit, as a party effect next to Doubles' wave. The high score list must hold a time and a move count; if it does not yet, the Game Kit class gets that as an addition.

## Third-party

The card faces are the English pattern playing cards by Dmitry Fomin, from Wikimedia Commons, CC0 1.0. They go in `THIRD_PARTY_NOTICES.md` and in the About Patience credits. The SVGs are converted at build time to HVIF or kept as SVG resources; they are not edited by hand.

## Rumble

With a controller that can rumble: a short tick when a card lands on a foundation, and a long swell during the card wave.

## Tests

- A host test of the Klondike rules (legal moves, turning the stock, the win check, undo).
- QEMU (lead): screenshots of the table in light and dark, a drag, the card wave, the best times, and the CPU fallback.
- The controller and touch only on hardware.
