# R5 window look

Plan only. Do not start this during a multi-user fix.

The reference picture (2026-10-29) is a lighter, rounder desktop: round window, soft shadow, round buttons and fields, more air in the Deskbar. The yellow tab in that picture is a **shape** example. Keep the current tab yellow (`B_WINDOW_TAB_COLOR`). Do not pale it.

The large “HAIKU” wordmark on that desktop is a wallpaper. It is not part of this work.

## Where the pixels are

| What you see | Where it is drawn | What one change covers |
|---|---|---|
| Yellow tab, title, close/zoom, outer frame, resize corner | `app_server` `DefaultDecorator` / `TabDecorator` | Every titled window |
| Buttons, text fields, lists, menus, scrollbars | `HaikuControlLook` (`src/kits/interface/HaikuControlLook.cpp`) | System controls. Apps that paint their own widgets stay square |
| Deskbar tray, leaf, clock, replicants | `src/apps/deskbar` (`BarView`, `ExpandoMenuBar`) | The Deskbar only. It is not a titled window, so the decorator does not round it |
| Panel gray, list white, tab yellow | Appearance `ui_color` values | Colors only. Shapes stay as they are |

`HaikuControlLook` already has a button radius argument. The default call passes `0`. The window tab does not. It is a beveled rectangle in `_DrawTab` / `_DrawFrame`.

There is no compositor. A shadow is either painted into an extra frame margin and blended onto what is already on screen, or it is skipped. Do not start Vulkan or a new compositor for this.

## Rules

- One default look. Do not add a second decorator that apps must opt into.
- A radius, a border, a gap and a shadow follow the font size: `u = be_plain_font->Size() / 12`, times the length at 12 points. That is a length in units. app_server multiplies it by the scale of the screen (100 to 300 %, `docs/design/SCALING.md`), also for the shadow, the frosted glass and the round corners the compositor makes. So a decorator or a control look never asks for the scale and never multiplies by it: the length would grow twice.
- One unit can be one or two pixels at 125, 150, 175 and 250 %. Draw thin lines with `StrokeLine()` or `FillRect()` on whole units; app_server puts them on whole pixels. Do not draw them into a bitmap: that is enlarged.
- Without a GPU, Lavapipe and the Skia CPU path draw at the same scale. In Safe mode everything is at 100 %, without glass or a shadow; larger text comes from the font size there.
- Menus, tooltips, and borderless windows stay square until a titled window looks right. They share the decorator and will pick up a sloppy radius if the tab path is not limited to titled looks.
- Hit testing must match the drawn outline. A round tab that still uses a square click rect misses the corners or steals clicks beside the tab.
- A shadow margin must not take mouse clicks. Desktop icons under the margin stay clickable.
- Form layout (labels, one line per field, own account card) stays in `docs/STYLE.md`. This file is chrome.

## Chunks

Each chunk is one bootable change. Stop after the chunk. Look at Tracker, one preference, an alert, and a menu before the next chunk.

1. **Tab shape.** `DefaultDecorator::_DrawTab` draws a round tab in the current yellow. Close and zoom still sit in the tab and still work. The window frame stays square. This is the proof that every titled window can change together.

2. **Window corners.** Round the outer frame, including the bottom corners. Inset the client area so the decorator owns the corner pixels and apps do not paint a square into the curve. Dragging and the resize corner still work.

3. **Buttons.** Default `HaikuControlLook` button radius, a flatter face, a little more padding. Check a preference, Tracker, and an alert. Leave checkboxes and menus for later.

4. **Fields and lists.** Same radius on text controls and on the border around a list or scroll view, so a form matches the window. Users & Accounts is the picture to compare.

5. **Deskbar.** More padding inside the tray. Its own rounded background, drawn by Deskbar, not by the window decorator. Leaf menu after the tray looks right.

6. **Shadow.** Extra frame margin, a short alpha gradient, clicks pass through. Only after chunks 1 and 2 are stable. If dragging leaves dirt on the desktop, drop the shadow and keep the rounds.

7. **Color pass.** Only if the gray still feels harsh after the shapes exist. Tune the existing Appearance colors (panel, border, list).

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
