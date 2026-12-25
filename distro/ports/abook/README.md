<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# A-Book for R5

A-Book by Maurice Michalski, enhanced for R5 Operating System. The programs are written again: no code or picture of A-Book 1.1 is in them. The name, the idea and the names of the fields in the files come from A-Book.

| File | What it is |
|---|---|
| `abook.ref` | where A-Book is, and the HaikuPorts recipe that the package takes the place of |
| `src/Calendar.cpp` | days, repeats and reminders; plain C++ |
| `src/Store.cpp` | the files with appointments and settings |
| `src/MonthView.cpp`, `src/DayPanel.cpp` | the month, and the day at the right of it |
| `src/SideWindows.cpp` | the window of an appointment, and the list of all of them |
| `src/BookWindow.cpp`, `src/BookApp.cpp` | the window and the program |
| `src/ABookDeskbar.cpp` | the item in the Deskbar that looks at the clock |
| `tests/run.sh` | tests `Calendar.cpp` on the build computer |
| `locales/` | the translations |
| `build-abook.sh` | builds the package, in WSL, after a Haiku build |

## The files

All are in the settings folder of the person.

| File | What is in it |
|---|---|
| `dates.a-book` | the appointments, as a flattened `BMessage` with one array for each field |
| `a-book.settings` | whether reminders are shown, how long before, and where the window was |
| `a-book.reminded` | until when reminders were shown |

`day`, `month` (from 0), `year`, `hour`, `minute` and `note` are the fields of A-Book 1.1, so appointments made with it are still there. `allDay`, `repeat`, `remind` and `color` are new. An old appointment gets the reminder time from the settings of 1.1. A file that cannot be read is kept as `dates.a-book.damaged`.

Every change is saved at once.

## Reminders

A-Book does not have to stay open. When there is an appointment with a reminder, a small item is in the Deskbar. Every minute it reads the appointments. When a reminder is due it starts A-Book with `--remind`: A-Book sends the notification, opens no window and quits. A click on the notification opens the window.

What came due while the computer was off is shown after the next start.

A day of the month that does not exist (the 31st in a month of 30 days, 29 February) is skipped when an appointment repeats.
