<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->
<!-- SPDX-License-Identifier: MIT -->
# Screenshots for the website and the release

The website (r5-operating-system.github.io, `screenshots/`) and the release notes use screenshots made in QEMU from the release build, all in one run, so a new build gives a new full set.

## How

In WSL, on a copy of the build's raw image:

```
scripts/qemu-screenshots.py <copy of r5-os.image> generated/shots-<build> [desktop,graphics,settings,programs]
```

- `scripts/qemu-screenshots.py` (host) plants the shot list and the demo files in its own copy of the image, boots QEMU, takes the welcome screen, chooses Try R5, and takes a screendump whenever the guest asks. It deletes its image copy at the end.
- `scripts/screenshots-guest.sh` (guest) is the shot list. Each scene is set up with the calls the Settings pages make (`r5-effects-test`, Deskbar's `R5ds` and `sloc`, `hey`), at 1920 x 1080 (`screenmode`). Every scene is taken twice, as `NAME-light.png` and `NAME-dark.png`, for the light and dark switch on the website (owner, 9 Dec 2026). Every shot is the whole desktop, never a cut-out window.
- The PNGs in `generated/shots-<build>/png/` go into the website's `screenshots/` folder as they are.

## Why they are sharp

QEMU's screendump is the frame buffer itself: every pixel exactly as R5 drew it, without the scaling of a QEMU window or a lossy format. The script writes it as PNG and checks that it is 1920 x 1080. The website keeps the pixels: it shows the whole desktop, makes nothing smaller, and stores lossless WebP.

## Demo files

The script makes its own demo files, so nothing personal is in view and every run looks the same: a letter and a club newsletter with tracked changes and a comment (OpenDocument, for Writan), a one-page PDF, a text file, and an archive of R5's own wallpapers. The text is written for these screenshots.

## Limits

- QEMU has no supported graphics chip: the desktop is drawn by the processor. Glass, shadows and animations look the same.
- Wi-Fi, Bluetooth and game controllers show their empty state.
- The welcome screen comes before Sign in, so it is taken once, in the light mode and at the resolution the boot chooses (which may not be 1920 x 1080; the script reports it).
- vkQuake2 needs the Quake II demo, which is not in the image. The first run takes its first-start window; the clicks to download the demo are added after that run.
- Sign in, switching people and the administrator prompt are not in the list yet.
