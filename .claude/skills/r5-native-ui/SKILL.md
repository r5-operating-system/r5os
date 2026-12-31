---
# SPDX-FileCopyrightText: 2026 The air/OS contributors
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
name: r5-native-ui
description: Design, build, change or review a window of R5 Operating System in C++ (BWindow, BView, a Settings page, a dialog, a menu, a game's window). Use it for any work on what a person sees or operates in R5 - layout, controls, menus, keyboard, wording, colors, themes, glass, scaling, translations - and for checking a diff or a screenshot of such work. Not for web pages, GPU or kernel code.
---

# R5 windows

R5 programs are Haiku programs: a `BWindow` with its own thread, controls that
send `BMessage`s, and the Layout API. R5 adds themes, dark mode, glass, a
display scale and its own library of interface classes. This skill says in
which order to work and where each rule is written.

`AGENTS.md` is the law. Where this skill and a document it names differ, the
document is right. Fix the skill in the same pull request.

## Before any code

1. **Name the task.** Who opens the window, and to do what? The most frequent
   action gets the best place. A rare one goes into a menu, or is left out.
2. **Read what is there.** A program that exists may have its own document
   (`docs/DEVICE-MANAGER.md`, `docs/WRITAN.md`) with choices made on purpose. For
   something new, pick the R5 window that looks most like yours:
   - a page of Settings: `distro/settings/ModuleAPI.md`, then an existing page
   - a program with a toolbar and side column: Sendan, `distro/apps/sendan`
   - a document: Writan, `distro/apps/writan`
   - a program's own settings: `BSettingsWindow`, used by Writan and Aomi
3. **Make the inventory table** and show it to the owner. One row for each
   piece you see and each system call you need: piece, the existing class or
   call, what is missing. Look in this order:
   1. `docs/APPEARANCE-KIT.md` (which class for what), `docs/LIBR5.md`,
      `docs/ICONS.md` and the headers in `distro/ui` and `distro/icons`
   2. the Haiku kits
   3. Haiku's own apps and preferences

   Use the first that fits. "New" needs a reason. If nothing fits, stop and ask.
4. **Design choices are the owner's.** Show a mockup and ask. Do not start
   until there is a yes.

## Rules that go wrong most often

**Shared parts**

- Do not draw a control that a class already draws. A new class or function in
  an R5 library needs a second user and the owner's yes.
- One `BAccentButton` per window, for the main action. The others are plain
  `BButton`s. The library makes the two equally high: never set a height for it.
- A button in a toolbar is a `BToolButton`.
- A list in Settings sits in a `BOverlayScrollView`.

**Themes, dark mode and glass**

- Every color comes from `ui_color()`, and every control is drawn by
  `be_control_look`. Pair each background with its own text color. Never use
  color alone to say something.
- Buttons, fields, cards and lists are square under R5 and Classic, and round
  under R5 Modern. Ask `theme_corner_radius()`; do not write a radius.
- Tabs (`BSegmentedControl`), labels, count badges and dots are round in every
  theme.
- Glass is asked for in the constructor with
  `BAppearanceKit::set_window_glass(this, true)`, and the background gets no
  fill of its own. Without a GPU the same window is the plain panel, so check
  both (`docs/r5book/appearance-effects.html`).

**Layout**

- Use `BLayoutBuilder` and the `B_USE_*_SPACING` constants. No pixel positions,
  and no size that assumes a font.
- A form stands on the panel, not in a white card. Labels are right-aligned in
  one column and the fields start on one line (`docs/STYLE.md`).
- Cards in one row have the same size. A heading stands exactly over its column.
- A Settings page fits 1030 by 610 at font size 12 without a scroll bar. A long
  list on the page may scroll.
- Read "Layout traps" in `references/behavior.md` before you look for a bug in
  a window that cannot grow or shrink.

**Icons**

- Use Haiku's real icons through `libr5icons`. For a small symbol beside text
  there are the line glyphs (`r5_glyph_bitmap()`).
- Render at the size shown, a whole number, and draw 1:1. Do not multiply by the
  display scale: the sharp picture does that (`docs/ICONS.md`).
- The pebble has its own rules in `AGENTS.md`, and no icon in Settings gets the preferences wrench.

**Words**

- Write as people talk: short, one fact per sentence, sentence case. Leave out
  a sentence that explains what the person can already see.
- Buttons are verbs that name the result: "Erase disk", not "Yes".
- "…" (`B_UTF8_ELLIPSIS`) when the command asks for more first, and by custom on
  "Settings…" and "About …". Not on a command that only opens a window.
- A message says what happened and what to do next. No error codes, no blame.
- Every text goes through `B_TRANSLATE`, with a placeholder such as `%name%`
  instead of glued pieces, and `BStringFormat` for plurals. German and French
  texts are longer: leave room (`docs/TRANSLATIONS.md`).
- The product is "R5 Operating System" or "R5", never Haiku or BeOS. Do not name
  a test computer.

**Behavior**

- A setting applies at once. Settings has Revert and Defaults, and no Save.
- One command is one message. Menu item, button and shortcut send the same one
  to the same handler.
- The window thread never waits for a disk, the network or another program.
- Menus, shortcuts, alerts, focus and drag and drop: `references/behavior.md`.

## When the code is there

Go through `references/review-checklist.md`, against your own diff and against
the mockup. Then push to the draft pull request and send the lead "ready to
build" with a list of what to look at on screen. A clean compile says nothing
about a layout. The lead builds and runs the window; a child session does not
(`AGENTS.md` and the brief say who builds).
