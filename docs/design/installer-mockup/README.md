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
| `n3t` | Choose your location and keyboard (owner, 10 Dec 2026, issue #5222) |
| `n3s` | The same, while searching for a city or country |
| `n4` | Check and install |
| `n4a` | The erase alert |
| `n5` | Installing R5 Operating System (the pebble pulses; the picture shows it at full strength) |
| `n5r` | Installing, the recovery step: "Setting up recovery" above the bar (owner, 8 Dec 2026) |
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

### Recovery

The recovery partition's screens (owner, 8 Dec 2026; `docs/design/INSTALLER.md`, section 16), made the same way. A dark desk and Haiku's yellow window tab on the panel ("Recovery mode · R5 Operating System") and Haiku's warning icon in an orange square on the desk at the top left make recovery unmistakable; the pill holds only Terminal, DriveSetup and Restart.

| Screen | What |
|---|---|
| `r0` | Advanced options of the boot menu, with "R5 Operating System, recovery…" |
| `r1` | Sign in as an administrator (Terminal and DriveSetup gray) |
| `r1a` | The same, when the boot counter started recovery by itself |
| `r2` | What do you want to do? (Roll back updates, Restore R5 Operating System, Copy files) |
| `r3` | Roll back updates (choose an earlier state) |
| `r4` | Restore R5 Operating System: the version recovery holds, or the latest one |
| `r5` | Copy files to an external drive |
| `r6` | Forgot your password: the erase alert |

`haiku-icons/` holds Haiku's own icons (MIT), converted from HVIF to SVG for this mockup only: `drive.svg` is `kDriveIcon` of the disk drivers (`haiku/src/add-ons/kernel/drivers/disk/scsi/scsi_disk/scsi_disk.cpp`), `installer.svg` the Installer's application icon (`haiku/src/apps/installer/Installer.rdef`), `clock.svg` the Clock's (`haiku/src/apps/clock/Clock.rdef`), `software-updater.svg` SoftwareUpdater's (`haiku/src/apps/softwareupdater/SoftwareUpdater.rdef`), `home.svg` Tracker's home folder (`R_HomeDirIcon`, `haiku/src/kits/tracker/TrackerIcons.rdef`), `dialog-warning.svg` the warning icon of BAlert (`haiku/src/kits/Icons.rdef`), `usb-disk.svg` the USB disk driver's icon (`kDeviceIcon`, `haiku/src/add-ons/kernel/drivers/disk/usb/usb_disk/icons.h`), `locked.svg` R5's `R5_ICON_LOCKED` (Haiku's `Action_Logout`, `distro/icons/lock_icons.inc`).
