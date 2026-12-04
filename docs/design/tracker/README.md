<!-- SPDX-License-Identifier: MIT -->
<!-- SPDX-FileCopyrightText: 2026 R5 Operating System Contributors -->

# Tracker 2027 mockup (4 Dec 2026)

The design is `../TRACKER-2027.md`. Tracker on a 1280 by 800 screen, font 12, in the R5 frame: yellow Haiku tab, 1 px line, no sidebar, breadcrumbs, tabs or toolbar (#4821).

| File | What it shows |
|---|---|
| `tracker.html` | Every state. The bar at the top picks the scene, Light or Dark, Glass (GPU) or No GPU, and Notes or Clean. A hash opens a state directly, for example `tracker.html#zip-dark-flat-clean` |
| `preview-light-glass.png`, `preview-dark-flat.png` | Quick preview of a photo |
| `hover-light-glass.png`, `hover-dark-flat.png` | The preview button (the two zoom squares, as an outline) on the file under the mouse, in icon view and list view (choice 10) |
| `previewdoc-dark-glass.png` | Quick preview of a Writan document, with real pages (the later stage; the first version shows the text with its styles) |
| `foldersize-light-flat.png`, `foldersize-dark-glass.png` | Folder sizes in list view and the selection total |
| `zip-light-glass.png`, `zip-dark-flat.png` | A zip opened as a folder, and the copy queue with a waiting job |
| `conflict-light-flat.png`, `conflict-dark-glass.png` | The question when a file already exists |
| `rename-light-glass.png`, `rename-dark-flat.png` | Renaming eight files at once with F2 |
| `thumbs-dark-glass.png`, `thumbs-light-flat.png` | Thumbnails for PDF, documents and video |
| `haiku-icons/` | Haiku's MIME icons (MIT), converted from HVIF to SVG for this mockup only. `doc-*.svg` are the Writan document icons (Haiku's PDF page without its flag, with a format label, `docs/ICONS.md`), with PDF in red `#D63A2F` |

- The PNGs are drawn with Edge (headless) at 1280 by 800, with notes.
- Photos are drawn stand-ins (SVG); the video frame uses `distro/artwork/r5-wallpaper.jpg`.
- Noto Sans loads from Google Fonts.
- Glass: only the chrome (menu bar, count line, preview frame, alerts) is glass. The file list and the previewed picture or page stay opaque. In No GPU the same areas are the plain panel.
