<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->

# Mr. Peeps mockup (25 Dec 2026)

`mrpeeps.html` shows Mr. Peeps for R5 in two layouts. The bar at the top picks the theme, light or dark, and glass or no GPU.

## Which class draws what

| Part of Mr. Peeps | Now | For R5 |
|---|---|---|
| Window | own view with tabs | one `BWindow` with three columns in a `BSplitView` |
| Buttons | menu bar | `BChromeView` with `BToolButton`, on glass |
| Groups | `BOutlineListView`, people inside | `BSourceListView` with counts |
| People | the same list | `BListView` with `PersonItem` |
| Picture | square box | `r5_account_picture_round()`, or the first letter |
| Fields | text controls on five tabs | `BCard` to read, `BTextField` to change |
| Search | none | `BTextField` |
| About | own window | `BAboutPanel` with `SetVersionNote()` |

`BUserListItem` was not used for the rows: it shows an account of this computer, with a login name and a role.

## What the owner chose (25 Dec 2026)

Layout B: a card for each person. The groups are at the left, the list with round letters in the middle, and the card at the right with only what is filled in. Edit shows all fields.
