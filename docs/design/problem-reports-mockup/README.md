# Problem Reports mockup (2 Jan 2027)

Crash reports in one place: the first version of what the roadmap called R5 Doctor (`docs/ROADMAP.md`, "Toward daily use", step 6). The pictures are 1280 by 800 and use the sizes and colors of build 10140. The crashes in them are made up. Built on 2 Jan 2027 (build 10141): `distro/apps/problemreports` and `distro/rest/src/servers/debug`.

| File | What it shows |
|---|---|
| `crash.png` | The window after an app stops, in place of "Oh no!" |
| `program.png` | Problem Reports: the reports, and what is known about the chosen one |
| `report.png` | The report itself, with the private names left out |
| `empty.png` | Problem Reports when nothing has stopped |

## What the owner chose

1. The program is called **Problem Reports**. It is a program of its own, not a page of Settings.
2. R5 saves a report by itself when an app stops. The person can turn that off, and a report goes away after 30 days. It no longer lands on the Desktop.
3. Debug and Write core file stay in the crash window, as two small links.
4. "Report a problem…" opens a new issue for R5 on GitHub in the browser, with the report ready to paste. R5 sends nothing itself.
5. The text debugger on the whole screen stays. `debug_server` opens it when `app_server`, `input_server` or `registrar` crashes, or when another program crashes while those are gone. R5 tries to save a report first, and then opens the debugger as now.

## How it works

- **An app of a person.** `debug_server` shows the window. On Close, Show report or Open again it starts `ProblemReports --save <team> <thread> <reason>` as the person the app belongs to. That lets the Debugger write its report, adds the lines at the top and the last 12 KB of the system log, and ends the app. The report goes to `~/config/var/problem-reports`, which only that person can read. So the window says "R5 saves a report", not "saved": the app has to stay until its report is written.
- **A program of the system (uid 0), so `app_server`, `input_server` and `registrar` too.** `debug_server` writes a short report itself, with the stack and the system log, in `/boot/system/var/problem-reports`. It waits at most three seconds for the disk. Then the window or the text debugger comes as before. An app of a person that stops while one of those three is gone gets the text debugger and no report: everybody can read the reports of the system.
- **The kernel debugger.** The kernel writes the log of a start that it still found in memory to `/var/log/previous_syslog`. When that log has a panic in it, `debug_server` makes a report of it at the next start. After the power was off there is no such log, and so no report.
- **Names.** Problem Reports replaces the names of the accounts, the computer, the folders under `/boot/home` and on other disks, the Wi-Fi networks it knows, and IP, hardware and e-mail addresses. It knows only those: a name that a program wrote in the log itself can stay in, so the person sees the text before it goes anywhere.
- **Limits.** At most 200 reports in a folder. A crash of Problem Reports or of the Debugger leaves no report, since that would start the same program again.

`ReportFormat.h` has the format and the folders. `debug_server` and Problem Reports both build it.

## Not in the first version

Checks of disks, drivers and common failures.

The icons are R5's and Haiku's own, written as SVG from the programs' resources: the ladybug of `debug_server`, WebPositive, Terminal and Tracker. The Deskbar is cut from a screenshot of build 10140.
