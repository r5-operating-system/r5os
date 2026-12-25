<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# R5 icons

The program icons R5 Operating System draws in the style of Haiku's icons,
for use outside R5: `hvif/` holds the icons as R5 ships them (Haiku Vector
Icon Format, open them in Icon-O-Matic), `svg/` the same icons as SVG, and
`overview.png` all of them on one picture. License: MIT, see `LICENSE`.

| File | Icon of |
| --- | --- |
| `settings` | Settings |
| `screen` | Screen |
| `personalization` | the Personalization category of Settings |
| `touchscreen` | the Touch screen page of Settings |
| `terminal` | Terminal |
| `activitymonitor` | ActivityMonitor, ProcessController and Pulse |
| `screensaver` | ScreenSaver |
| `screenshot` | Screenshot |
| `tv` | TV |
| `soundrecorder` | SoundRecorder |
| `showimage` | ShowImage |
| `serialconnect` | SerialConnect |
| `mediaconverter` | MediaConverter |
| `patience` | Patience |
| `doubles` | Doubles |
| `login` | Login |
| `nvme-drive` | an NVMe drive in Tracker |
| `aomi` | Aomi |
| `writan` | Writan |
| `sendan` | Sendan |
| `appsolutely` | Appsolutely |
| `appsolutely-installed` | Installed, in Appsolutely |

Do not edit these files. Each icon is made by a script in `scripts/`
(`docs/ICONS.md` names it) and lives in the program it belongs to;
`scripts/export-icons.py` copies it here and writes the SVG.
`scripts/export-icons.py --check` fails when a file here differs, and
`--overview` writes `overview.png` again. The two Appsolutely icons have no
program yet, so their HVIF files here are the source; they were drawn with
`docs/design/icon-perspective/appsol_sketches.py`.

The SVG is a translation: shapes are taken at the detail of 64 pixels, and
the rare diamond and conic gradients become round ones.
