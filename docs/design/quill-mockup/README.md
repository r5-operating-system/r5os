<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5OS Contributors -->

# Quill mockup (2 Dec 2026)

The design is `../QUILL.md`. The main window of Quill, the R5 word processor, on a 1280 by 800 screen, with a report open that has an image and a table.

| File | What it shows |
|---|---|
| `quill.html` | The window. The bar at the top picks the scene (Text, Styles, Table, Image, Page, Find and replace, Settings: General, Settings: Files, About Quill), Light or Dark, Glass (GPU) or No GPU, and Notes or Clean. A hash opens a state directly, for example `quill.html#table-dark-glass-clean` |
| `quill-light.png` | Text tab, light, glass |
| `quill-dark.png` | Table selected, dark, glass |
| `quill-image-flat.png` | Image selected, light, no GPU |
| `quill-find-dark-flat.png` | Find and replace, dark, no GPU |
| `quill-general-light-glass.png` | Quill settings, General page, light, glass behind it |
| `quill-files-dark-flat.png` | Quill settings, Files page, dark, no GPU |
| `quill-about-light-glass.png` | About Quill, light, glass |
| `quill-about-dark-flat.png` | About Quill, dark, no GPU |
| `quill-icons.html`, `quill-icons.png` | The document icons chosen by the owner, with Haiku's current icons for comparison |
| `quill-app-icon.svg`, `quill-app-icon.html`, `quill-app-icon.png` | The app icon chosen by the owner (GPL-3.0-or-later: it uses the R5 pebble colours) |
| `haiku-icons/` | Haiku's own icons (MIT), converted from HVIF to SVG for this sheet only: StyledEdit, the text file, Word, PDF, and the PDF page without its flag (`page.svg`) |

The pictures are drawn with Edge (headless) at 1280 by 846.

- The frame is the R5 frame: yellow Haiku tab with close and zoom box, 1 px line. Colours are R5 Modern light (A1) and dark (A2) from `../THEMING.md`.
- The page is opaque white paper in every state; only the chrome is glass.
- The toolbar icons are line stand-ins; the real window uses Haiku icons and `libr5icons` glyphs.
- The desktop is `distro/artwork/r5-wallpaper.jpg`. The page opens in a browser without a server; Manrope and Source Serif 4 load from Google Fonts.

- Quill settings (added 2 Dec 2026, round 1) is opaque in every mode, like R5's Settings: a form stays on the panel. About Quill shows glass behind its two cards in the GPU mode.
