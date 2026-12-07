# R5 installer mockup

`installer.html` is the specification of the new installer's look. The design and the technical plan are in `docs/design/INSTALLER.md`; its section 0 says how the mockup is used.

Open `installer.html` in a browser. The buttons at the top choose a screen. "Glass" and "Safe mode" choose the two looks: glass is the normal look, with a supported GPU and with Skia CPU alike; "Safe mode" is the fallback without a compositor. "R5 (square)" is the look to build. "R5 Modern (round)" is only there to compare and is not built. The screens under "Today" show the current installer, not the new one.

`r5-symbol.svg` is a copy of `distro/artwork/r5-symbol.svg` (GPL-3.0-or-later, like the other R5 artwork). The font is Manrope, which R5 ships in `distro/fonts/manrope`.

## screens/

One picture of every screen to build, 1190 by 720, made from `installer.html` (Microsoft Edge, headless) on 7 Dec 2026. `<screen>-glass.png` is the normal look, `<screen>-safe.png` the Safe mode fallback. The boot menu (`n7`) has one look. A screen alone opens with `installer.html#<screen>-glass` or `#<screen>-safe`.

| Screen | What |
|---|---|
| `n0` | Before you install (proposal, 7 Dec 2026: replaces Haiku's README window before screen 1) |
| `n1` | Choose how to install |
| `n1m` | The pebble menu of the pill, open |
| `n2` | Choose a disk |
| `n2b` | Choose a partition (myself) |
| `n2c` | Choose a default operating system |
| `n3` | Create your account |
| `n4` | Check and install |
| `n4a` | The erase alert |
| `n5` | Installing R5 Operating System (the pebble pulses; the picture shows it at full strength) |
| `n5e` | R5 couldn't be installed |
| `n6` | R5 Operating System is installed |
| `n7` | Boot menu |

### The welcome screen

The screen of the installation media with Try R5 and Install R5 (FirstBootPrompt), made the same way. It comes before the installer's first screen; its design is `docs/design/INSTALLER.md`, section 1a.

| Screen | What |
|---|---|
| `w1` | Try or install R5 |
| `w1l` | The language list of the pill, open |
| `w1m` | The pebble menu of the pill on the welcome screen, open |

`haiku-icons/` holds Haiku's own icons (MIT), converted from HVIF to SVG for this mockup only: `drive.svg` is `kDriveIcon` of the disk drivers (`haiku/src/add-ons/kernel/drivers/disk/scsi/scsi_disk/scsi_disk.cpp`), `installer.svg` the Installer's application icon (`haiku/src/apps/installer/Installer.rdef`).
