<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Memory for R5: Pairs with the Doubles look

Status: design, 16 Dec 2026, with the owner's choices. Sketch: `pairs-mockup/demo.html`.

## What it is

Haiku's Pairs (`haiku/src/apps/pairs`, MIT, Ralf Schülke and others) is a memory game. You turn over two cards at a time and look for the two with the same icon. In R5 it is called **Memory** (owner, 16 Dec 2026: everyone knows that name), and it gets the look and the shared pieces of Doubles (`docs/design/DOUBLES.md`), as Sudoku did (`docs/design/SUDOKU.md`). It is an R5 copy in `distro/`. Haiku's copyright stays on the copied files, and the R5 parts are SPDX snippets (MIT, "R5 Operating System Contributors"). Haiku's way of collecting the icons stays. The window and the way you play change.

## Owner's rule: one to one with Doubles

Memory looks exactly like Doubles and Sudoku: the board glass, the 8 px board edge, the radius (8, or 10 in R5 Modern), the tile glass, the thin light edge, the low shadow, the score place, the glyph bar, the pixel high scores, the window, light and dark. These come from the same code (the Game Kit, libr5icons and the shared Doubles pieces), not from a copy.

## Owner's choices (16 Dec 2026)

1. **Pictures: the program icons, as now** (owner, 16 Dec 2026). As in Haiku, the faces are the vector icons of the programs on the system. Each icon is drawn at the size of the tile with `r5_vector_icon_bitmap()`, so it is sharp at every size. An icon without vector data is not used.
2. **Back: an empty glass tile.** A covered card is Doubles' light tile (the 2 tile) with nothing on it. It turns over with a flip: it narrows to nothing and opens again with the face, about 160 ms. A face is the light tile with the icon in the middle.
3. **Score: time and moves.** A clock at the top right, as in Sudoku. Under it, behind the gold crown, is the best time for this size, and after it the number of moves behind the card glyph, as in Patience. A move is two cards turned over. There is a top 10 per size of the fastest games, with the columns name, time and moves. It is Doubles' pixel list with the same pixel font, colours and name entry (owner, 16 Dec 2026). Its background is transparent: while the list shows, the cards and the board glass are hidden, so the list sits straight on the window glass. Where two times are the same, fewer moves comes first.
4. **Effects:**
   - A pair that matches swells like a Doubles merge, and a light streak runs over both cards.
   - Two cards that do not match shake briefly, wait a moment and turn back.
   - When the whole board is open: Doubles' party.
   - Rumble with a controller that can rumble: a short tick for a pair, a dull bump for a miss, and Doubles' win pattern at the end.

## Look

- **The window:** an ordinary R5 window with the tab "Memory" and glass behind it (`set_window_glass()`). There is no menu bar.
- **Top right:** the clock, and under it the crown with the best time and the card glyph with the moves.
- **The board:** Doubles' board glass, with the cards in a square grid, 4 px apart. The sizes stay Haiku's: Beginner 4 x 4, Intermediate 6 x 6 and Expert 8 x 8. Haiku's icon size choice goes away, because the cards fill the window and the icons follow the card size.
- **A found pair** stays open and becomes a little lighter, so the cards you still have to find stand out.
- **Under the board:** the glyph bar: new game, best times (cup), more (⋯). Each glyph has a tooltip and a screen reader label. Memory has no undo and no hint.
- **More (⋯):** the size of a new game (Beginner, Intermediate, Expert) and About Memory with the R5 credits (as About Doubles), which says that Memory is Haiku's Pairs.

## Controls

Mouse and touch: tap a card. Keyboard: the arrows move a yellow ring, Space or Enter turns the card. Controller: the d-pad moves, A turns. A third tap while two cards that do not match are still open turns them back at once and turns the new card.

## Shared pieces

From Doubles: the glass tile, the merge swell, the shake, the party, the new game, cup and more glyphs, and from the Game Kit the high score list with name entry, the pixel font, the light streak and the rumble patterns. From Patience: the card glyph (`R5_GLYPH_CARD`) for the moves. Nothing new is needed in libr5icons.

## Name and where it goes

The program, its window, its Deskbar entry and its catalogs are called Memory; the link in Games is "Memory" (Pairs moved to Games on 16 Dec 2026). It keeps its signature and its settings file, so the chosen size stays. The binary and the source folder may keep the name Pairs; that is decided when it is built.

## Tests

- A host test of the new game logic: dealing, a match, a miss, the end of a game, the moves count.
- QEMU: the window, a flip, a pair, a miss, the best times, quit.
