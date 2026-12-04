# HarfBuzz in R5

HarfBuzz, the text shaping engine, for Writan's text layout (`docs/WRITAN.md`).
The owner chose on 2 Dec 2026 to build it here, MIT only, rather than use the
HaikuPorts package, which pulls in Graphite2 (LGPL/MPL/GPL) and libpng.

| | |
|---|---|
| Project | HarfBuzz, https://github.com/harfbuzz/harfbuzz |
| Version | 14.2.0 |
| Archive | `harfbuzz-14.2.0.tar.xz` from the GitHub release, SHA-256 `94017020f96d025bb66ae91574e4cf334bcad23e8175a8a40565b3721bc2eaff` |
| License | "Old MIT" (SPDX `MIT-Modern-Variant`, `COPYING`); copyright holders in `COPYING` and `AUTHORS`. `src/COPYING.ms-use` (MIT, Microsoft) covers the Universal Shaping Engine table |
| Built as | a static library (`libharfbuzz.a`) linked into Writan |

## What is here

The files `src/harfbuzz.cc` (the single-file build) includes, unchanged, with
`COPYING`, `AUTHORS` and `src/COPYING.ms-use`. HarfBuzz is built with its own
Unicode data and OpenType code only: no FreeType, Graphite, GLib, ICU,
CoreText, DirectWrite or Uniscribe parts. Added: this file, `Jamfile` and `src/harfbuzz-r5.cpp` (includes `harfbuzz.cc`, because jam gives the C++ headers to `.cpp` files only).

An update replaces `src/` with the closure of the new `src/harfbuzz.cc`,
updates the version and checksum above, and runs Writan's layout test.
