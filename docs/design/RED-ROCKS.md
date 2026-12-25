<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Red Rocks: the first Commander Keen episode with your own files

Status: built on 25 Dec 2026 as a package for Appsolutely. Sketch: `platform-game-mockup/index.html`.

## What it is

Red Rocks plays the first Commander Keen episode for a person who has the game. The program is new R5 code (MIT). It has no pictures, levels, sounds or texts of the game, and says so in About. They come from the person's own files every time it starts.

## Owner's choices (25 Dec 2026)

1. **New code.** Only facts about the files and the rules are used: the layout of a file, a number, a speed. No code or text was taken over. It is not clean room work: what was read before is in `docs/LICENSING.md`, "Not clean room: Red Rocks".
2. **Name and icon.** The name is Red Rocks and the icon is our own drawing of a small rocket between red rocks. The first name was Tin Rocket; a company that makes apps has Tinrocket as a registered trademark. One web search found no game or trademark called Red Rocks, which is not a full trademark search. No name, logo or character of the game is in the name or the icon. The description may say which game it plays.
3. **The files stay where they are.** Nothing is copied and nothing of them is written to disk. Settings keep the path of the folder, for each account.
4. **The first episode only.**
5. **The first window looks like that of vkQuake2**: glass, the header, one card to choose the folder, a note when something is wrong, and Cancel. Both programs use `BFirstStartWindow` of libr5ui (`docs/LIBR5.md`).
6. **Only in the store.** Red Rocks is a package that a person installs from Appsolutely. It is not on the image. Its link is in Games in the Deskbar menu.

## The rule for this repository

No file of the game, and nothing made from one, goes into git, an issue, a pull request, a package or a public screenshot. The tests make their own files (`distro/apps/redrocks/tests/MadeUpFiles.cpp`). Red Rocks does not say where the files can be downloaded.

## The windows

- **First start.** The card says that the folder has KEEN1.EXE and the .CK1 files, and opens the file panel for folders. The folder, or one of its files, can also be dropped on the window. Red Rocks then names the files that are missing or damaged, or says that this is another version. The same window comes when the folder is gone, and from "Choose other game files…" in the menu. A game in progress is saved first.
- **The game.** The score, lives, shots, ship parts and keys are in a row over the picture. Under it are the glyph buttons of Doubles: New game, High scores and More. More has Pause, Full screen, Save game and Open game (five places), Sound, Choose other game files… and About.
- **The picture** is 320 x 200 and is drawn a whole number of times as large, in the pixels of the screen, so it is sharp at every Scale (`SCALING.md`). The rest of the room is black.
- **The size.** The first time the window fits the picture without a border: a whole number of times its size in the pixels of the screen, twice its size or the nearest below that, and smaller when the screen has no room. At 125 % that is 2 times in pixels, at 150 % 3 and at 200 % 4. After that it keeps the size the person gave it.
- **The cards.** At the start, in a pause, when a statue speaks, at the ship and at the end of a game, the game stands still and a card (`BCard`) lies over the picture.
- **Pause** also comes by itself when another window is used or the menu is opened.
- **High scores** are the list of the Game Kit (`BHighScoreList`, `BHighScoreView`), with the number of levels done as the second column.
- **Saved games.** The game that goes on is saved on the map after each level and when Red Rocks closes. Inside a level, the state from before that level is saved.

Keys: the arrows walk, Z or Ctrl jumps, X is the pogo stick, Space shoots, P or Escape pauses, Alt+Enter is full screen, Alt+N a new game, Alt+H the high scores. Controller: the d-pad or left stick walks, A jumps, B is the pogo stick, X shoots, Start pauses.

## The parts

| Files | Task |
| --- | --- |
| `ByteReader`, `Unpack`, `LevelMap`, `PictureSet`, `ToneSet` | Read the files. Every length and index is checked. |
| `StubMachine`, `StubInstructions`, `ProgramFile` | Unpack the program file in memory by running its own small unpacker on a tiny 8086, and read the tile table, points and statue texts from it. The machine has its own 1 MB, no system calls and a limit on its steps. |
| `Field`, `HeroMoves`, `Creatures`, `Shots`, `LevelPlay` | A level |
| `MapPlay`, `Game` | The map, and the game from the title to its end |
| `Canvas`, `ToneMixer` | Picture and sound, without the system |
| `GameView`, `StatusView`, `MessageCard`, `SoundOutput`, `SavedGames`, `FolderWindow`, `RedRocksWindow`, `RedRocksApp` | The R5 side |

Everything but the last row builds without R5, for the host tests. The settings file, the controller and the high scores after a fade are the shared pieces of Doubles. About is `BAboutPanel` of libr5ui, because the About window of Doubles shows the build of R5 it was made with, and a package has a version of its own.

## The package

`distro/apps/redrocks/build-redrocks.sh` builds `redrocks-<version>` in WSL, after an image build that has this repository's libr5ui. The version is in the script and in `RedRocks.rdef`. The translations are in `locales/`; `make-catalogs.py` puts them in the package. The script stops when anything but the program is in the package's `apps` folder. The package gets the role `app` in `distro/packages/packages.sha256`, and the store's server takes it from there.

## How close it is

Known, because it is in the files: the pictures, the levels, the title, what each tile does, the points, the sounds and the statue texts.

Numbers taken over from the notes of the rebuild (`docs/LICENSING.md`): 140 ticks in a second, how fast things fall, the speed and the wait of a jump, 5 shots in a raygun, and 10000 points for a ship part.

**Guessed** from how the game looks when it is played: how fast he walks and slows down, sliding on ice, the height of the pogo stick, the speed of a shot, the speeds and habits of all creatures, how much the last guard can take, how the stone over it falls, how long he is frozen, and the speed on the map. It will feel close, and not the same.

Known to be different or missing:

- A short press of the jump key does not make a lower jump.
- The story, the help pages and the pictures of the ending are not shown. The end of a game is a card.
- The original's saved games and high scores are not read.
- The row with the score replaces the original's score window.
- There is no recorded demo on the title.
- One version of the game is known. Another one is refused with a message.

## Icon

`scripts/generate-redrocks-icon.py` draws it with `scripts/floor_icon.py` (`docs/ICONS.md`).

## Tests

- `scripts/test-redrocks.sh` builds two host tests with the address and undefined-behaviour sanitizers and runs them on made-up files. The first reads whole, cut off and randomly damaged files. The second plays the rules: walking, jumping, doors, points, dying, the exit, the ship and the end of a game.
- By hand on R5: the first window with a wrong, an incomplete and a right folder; a level; pause; full screen; Scale 100, 125 and 200 %; sound; a saved game; the high scores; a controller; R5 and R5 Modern, light and dark.
