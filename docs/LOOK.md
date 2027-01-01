# R5 window look

How windows, controls and the Deskbar look, and the rules for a change. The colors and themes are in `docs/design/THEMING.md`, the forms in `docs/STYLE.md`.

It started from a reference picture of 29 Oct 2026: a lighter, rounder desktop with a soft shadow and more air. That look is built, as R5 Modern, next to R5 (square) and Classic (Haiku). The tab keeps its yellow (`B_WINDOW_TAB_COLOR`).

## Where the pixels are

| What you see | Where it is drawn | What one change covers |
|---|---|---|
| Yellow tab, title, close and zoom, outer frame, resize corner | The decorator of the theme: `R5Decorator`, `R5ModernDecorator` (`distro/desktop/src/add-ons/decorators`), or Haiku's in `app_server` | Every titled window |
| Buttons, text fields, lists, menus, scroll bars | The control look of the theme: `R5ControlLook`, `R5ModernControlLook` (`distro/desktop/src/add-ons/control_look`), or `HaikuControlLook` | System controls. A program that paints its own controls does not change |
| Deskbar tray, leaf, clock, replicants | `distro/desktop/src/apps/deskbar` | The Deskbar only. It is not a titled window, so the decorator does not round it |
| Shadow, frosted glass, round corners of a window, animations | The compositor (`distro/app_server/Compositor.cpp`, `docs/APP-SERVER-COMPOSITOR.md`) | Every window. Not in Safe mode |
| Panel gray, list white, tab yellow | `ui_color` values of the theme | Colors only. Shapes stay as they are |

## Rules

- A look is a part of a theme and holds for every program. Do not add a decorator or a control look that a program has to ask for.
- A radius, a border, a gap and a shadow follow the font size: `u = be_plain_font->Size() / 12`, times the length at 12 points. That is a length in units. app_server multiplies it by the scale of the screen (100 to 300 %, `docs/design/SCALING.md`), also for the shadow, the frosted glass and the round corners the compositor makes. So a decorator or a control look never asks for the scale and never multiplies by it: the length would grow twice.
- One unit can be one or two pixels at 125, 150, 175 and 250 %. Draw thin lines with `StrokeLine()` or `FillRect()` on whole units; app_server puts them on whole pixels. Do not draw them into a bitmap: that is enlarged.
- Without a GPU, Lavapipe and the Skia CPU path draw at the same scale. In Safe mode everything is at 100 %, without glass or a shadow; larger text comes from the font size there.
- Hit testing must match the drawn outline. A round tab that still uses a square click rect misses the corners or steals clicks beside the tab.
- A shadow margin must not take mouse clicks. Desktop icons under the margin stay clickable.
- Form layout (labels, one line per field, own account card) stays in `docs/STYLE.md`. This file is chrome.

## Themes

A theme is a saved combination of the parts above (decorator, control look, scroll bars, Deskbar style, a `ui_color` set for light or dark with an accent, effects), not a drawing engine: no drawing rules, no CSS, no second way to paint a control. Each part stays a Haiku add-on or setting, and a program keeps the `libbe` ABI and only looks different, through `BControlLook` and `ui_color`. The plan, the owner's decisions of 23 Nov 2026 and how it is built are in `docs/design/THEMING.md`; the calls are in `docs/LIBR5.md` ("Themes"). Dark mode is part of it: every part decides light or dark from the panel colour.

## Tracker

A folder window is quiet: the names stand out, the rest is lighter (owner, 29 Dec 2026; the pictures are in `docs/design/tracker-window-mockup/`). It holds for list view, icon view and the Open and Save panels. The desktop keeps its names as they are. The sizes and colors have one place, `distro/desktop/src/kits/tracker/TrackerLook.h`. They are for the plain font at 12 points and grow with it.

| Part | Size | Where |
|---|---|---|
| Column names | 24 high, text 11, one line under them | `kTrackerHeadingHeight`, `kTrackerSmallText`, `BTitleView` |
| Row | 18 Compact, 24 Normal, 30 Spacious (the default) | `tracker_row_height()`, Settings > Personalization > Tracker |
| Between two columns | 20, 10 on each side | `tracker_column_margin()` |
| Name column | follows the window, never under 145 | `kTrackerNameWidth`, `BColumn::Grows()` |
| Left line of the icons, the first column name and the status line | 16 with the Modern controls, 10 with R5's and Haiku's | `tracker_left_line()` |
| Status line | 24 high, text 11, one line above it | `kTrackerStatusHeight`, `BCountView` |

- **Selection.** A band of the accent as a light tint from edge to edge, in icon view a plate of the same color behind the name. It is gray in a window that is not active. A click counts only on the icon and the text, so a rectangle can still be dragged from the empty part of a row.
- **Beside the name.** Size, kind and date are lighter than the name, and less so on the band.
- **Column names.** No bevels and no lines between them until the pointer is on them. The triangle stands after the name of the column that sorts.
- **Name column.** It takes the room the other columns leave. A width the person sets stays. A folder with saved columns keeps them.
- **Long names** end in "…". On the desktop they are still cut in the middle.
- **Dates** come from `r5_recent_date_string()` (`docs/LIBR5.md`). Get info shows the full date.
- **Status line and scroll bars.** The status line has the count at the left, the selection and its size at the right. The scroll bars are the theme's own, beside the list, and are gone when everything fits.
- **Lines.** There is none between the menu and the path bar. The one above the column names and all others stay. With Haiku's controls (the theme Classic) every line of Haiku's stays, also that one.
- **Glass.** Menu, path bar, column names and status line; never the list. The file panels have none. Without a GPU, or with the effect off, these parts have the panel color.

## Not in these chunks

- The desktop picture. That is `r5-wallpaper.jpg`, scaled to fit. The two Haiku logo pictures are not installed.
- Restyling one preference by hand so it looks round while other windows stay square.
- Hiding controls, changing multi-user behavior, or moving settings into one Preferences window.
