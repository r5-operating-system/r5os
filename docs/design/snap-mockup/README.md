<!-- SPDX-License-Identifier: MIT -->
<!-- Copyright 2026 R5 Operating System Contributors -->

# Window snapping mockup (24 Dec 2026)

The pictures of `docs/design/SNAP.md`. Open `index.html` from the repository, without a server; it uses the wallpaper, the Manrope font and the pebble from their own places. `index.html?s=<name>` shows one picture, and `<name>.png` is drawn from it with Chrome.

Where the parts come from:

- **Window frames.** Sizes from `R5ModernDecorator.cpp` (tab 32 high and at least 250 wide, corners 18, buttons 15 and 16). Colours read from pictures of a running R5.
- **Deskbar, tray, desktop icons, pointer.** Cut from pictures of R5 in QEMU, 10 to 24 Dec 2026.
- **Settings.** The real page as a picture. The boxes Icons and Windows and the name Deskbar are drawn over it. The light picture is of 23 Dec. The dark one is of 10 Dec, so its list, its subtitle and its Menu box are older than today's; the right column has the same sizes.
- **Blur.** The browser's, 9 pixels, the "balanced" step of `WindowEffectLevels.h`.

New are only the preview area, the bar and the box Windows. The windows are drawn in HTML, so their text is not exactly that of StyledEdit. Safe mode shows the R5 frame.
