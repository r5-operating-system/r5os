# Red Rocks

Red Rocks plays the first Commander Keen episode for a person who has the game. The program is R5's own code (MIT). It has no pictures, levels, sounds or texts of the game, and About says so. They come from the person's own files each time it starts.

Version 1.1.0 is a new program. The first version (1.0) was removed without being read by the author of this one, and nothing of it was used.

## Owner's choices (25 Dec 2026)

1. **New code, clean room.** See below.
2. **Name and icon.** The name is Red Rocks and the icon is R5's own drawing of a small rocket between red rocks (`scripts/generate-redrocks-icon.py`, `docs/ICONS.md`). No name, logo or character of the game is in the name or the icon. The description may say which game it plays.
3. **The files stay where they are.** Nothing is copied, and nothing of them is written to disk. The settings keep the path of the folder, for each account.
4. **The first episode only.**
5. **The first window** is `BFirstStartWindow` of libr5ui, as for vkQuake2.
6. **Only in the store.** Red Rocks is a package that a person installs from Appsolutely. It is not on the image. Its link is in Games in the Deskbar menu.

No file of the game, and nothing made from one, goes into git, an issue, a pull request, a package or a public screenshot. Red Rocks does not say where the files can be downloaded.

## Clean room

Two sessions did the work, and they did not share code.

- **The reader** wrote a document with facts: how the files are laid out, and what the game does. That document stays out of the repository.
- **The author** (Claude, 25 and 26 Dec 2026) wrote this program from that document, this list of the owner's choices, the sketch in `platform-game-mockup/`, and R5's own MIT code. The author did not open the first version, any disassembled or decompiled program, the source of any Commander Keen game or of a remake, or the game's files.

Where the document did not have a fact, the author did not look for it elsewhere. The choice is in "Own choices" below.

## The parts

| Folder | What | Depends on |
| --- | --- | --- |
| `engine/` | The files, the picture, the sound, a level, the map, the ending, the buttons for fingers | only the C++ library |
| `src/` | The window, the cards, the keys, the controller, the sound output, the settings | R5 |
| `tests/` | Host tests, with files that they make themselves | `engine/` |
| `locales/` | Dutch, German and French | |

`Session` is the engine's front: the window gives it what is held (`Input`), calls `Update()` 24 times a second, and shows its picture, its sounds and its cards.

The game files are untrusted. The program file is unpacked by reading its compressed data directly. Nothing of it is run, and there is no model of a processor. Every length, offset and index is checked, and a file that is wrong gives a message, not a crash.

## The windows

- **First start.** One card opens the file panel for folders. The folder, or one of the files in it, can also be dropped on the window. A note names the files that are missing or damaged, or says that this is another version. The same window comes when the folder is gone, and from "Choose other game files…". The game in progress is saved first, and Cancel then goes back to it.
- **The game.** The score, lives, shots, pogo stick, ship parts and keys are in a row over the picture, with the pictures of the person's own files. Under it are New game, High scores and More. More has Pause, Full screen, Save game and Open game (five places), Sound, Story, Help, Choose other game files… and About.
- **The picture** is 320 x 200 and is drawn a whole number of times as large in the pixels of the screen, so it is sharp at every Scale (`SCALING.md`). The room round it is black, or the border colour of the game.
- **The size.** The first time the window fits the picture at twice its size, or the nearest whole number below that in pixels of the screen, and smaller when the screen has no room. After that it keeps the size the person gave it.
- **The cards.** At the start, in a pause, when a statue speaks, at the ship and at the end of a game, the game stands still and a card lies over the picture. When a card does not fit, its letters become smaller.
- **Pause** also comes by itself when another window is used or the menu is opened.
- **High scores** are the list of the Game Kit, with the number of levels done as the second column. A score is in the list as soon as the game is over; the name can be typed after the card.
- **Saved games.** The game that goes on is saved after each level and when Red Rocks closes. Inside a level, the state from before that level is saved.

| | Keyboard | Controller | Finger |
| --- | --- | --- | --- |
| Walk, climb the map, scroll a text | arrows, keypad | d-pad, left stick | circle at the left |
| Jump | Z or Ctrl | A | arrow up |
| Pogo stick | X | B | stick |
| Shoot | Space | X | dot |
| Pause | P or Escape | Start | the More button |
| Card | Enter, Escape | A for the main button, B for the other | tap |

Alt+Enter is the full screen, Alt+N a new game, Alt+H the high scores and Alt+S the sound. The buttons for fingers come at the first touch and go when a key or a controller is used. The mouse never shows them.

## Own choices

Eight facts were missing in the document. What the author chose instead is in one file, `engine/Choices.h`, with the same numbers, so that it is easy to change when a fact becomes known.

1. A teleporter's place that is smaller than the map is read as tiles, else as parts of a pixel.
2. The texts of the ending are read as separate strings: the first at the ship, the last at the last flight, the others in between. They are typed at the bottom of the picture. A key shows the whole text at once, a second key goes on. Without a key each text stays for a fixed time. A key also skips the flight.
3. After a shot from the pogo stick he is in the air without it.
4. A shot starts one tile to the right of him, or at his left side.
5. The edge that he goes behind at the exit is two tiles high and stands two columns after the exit tile.
6. He stands on the map without the half tile that he is lower in a level.
7. Without its key, a door always stops him. Creatures and shots go by the sides of its tiles.
8. Looks: the flash of the border is bright red and yellow, the time of the pictures of a robot that turns and of a stunned creature, he is not seen while a teleporter works, and the map has the sound of a wall only when he stands still.

Chosen differently from the game on purpose:

- A saved game that has all four parts goes on at the ending.
- Shooting has a key of its own, Space.
- Left out: the cheats, the fades, the demo, the previews of the other episodes, and the game's own files for scores and saved games. The status window of the game is the row over the picture.

## Buttons for fingers

To be shown to the owner. A finger that touches the picture brings four round, see-through buttons: a large circle with the four directions at the lower left, and shoot, pogo and jump at the lower right. A key or a controller takes them away, and the mouse never shows them.

A button is at least 44 units wide at 100 % (`TOUCH.md`, part 6) and grows with the picture. The buttons stay inside the picture's view, so they never cover the row with the score or the buttons under the picture. The fill is the panel colour, the lines are the text colour and a pressed button has the highlight colour of the system. The arrows are R5's own glyph (`r5_glyph_bitmap()`), turned. R5 has no glyph for a pogo stick or a shot, so those two are lines on the same grid.

## Tests

`scripts/test-redrocks.sh` runs `files_test` and `play_test` in WSL with AddressSanitizer and UBSan; `scripts/quality/host-tests.py` runs them too. They pack and unpack their own files, damage them in 150 rounds, and play made-up levels: walking, jumping, the pogo stick, ice, doors, exits, each creature, the map, five lives, the ending and saved games. `LONG_TEST=1` plays 600 rounds of random keys instead of 40.

Whether the game plays like the original can only be seen with the person's own files.

## The package

`distro/apps/redrocks/build-redrocks.sh` makes `redrocks-1.1.0-1-x86_64.hpkg`. It stops when a translation is missing, or when a file is in the package that it did not make.
