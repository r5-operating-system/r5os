<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->

# Pogger mockup (25 Dec 2026)

`pogger.html` shows Pogger for R5 in two layouts. The bar at the top picks the theme, light or dark, and glass or no GPU.

## Which class draws what

| Part of Pogger | Now | For R5 |
|---|---|---|
| Window | tabs Feeds, Entries, Updates | one `BWindow` with three columns in a `BSplitView` |
| Buttons | menu bar | `BChromeView` with `BToolButton`, on glass |
| Feeds | `BListView` | `BSourceListView` with counts |
| Articles | not there; Tracker shows them | `BSummaryListView` |
| Text | the web browser | `BTextView`, with the HTML reader of Sendan |
| Search | none | `BTextField` |
| Add, change, settings | windows and a tab | `SideWindow` with `BTextField`, `BAccentButton` and `BMenuField`, on glass |
| Deskbar | own replicant | `PoggerDeskbarItem` with `r5_deskbar_tray_look()` |
| News | `BNotification` | `BNotification` |
| About | `BAlert` | `BAboutPanel` with `SetVersionNote()` |

libr5icons has no symbol for a feed, so the Deskbar item draws the dot and the two waves itself, in the pen of the other line symbols.

## What the owner chose (25 Dec 2026)

Layout B: read in the window. The feeds are at the left with All and Unread, the articles in the middle, and the text at the right. Every article stays a file that Tracker shows too.
