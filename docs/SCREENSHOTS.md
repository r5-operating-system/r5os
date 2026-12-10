<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Screenshots for the website and the release

The website (r5-operating-system.github.io, `screenshots/`) and the release notes use screenshots made in QEMU from the release build, all in one run, so a new build gives a new full set.

## How

In WSL, on a copy of the build's raw image:

```
scripts/qemu-screenshots.py <copy of r5-os.image> generated/shots-<build> [welcome,installer,desktop,graphics,settings,programs]
```

- `scripts/qemu-screenshots.py` (host) boots up to three times, and takes a screendump whenever the guest asks. It deletes its image copies and the second disk at the end.
  1. **installer**: with an empty second disk of 24 GB (a sparse file; it takes the room the installer writes). The run's own disk is the installation medium, which the installer never shows, so it is never erased. The boot ends with the installer's own restart (QEMU `-no-reboot`).
  2. **recovery**: the disk the installer made, started through UEFI (OVMF, q35) with a USB keyboard, because the loader only gets keys from one in QEMU. The host presses Esc once OVMF hands over (not before: OVMF opens its own setup on Esc), then chooses Advanced options and "R5 Operating System, recovery…", and takes the recovery screen after `RECOVERY_WAIT` seconds. Recovery has no shot list of its own, so its windows are not checked. It needs the installer in the same run; `SHOTS_OVMF` names the OVMF code file when it is not in `/usr/share/OVMF`.
  3. **session**: the welcome screen and Sign in, then Try R5 signs in and the desktop scenes run.
- `scripts/screenshots-guest.sh` (guest) is the shot list. Before Sign in it runs as root from a launch job (`--root installer` or `--root session`): the welcome screen, Sign in and the installer are on Login's own desktop, which only a uid 0 program can change. After Sign in the UserBootscript runs the desktop scenes as the person. Each scene is set up with the calls the Settings pages make (`r5-effects-test`, Deskbar's `R5ds` and `sloc`, `hey`), at 1920 x 1080 (`screenmode`). Every scene is taken twice, as `NAME-light.png` and `NAME-dark.png`, for the light and dark switch on the website (owner, 9 Dec 2026). The welcome screen, the installer and recovery are taken in light only, as `NAME-light.png`: they and Try R5 have no dark look (owner, 10 Dec 2026). Sign in is taken in both. Every shot is the whole desktop, never a cut-out window.
- The PNGs in `generated/shots-<build>/png/` go into the website's `screenshots/` folder as they are, except `installer-location` and `installer-check`, which are only for the record.

## The scenes

| Shots | What they show |
|---|---|
| `welcome` | The welcome screen of the installation medium: Try R5 and Install R5, with the pill |
| `signin` | Sign in for Try R5 (the account without a password) |
| `installer-disk` | Install R5, "Choose a disk": the empty second disk, chosen |
| `installer-account` | "Create your account": a name, the suggested username, the password as dots |
| `installer-location` | "Choose your location and keyboard": Netherlands (Amsterdam) found with the search, the time set automatically, the keyboard as it is. For the record, not for the website (owner may change that) |
| `installer-check` | "Check and install", with the Location and Keyboard lines. For the record, not for the website (owner may change that) |
| `installer-progress` | "Installing R5 Operating System" with the progress bar |
| `installer-done` | "R5 Operating System is installed", with the restart countdown |
| `recovery` | The recovery screen, started from the loader's menu on the disk the installer made |
| `hero` | The first picture of the website: Settings on Home and the Documents folder side by side, with the floating Deskbar free on the screen (no cut-out of the Deskbar any more) |
| `settings` | Settings on Home |
| `deskbar-standard`, `-round` | The Deskbar of the theme R5 (square) and of R5 Modern (round), beside the Theme page, each theme as it is: no card reads "(changed)" |
| `deskbar-pill`, `-bar` | The compact and horizontal layouts, beside the Desktop and Deskbar page where they are chosen |
| `theme`, `windows-r5`, `-modern`, `-classic` | The Theme page under each window look |
| `glassy` | Writan's glass menu bar, toolbar and side panel over a photo in ShowImage, strength Glassy |
| `terminal` | Terminal |
| `vulkan` | VulkanTeapot in front of About R5, overlapping its left edge |
| `vkquake2-first-start` | vkQuake II's first start, which offers the demo |
| `vkquake2` | vkQuake II in the game, on the demo's first map (demo1), with the official Quake II demo data. Not for the website: the demo's licence forbids publicly displaying it (section 2 j), until the owner decides otherwise. If it is ever used, the caption is: "Quake II © 1997–2001 id Software, Inc. Quake is a trademark of id Software / ZeniMax Media. R5 is not affiliated with them." |
| `about` | About R5 |
| `settings-<page>` | Information, Display, Power, Game controllers, Notifications, Network, Wi-Fi, Bluetooth, Accounts, Wallpaper, Desktop and Deskbar, What's new |
| `writan`, `writan-review` | Writan with the letter, and with the newsletter's tracked changes and comment |
| `tracker`, `tracker-archive` | The Documents folder, and the photo archive "Holiday photos.tar" browsed in Tracker as a read-only folder |
| `aomi`, `devicemanager`, `midimonitor` | Aomi with the R5 website, Device Manager, MIDI Monitor |

The installer's steps are driven with its own messages (Next, the backup tick, the erase alert's consent and Erase), sent with `hey` as a click on the button would; the account is typed with QEMU's keyboard. Only if `hey` cannot choose Install R5 does the guest click its card, at a place worked out from the layout code (`WELCOME_INSTALL_CARD_X`, `_Y` in the guest script). Sign in needs no click: its button has the focus for Try R5's account, so Enter signs in.

## Every scene closes what it opened

A scene quits the programs it started. After it, `tidy` closes every visible window that does not belong to the desktop (Deskbar, Tracker's desktop, the system servers): a left-over Expander, an alert, a second Tracker window. What it closed is listed at the end of the run.

Before each shot the guest lists the visible windows (`roster`, then `hey` for each program's windows) and compares them with what the scene expects. `generated/shots-<build>/shots.txt` lists every shot with its windows and a warning for each window that does not belong, or that is missing; the same warnings are printed at the end. A run with warnings is looked at before its shots go on the website.

## Why they are sharp

QEMU's screendump is the frame buffer itself: every pixel exactly as R5 drew it, without the scaling of a QEMU window or a lossy format. The script writes it as PNG and checks that it is 1920 x 1080. The website keeps the pixels: it shows the whole desktop, makes nothing smaller, and stores lossless WebP.

## Demo files

The script makes its own demo files, so nothing personal is in view and every run looks the same: a letter and a club newsletter with tracked changes and a comment (OpenDocument, for Writan), a one-page PDF, a text file, and an archive of R5's own wallpapers (the seven of the brand kit, `docs/website/brand-kit/wallpapers`, and the image's own). The text is written for these screenshots. The installer's account (Alex Morgan) only exists on the second disk, which is deleted after the run.

## Limits

- QEMU has no supported graphics chip: the desktop is drawn by the processor. Glass, shadows and animations look the same.
- Wi-Fi, Bluetooth and game controllers show their empty state.
- Sign in is taken for Try R5's account, which has no password field. Sign in of an installed R5 would need a boot of the installed disk; that is not in the list.
- The installer restarts ten seconds after Done and has no setting to wait. The guest pauses its team (SIGSTOP) for the Done shot and lets it go on afterwards; the progress shot is taken as soon as Stop shows. Neither of the two gets the window check, which takes seconds.
- The vkQuake II scene uses the official, unmodified Quake II demo, the file vkQuake II's own first start downloads (same addresses, same SHA-256 and size, `r5_first_start.cpp`). The host downloads it once into `generated/shots-<build>/q2-demo/` (about 40 MB), checks it, takes only `baseq2/pak0.pak` out of it, and plants that only in the screenshot copy of the image; the guest puts it where the first start would, and an `autoexec.cfg` opens the map. It is never committed and never in the real image. Without the download there is no vkQuake II shot, not a shot of the console.
- Switching people and the administrator prompt are not in the list yet.
