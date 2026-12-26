<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->

# TakeNotes mockup (25 Dec 2026)

`takenotes.html` shows TakeNotes for R5 in three layouts. The bar at the top picks the theme, light or dark, and glass or no GPU.

## Which class draws what

| Part of TakeNotes | Now | For R5 |
|---|---|---|
| Window | `BWindow` with a menu bar and a toolbar | `BWindow`, plain paper, no menu bar |
| Text | `BTextView` with own style code | `BRichTextView` (libr5ui) in a `BOverlayScrollView` |
| Bar at the bottom | none | `PaperButton`, a `BControl`; see below |
| Labels for the alarm and tags | none | `LabelsView` |
| Everything else | menus | `BPopUpMenu` behind the three dots |
| Alarm | five number fields | `DateTimeView`, the calendar of Sendan's "Send later" |
| Tags, link | own windows | `SideWindow` with `BTextControl` and `BAccentButton`, on glass |
| Note color | `BColorControl` | `BColorPicker` |
| Alarm that rings | `BAlert` | `BNotification`, and the note opens |
| On the desktop | `NoteView` | `NoteView`, written again, with `BDragger` |
| Deskbar | own replicant | `DeskbarItem` with `r5_deskbar_tray_look()` |
| Open, save | `BFilePanel` | `BFilePanel` |
| About | `BAlert` | `BAboutPanel` with `SetVersionNote()` |

Why not `BToolButton` and `BColorDots`: they take the colors of the theme. On yellow paper in dark mode that is white on yellow. `PaperButton` takes its color from the paper.

## What the owner chose (25 Dec 2026)

1. Layout B: a sticky note. Every note is a window in its own color, without a menu bar. The bar at the bottom has a new note, six colors, bold, the alarm and more. The alarm and the tags are round labels on the note.
2. A note is saved while you type, in a folder Notes in your own Documents. Saving it somewhere else stays possible.
