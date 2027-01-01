<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Memory for R5: Pairs with the Doubles look

Status: design, 16 Dec 2026, with the owner's choices. Sketch: `pairs-mockup/demo.html`.

## What it is

Haiku's Pairs (`haiku/src/apps/pairs`, MIT, Ralf Schülke and others) is a memory game. You turn over two cards at a time and look for the two with the same icon. In R5 it is called **Memory** (owner, 16 Dec 2026: everyone knows that name), and it gets the look and the shared pieces of Doubles (`docs/design/DOUBLES.md`), as Sudoku did (`docs/design/SUDOKU.md`). It is built as an R5 program of its own in `distro/apps/memory` (MIT), shaped like Doubles and Patience, and Haiku's `src/apps/pairs` stays as it is. Only Haiku's way of collecting the icons is taken over (`MemoryIcons.cpp`), with Haiku's copyright on that file and the R5 part in an SPDX snippet. The window and the way you play are new.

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

What was missing was added to the shared code, not to Memory:

- `Atlas::AddPicture()` and `Atlas::Find()`: a picture made by the program (here an icon from `r5_vector_icon_bitmap()`) goes into the board's texture, as the pebble does.
- `start_party()` and `add_party()` in `GlassTiles`: Doubles' party, now also used by Doubles itself.
- In the Game Kit, `BGameKit::format_game_time()` (`<GameTime.h>`): the clock text "4:07". Patience, Sudoku and the best times list each had a copy of their own; they use this one now.
- In the Game Kit, `B_HIGH_SCORE_FASTEST_FEWEST` and `BHighScoreList::PlaceFor(score, detail)`: fastest first, and on the same time fewer moves first. Patience uses it too.
- In the shared Doubles folder, for Memory and Patience: `GameClock` (the clock that stops in the background and shows the time, the best time and the moves), `BestTimesCard` (the list in the board's place after the fade), `GameSettings` (the settings file shared with the best times, and the window's place on the screen) and `ControllerInput::Direction()` (the d-pad or the stick, also used by Doubles and Sudoku).

The icons are drawn at 72 % of the card, but never larger than what lets every icon of the board fit in the board's 1024 pixel texture at once (168 pixels at 8 x 8), so a large window on a large screen still draws the whole board sharp. An icon that `r5_vector_icon_bitmap()` cannot draw is left out when Memory starts and does not count toward the 32 it needs.

## Name and where it goes

The program, its window, its Deskbar entry and its catalogs are called Memory; the link in Games is "Memory". The binary is `/system/apps/Memory` with the signature `application/x-vnd.R5-Memory` (owner, 16 Dec 2026). Its settings file is `Memory`; Haiku's Pairs saved no size, so nothing is carried over. Pairs is left out of the image (out of Demos and Games), as Haiku3d is; its source stays.

## Tests

- A host test of the new game logic: dealing, a match, a miss, the end of a game, the moves count (`scripts/test-memory-rules.sh`).
- QEMU: the window, a flip, a pair, a miss, the best times, quit.
