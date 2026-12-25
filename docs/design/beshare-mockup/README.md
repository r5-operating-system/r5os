<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# BeShare mockup (25 Dec 2026)

`beshare.html` shows BeShare's window for R5. The bar at the top picks the layout, the theme, light or dark, glass or no GPU, and the About window. A hash opens a state directly, for example `beshare.html#tabs-r5-dark-flat`.

With a GPU, the menu bar, the toolbars and the status line are glass. The lists and the chat are opaque in every mode. Without a GPU everything is opaque, with the same layout.

## Which class draws what

| Part of BeShare | Now | For R5 |
|---|---|---|
| Window | `BWindow`, fixed frames | `BWindow` with `set_chrome_glass()` |
| Menu bar | `BMenuBar` | `BChromeMenuBar` |
| Server, name, status | `BMenuField` and `BTextControl` | `BChromeView` with `BTextField` and `BMenuField` |
| Search | `BTextControl`, two `BButton`s | `BTextField`, `BAccentButton`, `BToolButton` |
| Buttons under a list | `BButton` | `BToolButton` |
| Files found | `ColumnListView` (Santa's Gift Bag) | Haiku's `BColumnListView` |
| People | `ColumnListView` (Santa's Gift Bag) | `BSummaryListView`, two lines each |
| Transfers | `BListView`, own drawing in fixed black and white | the same list, drawn with `ui_color()` |
| Chat | `BTextView` | the same view, colours from the theme |
| Dividers | own `SplitPane` | Haiku's `BSplitView` |
| Settings | menus with check marks | `BSettingsWindow`, three pages |
| Colours | own colour window | gone; the theme |
| About | `BAlert` | `BAboutPanel` with `SetVersionNote()` |

The file icons are placeholders. BeShare shows the icon of each file type.

## What the owner chose (25 Dec 2026)

1. Layout A: files, transfers, chat and people are all in view.
2. People have two lines: the name with the status under it, and the number of files at the right.
3. Colours come from the theme only.
4. All settings are in one R5 settings window.
5. About says "Enhanced for R5 Operating System", not "Part of".
