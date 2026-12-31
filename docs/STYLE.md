# R5 desktop style

How preference windows and account cards should look. Haiku controls, panel gray, one reading line per field. Window chrome (round tabs, buttons, Deskbar, shadow) is `docs/LOOK.md`.

## Forms

- The window background is the normal panel (`B_PANEL_BACKGROUND_COLOR`). Do not put a white document card behind a form.
- A heading or a summary (About, Information, an account) may sit in a `BCard` (`docs/APPEARANCE-KIT.md`). A form stays on the panel.
- Labels share one column and are right-aligned. Values share the next column, start on the same vertical line, and are left-aligned.
- A label and its field sit on one row and share that row's vertical center. A text field is one line high.
- Do not let a grid row grow with the window or with a tall neighbor (an avatar, a list). Extra space is glue outside the form. Pin the text view's max height to one line.
- Buttons that belong together sit on one row. In Settings the machine lock is at the left of the bottom row, before Revert and Defaults (`docs/SETTINGS.md`).
- Hide a column with the layout item's `SetVisible`, after the window is shown. `BView::IsHidden()` before `Show()` follows the window, so a `Hide()` in the constructor never runs.

## People list

The Users list stays two lines: the name in bold, then the username and the role (`administrator` or `standard`). That list is worth keeping.

## Whose data

- The signed-in person can edit their own name, email, picture, and password while the machine lock is on. The lock is for the computer and for other people.
- Nobody sees the people list, and Add, Disable and Delete are gray, until the lock is open. An administrator starts locked too (owner, 2 Dec 2026).
- Sign in still lists every account that can sign in.

## Deskbar tray symbols

In the Deskbar style Default (R5) a tray item draws a plain line symbol in one colour, the Deskbar text colour, 2 px lines, the size and baseline of the clock. No colours of its own, no bevels; a state shows in the shape (fewer arcs, an empty battery, a cross through the speaker). Only a warning (a battery almost empty) may use the warning colour. Application icons stay the real Haiku icons. In Classic (Haiku) every item keeps its own icon. The calls and an example are in `docs/ICONS.md`, "Tray symbols".
