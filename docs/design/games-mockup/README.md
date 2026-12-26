<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Mockup of seven small games (26 Dec 2026)

`games.html` shows the windows of seven games for R5's store. The bar at the top picks the page (action or puzzles), the theme, light or dark, and glass or no GPU. Nothing is built yet.

| Game | Comes from | Licence |
|---|---|---|
| Snake | `tsoding/smooth-snake`, Alexey Kutepov, 2022 | MIT |
| Space game with rocks | `tsotchke/asteroids`, Tsotchke, 2024 | MIT |
| Peggy | `andimachovec/Peggy` on Codeberg, Andi Machovec, 2021 | MIT, in the source files |
| HexVexed | `HaikuArchives/HexVexed`, Scott McCreary and others, 2007 to 2026 | MIT |
| Nonogram, Flood, Untangle | Simon Tatham's Portable Puzzle Collection (`pattern.c`, `flood.c`, `untangle.c`) | MIT |

All seven use the frame of R5's own games: `GlassBoardView` and `GlassTiles` for the board, the numbers at the top, `BToolButton` under the board, `ControllerInput`, `GameSounds`, `GameSettings` and `BAboutPanel`.
