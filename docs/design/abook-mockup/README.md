<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->

# A-Book mockup (25 Dec 2026)

`abook.html` shows A-Book for R5 in two layouts. The bar at the top picks the theme, light or dark, and glass or no GPU.

## Which class draws what

| Part of A-Book | Now | For R5 |
|---|---|---|
| Months | twelve tabs with a `BView` for each day | one `MonthView`; Haiku's `BCalendarView` shows only numbers |
| Buttons | menu bar | `BChromeView` with `BToolButton`, on glass |
| The day | none | `BGroupView` with a `BCard` for each appointment |
| New and change | own window with text fields for the time | a window on glass with `BTextField`, `DateEdit`, `TimeEdit`, `BMenuField` and `BColorDots` |
| All dates | own window | `BSummaryListView` |
| Reminder | alert | `BNotification` |
| About | own window | `BAboutPanel` with `SetVersionNote()` |

## What the owner chose (25 Dec 2026)

Layout B: the month with the appointments in it, and the chosen day at the right.
