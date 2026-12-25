<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->

# PhotoGrabber mockup (25 Dec 2026)

`photograbber.html` shows PhotoGrabber for R5 in two layouts. The bar at the top picks the theme, light or dark, and glass or no GPU.

## Which class draws what

| Part of PhotoGrabber | Now | For R5 |
|---|---|---|
| Photos | own icon view on dark gray | `PhotoGrid`, a heading for each day |
| Buttons | menu bar and own dock | `BChromeView` with `BToolButton`, on glass |
| Choice of camera | settings window | `BMenuField` in the toolbar |
| Copy, delete | menu items | `BAccentButton` and `BButton` at the bottom |
| Progress | own dock | `BStatusBar` |
| About | own window | `BAboutPanel` with `SetVersionNote()` |

No class of R5 or Haiku shows pictures in groups, so `PhotoGrid` is new.

## What the owner chose (25 Dec 2026)

Layout B: the photos of each day, the new ones selected, and the ones that were copied before lighter.

A film shows its kind ("MOV") and not its length: the camera does not tell that without sending the whole film.
