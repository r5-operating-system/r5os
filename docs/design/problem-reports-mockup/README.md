# Problem Reports mockup (2 Jan 2027)

Crash reports in one place: the first version of what the roadmap called R5 Doctor (`docs/ROADMAP.md`, "Toward daily use", step 6). The pictures are 1280 by 800 and use the sizes and colors of build 10140. The crashes in them are made up. Not built yet.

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
5. The text debugger on the whole screen stays. `debug_server` opens it when `app_server`, `input_server` or `registrar` crashes, or when another program crashes while those are gone. R5 tries to save a report first, and then opens the debugger as now. Whether a report can always be saved at that moment has not been looked into.

## What exists already

- `debug_server` shows the crash window and, for "Save report", starts `Debugger --save-report` as the person the app belongs to. In QEMU that wrote an 18 KB text file on the Desktop, with the threads, the stack, the loaded files and the R5 build. It has no system log lines.
- The kernel keeps the log of a start that ended in the kernel debugger in `/var/log/previous_syslog`.

## Not in the first version

Checks of disks, drivers and common failures.

The icons are R5's and Haiku's own, written as SVG from the programs' resources: the ladybug of `debug_server`, WebPositive, Terminal and Tracker. The Deskbar is cut from a screenshot of build 10140.
