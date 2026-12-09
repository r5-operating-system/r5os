# Epson ESC/P-R in R5

Epson's own ESC/P-R library, for the Epson Inkjet printer driver
(`docs/PRINTERS.md`). Many Epson inkjets (the Expression Home XP-2200 series,
for example) do not speak IPP: they offer only port 9100 and LPD, and take
ESC/P-R. The owner chose on 9 Dec 2026 to print to them with Epson's Linux
driver, built into a separate printer driver add-on.

| | |
|---|---|
| Project | Epson Inkjet Printer Driver (ESC/P-R) for Linux, `epson-inkjet-printer-escpr` |
| Version | 1.8.10 |
| Archive | `epson-inkjet-printer-escpr_1.8.10.orig.tar.gz` from deb.debian.org (Debian `pool/main/e/epson-inkjet-printer-escpr`), SHA-256 `05bba6cfff028b46272d8d430dd421491c0c71b9f813ba33d611e3a3dcaa138e` |
| License | GPL-2.0-or-later (`COPYING`, `LICENSES/GPL-2.0-or-later.txt`) |
| Copyright | Seiko Epson Corporation 2000-2016, AVASYS Corporation 2000-2009 |
| Built as | part of the `Epson Inkjet` printer driver add-on, which is therefore GPL-2.0-or-later as a whole |

## Licence evidence

- `COPYING` in the archive is the GNU GPL version 2.
- `lib/Makefile.am`: "either version 2 of the License, or (at your option)
  any later version".
- `src/filter.c` and the other `src/` files carry the same GPL notice.
- Debian's `debian/copyright` lists the package as GPL-2+.
- The headers in `lib/` say "Copyright (C) Seiko Epson Corporation ... All
  rights reserved" without their own licence text; they are distributed
  under the package licence above.

## What is here

- `lib/`: all 29 `.c` and `.h` files of the archive's `lib/`, with Windows
  line ends turned into Unix ones. One change, in `epson-escpr-api.c`
  (marked at the top of the file as GPL-2.0 section 2a asks): with
  `R5_ESCPR` defined, `SendCommand()` hands the printer data to
  `escpr_r5_write()` instead of writing it to standard output.
- `EscprJob.c` (GPL-2.0-or-later): the job set-up and per-page calls of the
  archive's `src/filter.c`, rewritten to take the page from the driver line
  by line. `EscprJob.h` (MIT) is the small C interface the driver calls.
- `COPYING`: the licence text from the archive.
- R5's own files, MIT: `EpsonInkjet*.cpp`, `EpsonInkjet*.h`,
  `EpsonInkjet.rdef`, `Jamfile`, this file.

The CUPS filter, the wrapper, the PPD files and the build files of the
archive are not copied. The paper types and the quality names come from the
XP-2200 series PPD of the archive.

`scripts/apply-print-escpr.py` copies this folder to
`src/add-ons/print/drivers/epson_inkjet`. An update replaces `lib/` from a
new release, carries the `SendCommand()` change over, checks `EscprJob.c`
against the new `src/filter.c`, and updates the version and checksum above.

## Limits

- 360 dpi, 3 mm borders, one sided. No borderless printing and no duplex.
- A4, Letter, Legal and A5. No 10 x 15 cm photo paper yet: libprint has no
  paper size for it.
- One job at a time: a second job waits until the first has ended.
- The library is told that more pages may follow, because the driver does
  not know the page count ahead.
- The paper types are the XP-2200 series list; the printer is not asked
  which ones it has.
