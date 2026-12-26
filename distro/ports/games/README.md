<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Seven small games for R5's store

Each game is a package of its own. The programs are written for R5 (MIT) and share one window.

| Game | Package | What comes from elsewhere |
|---|---|---|
| Snake | `snake-1.0-1` | the idea, the open edges and the speed: [smooth-snake](https://github.com/tsoding/smooth-snake) by Alexey Kutepov, MIT |
| Rockfall | `rockfall-1.0-1` | the idea and how the ship moves: [asteroids](https://github.com/tsotchke/asteroids) by Tsotchke, MIT |
| Peggy | `peggy-0.7.5.r5.1-1` | name, signature, rules and icon: [Peggy](https://codeberg.org/andimachovec/Peggy) by Andi Machovec, MIT |
| HexVexed | `hexvexed-1.8.r5.1-1` | name, signature, rules and icon: [HexVexed](https://github.com/HaikuArchives/HexVexed) by Scott McCreary and others, MIT |
| Nonogram, Flood, Untangle | `nonogram-1.0-1`, `flood-1.0-1`, `untangle-1.0-1` | the code that makes the puzzles, compiled in unchanged: [Simon Tatham's Portable Puzzle Collection](https://www.chiark.greenend.org.uk/~sgtatham/puzzles/), MIT |

`games.ref` has the exact commits.

| Folder or file | What it is |
|---|---|
| `common/` | the window, the field, the card at the end, About, Help and drawing. Lights Off uses the card, the numbers at the top and the Help window too |
| `<game>/` | the rules (`*Game`, `RockWorld`), the field that draws them (`*Field`), the window, the icon and the translations |
| `<game>/LICENSE` | the licence text of the game it comes from; it goes into the package |
| `tests/run.sh` | tests the rules of all seven on the build computer |
| `build-game.sh <game>` or `all` | builds the packages, in WSL, after a Haiku build and a Mesa build (for the Vulkan headers) |

The renderer, the clock, the controller, the best results and the settings file are the code that R5's own games share (`distro/apps/doubles`). `make-catalogs.py` is the one of BeMines. `scripts/generate-store-game-icons.py` writes the icons of the five games that had none of their own for Haiku.

## A new game

1. Derive the field from `GameField`, or from `ActionField` when it plays by itself, and the window from `GameWindow`. Keep the rules in a class without Haiku headers, so that `tests/` can check them.
2. Add the game to the list in `build-game.sh` and to the tests.
3. A new text needs a line in `nl.tsv`, `de.tsv` and `fr.tsv`. The build prints how many texts stay English. A line for a text that is no longer there stops the build.
