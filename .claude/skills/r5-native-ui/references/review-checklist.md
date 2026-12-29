<!--
SPDX-FileCopyrightText: 2026 The air/OS contributors
SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
SPDX-License-Identifier: MIT
-->

# Checklist for a window

For the author before "ready to build", and for the reviewer. Report in this
order, each with the file and line, what the person notices, and the fix. The
general checklist for code is `docs/REVIEW-RULES.md`.

## In the diff

**Blocking**

- [ ] A command that can only be reached by hovering, a gesture, a context menu
      or a toolbar.
- [ ] Slow work on the window thread.
- [ ] Data can be lost: a destructive default button, a delete without undo or
      question, settings overwritten after a failed read.
- [ ] A dead end for the keyboard: a control Tab does not reach, a dialog without
      default or Escape, a window that opens without the focus on its list or first
      field.

**Serious**

- [ ] A control or helper written by hand that is in `docs/APPEARANCE-KIT.md`,
      `docs/LIBR5.md` or the Haiku kits. Compare the diff with the inventory
      table.
- [ ] A fixed color, font, radius or pixel position. Search for `FillRoundRect`,
      `StrokeRoundRect`, `FillTriangle`, `StrokeEllipse`, `StrokeLine`,
      `SetHighColor(` with numbers, `rgb_color`, `make_color`, `MoveTo` and
      `ResizeTo`.
- [ ] An opaque fill over the background of a glass window.
- [ ] A text without `B_TRANSLATE`, or a sentence glued together from pieces.
- [ ] A layout trap from `behavior.md`: a lone `BStringView` in a column,
      `SetSizeLimits()` with automatic limits, a text view without word wrap.
- [ ] A glyph or icon that is not made again after a change of colors, font or
      scale.
- [ ] A list with boxed column headings, inverted text for the selection, a scroll
      bar without need, or a line between the menu and the bar under it, except
      under Classic (`behavior.md`, "Lists, and the lines of a window").
- [ ] A list that loses its place when data arrives, or a window that can open
      outside the screen.
- [ ] A second accent button, or a height set by hand on a button.

**Consistency**

- [ ] Menu, toolbar and shortcut of one command disagree about its state.
- [ ] Another order or shortcut than the table in `behavior.md`.
- [ ] Not sentence case, "..." for "…", a "…" on a command that acts at once.
- [ ] A sentence that adds nothing, or that people would not say.
- [ ] An icon scaled after rendering, or used for two different things.

## On screen

Whoever runs the window looks at the picture itself, not only at a title or a
log line. Name what was not looked at.

- [ ] Side by side with the mockup: order, spacing, alignment, words.
- [ ] R5 and R5 Modern, each light and dark.
- [ ] With glass, and without a GPU.
- [ ] The main task with the mouse, and once with only the keyboard.
- [ ] Empty, loading, failed, and filled with long names.
- [ ] The smallest size, a large size, and small again. Every tab, with the longest
      real data: the right edge of each box and list shows.
- [ ] Dutch, German and French: nothing cut off.
- [ ] A program that saves files: save on a FAT stick, twice under one name.
- [ ] The accent button and the button beside it are equally high. Zoom in.
- [ ] At a display scale above 100 %: icons sharp, nothing cut off.
- [ ] Settings: the page fits 1030 by 610 at font size 12, Revert and Defaults
      work, and a locked page writes nothing.
