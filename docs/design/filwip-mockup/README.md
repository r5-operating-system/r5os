<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# FilWip mockup (25 Dec 2026)

`filwip.html` shows FilWip's window for R5 in two layouts. The bar at the top picks the theme, light or dark, and glass or no GPU.

## Which class draws what

| Part of FilWip | Now | For R5 |
|---|---|---|
| Window | `BWindow` | `BWindow` with `set_window_glass()` |
| Menu bar | `BMenuBar`, `BToolBar` | `BChromeMenuBar` with FilWip and Selection; no toolbar |
| List | `BColumnListView` with folders, files and size | `CleanList`, a `BListView` in a `BOverlayScrollView` |
| A row | own column with a box | `CleanRow`, a `BListItem` that draws its box with `be_control_look->DrawCheckBox()`, as Settings' Repositories does |
| Presets | `BMenuField` | `BMenuField` |
| Clean up | `BButton` | `BAccentButton` |
| Progress | own window with a `BStatusBar` | `BStatusBar` at the bottom of the same window |
| Before erasing | optional `BAlert` | always a `BAlert` |
| Preferences | two windows | none; nothing is left to set |
| About | `BAboutWindow` | `BAboutPanel` with `SetVersionNote()` |

Why not `BSummaryListView`: a row there is bold in both lines or in none, and it has no place for a box. The names here are bold and the sentences are not.

## What the owner chose (25 Dec 2026)

1. Layout B: a list in plain words. Each item says what it is, or what happens when you erase it. The size you selected is at the bottom.
2. Only files that belong to the person. The system logs, older system versions and the system's temporary files are gone from the list.
