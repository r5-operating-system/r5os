<!--
SPDX-FileCopyrightText: 2026 The air/OS contributors
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Menus, keyboard, threads and layout traps

What a Haiku window is expected to do, for the points that R5's own documents do
not cover.

## Lists, and the lines of a window

The owner chose these rules for Tracker and for the lists of every program (29
Dec 2026). The sizes are in `docs/LOOK.md`, "Tracker". They are for the plain
font at 12 points and grow with it.

- **Rows** are 30 high. A program that offers a choice has the same three as
  Tracker: Compact (18), Normal (24) and Spacious (30).
- **Column headings** are flat: 24 high, one line under them, no boxes. The
  lines between columns show only while the pointer is on the headings.
- **The selection** is a band from edge to edge in a light tint of the accent
  color, gray in a window that is not active. It does not invert the text.
- **Text beside the name** is lighter than the name, and the same in every
  column. Dates come from `r5_recent_date_string()`. A long name ends in "…".
- **One left line** for the first menu, the headings, the icons and the status
  text.
- **Scroll bars** are the theme's own, and are there only when something does
  not fit. A window opens wide enough for its columns.
- **The menu and the navigation or tool bar under it are one block.** No line
  between them, one line under the last. A window with only a menu keeps the
  line under the menu: `BMenuBar::SetBorders()` without `B_BOTTOM_BORDER` leaves
  it out. Classic keeps every line of Haiku.
- **With glass**, the menu, bar, headings and status line are glass. The list
  never is.

The code for this is in `src/kits/tracker/TrackerLook.h`, private to Tracker. Do
not copy it into a second program: move what that program needs to `libr5ui`
first, and let Tracker use it from there. An older program gets these rules when
its window is worked on anyway.

## Menus

A window with commands has a `BMenuBar`. The order is File, Edit, View, the
program's own menus, Help. Leave out what does not apply.

| Menu | Item | Command key + |
| --- | --- | --- |
| File | New / Open… / Close / Save / Save as… | N / O / W / S / Shift+S |
| File | Print… / Quit (always last) | P / Q |
| Edit | Undo / Redo | Z / Shift+Z |
| Edit | Cut / Copy / Paste / Select all | X / C / V / A |
| Edit | Find… / Find again / Find previous | F / G / Shift+G |
| any | Settings… | , |

- Do not give these keys another meaning. Control combinations belong to the
  system and to Terminal.
- Every command is in the menu bar. A toolbar, a context menu, a shortcut or a
  gesture is a second way to it, never the only one. A game or a one-page utility
  without a menu bar shows its commands in the window.
- Disable an item that does not apply now, instead of hiding it. Set enabled and
  marked states in `MenusBeginning()`.
- A check mark shows a state, such as "Show hidden devices". A pair of actions may
  change its name instead: "Turn off driver", "Turn on driver".
- A context menu holds only the likely commands for the thing clicked, and
  selects that thing first.

## Alerts

- Ask only before something is lost for good. Undo is better than a question.
  Never ask "Are you sure you want to quit?".
- The last button of a `BAlert` is the default (Return). Put the safe answer
  there, with Cancel on Escape: `SetShortcut(index, B_ESCAPE)`. An answer that
  destroys something is never the default. Several older alerts in R5 have Cancel
  first and the destructive answer last; do not copy those.
- Use `Go(BInvoker*)`. `Go()` without an invoker blocks its thread. The alert
  does not delete the invoker: make it a member of the window.
- No alert for success or for information, none at launch, and never two at once.
  Show it in the window, or send a `BNotification` when the window may be hidden.

Closing a changed document: "Save changes to “Report” before closing?" with
Don't save, Cancel and Save. `QuitRequested()` returns false and sends the alert.
After the save the window gets `B_QUIT_REQUESTED` again.

## Keyboard and mouse

- Tab reaches every control, in reading order. That order is the order of the
  view tree. Option+Tab goes to the next group (`B_NAVIGABLE_JUMP`).
- A `BTextView` is not in that order by itself. Give a read-only one that scrolls
  `B_NAVIGABLE`.
- Return presses the default button and Escape cancels. The first field, the
  list or the document has the focus when the window opens. That takes a
  `MakeFocus()`.
- `BWindow` already handles Command with W, X, C, V and A, and Command+Control
  with M, Z, H, F and B. Command+C goes to the view with the focus: a shortcut of
  your own for it breaks that.
- A list: a click selects, a double click or Return opens
  (`SetInvocationMessage()`), Delete removes with Undo.
- A view of your own that takes clicks also takes keys: `B_NAVIGABLE`,
  `KeyDown()`, and a focus line in `keyboard_navigation_color()`.
- Nothing depends on hovering. An icon without a label has a tooltip.
- Do not move the focus or the scroll position when data arrives.

## Threads and data

- Read, scan, download and decode in another thread, and post the result to the
  window as a message. Give each request a number and drop an old answer.
- Show the difference between loading, empty, failed and a real zero. An empty
  list says so in one short sentence. As a row in a `BListView`, that sentence is
  disabled (`SetEnabled(false)`) and enables no button.
- After a refresh, keep the selection and the scroll position by identity, not
  by index.
- Settings go in `find_directory(B_USER_SETTINGS_DIRECTORY)`, written with
  `r5_replace_file()` so that a crash leaves no half file. Never hardcode a home
  folder.
- A file the person saves can go to a USB stick with FAT, which has no
  attributes. Use `r5_replace_file_typed()`, and treat a failure of any other
  attribute as no error.
- Restore the window's frame, and bring the window onto the screen that is there
  now with `MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN)`, also for a window placed
  beside another.
- Command+Q goes to the application. A `QuitRequested()` of your own there calls
  `BApplication::QuitRequested()` first, or no window is asked and nothing is saved.

## What changes while the program runs

| Message | Do |
| --- | --- |
| `B_COLORS_UPDATED` | make colored glyphs again, also with `r5_button_set_glyph()`; ask the corner radius again |
| `B_FONTS_UPDATED` | set again every size you computed from the font |
| `B_SCREEN_CHANGED` | make kept icons again: the scale may be another. A window gets this through its hook `ScreenChanged()`, not in `MessageReceived()` |

`ui_color()` in `Draw()` and `SetViewUIColor()` follow by themselves.

## Layout traps

Checked in this repository, in `haiku/src/kits/interface` and in R5's own copies
in `distro/desktop/src/kits/interface`.

- **The smallest maximum wins.** Across a group (the width in a vertical one)
  the maximum is the smallest maximum of all children (`OneElementLayouter`).
  `BStringView`, `BCheckBox`, `BRadioButton` and `BButton` give their preferred
  size as their maximum. One of them alone in a column stops the column from
  growing, and with `B_AUTO_UPDATE_SIZE_LIMITS` the whole window. Put it in a
  horizontal group with glue, or give it an unlimited explicit maximum width and
  a left alignment. A `BTabView` takes the smallest maximum of all its tabs, also
  of those that do not show.
- **`SetSizeLimits()` does not last** in a window with `B_AUTO_UPDATE_SIZE_LIMITS`:
  each layout sets the limits again from the views. Give the view that matters an
  explicit minimum size, from the font.
- **An explicit minimum replaces what the contents ask for.** Too small a number
  cuts them off without a warning, for example in another language. Ask
  `MinSize()` first and take the larger of the two.
- **A `BTextView` without word wrap is as wide as its longest line, at least.** A
  `BScrollView` passes that on, and in a `BTabView` it makes every tab too wide:
  buttons and scroll bars at the right fall outside the window. Give the scroll
  view an explicit minimum size.
- **A read-only `BTextView` floats in the middle.** It has a height for its
  width, so `BLayoutItem::AlignInFrame()` caps it at the height of its text and
  centers it. Set
  `SetExplicitAlignment(BAlignment(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP))`.
- **A view without a layout** needs its own `MinSize()`, or the window cannot
  shrink again.
- **Hiding:** `IsHidden()` before `Show()` follows the window. Hide a column with
  its layout item, after the window is shown (`docs/STYLE.md`).
- **After growing, shrink.** Make the window large and then small again, and look
  whether it follows.
