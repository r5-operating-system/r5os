<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5 Operating System Contributors -->

# A tidier Tracker window (29 Dec 2026)

A design with pictures. **Built** the same day (`CHANGELOG.md`, 29 Dec 2026; `docs/LOOK.md`, "Tracker").

Open `tracker-window.html` from the repository; it needs no server. The buttons choose the picture, the theme, light or dark, and glass or no GPU. The address keeps that choice: `#few-mo-l-glass`. With `,shot` after it the buttons are gone, and the PNG files are drawn that way with a headless browser. Classic is always light and without glass.

## The owner's choices

1. Four things change: quiet headings, the selection as a band, a status line with scroll bars that come only when needed, and a Kind column with lighter text beside the name.
2. Three row heights in Settings › Tracker: Compact 18, Normal 24, Spacious 30. Spacious is the default.
3. Short dates: "Today, 9:12 AM", "Yesterday, 6:05 PM", "Dec 4", and "Aug 16, 2025" for another year. Get Info keeps the full date. The clock follows the person's 12 or 24 hour format.
4. It applies to the list, the icon view, and Open and Save.
5. A click still counts on the icon and the text only. The band is for the eye, so a drag from the empty part of a row still draws the selection rectangle.
6. The band is a light tint of the accent colour. The chosen name in the icon view gets the same tint.
7. The scroll bars are the theme's own, in their own place, and gone when everything fits.
8. The Name column grows with the window. A width the person sets stays.
9. No line between the menu and the path bar. The line above the column names stays, and so do the others. Classic keeps Haiku's lines.
10. A long name is cut at the end. Tracker cuts it in the middle today. The extension is hidden by default, so the middle has little left to save. Two names that differ only at their end look the same until the column is wider.

The yellow tab, the window frame, the theme and accent colours, Haiku's icons, attributes as columns, queries and every function Tracker has today stay.

## The pictures

| File | What it shows |
| --- | --- |
| `few-*`, `many-*` | today beside new, the same window and files |
| `empty-*`, `icons-*`, `panel-*` | an empty folder, the icon view, Open |
| `rows-*` | the three row heights |
| `states-*` | pointer on the headings, columns that do not fit, a window behind another, typing a name |
| `long-names-*` | names cut in the middle and at the end |
| `lines-*` | five ways to use lines; E is chosen |
| `size-*` | 100 % and 150 % |
| `themes-glass`, `themes-no-gpu` | R5 Modern and R5, light and dark |
| `mixed-*` | R5 Modern windows with R5 controls, and the reverse |

## Sizes at font 12

All of these follow the font and Scale; none is a fixed number of pixels in code.

- One left line for the menu titles, the headings, the icons and the status text: 16 with R5 Modern controls, 10 with R5 and Classic. It comes from the inset of the menu bar.
- Headings 24 high, text 11. Status line 24 high, text 11.
- Columns: Name (the rest, at least 145), Size 72 aligned right, Kind 128, Modified 140, with 20 between them.
- Band: 18 % accent mixed into the list background in light, 36 % in dark, 32 % in Classic. In a window behind another it is gray, 12 % of the text colour. It runs from edge to edge and is straight in every theme.
- Text beside the name: 66 % of the text colour in light, 70 % in dark.

## What changes in which class

Paths are in `distro/desktop/src/kits/tracker/` unless another one is given.

| Part | Where | Change |
| --- | --- | --- |
| Headings | `TitleView.cpp`: `BTitleView::Draw()`, `BColumnTitle::Draw()`, `_FollowPlainFont()` | Flat, no boxes. The divider lines and a light plate show only while the pointer is on the headings. The sort triangle comes after the name and takes the text colour; today it is almost black in dark mode. Dragging, resizing, sorting and the right-click menu stay. |
| Row height | `PoseView.cpp`: `fListElemHeight` (twice), `fListOffset`; `Pose.cpp`: `BPose::_ListIconRect()`; `TrackerSettings`; `distro/settings/TrackerModule.cpp`, tab Windows | The height comes from the font and the chosen step. Today it is the font's own height, 17. |
| Band | `Pose.cpp`: `BPose::Draw()`, `BPose::DrawTextWidget()`; `PoseView.cpp`: `_DrawLabelOverlays()` | Fill the row before the text, in place of `InvertRect()` on the name. `BPose::PointInPose()` does not change. |
| Columns | `PoseView.cpp`: `SetupDefaultColumnsIfNeeded()` | Adds Kind (`kAttrMIMEType`, already in `ContainerWindow.cpp`) and the new widths. Name takes the room that is left. A folder with saved columns keeps them. |
| Names | `WidgetAttributeText.cpp`: `NameAttributeText::FitValue()` | `B_TRUNCATE_END` in place of `B_TRUNCATE_MIDDLE`, in the list and the icon view. A chosen icon still shows up to five lines. |
| Dates | `WidgetAttributeText.cpp`: `TruncTimeBase()` | Short dates. Sendan has nearly the same in `MainWindow::_WhenText()`, and Recovery writes "Today" too, so this should be one shared call. |
| Status line | `CountView.cpp`; `ContainerWindow.cpp`: `_SizeCountView()` and the layout grid | A row of its own under the list. Left the count and the directory menu, right the selection. Typed text, the filter, the archive mark and the busy sign stay. Open and Save have no directory menu there, as today. |
| Scroll bars | `PoseView.cpp`: `AddScrollBars()`, `UpdateScrollRange()`; `FilePanelPriv.cpp` for Open and Save | Shown only when needed. The vertical one starts under the headings, and the headings keep the columns of the rows when it comes. |
| Glass | `BAppearanceKit::set_window_glass()`, `set_view_glass()` | Menu, path bar, headings and status line. The list stays opaque. Tracker's code has no glass call today. |
| Lines | the menu bar in `ContainerWindow.cpp` | No line under the menu with the two R5 control looks. |

The frame (decorator) and the controls (control look) are separate choices in a theme, so the left line follows the controls and not the frame. The status line of 24 keeps its text clear of the round corners of R5 Modern.

## Not found out yet

- Whether other programs count on the fixed place of Tracker's scroll bars.
- Names on the desktop stand on the wallpaper. They are not in this design and stay as they are.

## Where it comes from

The idea of a calmer list comes from [Nocturne](https://github.com/danielonet/haiku-nocturn-desktop) (MIT), seen at commit `143d0d86e2`. No code, icons or pictures were taken from it. The windows here are drawn in HTML from sizes and colours of R5's own sources, `R5ModernDecorator.cpp` and `distro/ui/Themes.cpp`, and pictures of a running R5. The browser draws the text and the blur, so both differ a little from R5.
