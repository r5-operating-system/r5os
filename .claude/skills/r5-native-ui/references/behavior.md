<!--
SPDX-FileCopyrightText: 2026 The air/OS contributors
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Menus, keyboard, threads and layout traps

What a Haiku window is expected to do, for the points that R5's own documents do
not cover.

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
- A check mark shows a state. Do not rename the item for it.
- A context menu holds only the likely commands for the thing clicked, and
  selects that thing first.

## Alerts

- Ask only before something is lost for good. Undo is better than a question.
  Never ask "Are you sure you want to quit?".
- The last button of a `BAlert` is the default (Return). Put the safe answer
  there, with Cancel on Escape: `SetShortcut(index, B_ESCAPE)`. A destructive
  answer is never the default.
- Use `Go(new BInvoker(...))`. `Go()` without an invoker blocks its thread.
- No alert for success or for information, none at launch, and never two at once.
  Show it in the window, or send a `BNotification` when the window may be hidden.

Closing a changed document: "Save changes to “Report” before closing?" with
Don't save, Cancel and Save. `QuitRequested()` returns false and sends the alert.
After the save the window gets `B_QUIT_REQUESTED` again.

## Keyboard and mouse

- Tab reaches every control, in reading order. That order is the order of the
  view tree. Option+Tab goes to the next group (`B_NAVIGABLE_JUMP`).
- Return presses the default button and Escape cancels. The first field, the
  list or the document has the focus when the window opens.
- `BWindow` already handles Command with W, X, C, V and A, and Command+Control
  with M, Z, H, F and B.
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
  list says so in one short sentence.
- After a refresh, keep the selection and the scroll position by identity, not
  by index.
- Settings go in `find_directory(B_USER_SETTINGS_DIRECTORY)`, written with
  `r5_replace_file()` so that a crash leaves no half file. Never hardcode a home
  folder.
- Restore the window's frame, and move it onto the screen that is there now.

## What changes while the program runs

| Message | Do |
| --- | --- |
| `B_COLORS_UPDATED` | make colored glyphs again, ask the corner radius again |
| `B_FONTS_UPDATED` | set again every size you computed from the font |
| `B_SCREEN_CHANGED` | make kept icons again: the scale may be another |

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
  a left alignment.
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
