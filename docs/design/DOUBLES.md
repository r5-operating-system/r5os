<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Doubles: a sliding number game for R5

Status: design, 15 Dec 2026, with the owner's choices. Nothing is built. Mockup: `doubles-mockup/doubles-mockup.png` (from `doubles-mockup/index.html`).

## What it is

A small game in Applications. Numbered tiles lie on a board. An arrow key (or a swipe, or the controller) slides every tile as far as it goes in that direction. Two tiles with the same number that meet become one tile with twice the number, and the score grows by that number. After every move a new 2 (sometimes a 4) appears on an empty square. Reaching 2048 wins, and you can play on after that. The game ends when no move is left.

Doubles is R5's own program: its own name, look, code and text, all MIT ("R5 Operating System Contributors"). Only the kind of game is shared with the well-known sliding number games. No code, art, colours or name come from any of them.

## Owner's choices (15 Dec 2026)

1. Name: **Doubles**.
2. Drawing: **Vulkan**, with glass behind the window.
3. Tiles: **glass with colour**, kept tight (owner, second look). The corners are small (6 px at 4 x 4), the edge is a thin light line, and the shadow is low, with no gloss band. The colours follow the R5 wave of the pebble and the logo: light blue tints of `#0084FF`, then the sky blue `#3898FF`, the R5 blue `#0084FF`, the seafoam `#65B891`, and the tab gold `#FFB800`. Text is slate (`#334155`) on light tiles and on gold. 2048 and above are slate `#0F172A` with gold numbers and a soft gold glow. There is a light and a dark theme; in the dark theme the 2 and the 4 are translucent slate.
4. First version: **Undo** (one move back) and the **best score** kept; **swipes** with touch, alongside arrows and WASD; the **game controller**; and boards of **4 x 4 and 5 x 5**.

## Controls

The whole game can be played with the keyboard alone; the mouse is never needed.

| Key | Action |
|---|---|
| Left, Right, Up, Down | Slide the tiles in that direction |
| A, D, W, S | The same, for the left hand |
| Alt+Z, or Backspace | Undo the last move |
| Alt+N | New game |
| Alt+H | The high score list (Escape closes it) |
| Alt+4, Alt+5 | A 4 x 4 or 5 x 5 board (asks first while a game is in progress) |
| Enter | On the "You won" or "No moves left" card: the highlighted choice |
| Tab | Moves the focus between the buttons and the board, as in every R5 window |

The board has the keyboard focus when the window opens, so the arrows work at once. The menu shortcuts use Alt, R5's command key. A held arrow key does not repeat moves: each move needs a new key press, so tiles do not run away. The game controller uses its d-pad and left stick in the same way: A starts a new game on the end card, and B undoes. A swipe on a touchscreen or a touchpad makes the same move as the arrow in that direction.

**Rumble** (owner, 15 Dec 2026): when the controller can rumble (`BGameController::CanRumble()`, R5Book `game-kit.html`), the game uses it. A controller without rumble plays the same, without it.

| Moment | Rumble (`SetRumble(strong, weak, duration)`) |
|---|---|
| A merge | a short tick on the light motor, stronger for bigger tiles: weak 0.25 to 0.6, 40 ms |
| Several merges in one move | one pulse, not one per merge, with the strength of the biggest |
| A move that is not possible (the board nudges) | a dull bump on the heavy motor: strong 0.35, 60 ms |
| Reaching 2048 (the wave) | a wave on both motors that swells and fades over about 0.8 s |
| No moves left | two slow, low pulses |

On Xbox controllers the trigger motors (`SetTriggerRumble()`) add a light tap on the side of the move: left for a move left, right for a move right. The DualSense trigger effects are not used. Rumble only plays for moves made with the controller, and it stops when the window loses the focus (`StopRumble()`).

## Look

- An ordinary R5 window (yellow tab). `set_window_glass()` puts frosted glass behind the whole window, so the desktop shows through softly around the board.
- **As little text as possible** (owner, 15 Dec 2026). The window tab already says Doubles, so there is no title. At the top right is the score in large numbers (Manrope ExtraBold), with the best score small under it behind a gold crown. (Score boxes in the pixel font were tried and dropped by the owner, 15 Dec 2026.) Under the board, centred, is a row of glyph buttons without words (owner's OK, 15 Dec 2026): undo (a bent arrow back), new game (a round arrow), board size (a grid; it switches between 4 x 4 and 5 x 5), high scores (a cup), and more (three dots: About Doubles). Every glyph has a tooltip with its name and key (`BToolTip`) and a label for the screen reader. The glyphs are thin lines in the text colour, drawn as vector shapes at the size they are shown. They are new: Haiku has no undo, restart or cup icon.
- Text uses the R5 system font, Manrope (`be_plain_font`, `be_bold_font`); the tile numbers are Manrope ExtraBold.
- The board is one Vulkan surface. Each tile is a rounded square of tinted glass. A highlight over its upper half gives the glass light, and a soft shadow sits under it. The number is white.
- **Movement** (all on the GPU; the owner's choice of effects, 15 Dec 2026):
  - Tiles slide in about 100 ms, with ease-out. While they slide they stretch slightly in that direction (at most 6 %) and spring back when they stop.
  - A soft streak of light runs over the glass of each row or column that moves, in the direction of the move.
  - A merge swells the tile to 106 % and back, with a short yellow ring of light in the window tab's yellow. The points float up from the tile in the pixel font ("+128") and fade.
  - A new tile fades and grows in.
  - A move that is not possible nudges the whole board 4 px in that direction, and it springs back.
  - Tiles of 2048 and above pulse slowly with light.
  - Reaching 2048 is a party (owner: "more exuberant", 15 Dec 2026), about 2.5 s:
    - the 2048 tile jumps out to 145 % with a gold glow, and the board gives a short shake;
    - gold light flashes out from that tile;
    - two ripples run out from it over the whole board, like the R5 wave;
    - three bursts of pixel fireworks in the R5 wave colours (blue, sky, seafoam, gold), one from the tile and two beside it, with gravity, flying over the edge of the board;
    - pixel confetti falls over the window;
    - "2048!" grows in, in large gold pixels, in the middle of the board and fades.
    Then the "You won" card appears. The rumble follows it: a hit at the jump, then the wave on both motors.
  - Not chosen: light refraction through the glass, light that follows the pointer, and frosting at game over.
- "You won" and "No moves left" are a glass card over the board, with "Keep going" or "New game".
- Light and dark follow the R5 theme (`B_COLORS_UPDATED`). The tile colours are the same in both; only the board and the window change.

## High scores (owner, 15 Dec 2026)

Like an arcade machine of the past, drawn in pixels. Mockup: `doubles-mockup/doubles-highscores.png` (from `highscores.html`).

- **Top 10 per board:** one list for 4 x 4 and one for 5 x 5. Each row has the place, the name, the score and the highest tile.
- **Name entry:** when a game ends with a score that makes the list, the card "HIGH SCORES 4x4" opens with a new row at its place. That row is gold and blinks. You type a name of up to 10 characters; it starts filled in with your account's full name (`getpwuid()`), cut to 10. Backspace erases, Enter saves, and Escape keeps the name that was filled in. Letters, digits, the space and `. - _` are allowed. The pixel font has capitals only, so the name is shown in capitals and saved as typed.
- **Pixels straight on the window glass** (owner, 15 Dec 2026): the list has no card or box. When it opens, the tiles, the empty squares and the board background fade out, and the pixels stand on the window's own glass in the place of the board. In the light theme the title and the names are slate (`#0F172A`, `#1E293B`); in the dark theme the title is the tab gold and the names are light slate. The highest tile and the column heads are R5 blue, and the new row is gold on a soft gold band. All text uses Doubles' own 5 x 7 pixel font, drawn as sharp squares in Vulkan, with a one-pixel shadow, as WavePebble 3D draws its frame counter. The font is new and MIT, and lives in the Game Kit (see "What is reused"). It differs from WavePebble 3D's 3 x 5 font.
- **The list button:** "High scores" in the top row (Alt+H) opens the card at any time; Escape closes it. On the card, Enter starts a new game.
- **Where it is kept:** in each account's own settings, `~/config/settings/Doubles`, next to the game in progress. Every person on the computer has their own list. A list shared by everyone on one computer would need a service that writes outside the homes. That is not in the first version.

## From R5 (owner, 15 Dec 2026)

It must be clear that Doubles comes from R5.

- **About Doubles**, in the app menu (Alt+?, and the usual About item), is Haiku's standard `BAboutWindow` for a program: the Doubles icon, the version (R5's version and build from `r5_os_version.h`), "Part of R5 Operating System", the copyright "R5 Operating System Contributors", and the MIT licence. It has an "About R5" button that opens the Settings page with `r5_settings_open_page("about")`. The owner confirmed (15 Dec 2026) that this is the game's own About, with credits to R5; AGENTS.md's rule is about About R5, which stays the Settings page.
- **The R5 pebble on the "You won" card** and in About Doubles, drawn with `r5_pebble_bitmap()` at the size it is shown, under the words "Doubles, from R5". It only fades in.

## Without a GPU

Vulkan runs on Lavapipe, so the board looks the same, only slower. A move must still finish within 100 ms at 4 x 4 in QEMU. When app_server composes on the CPU there is no window glass, as everywhere in R5 (`appearance-effects.html`): the window then has the panel colour, and the board itself is unchanged. If Vulkan cannot start at all, the board is drawn with a `BView` in the same colours, without light or glass, so the game always works.

## What is reused (inventory)

| Piece | Existing implementation | Where |
|---|---|---|
| Window glass | `BAppearanceKit::set_window_glass()` | libr5ui, R5Book `appearance-effects.html` |
| Vulkan in a window | `vkCreateViewSurfaceRFIVE`, as in WavePebble 3D and VulkanTeapot | R5Book `vulkan.html`, `distro/apps/pebble3d` |
| CPU device check (Lavapipe) | WavePebble 3D's `Renderer` device check | `distro/apps/pebble3d/Renderer.cpp` |
| Shaders built at build time | `make-shaders.sh` to a `_spv.h` header | `distro/apps/pebble3d` |
| Numbers on tiles | Drawn with `BFont` into an offscreen `BBitmap` (app_server), uploaded once per value as a texture | Interface Kit |
| Score and Best cards | `BAppearanceKit::BCard` | libr5ui |
| New game button | the accent button | libr5ui (`LIBR5.md`, "Accent button") |
| 4 x 4 / 5 x 5 | the segmented control | libr5ui (`LIBR5.md`, "Segmented control") |
| Theme colours | `ui_color()`, `B_COLORS_UPDATED` | Interface Kit |
| Game controller | `BGameController` | libr5game, R5Book `game-kit.html` |
| Touchpad swipe | wheel messages with `input_wheel_phase` | R5Book `haiku-additions.html` |
| Touchscreen swipe | `MouseDown`/`MouseUp` with the direction of the drag (the touchscreen is an absolute pointer) | Interface Kit; the only new input code |
| Best score and the game in progress | a `BMessage` in `~/config/settings/Doubles` (`find_directory(B_USER_SETTINGS_DIRECTORY)`) | Storage Kit |
| Translations | `B_TRANSLATE`, catalogs in `distro/catalogs` | R5 translation rule |
| Icon | the cube of Haiku's Sudoku icon (`haiku/src/apps/sudoku/Sudoku.rdef`, MIT), four times in a square, recoloured sky, R5 blue, seafoam and gold, without the grid and without a shadow, filling the icon like a normal Haiku icon (owner, 15 Dec 2026). Preview: `doubles-mockup/doubles-icon.png`. Made as HVIF by a generator script, as Writan's and Sendan's icons are | Haiku's Sudoku icon |

New code in Doubles itself: the game rules (`Board`), the tile renderer (one pipeline, instanced quads), and the swipe detection.

**Shared, for other games too** (owner, 15 Dec 2026; Haiku's Sudoku is the next user):

- **libr5icons:** the glyphs undo, new game, board size, high scores (the cup) and more (three dots), as new predefined icons at the end of the enum, each with a line in `docs/ICONS.md`.
- **Game Kit (libr5game):** the pieces a game needs: the high score list (kept per person, top 10 per variant, with name entry), the 5 x 7 pixel font, the party effects and the rumble patterns. Their class names and calls are worked out in the build brief, in the BeOS style of `docs/LIBR5.md` (a class in an R5 kit namespace, `status_t` results), and described in `docs/LIBR5.md` and R5Book `game-kit.html` in the same change.
- **libr5ui** stays as it is: the glass and the colours already come from it.

## Where it goes

`distro/apps/doubles`, built with the `Application` jam rule, in the regular image. It ships in the image, not as a store package, because it is small.

**A new Games menu in the Deskbar** (owner, 15 Dec 2026): next to Applications, the Deskbar menu gets **Games**, with Doubles in it. The Deskbar menu is built from the folders in `data/deskbar/menu`, so Games is a folder `data/deskbar/menu/Games` holding a link `Doubles` to the program, the same way WavePebble 3D sits under Demos. Deskbar needs no code change for that. vkQuake2 moves from Applications to Games, and Haiku's Sudoku moves from Demos to Games, in the same change. Applications then only holds programs, and Demos only demos. Where the image puts Sudoku's Demos link is looked up when this is built. How Applications and Demos get their menu icon is checked when this is built, and Games gets its icon the same way.

## Tests

- Rules as a unit test on the host: slide and merge in all four directions, no double merge in one move, score, game over, undo, and 5 x 5.
- QEMU (lead): screenshots of light and dark, 4 x 4 and 5 x 5, a merge, the win card, and the CPU fallback (`gpu false`).
- Touch, touchpad and the controller only on hardware (On Selected Hardware); QEMU sends none of them.
