<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5OS Contributors -->

# Writan mockup (2 Dec 2026)

The design is `../WRITAN.md`. The main window of Writan, the R5 word processor, on a 1280 by 800 screen, with a report open that has an image and a table.

| File | What it shows |
|---|---|
| `writan.html` | The window. The bar at the top picks the scene (Text, Styles, Table, Image, Page, Find and replace, Settings: General, Settings: Files, About Writan), Light or Dark, Glass (GPU) or No GPU, and Notes or Clean. A hash opens a state directly, for example `writan.html#table-dark-glass-clean` |
| `writan-light.png` | Text tab, light, glass |
| `writan-dark.png` | Table selected, dark, glass |
| `writan-image-flat.png` | Image selected, light, no GPU |
| `writan-find-dark-flat.png` | Find and replace, dark, no GPU |
| `writan-general-light-glass.png` | Writan settings, General page, light, glass behind it |
| `writan-files-dark-flat.png` | Writan settings, Files page, dark, no GPU |
| `writan-about-light-glass.png` | About Writan, light, glass |
| `writan-about-dark-flat.png` | About Writan, dark, no GPU |
| `writan-icons.html`, `writan-icons.png` | The document icons chosen by the owner, with Haiku's current icons for comparison |
| `writan-app-icon.svg`, `writan-app-icon.html`, `writan-app-icon.png` | The app icon chosen by the owner (GPL-3.0-or-later: it uses the R5 pebble colours) |
| `haiku-icons/` | Haiku's own icons (MIT), converted from HVIF to SVG for this sheet only: StyledEdit, the text file, Word, PDF, and the PDF page without its flag (`page.svg`) |

The pictures are drawn with Edge (headless) at 1280 by 846.

- The frame is the R5 frame: yellow Haiku tab with close and zoom box, 1 px line. Colours are R5 Modern light (A1) and dark (A2) from `../THEMING.md`.
- The page is opaque white paper in every state; only the chrome is glass.
- The toolbar icons are line stand-ins; the real window uses Haiku icons and `libr5icons` glyphs.
- The desktop is `distro/artwork/r5-wallpaper.jpg`. The page opens in a browser without a server; Manrope and Source Serif 4 load from Google Fonts.

- Writan settings (added 2 Dec 2026, round 1) is opaque in every mode, like R5's Settings: a form stays on the panel. About Writan shows glass behind its two cards in the GPU mode.
